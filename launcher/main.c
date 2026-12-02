#include "mono-api.h"
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/power.h>
#include <sys/stat.h>

#define DATA "ux0:data/Terraria"
#define MANAGED DATA "/managed"
/* The bootstrap Mono backs ordinary GC allocations with newlib memalign. */
unsigned int _newlib_heap_size_user = 320 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;
static SceUID log_fd = -1;

/* VitaSDK's pthread sem_post also signals the kernel when no thread is
 * waiting. That token survives a fast userspace wait and can incorrectly
 * satisfy a later Mono GC handshake. The multi-post path only wakes waiters. */
int __wrap_sem_post(sem_t *sem)
{
    return sem_post_multiple(sem, 1);
}
#ifdef TERRARIA_GRAPHICS
#include <SDL3/SDL.h>
#include <vitaGL.h>
extern const unsigned char vita_sdl3_symbols[];
extern const unsigned char vita_fna3d_symbols[];
extern const unsigned char vita_faudio_symbols[];
extern const char *vita_sdl_base_path;
static int trace_graphics;
#endif

static void output(const char *message)
{
    if (!message) return;
    sceClibPrintf("%s", message);
    if (log_fd >= 0) sceIoWrite(log_fd, message, strlen(message));
}

static int launch_probe(void)
{
    FILE *selection = fopen(DATA "/launch.txt", "r");
    if (!selection) return access(MANAGED "/Terraria.exe", F_OK) != 0;
    char target[32] = {0};
    fgets(target, sizeof(target), selection);
    fclose(selection);
    target[strcspn(target, "\r\n")] = '\0';
    return strcmp(target, "BootProbe.exe") == 0;
}

#ifdef TERRARIA_GRAPHICS
SDL_Window *__real_SDL_CreateWindow(const char *, int, int, SDL_WindowFlags);

SDL_Window *__wrap_SDL_CreateWindow(const char *title, int width, int height, SDL_WindowFlags flags)
{
    char message[128];
    snprintf(message, sizeof(message), "SDL window %dx%d flags=%llx\n", width, height,
             (unsigned long long)flags);
    output(message);
    /* FNA creates its window before Terraria applies its display settings. */
    return __real_SDL_CreateWindow(title, 960, 544, flags);
}

typedef struct {
    int width;
    int height;
    int color_format;
    int samples;
    SDL_Window *window;
    unsigned char fullscreen;
    int depth_format;
    int interval;
    int orientation;
    int usage;
} PresentationParameters;

void *__real_FNA3D_CreateDevice(PresentationParameters *, unsigned char);
void __real_FNA3D_ResetBackbuffer(void *, PresentationParameters *);

static void check_backbuffer(PresentationParameters *parameters)
{
    if (!trace_graphics) return;
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(parameters->window, &width, &height);
    char message[160];
    snprintf(message, sizeof(message), "Backbuffer %dx%d, drawable %dx%d, samples %d\n",
             parameters->width, parameters->height, width, height, parameters->samples);
    output(message);
}

void *__wrap_FNA3D_CreateDevice(PresentationParameters *parameters, unsigned char debug)
{
    check_backbuffer(parameters);
    return __real_FNA3D_CreateDevice(parameters, debug);
}

void __wrap_FNA3D_ResetBackbuffer(void *device, PresentationParameters *parameters)
{
    check_backbuffer(parameters);
    __real_FNA3D_ResetBackbuffer(device, parameters);
}

bool __real_VitaGLGlue_SwapWindow(SDL_Window *window);

bool __wrap_VitaGLGlue_SwapWindow(SDL_Window *window)
{
    static unsigned frame;
    if (trace_graphics && (++frame <= 5 || frame == 120)) {
        GLint active_target = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &active_target);
        char message[132];
        snprintf(message, sizeof(message), "Present %u: draw framebuffer %#x, status %#x\n",
                 frame, active_target, glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER));
        output(message);
    }
    return __real_VitaGLGlue_SwapWindow(window);
}

int __real_sceDisplaySetFrameBuf(const SceDisplayFrameBuf *, SceDisplaySetBufSync);

int __wrap_sceDisplaySetFrameBuf(const SceDisplayFrameBuf *buffer, SceDisplaySetBufSync sync)
{
    static unsigned frame;
    int result = __real_sceDisplaySetFrameBuf(buffer, sync);
    if (trace_graphics && buffer && (++frame <= 5 || frame == 120)) {
        char message[150];
        snprintf(message, sizeof(message), "Display %u: %ux%u, pitch %u, address %p, result %#x\n",
                 frame, buffer->width, buffer->height, buffer->pitch, buffer->base, result);
        output(message);
    }
    return result;
}

extern void *__real_VitaGLGlue_GetProcAddress(const char *name);
static void (*backend_get_integer)(GLenum, GLint *);

static void vita_get_integer(unsigned int parameter, int *value)
{
    if (parameter == 0x8824 /* GL_MAX_DRAW_BUFFERS */) {
        *value = 1;
        return;
    }
    backend_get_integer(parameter, value);
}

static void vita_blit(GLint src_x0, GLint src_y0, GLint src_x1, GLint src_y1,
                      GLint dst_x0, GLint dst_y0, GLint dst_x1, GLint dst_y1,
                      GLbitfield mask, GLenum filter)
{
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
        glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return;
    glBlitFramebuffer(src_x0, src_y0, src_x1, src_y1, dst_x0, dst_y0, dst_x1, dst_y1, mask, filter);
}

static void vita_blit_named(GLuint read, GLuint write,
                            GLint src_x0, GLint src_y0, GLint src_x1, GLint src_y1,
                            GLint dst_x0, GLint dst_y0, GLint dst_x1, GLint dst_y1,
                            GLbitfield mask, GLenum filter)
{
    if (glCheckNamedFramebufferStatus(read, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
        glCheckNamedFramebufferStatus(write, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return;
    glBlitNamedFramebuffer(read, write, src_x0, src_y0, src_x1, src_y1,
                           dst_x0, dst_y0, dst_x1, dst_y1, mask, filter);
}

void *__wrap_VitaGLGlue_GetProcAddress(const char *name)
{
    if (strcmp(name, "glGetIntegerv") == 0) {
        backend_get_integer = __real_VitaGLGlue_GetProcAddress(name);
        return (void *)vita_get_integer;
    }
    if (strcmp(name, "glBlitFramebuffer") == 0) return (void *)vita_blit;
    if (strcmp(name, "glBlitNamedFramebuffer") == 0) return (void *)vita_blit_named;
    return __real_VitaGLGlue_GetProcAddress(name);
}

int __real_sceIoGetstat(const char *, SceIoStat *);

int __wrap_sceIoGetstat(const char *path, SceIoStat *stat)
{
    /* The reference backend selects its single-thread mode with a file probe. */
    if (strcmp(path, "ux0:data/StardewValley/vita-gl-same-thread") == 0) {
        memset(stat, 0, sizeof(*stat));
        return 0;
    }
    return __real_sceIoGetstat(path, stat);
}

int __real_sceAppMgrAppParamGetString(int, int, char *, SceSize);

int __wrap_sceAppMgrAppParamGetString(int pid, int param, char *value, SceSize size)
{
    /* The reference vitaGL asks for 256 bytes into its 12-byte title buffer. */
    if (param == 12 && size == 256) size = 12;
    if (size) memset(value, 0, size);
    int result = __real_sceAppMgrAppParamGetString(pid, param, value, size);
    if (size) value[size - 1] = '\0';
    return result;
}
#endif

static void mono_print(const char *message, int stream)
{
    (void)stream;
    output(message);
}

static void mono_log(const char *domain, const char *level, const char *message,
                     int fatal, void *user)
{
    (void)user;
    output(domain); output("/"); output(level); output(": "); output(message); output("\n");
    if (fatal) {
        SceKernelFreeMemorySizeInfo free_mem;
        memset(&free_mem, 0, sizeof(free_mem));
        free_mem.size = sizeof(free_mem);
        sceKernelGetFreeMemorySize(&free_mem);
        char mem_info[192];
        snprintf(mem_info, sizeof(mem_info),
                 "MEM: gc_heap=%lld KB gc_used=%lld KB free_user=%d KB free_cdram=%d KB\n",
                 mono_gc_get_heap_size() / 1024, mono_gc_get_used_size() / 1024,
                 free_mem.size_user / 1024, free_mem.size_cdram / 1024);
        output(mem_info);
    }
}

static void unhandled(MonoObject *exception, void *user)
{
    (void)user;
    MonoClass *type = mono_object_get_class(exception);
    output("UNHANDLED: "); output(mono_class_get_namespace(type)); output(".");
    output(mono_class_get_name(type)); output("\n");
}

/* kubridge is optional during Vita3K bring-up. The dependency allocator falls
 * back to the SceKernel VM APIs when these unavailable extension calls fail. */
int kuKernelMemReserve(void) { return -1; }
int kuKernelMemCommit(void) { return -1; }
int kuKernelMemDecommit(void) { return -1; }
int kuKernelFlushCaches(void) { return -1; }

int main(void)
{
    sceIoMkdir(DATA, 0777);
    sceIoRemove(DATA "/launcher.log");
    log_fd = sceIoOpen(DATA "/launcher.log", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    output("Terraria Vita: native launcher start\n");
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    chdir(DATA);
    setenv("MONO_GC_PARAMS", "major=marksweep,nursery-size=4m,soft-heap-limit=204m", 1);
    setenv("MONO_DEBUG", "explicit-null-checks", 1);
    setenv("FNA_PLATFORM_BACKEND", "SDL3", 1);
    mono_trace_set_print_handler(mono_print);
    mono_trace_set_printerr_handler(mono_print);
    mono_trace_set_log_handler(mono_log, NULL);
    mono_trace_set_level_string("info");
    mono_install_unhandled_exception_hook(unhandled, NULL);
    mono_threads_set_default_stacksize(2 * 1024 * 1024);
    vita_native_install();
#ifdef TERRARIA_GRAPHICS
    trace_graphics = access(DATA "/trace-graphics", F_OK) == 0;
    vita_sdl_base_path = DATA "/";
    vita_native_register_library("SDL3", vita_sdl3_symbols);
    vita_native_register_library("FNA3D", vita_fna3d_symbols);
    vita_native_register_library("FAudio", vita_faudio_symbols);
#endif
    mono_set_dirs(DATA "/mono", DATA "/etc");
    char *paths[] = { MANAGED, DATA "/mono/4.5", NULL };
    mono_set_assemblies_path_direct(paths);
    mono_config_parse_memory("<configuration><dllmap dll=\"System.Native\" target=\"System.Native\" /></configuration>");
    int probe = launch_probe();
    mono_jit_set_aot_mode(probe ? MONO_AOT_MODE_INTERP_ONLY : MONO_AOT_MODE_NORMAL);
    output(probe ? "Terraria Vita: initializing Mono interpreter\n"
                 : "Terraria Vita: initializing Mono JIT\n");
    MonoDomain *domain = mono_jit_init_version("TerrariaVita", "v4.0.30319");
    if (!domain) { output("ERROR: Mono domain initialization failed\n"); return 1; }
    output("Terraria Vita: Mono initialized\n");
    const char *path = probe ? MANAGED "/BootProbe.exe" : MANAGED "/Terraria.exe";
    MonoAssembly *assembly = mono_domain_assembly_open(domain, path);
    if (!assembly) { output("ERROR: managed entry assembly not found\n"); return 2; }
    char *args[] = { (char *)path, NULL };
    output("Terraria Vita: entering managed code\n");
    int result = mono_jit_exec(domain, assembly, 1, args);
    output("Terraria Vita: managed code returned\n");
    /* The game owns the process. On Vita3K, stopping JIT worker threads via
     * mono_jit_cleanup can fail after the game loop exits. */
    if (probe) mono_jit_cleanup(domain);
    if (log_fd >= 0) sceIoClose(log_fd);
    sceKernelDelayThread(1000000);
    sceKernelExitProcess(result);
    return result;
}

#include "mono-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <sys/stat.h>

#define DATA "ux0:data/Terraria"
#define MANAGED DATA "/managed"
/* The bootstrap Mono backs ordinary GC allocations with newlib memalign. */
#ifndef TERRARIA_HEAP_MIB
#define TERRARIA_HEAP_MIB 304
#endif

#if defined(TERRARIA_GXM_PROBE) || defined(TERRARIA_GXM_RUNTIME)
void vita_register_gxm_fna3d(void);
#endif
unsigned int _newlib_heap_size_user = TERRARIA_HEAP_MIB * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 4 * 1024 * 1024;
static SceUID log_fd = -1;

#if defined(TERRARIA_GRAPHICS) || defined(TERRARIA_GXM_RUNTIME)
#include <SDL3/SDL.h>
#ifdef TERRARIA_VITAGL
#include <vitaGL.h>
extern const unsigned char vita_fna3d_symbols[];
static int trace_graphics;
static int profile_memory;
static unsigned blit_calls;
static unsigned blit_skipped;
static SceUInt64 blit_us;
#endif
extern const unsigned char vita_sdl3_symbols[];
extern const unsigned char vita_faudio_symbols[];
extern const char *vita_sdl_base_path;
#endif

static void output(const char *message)
{
    if (!message) return;
    sceClibPrintf("%s", message);
    if (log_fd >= 0) sceIoWrite(log_fd, message, strlen(message));
}

#if defined(TERRARIA_VITAGL) && defined(TERRARIA_KUBRIDGE)
void *__real_gpu_alloc_mapped_aligned_for_gpu(size_t alignment, size_t size);

void *__wrap_gpu_alloc_mapped_aligned_for_gpu(size_t alignment, size_t size)
{
    void *memory = __real_gpu_alloc_mapped_aligned_for_gpu(alignment, size);
    if (!memory) {
        char line[192];
        snprintf(line, sizeof(line),
                 "VitaGL allocation failed: bytes=%u align=%u free RAM=%u CDRAM=%u PHYCONT=%u\n",
                 (unsigned int)size, (unsigned int)alignment, (unsigned int)vglMemFree(VGL_MEM_RAM),
                 (unsigned int)vglMemFree(VGL_MEM_VRAM), (unsigned int)vglMemFree(VGL_MEM_PHYCONT));
        output(line);
    }
    return memory;
}
#endif

SceUID __real_sceKernelAllocMemBlock(const char *, SceKernelMemBlockType, SceSize, SceKernelAllocMemBlockOpt *);
SceUID __real_sceKernelAllocMemBlockForVM(const char *, SceSize);
static void record_mem_failure(const char *name, SceSize size, unsigned int type, SceUID result)
{
    SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
    sceKernelGetFreeMemorySize(&info);
    char line[220];
    snprintf(line, sizeof(line), "ALLOC FAILED %s type=%x size=%u err=%x user=%u cdram=%u phycont=%u\n",
             name, type, size, result, info.size_user, info.size_cdram, info.size_phycont);
    output(line);
}
SceUID __wrap_sceKernelAllocMemBlock(const char *name, SceKernelMemBlockType type, SceSize size, SceKernelAllocMemBlockOpt *opt)
{
    SceUID result = __real_sceKernelAllocMemBlock(name, type, size, opt);
    if (result < 0) record_mem_failure(name, size, type, result);
    return result;
}
SceUID __wrap_sceKernelAllocMemBlockForVM(const char *name, SceSize size)
{
    SceUID result = __real_sceKernelAllocMemBlockForVM(name, size);
    if (result < 0) record_mem_failure(name, size, 0, result);
    return result;
}
#ifndef TERRARIA_GXM_PROBE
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
#endif

typedef struct {
    uint32_t start_ms, duration_ms, buttons;
    uint8_t lx, ly;
} AutoInputStep;

static AutoInputStep auto_input[64];
static unsigned auto_input_count;

static void load_auto_input(void)
{
    FILE *file = fopen(DATA "/auto-input.txt", "r");
    if (!file) return;
    char line[128];
    while (auto_input_count < (unsigned)(sizeof(auto_input) / sizeof(auto_input[0])) &&
           fgets(line, sizeof(line), file)) {
        char *cursor = line;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0' || *cursor == '\r' || *cursor == '\n' || *cursor == '#') continue;
        uint32_t start_ms = 0, duration_ms = 0, buttons = 0;
        unsigned lx = 128, ly = 128;
        int parsed = sscanf(cursor, "%u %u %x %u %u", &start_ms, &duration_ms, &buttons, &lx, &ly);
        if (parsed >= 3) {
            auto_input[auto_input_count++] = (AutoInputStep){
                .start_ms = start_ms, .duration_ms = duration_ms, .buttons = buttons,
                .lx = (uint8_t)(lx > 255 ? 255 : lx), .ly = (uint8_t)(ly > 255 ? 255 : ly),
            };
        }
    }
    fclose(file);
    if (auto_input_count) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Terraria Vita: auto-input loaded (%u steps)\n", auto_input_count);
        output(msg);
    }
}

int __real_sceCtrlPeekBufferPositive2(int port, SceCtrlData *pad_data, int count);

int __wrap_sceCtrlPeekBufferPositive2(int port, SceCtrlData *pad_data, int count)
{
    int rc = __real_sceCtrlPeekBufferPositive2(port, pad_data, count);
    /* SDL3 polls port 1 first for the primary controller and falls back to port 0. */
    if (rc <= 0 || (port != 0 && port != 1) || auto_input_count == 0) return rc;
    static SceUInt64 last_poll_us, origin_us;
    static unsigned steady_polls;
    SceUInt64 now = sceKernelGetSystemTimeWide();
    if (origin_us == 0) {
        if (last_poll_us != 0 && (now - last_poll_us) < 500000ULL) ++steady_polls;
        else steady_polls = 0;
        last_poll_us = now;
        if (steady_polls >= 15) {
            origin_us = now;
            output("Terraria Vita: auto-input timeline started\n");
        }
        return rc;
    }
    uint32_t elapsed_ms = (uint32_t)((now - origin_us) / 1000ULL);
    for (unsigned s = 0; s < auto_input_count; ++s) {
        const AutoInputStep *step = &auto_input[s];
        if (elapsed_ms >= step->start_ms && elapsed_ms < step->start_ms + step->duration_ms) {
            for (int i = 0; i < rc; ++i) {
                pad_data[i].buttons |= step->buttons;
                if (step->lx != 128 || step->ly != 128) {
                    pad_data[i].lx = step->lx;
                    pad_data[i].ly = step->ly;
                }
            }
        }
    }
    return rc;
}

#if defined(TERRARIA_GRAPHICS) || defined(TERRARIA_GXM_RUNTIME)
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

#ifdef TERRARIA_VITAGL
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
    static unsigned swap_samples;
    static SceUInt64 sample_start_us;
    static SceUInt64 swap_sum_us;
    static SceUInt64 swap_max_us;
    if (trace_graphics || profile_memory) ++frame;
    if (trace_graphics && (frame <= 5 || frame == 120)) {
        GLint active_target = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &active_target);
        char message[132];
        snprintf(message, sizeof(message), "Present %u: draw framebuffer %#x, status %#x\n",
                 frame, active_target, glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER));
        output(message);
    }
    SceUInt64 start = profile_memory ? sceKernelGetSystemTimeWide() : 0;
    bool result = __real_VitaGLGlue_SwapWindow(window);
    if (profile_memory) {
        SceUInt64 now = sceKernelGetSystemTimeWide();
        if (!sample_start_us) sample_start_us = start;
        SceUInt64 elapsed = now - start;
        swap_sum_us += elapsed;
        if (elapsed > swap_max_us) swap_max_us = elapsed;
        if (++swap_samples >= 300 || now - sample_start_us >= 5000000) {
            char message[224];
            snprintf(message, sizeof(message),
                     "SWAP frames=%u mean=%.2fms max=%.2fms blit_calls=%u blit_skipped=%u blit_ms=%.2f\n",
                     swap_samples, (double)swap_sum_us / (1000.0 * swap_samples),
                     (double)swap_max_us / 1000.0,
                     blit_calls, blit_skipped, (double)blit_us / 1000.0);
            output(message);
            SceKernelFreeMemorySizeInfo info = { .size = sizeof(info) };
            if (sceKernelGetFreeMemorySize(&info) >= 0) {
                snprintf(message, sizeof(message),
                         "MEM frame=%u gc_heap=%lld KB gc_used=%lld KB free_user=%d KB free_cdram=%d KB free_phycont=%d KB\n",
                         frame, mono_gc_get_heap_size() / 1024, mono_gc_get_used_size() / 1024,
                         info.size_user / 1024, info.size_cdram / 1024, info.size_phycont / 1024);
                output(message);
            }
            sample_start_us = now;
            swap_samples = 0;
            swap_sum_us = swap_max_us = 0;
            blit_calls = blit_skipped = 0;
            blit_us = 0;
        }
    }
    return result;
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
    SceUInt64 start = profile_memory ? sceKernelGetSystemTimeWide() : 0;
    if (profile_memory) ++blit_calls;
    if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
        glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (profile_memory) {
            ++blit_skipped;
            blit_us += sceKernelGetSystemTimeWide() - start;
        }
        return;
    }
    glBlitFramebuffer(src_x0, src_y0, src_x1, src_y1, dst_x0, dst_y0, dst_x1, dst_y1, mask, filter);
    if (profile_memory) blit_us += sceKernelGetSystemTimeWide() - start;
}

static void vita_blit_named(GLuint read, GLuint write,
                            GLint src_x0, GLint src_y0, GLint src_x1, GLint src_y1,
                            GLint dst_x0, GLint dst_y0, GLint dst_x1, GLint dst_y1,
                            GLbitfield mask, GLenum filter)
{
    SceUInt64 start = profile_memory ? sceKernelGetSystemTimeWide() : 0;
    if (profile_memory) ++blit_calls;
    if (glCheckNamedFramebufferStatus(read, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
        glCheckNamedFramebufferStatus(write, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (profile_memory) {
            ++blit_skipped;
            blit_us += sceKernelGetSystemTimeWide() - start;
        }
        return;
    }
    glBlitNamedFramebuffer(read, write, src_x0, src_y0, src_x1, src_y1,
                           dst_x0, dst_y0, dst_x1, dst_y1, mask, filter);
    if (profile_memory) blit_us += sceKernelGetSystemTimeWide() - start;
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
        /* Keep the default single-thread path; allow an opt-in render thread
           experiment by creating ux0:data/Terraria/use-render-thread. */
        if (access(DATA "/use-render-thread", F_OK) == 0)
            return __real_sceIoGetstat(path, stat);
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
#endif /* TERRARIA_VITAGL */
#endif /* TERRARIA_GRAPHICS || TERRARIA_GXM_RUNTIME */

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

#ifndef TERRARIA_KUBRIDGE
/* Vita3K does not implement kubridge; this fallback is for emulator builds only. */
int kuKernelMemReserve(void) { return -1; }
int kuKernelMemCommit(void) { return -1; }
int kuKernelMemDecommit(void) { return -1; }
int kuKernelFlushCaches(void) { return -1; }
#else
extern void *vita_exec_alloc(size_t size);
extern const char *vita_exec_backend(void);
extern void vita_exec_shutdown(void);
#endif

#ifdef TERRARIA_MIXED_AOT
extern void *mono_aot_module_FNA_info;
extern void *mono_aot_module_ReLogic_info;
extern void *mono_aot_module_Terraria_info;
extern void mono_aot_register_module(void *);
#endif

int main(void)
{
    sceIoMkdir(DATA, 0777);
    sceIoRemove(DATA "/launcher.log");
    log_fd = sceIoOpen(DATA "/launcher.log", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    output("Terraria Vita: native launcher start\n");
    int arm_result = scePowerSetArmClockFrequency(444);
    int bus_result = scePowerSetBusClockFrequency(222);
    // The GPU starts on its lowest clock; raise it (and the crossbar) to the
    // console maximum before creating the graphics context.
    int gpu_before = scePowerGetGpuClockFrequency();
    int xbar_before = scePowerGetGpuXbarClockFrequency();
    int gpu_result = scePowerSetGpuClockFrequency(166);
    int xbar_result = scePowerSetGpuXbarClockFrequency(166);
    char clock_line[192];
    snprintf(clock_line, sizeof(clock_line), "CLOCK arm=%dMHz bus=%dMHz gpu=%dMHz xbar=%dMHz arm_result=%#x bus_result=%#x gpu_result=%#x xbar_result=%#x gpu_before=%d xbar_before=%d\n",
             scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency(),
             (unsigned int)arm_result, (unsigned int)bus_result, (unsigned int)gpu_result, (unsigned int)xbar_result, gpu_before, xbar_before);
    output(clock_line);
    chdir(DATA);
    setenv("MONO_GC_PARAMS", "major=marksweep,nursery-size=4m,soft-heap-limit=204m", 1);
    setenv("MONO_DEBUG", "explicit-null-checks", 1);
    setenv("FNA_PLATFORM_BACKEND", "SDL3", 1);
    mono_trace_set_print_handler(mono_print);
    mono_trace_set_printerr_handler(mono_print);
    mono_trace_set_log_handler(mono_log, NULL);
    mono_trace_set_level_string(access(DATA "/trace-mono", F_OK) == 0 ? "info" : "warning");
    mono_install_unhandled_exception_hook(unhandled, NULL);
    mono_threads_set_default_stacksize(2 * 1024 * 1024);
    vita_native_install();
#if defined(TERRARIA_GXM_PROBE) || defined(TERRARIA_GXM_RUNTIME)
    vita_register_gxm_fna3d();
#endif
#ifdef TERRARIA_GXM_RUNTIME
    output("Terraria Vita: graphics backend SceGxm (TERRARIA_GXM build)\n");
#endif
#if defined(TERRARIA_GRAPHICS) || defined(TERRARIA_GXM_RUNTIME)
#ifdef TERRARIA_VITAGL
    trace_graphics = access(DATA "/trace-graphics", F_OK) == 0;
    profile_memory = access(DATA "/profile-frames", F_OK) == 0;
#ifdef TERRARIA_KUBRIDGE
    SDL_SetHint("FNA3D_VITAGL_RAM_POOL_MB", TERRARIA_VITAGL_RAM_POOL_MB);
#else
    SDL_SetHint("FNA3D_VITAGL_RAM_POOL_MB", "8");
#endif
    vita_native_register_library("FNA3D", vita_fna3d_symbols);
#endif
    vita_sdl_base_path = DATA "/";
    vita_native_register_library("SDL3", vita_sdl3_symbols);
    vita_native_register_library("FAudio", vita_faudio_symbols);
#endif
    mono_set_dirs(DATA "/mono", DATA "/etc");
    char *paths[] = { MANAGED, DATA "/mono/4.5", NULL };
    mono_set_assemblies_path_direct(paths);
    mono_config_parse_memory("<configuration><dllmap dll=\"System.Native\" target=\"System.Native\" /></configuration>");
#ifdef TERRARIA_KUBRIDGE
    /* VM domains only allow writes on the opening thread. Fail before starting
     * Mono rather than falling back to a backend that crashes worker threads. */
    if (!vita_exec_alloc(64) || strcmp(vita_exec_backend(), "kubridge RWX") != 0) {
        output("ERROR: kubridge executable memory unavailable\n");
        vita_exec_shutdown();
        if (log_fd >= 0) sceIoClose(log_fd);
        return 1;
    }
#endif
#ifdef TERRARIA_GXM_PROBE
    int probe = 1;
#else
    int probe = launch_probe();
#endif
    mono_jit_set_aot_mode(probe ? MONO_AOT_MODE_INTERP_ONLY : MONO_AOT_MODE_NORMAL);
    output(probe ? "Terraria Vita: initializing Mono interpreter\n"
                 : "Terraria Vita: initializing Mono JIT\n");
#ifdef TERRARIA_MIXED_AOT
    if (!probe) {
        mono_aot_register_module(mono_aot_module_FNA_info);
        mono_aot_register_module(mono_aot_module_ReLogic_info);
        mono_aot_register_module(mono_aot_module_Terraria_info);
    }
#endif
    MonoDomain *domain = mono_jit_init_version("TerrariaVita", "v4.0.30319");
    if (!domain) {
        output("ERROR: Mono domain initialization failed\n");
#ifdef TERRARIA_KUBRIDGE
        vita_exec_shutdown();
#endif
        return 1;
    }
    output("Terraria Vita: Mono initialized\n");
    const char *path = probe ? MANAGED "/BootProbe.exe" : MANAGED "/Terraria.exe";
    MonoAssembly *assembly = mono_domain_assembly_open(domain, path);
    if (!assembly) {
        output("ERROR: managed entry assembly not found\n");
#ifdef TERRARIA_KUBRIDGE
        mono_jit_cleanup(domain);
        vita_exec_shutdown();
#endif
        return 2;
    }
    char *args[] = { (char *)path, NULL };
    load_auto_input();
    output("Terraria Vita: entering managed code\n");
    int result = mono_jit_exec(domain, assembly, 1, args);
    output("Terraria Vita: managed code returned\n");
    /* The game owns the process. On Vita3K, stopping JIT worker threads via
     * mono_jit_cleanup can fail after the game loop exits. */
#ifdef TERRARIA_KUBRIDGE
    mono_jit_cleanup(domain);
    vita_exec_shutdown();
#else
    if (probe) mono_jit_cleanup(domain);
#endif
    if (log_fd >= 0) sceIoClose(log_fd);
    sceKernelDelayThread(1000000);
    sceKernelExitProcess(result);
    return result;
}

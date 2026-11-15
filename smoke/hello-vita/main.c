#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>

#define APP_DIR "ux0:data/terraria-vita"

int main(void)
{
    const char *message = "hello-vita: toolchain ok\n";

    sceIoMkdir(APP_DIR, 0777);

    SceUID fd = sceIoOpen(APP_DIR "/smoke.txt",
                          SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd >= 0) {
        sceIoWrite(fd, message, strlen(message));
        sceIoClose(fd);
    }

    sceClibPrintf("hello-vita: toolchain ok\n");
    sceClibPrintf("hello-vita: wrote %s/smoke.txt\n", APP_DIR);
    sceKernelDelayThread(1000 * 1000);
    sceKernelExitProcess(0);
    return 0;
}

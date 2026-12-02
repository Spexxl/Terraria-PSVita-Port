#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tools/env.sh"
TC="$ROOT/external/stardew-toolchain/toolchain"
OUT="$ROOT/work/runtime"
mkdir -p "$OUT"
GRAPHICS=()
if [ "${RUNTIME_GRAPHICS:-1}" = 1 ]; then
    GRAPHICS+=(-DTERRARIA_GRAPHICS -Wl,--wrap=SDL_CreateWindow -Wl,--wrap=VitaGLGlue_GetProcAddress
        -Wl,--wrap=sceIoGetstat -Wl,--wrap=sceAppMgrAppParamGetString
        -Wl,--wrap=FNA3D_CreateDevice -Wl,--wrap=FNA3D_ResetBackbuffer
        -Wl,--wrap=VitaGLGlue_SwapWindow -Wl,--wrap=sceDisplaySetFrameBuf
        "$TC/launcher/vita_sdl3_table.c.obj" "$TC/launcher/vita_fna3d_table.c.obj"
        "$TC/launcher/vita_faudio_table.c.obj" "$TC/launcher/vita_sdl_overrides.c.obj"
        "$TC/launcher/vita_gl_glue.c.obj" "$TC/launcher/vita_glsl_rewrite.c.obj")
    for entry in LoadLibrary SetAttribute GetAttribute CreateContext DestroyContext GetProcAddress SwapWindow SetSwapInterval; do
        GRAPHICS+=("-Wl,--wrap=SDL_GL_$entry" "-Wl,--defsym=__wrap_SDL_GL_$entry=VitaGLGlue_$entry")
    done
    GRAPHICS+=(-lFNA3D -lFAudio -lSDL3 -lmojoshader -lvitaGL -lSceShaccCgExt -lvitashark -lmathneon -lstdc++ -ltaihen_stub)
fi
WRAPS=()
for function in open fopen stat lstat access mkdir rmdir unlink remove rename opendir chdir chmod truncate utime utimes realpath getcwd; do
    WRAPS+=("-Wl,--wrap=$function")
done
STUBS=()
for module in KernelThreadMgr KernelModulemgr KernelProcessmgr KernelSysmem Iofilemgr LibKernel Power Sysmodule AppMgr AppUtil Display Gxm Ctrl Touch Audio AudioIn CommonDialog Hid Motion Camera Net NetCtl Rtc ShaccCg KernelDmacMgr; do
    if [ -f "$VITASDK/arm-vita-eabi/lib/libSce${module}_stub.a" ]; then STUBS+=("-lSce${module}_stub"); fi
done
arm-vita-eabi-gcc -O2 -g -Wall -Wextra -Wl,-q -Wl,-Map,"$OUT/launcher.map" \
    -o "$OUT/launcher.elf" "$ROOT/launcher/main.c" "$ROOT/launcher/semaphore.c" \
    -L"$TC/lib" "${WRAPS[@]}" \
    -Wl,--wrap=sem_init,--wrap=sem_destroy,--wrap=sem_post,--wrap=sem_post_multiple,--wrap=sem_wait,--wrap=sem_trywait,--wrap=sem_timedwait -Wl,--wrap=sceKernelAllocMemBlock -Wl,--wrap=sceKernelAllocMemBlockForVM \
    -Wl,--start-group -lmonosgen-2.0 -lvitanative -lvitashim -lpthread -lm -lz \
    "${GRAPHICS[@]}" "${STUBS[@]}" -Wl,--end-group
vita-elf-create "$OUT/launcher.elf" "$OUT/launcher.velf"
vita-make-fself -c "$OUT/launcher.velf" "$OUT/eboot.bin"
vita-mksfoex -d ATTRIBUTE2=12 -s TITLE_ID=TRRA00002 -s APP_VER=00.02 \
    "Terraria Vita Runtime" "$OUT/param.sfo"
python3 "$ROOT/smoke/hello-vita/make-icon.py" "$OUT/icon0.png"
vita-pack-vpk -s "$OUT/param.sfo" -b "$OUT/eboot.bin" \
    -a "$OUT/icon0.png=sce_sys/icon0.png" "$OUT/terraria-runtime.vpk"
echo "Runtime VPK: $OUT/terraria-runtime.vpk"

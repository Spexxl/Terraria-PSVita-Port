#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tools/env.sh"
TC="$ROOT/external/stardew-toolchain/toolchain"
DEFAULT_OUT="$ROOT/work/runtime"
if [ "${RUNTIME_GXM_PROBE:-0}" = 1 ]; then DEFAULT_OUT="$ROOT/work/gxm-native/runtime"; fi
OUT="${RUNTIME_OUTPUT:-$DEFAULT_OUT}"
mkdir -p "$OUT"
KUBRIDGE_FLAGS=()
KUBRIDGE_LIBS=()
if [ "${RUNTIME_KUBRIDGE:-0}" = 1 ]; then
    # Generate only the imports we use; no dependency on a developer's SDK state.
    stub_dir="$OUT/kubridge-stubs"
    vita-libs-gen "$ROOT/tools/kubridge-imports.yml" "$stub_dir"
    for source in "$stub_dir"/*.S; do
        arm-vita-eabi-as --defsym GEN_WEAK_EXPORTS=0 "$source" -o "${source%.S}.o"
    done
    arm-vita-eabi-ar rcs "$stub_dir/libkubridge_stub.a" "$stub_dir"/*.o
    # Leave hardware RAM for the AOT image, executable arenas and vitaGL pools.
    KUBRIDGE_FLAGS=(-DTERRARIA_KUBRIDGE "-DTERRARIA_HEAP_MIB=${RUNTIME_HEAP_MIB:-256}"
        "-DTERRARIA_VITAGL_RAM_POOL_MB=\"${RUNTIME_VITAGL_RAM_POOL_MB:-24}\"")
    KUBRIDGE_LIBS=("$stub_dir/libkubridge_stub.a")
fi
GRAPHICS=()
VPK_ARGS=()
TITLE_ID=TRRA00002
if [ "${RUNTIME_GXM_PROBE:-0}" = 1 ]; then
    TITLE_ID=TRRA00005
    GXM_GENERATED=$(mktemp -d "$OUT/gxm.XXXXXXXX")
    trap 'rm -rf -- "$GXM_GENERATED"' EXIT
    bash "$ROOT/tools/extract-gxm-shaders.sh" > "$GXM_GENERATED/shaders.c"
    GRAPHICS=(-DTERRARIA_GXM_PROBE "$ROOT/launcher/gxm/device.c" "$ROOT/launcher/gxm/pipeline.c"
        "$ROOT/launcher/gxm/fna3d.c" "$ROOT/launcher/gxm/fna3d-mono.c" "$GXM_GENERATED/shaders.c")
    VPK_ARGS=(-a "$ROOT/smoke/gxm-vita/SDL-SHADERS-LICENSE.txt=SDL-SHADERS-LICENSE.txt")
elif [ "${RUNTIME_GRAPHICS:-1}" = 1 ]; then
    if [ "${RUNTIME_KUBRIDGE:-0}" = 1 ]; then
        GRAPHICS+=(-Wl,--wrap=gpu_alloc_mapped_aligned_for_gpu)
    fi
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
AOT_ARGS=()
if [ "${RUNTIME_MIXED_AOT:-0}" = 1 ]; then
    AOT_DIR="${VITA_WORK:-$ROOT/work/vita-managed}/aot-mixed"
    MANAGED="${VITA_WORK:-$ROOT/work/vita-managed}/src/Terraria/bin/Release/net472"
    python3 - "$AOT_DIR" "$MANAGED" "$MONO_BCL" <<'PY_CHECK'
import hashlib, json, pathlib, sys
aot, managed, bcl = map(pathlib.Path, sys.argv[1:])
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
report = json.loads((aot / "summary.json").read_text())
if report.get("profile") != "mixed" or report["mscorlibSha256"] != digest(bcl / "mscorlib.dll"):
    raise SystemExit("AOT mode or runtime BCL changed; regenerate mixed AOT")
entries = {entry["name"]: entry for entry in report["assemblies"]}
for name in ("FNA", "ReLogic", "Terraria"):
    entry = entries[name]
    assembly = managed / (name + (".exe" if name == "Terraria" else ".dll"))
    if digest(assembly) != entry["assemblySha256"] or digest(aot / (name + ".o")) != entry["objectSha256"]:
        raise SystemExit("AOT inputs changed for " + name + "; regenerate mixed AOT")
PY_CHECK
    mkdir -p "$OUT/aot-rx"
    for name in FNA ReLogic Terraria; do
        arm-vita-eabi-objcopy --set-section-flags .data.rel.ro=alloc,load,readonly,code,contents \
            "$AOT_DIR/$name.o" "$OUT/aot-rx/$name.o"
        AOT_ARGS+=("$OUT/aot-rx/$name.o")
    done
    AOT_ARGS+=(-DTERRARIA_MIXED_AOT -Wl,-T,"$ROOT/tools/aot-layout.ld")
fi
STUBS=()
for module in KernelThreadMgr KernelModulemgr KernelProcessmgr KernelSysmem Iofilemgr LibKernel Power Sysmodule AppMgr AppUtil Display Gxm Ctrl Touch Audio AudioIn CommonDialog Hid Motion Camera Net NetCtl Rtc ShaccCg KernelDmacMgr; do
    if [ -f "$VITASDK/arm-vita-eabi/lib/libSce${module}_stub.a" ]; then STUBS+=("-lSce${module}_stub"); fi
done
arm-vita-eabi-gcc -O2 -g -Wall -Wextra -Wl,-q -Wl,-Map,"$OUT/launcher.map" \
    -o "$OUT/launcher.elf" "$ROOT/launcher/main.c" "$ROOT/launcher/semaphore.c" "${AOT_ARGS[@]}" "${KUBRIDGE_FLAGS[@]}" \
    -L"$TC/lib" "${WRAPS[@]}" \
    -Wl,--wrap=sem_init,--wrap=sem_destroy,--wrap=sem_post,--wrap=sem_post_multiple,--wrap=sem_wait,--wrap=sem_trywait,--wrap=sem_timedwait -Wl,--wrap=sceKernelAllocMemBlock -Wl,--wrap=sceKernelAllocMemBlockForVM \
    -Wl,--start-group -lmonosgen-2.0 -lvitanative -lvitashim -lpthread -lm -lz \
    "${GRAPHICS[@]}" "${STUBS[@]}" "${KUBRIDGE_LIBS[@]}" -Wl,--end-group
if [ "${RUNTIME_MIXED_AOT:-0}" = 1 ]; then
    python3 "$ROOT/tools/verify-arm-aot-branches.py" "$OUT/launcher.elf"
fi
if [ "${RUNTIME_GXM_PROBE:-0}" = 1 ]; then
    symbols=$(arm-vita-eabi-nm "$OUT/launcher.elf")
    if ! rg -q ' [Tt] sceGxmDraw$' <<< "$symbols" || rg -q ' [Tt] (vgl[A-Z]|gl[A-Z]|egl[A-Z])' <<< "$symbols"; then
        echo 'ERROR: expected SceGxm and no OpenGL implementation in the Mono probe' >&2
        exit 1
    fi
fi
vita-elf-create "$OUT/launcher.elf" "$OUT/launcher.velf"
vita-make-fself -c "$OUT/launcher.velf" "$OUT/eboot.bin"
vita-mksfoex -d ATTRIBUTE2=12 -s TITLE_ID="$TITLE_ID" -s APP_VER=00.02 \
    "Terraria Vita Runtime" "$OUT/param.sfo"
python3 "$ROOT/smoke/hello-vita/make-icon.py" "$OUT/icon0.png"
vita-pack-vpk -s "$OUT/param.sfo" -b "$OUT/eboot.bin" \
    -a "$OUT/icon0.png=sce_sys/icon0.png" "${VPK_ARGS[@]}" "$OUT/terraria-runtime.vpk"
echo "Runtime VPK: $OUT/terraria-runtime.vpk"

#!/usr/bin/env bash
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
source "$ROOT/tools/env.sh"

OUT="$HERE/build"
mkdir -p "$OUT"

sdl_flags=$(arm-vita-eabi-pkg-config --static --libs-only-l sdl3)
read -r -a sdl_libs <<< "$sdl_flags"
arm-vita-eabi-gcc -O2 -Wall -Wextra -Werror -Wl,-q \
    "$HERE/main.c" -o "$OUT/gxm-probe.elf" "${sdl_libs[@]}"

symbols=$(arm-vita-eabi-nm "$OUT/gxm-probe.elf")
if ! grep -qE ' [Tt] sceGxmDraw$' <<< "$symbols" ||
    grep -qE ' [Tt] (vgl[A-Z]|gl[A-Z]|egl[A-Z]|SDL_GL_CreateContext_REAL$)' <<< "$symbols"; then
    echo 'ERROR: expected sceGxmDraw and no OpenGL implementation in the probe' >&2
    exit 1
fi

vita-elf-create "$OUT/gxm-probe.elf" "$OUT/gxm-probe.velf"
vita-make-fself -c "$OUT/gxm-probe.velf" "$OUT/eboot.bin"
vita-mksfoex -s TITLE_ID=TRRA00003 "Vita GXM Probe" "$OUT/param.sfo"
vita-pack-vpk -s "$OUT/param.sfo" -b "$OUT/eboot.bin" "$OUT/gxm-probe.vpk"
printf 'Ready: %s\n' "$OUT/gxm-probe.vpk"

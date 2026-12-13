#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/tools/env.sh"

OUT="$ROOT/work/gxm-native"
mkdir -p "$OUT"
BUILD=$(mktemp -d "$OUT/build.XXXXXXXX")
trap 'rm -rf -- "$BUILD"' EXIT

bash "$ROOT/tools/extract-gxm-shaders.sh" > "$BUILD/shaders.c"

shader_flags=()
name=gxm-native
title=TRRA00004
if [[ -n "${GXM_TEST_CLEAR_FRAGMENT:-}" ]]; then
    shader_flags+=('-DGXM_CLEAR_COLOR_UNIFORM="uniforms_float4"')
    name=gxm-effect
    title=TRRA00006
fi

arm-vita-eabi-gcc -g -O2 -Wall -Wextra -Werror -Wl,-q -I "$ROOT/launcher/gxm" \
    "${shader_flags[@]}" \
    "$ROOT/smoke/gxm-vita/native.c" "$ROOT/launcher/gxm/device.c" "$ROOT/launcher/gxm/pipeline.c" \
    "$ROOT/launcher/gxm/fna3d.c" "$BUILD/shaders.c" \
    -lSceGxm_stub -lSceDisplay_stub -lSceCtrl_stub -o "$BUILD/native.elf"
symbols=$(arm-vita-eabi-nm "$BUILD/native.elf")
if ! grep -qE ' [Tt] sceGxmDraw$' <<< "$symbols" || grep -qE ' [Tt] (SDL_|vgl[A-Z]|gl[A-Z]|egl[A-Z])' <<< "$symbols"; then
    echo 'ERROR: expected only the native GXM graphics path' >&2
    exit 1
fi
vita-elf-create "$BUILD/native.elf" "$BUILD/native.velf"
vita-make-fself -c "$BUILD/native.velf" "$BUILD/eboot.bin"
vita-mksfoex -s TITLE_ID="$title" "Native GXM Probe" "$BUILD/param.sfo"
vita-pack-vpk -s "$BUILD/param.sfo" -b "$BUILD/eboot.bin" \
    -a "$ROOT/smoke/gxm-vita/SDL-SHADERS-LICENSE.txt=SDL-SHADERS-LICENSE.txt" "$BUILD/gxm-native.vpk"
mv -- "$BUILD/gxm-native.vpk" "$OUT/$name.vpk"
printf 'Ready: %s\n' "$OUT/$name.vpk"

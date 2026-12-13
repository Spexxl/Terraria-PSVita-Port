#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/tools/env.sh"

OUT="$ROOT/work/gxm-native"
mkdir -p "$OUT"
BUILD=$(mktemp -d "$OUT/build.XXXXXXXX")
trap 'rm -rf -- "$BUILD"' EXIT

# Reuse the zlib-licensed sprite and clear shaders installed with SDL3. The native
# VPK embeds just the programs and links no code from SDL3 or vitaGL.
arm-vita-eabi-ar p "$VITASDK/arm-vita-eabi/lib/libSDL3.a" SDL_render_vita_gxm_tools.c.obj > "$BUILD/sdl.o"
arm-vita-eabi-objcopy --dump-section ".rodata=$BUILD/rodata" "$BUILD/sdl.o"
arm-vita-eabi-nm -S "$BUILD/sdl.o" > "$BUILD/symbols"
python3 - "$BUILD" > "$BUILD/shaders.c" <<'PY'
from pathlib import Path
import sys

work = Path(sys.argv[1])
data = (work / 'rodata').read_bytes()
symbols = {parts[-1]: parts[:3] for line in (work / 'symbols').read_text().splitlines()
           if len(parts := line.split()) == 4}
for name in ('gxm_shader_texture_v', 'gxm_shader_texture_f', 'gxm_shader_clear_v', 'gxm_shader_clear_f'):
    offset, size, kind = symbols[name]
    offset, size = int(offset, 16), int(size, 16)
    program = data[offset:offset + size]
    if kind.lower() != 'r' or len(program) != size or not program.startswith(b'GXP\0'):
        raise SystemExit(f'{name}: expected a read-only GXP program in SDL3')
    print(f'_Alignas(16) const unsigned char {name}[] = {{')
    for start in range(0, len(program), 16):
        print('    ' + ', '.join(f'0x{b:02x}' for b in program[start:start + 16]) + ',')
    print('};')
PY

arm-vita-eabi-gcc -g -O2 -Wall -Wextra -Werror -Wl,-q -I "$ROOT/launcher/gxm" \
    "$ROOT/smoke/gxm-vita/native.c" "$ROOT/launcher/gxm/device.c" "$ROOT/launcher/gxm/pipeline.c" "$BUILD/shaders.c" \
    -lSceGxm_stub -lSceDisplay_stub -lSceCtrl_stub -o "$BUILD/native.elf"
symbols=$(arm-vita-eabi-nm "$BUILD/native.elf")
if ! rg -q ' [Tt] sceGxmDraw$' <<< "$symbols" || rg -q ' [Tt] (SDL_|vgl[A-Z]|gl[A-Z]|egl[A-Z])' <<< "$symbols"; then
    echo 'ERROR: expected only the native GXM graphics path' >&2
    exit 1
fi
vita-elf-create "$BUILD/native.elf" "$BUILD/native.velf"
vita-make-fself -c "$BUILD/native.velf" "$BUILD/eboot.bin"
vita-mksfoex -s TITLE_ID=TRRA00004 "Native GXM Probe" "$BUILD/param.sfo"
vita-pack-vpk -s "$BUILD/param.sfo" -b "$BUILD/eboot.bin" \
    -a "$ROOT/smoke/gxm-vita/SDL-SHADERS-LICENSE.txt=SDL-SHADERS-LICENSE.txt" "$BUILD/gxm-native.vpk"
mv -- "$BUILD/gxm-native.vpk" "$OUT/gxm-native.vpk"
printf 'Ready: %s\n' "$OUT/gxm-native.vpk"

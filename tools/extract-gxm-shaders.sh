#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tools/env.sh"
BUILD=$(mktemp -d)
trap 'rm -rf -- "$BUILD"' EXIT

# Reuse the zlib-licensed sprite and clear shaders installed with SDL3. The native
# VPK embeds just the programs and links no code from SDL3 or vitaGL.
arm-vita-eabi-ar p "$VITASDK/arm-vita-eabi/lib/libSDL3.a" SDL_render_vita_gxm_tools.c.obj > "$BUILD/sdl.o"
arm-vita-eabi-objcopy --dump-section ".rodata=$BUILD/rodata" "$BUILD/sdl.o"
arm-vita-eabi-nm -S "$BUILD/sdl.o" > "$BUILD/symbols"
python3 - "$BUILD" "${GXM_TEST_CLEAR_FRAGMENT:-}" <<'PY'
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
    if name == 'gxm_shader_clear_f' and sys.argv[2]:
        program = Path(sys.argv[2]).read_bytes()
        if not program.startswith(b'GXP\0'):
            raise SystemExit('Expected a compiled fragment GXP file')
    print(f'_Alignas(16) const unsigned char {name}[] = {{')
    for start in range(0, len(program), 16):
        print('    ' + ', '.join(f'0x{b:02x}' for b in program[start:start + 16]) + ',')
    print('};')
PY

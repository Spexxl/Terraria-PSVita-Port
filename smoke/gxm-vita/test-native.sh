#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="$ROOT/work/gxm-native"
mkdir -p "$OUT"
export VITA3K_VIRTUAL_WORK
VITA3K_VIRTUAL_WORK=$(mktemp -d "$OUT/test.XXXXXXXX")
export VITA3K_RENDERER=Vulkan
runner="$ROOT/tools/vita3k-virtual.sh"
log="$VITA3K_VIRTUAL_WORK/vita3k-data/Vita3K/Vita3K/ux0/data/gxm-native.log"
capture="$VITA3K_VIRTUAL_WORK/frame.png"

cleanup() {
    result=$?
    trap - EXIT
    if (( result != 0 )); then
        if [[ -f "$log" ]]; then cat "$log" >&2; fi
        if [[ -f "$VITA3K_VIRTUAL_WORK/vita3k-virtual.log" ]]; then
            tail -60 "$VITA3K_VIRTUAL_WORK/vita3k-virtual.log" >&2
        fi
        if [[ -f "$VITA3K_VIRTUAL_WORK/display-runtime/mutter.log" ]]; then
            tail -25 "$VITA3K_VIRTUAL_WORK/display-runtime/mutter.log" >&2
        fi
    fi
    bash "$runner" stop || true
    rm -rf -- "$VITA3K_VIRTUAL_WORK"
    exit "$result"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

vpk="$OUT/gxm-native.vpk"
expected='PASS FNA3D to SceGxm: 8 frames with texture upload, clear, target and swap'
capture_name=vita3k.png
if [[ "${1:-}" == --effect ]]; then
    compiled="$ROOT/work/gxm-effects/compiler-report/ScreenShader/10.gxp"
    if [[ ! -s "$compiled" ]]; then
        printf 'Missing ScreenShader stage 10. Run the compiler probe with spirv-opt first.\n' >&2
        exit 1
    fi
    GXM_TEST_CLEAR_FRAGMENT="$compiled" bash "$ROOT/smoke/gxm-vita/build-native.sh"
    vpk="$OUT/gxm-effect.vpk"
    capture_name=vita3k-effect.png
elif [[ "${1:-}" == --managed || "${1:-}" == --managed-effect ]]; then
    source "$ROOT/tools/env.sh"
    data="$VITA3K_VIRTUAL_WORK/vita3k-data/Vita3K/Vita3K/ux0/data/Terraria"
    mkdir -p "$data/managed" "$data/mono/4.5"
    cp "$MONO_BCL/mscorlib.dll" "$data/mono/4.5/"
    csharp_flags=()
    xna_effect=0
    if [[ "$1" == --managed-effect ]]; then
        cp "$ROOT/work/gxm-effects/report/ScreenShader/effect.fxb" "$data/managed/ScreenShader.fxb"
        cp "$ROOT/work/gxm-effects/report/SpriteEffect/effect.fxb" "$data/managed/SpriteEffect.fxb"
        cp "$ROOT/work/gxm-effects/report/PixelShader/effect.fxb" "$data/managed/PixelShader.fxb"
        cp "$ROOT/work/gxm-effects/report/TileShader/effect.fxb" "$data/managed/TileShader.fxb"
        csharp_flags+=(-define:GXMEFFECT)
        xna_effect=1
    fi
    csc="$(dirname "$(readlink -f "$(command -v dotnet)")")/sdk/$(dotnet --version)/Roslyn/bincore/csc.dll"
    dotnet "$csc" -nologo -noconfig -nostdlib -unsafe "${csharp_flags[@]}" -r:"$MONO_BCL/mscorlib.dll" \
        -out:"$data/managed/BootProbe.exe" "$ROOT/smoke/gxm-vita/ManagedProbe.cs"
    RUNTIME_GXM_PROBE=1 RUNTIME_GXM_XNA_EFFECT="$xna_effect" RUNTIME_KUBRIDGE=0 RUNTIME_MIXED_AOT=0 \
        RUNTIME_OUTPUT="$VITA3K_VIRTUAL_WORK/runtime" bash "$ROOT/tools/build-runtime.sh"
    vpk="$VITA3K_VIRTUAL_WORK/runtime/terraria-runtime.vpk"
    log="$VITA3K_VIRTUAL_WORK/vita3k-virtual.log"
    expected='PASS managed FNA3D indexed draws to SceGxm: 8 frames'
    capture_name=vita3k-mono.png
    if [[ "$xna_effect" == 1 ]]; then
        expected='PASS managed XNA effect draws to SceGxm: 8 frames'
        capture_name=vita3k-mono-effect.png
    fi
fi

bash "$runner" run --frontend sdl -l 2 "$vpk"
for (( attempt=0; attempt<100; ++attempt )); do
    if grep -qF "$expected" "$log" 2>/dev/null; then break; fi
    sleep 0.2
done
grep -qF "$expected" "$log"

# Let the final buffer reach the display before reading the host window.
sleep 0.5
bash "$runner" screenshot "$capture"
python3 - "$capture" "$capture_name" <<'PY'
import shutil
import subprocess
import sys

path = sys.argv[1]
host = ['flatpak-spawn', '--host'] if shutil.which('flatpak-spawn') else []
size = subprocess.check_output(host + ['ffprobe', '-v', 'error', '-select_streams', 'v:0',
                                       '-show_entries', 'stream=width,height', '-of', 'csv=s=x:p=0', path], text=True)
width, height = map(int, size.strip().split('x'))
pixels = subprocess.check_output(host + ['ffmpeg', '-v', 'error', '-i', path, '-frames:v', '1',
                                         '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'])
expected = {
    (0.19, 0.40): (20, 20, 20),
    (0.33, 0.40): (0, 120, 100),
    (0.44, 0.40): (0, 120, 100),
    (0.57, 0.40): (240, 0, 0),
    (0.33, 0.61): (0, 0, 200),
    (0.57, 0.61): (240, 240, 0),
}
tolerances = {}
if sys.argv[2] in ('vita3k.png', 'vita3k-effect.png'):
    expected[(0.19, 0.40)] = (255, 255, 255)
    expected[(0.138, 0.173)] = (255, 0, 0)
    expected[(0.348, 0.173)] = (0, 255, 0)
    expected[(0.850, 0.302)] = (255, 255, 255)
    expected[(0.850, 0.711)] = (20, 20, 20)
    expected[(0.149, 0.506)] = (255, 255, 255)
    expected[(0.149, 0.791)] = (20, 20, 20)
if sys.argv[2] in ('vita3k-mono.png', 'vita3k-mono-effect.png'):
    expected = {(x, y): (64, 128, 191) if x < 0.25 else (240, 0, 0) if x < 0.5 else (0, 240, 0)
                for x, y in expected}
    expected[(0.33, 0.81)] = (240, 240, 0)
if sys.argv[2] == 'vita3k-mono.png':
    expected[(0.378, 0.197)] = (240, 0, 0)
    expected[(0.622, 0.197)] = (0, 240, 0)
    expected[(0.852, 0.548)] = (0, 240, 0)
    expected[(0.852, 0.248)] = (64, 128, 191)
    expected[(0.134, 0.787)] = (0, 240, 0)
    expected[(0.134, 0.260)] = (64, 128, 191)
    expected[(0.849, 0.171)] = (240, 0, 0)
    expected[(0.590, 0.760)] = (255, 255, 255)
    expected[(0.762, 0.760)] = (143, 143, 143)
    tolerances[(0.590, 0.760)] = 24
    tolerances[(0.762, 0.760)] = 24
if sys.argv[2] == 'vita3k-mono-effect.png':
    expected[(0.53, 0.81)] = (32, 184, 215)
    expected[(0.51, 0.81)] = (64, 128, 191)
    expected[(0.182, 0.275)] = (0, 0, 0)
    expected[(0.155, 0.317)] = (255, 255, 255)
    expected[(0.129, 0.191)] = (255, 255, 255)
for (x, y), color in expected.items():
    i = (int(y * height) * width + int(x * width)) * 3
    sample = tuple(pixels[i:i + 3])
    tolerance = tolerances.get((x, y), 2)
    if any(abs(a - b) > tolerance for a, b in zip(sample, color, strict=True)):
        raise SystemExit(f'pixel at ({x}, {y}): expected {color}, got {sample}')
print(f'Vita3K: {len(expected)} pixels matched the GXM output')
PY
mv -- "$capture" "$OUT/$capture_name"

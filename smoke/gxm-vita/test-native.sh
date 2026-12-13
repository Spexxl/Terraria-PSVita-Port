#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="$ROOT/work/gxm-native"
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

bash "$runner" run --frontend sdl -l 2 "$OUT/gxm-native.vpk"
for (( attempt=0; attempt<100; ++attempt )); do
    [[ ! -s "$log" ]] || break
    sleep 0.2
done
rg -qx 'PASS native SceGxm: 8 frames with indexed sprite batches, alpha and a render target' "$log"

# Let the final buffer reach the display before reading the host window.
sleep 0.5
bash "$runner" screenshot "$capture"
python3 - "$capture" <<'PY'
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
for (x, y), color in expected.items():
    i = (int(y * height) * width + int(x * width)) * 3
    sample = tuple(pixels[i:i + 3])
    if any(abs(a - b) > 2 for a, b in zip(sample, color, strict=True)):
        raise SystemExit(f'pixel at ({x}, {y}): expected {color}, got {sample}')
print(f'Vita3K: {len(expected)} pixels matched the GXM output')
PY
mv -- "$capture" "$OUT/vita3k.png"

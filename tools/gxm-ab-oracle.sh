#!/usr/bin/env bash
# A/B Visual Oracle for XNA Effects: evaluates the shared fixture on the host CPU
# (reference) and renders the exact same fixture on native SceGxm inside Vita3K's
# private virtual display, then compares pixel-by-pixel to produce diff-map.png
# and report.txt.
#
# Usage:
#   tools/gxm-ab-oracle.sh [options]
#
# Options:
#   --case <name>       Effect/fixture case name (default: SpriteEffect)
#   --tolerance <n>     Max per-channel RGB delta (0-255) allowed (default: 4)
#   --out <dir>         Output directory (default: work/gxm-qa/oracle/<case>)
#   --skip-gxm          Reuse existing gxm-window.png in --out (only re-run host ref + diff)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tools/env.sh"

CASE="SpriteEffect"
TOLERANCE=4
OUT_DIR=""
SKIP_GXM=0

while [ $# -gt 0 ]; do
    case "$1" in
        --case) CASE="$2"; shift 2 ;;
        --tolerance) TOLERANCE="$2"; shift 2 ;;
        --out) OUT_DIR="$2"; shift 2 ;;
        --skip-gxm) SKIP_GXM=1; shift ;;
        -h|--help)
            sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *) printf 'ERROR: unknown option: %s\n' "$1" >&2; exit 1 ;;
    esac
done

[ -n "$OUT_DIR" ] || OUT_DIR="$ROOT/work/gxm-qa/oracle/$CASE"
mkdir -p "$OUT_DIR"

SCENE_SRC="$ROOT/tests/gxm-oracle/OracleScene.cs"
PROBE_SRC="$ROOT/tests/gxm-oracle/OracleProbe.cs"
HOST_REF_SRC="$ROOT/tests/gxm-oracle/HostReference.cs"
FXB_SRC="$ROOT/work/gxm-effects/report/$CASE/effect.fxb"
if [ "$CASE" != "menu" ] && [ "$CASE" != "world" ]; then
    [ -f "$SCENE_SRC" ] || { printf 'ERROR: missing %s\n' "$SCENE_SRC" >&2; exit 1; }
    [ -f "$PROBE_SRC" ] || { printf 'ERROR: missing %s\n' "$PROBE_SRC" >&2; exit 1; }
    [ -f "$HOST_REF_SRC" ] || { printf 'ERROR: missing %s\n' "$HOST_REF_SRC" >&2; exit 1; }
    [ -f "$FXB_SRC" ] || { printf 'ERROR: missing %s (run make inspect-gxm-effects)\n' "$FXB_SRC" >&2; exit 1; }
fi

VITA_DATA="$ROOT/work/vita3k-data/Vita3K/Vita3K/ux0/data/Terraria"
VITA3K_LOG="$ROOT/work/vita3k-virtual.log"
RUNNER="$ROOT/tools/vita3k-virtual.sh"
CSC="$(dirname "$(readlink -f "$(command -v dotnet)")")/sdk/$(dotnet --version)/Roslyn/bincore/csc.dll"
MONO_HOST="${MONO_HOST:-$ROOT/external/mono-6.14.1/usr/bin/mono-sgen}"
MONO_HOST_BCL="${MONO_HOST_BCL:-$ROOT/external/mono-6.14.1/usr/lib/mono/4.5}"
MONO_HOST_CONFIG="${MONO_HOST_CONFIG:-$ROOT/external/mono-6.14.1/etc/mono/config}"
MONO_HOST_NATIVE="${MONO_HOST_NATIVE:-$ROOT/external/mono-6.14.1/usr/lib64}"

run_menu_gxm_leg() {
    mkdir -p "$VITA_DATA"
    rm -f "$VITA_DATA/managed.log" "$VITA_DATA/launcher.log"
    cleanup_menu() {
        bash "$RUNNER" stop >/dev/null 2>&1 || true
    }
    trap cleanup_menu EXIT

    printf '==> Booting Terraria (TRRA00002) in Vita3K virtual display for menu case\n'
    bash "$RUNNER" run --frontend sdl -l 2 -r TRRA00002

    local ok=0
    for _ in $(seq 1 180); do
        if [ -f "$VITA_DATA/managed.log" ] && grep -qE 'Vita: drew (main menu|menu frame)' "$VITA_DATA/managed.log" 2>/dev/null; then
            ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    sleep 0.5
    bash "$RUNNER" screenshot "$OUT_DIR/gxm-window.png" || true
    cp -f "$VITA3K_LOG" "$OUT_DIR/gxm.log" || true
    [ -f "$VITA_DATA/launcher.log" ] && cp -f "$VITA_DATA/launcher.log" "$OUT_DIR/gxm-launcher.log" || true
    [ -f "$VITA_DATA/managed.log" ] && cp -f "$VITA_DATA/managed.log" "$OUT_DIR/managed.log" || true
    bash "$RUNNER" stop
    trap - EXIT

    if [ "$ok" -ne 1 ]; then
        printf 'ERROR: Menu did not reach "Vita: drew main menu" (see %s/gxm.log)\n' "$OUT_DIR" >&2
        exit 1
    fi
}

run_world_gxm_leg() {
    mkdir -p "$VITA_DATA"
    rm -f "$VITA_DATA/managed.log" "$VITA_DATA/launcher.log"
    cleanup_world() {
        bash "$RUNNER" stop >/dev/null 2>&1 || true
    }
    trap cleanup_world EXIT

    printf '==> Booting Terraria (TRRA00002) in Vita3K virtual display for world case\n'
    bash "$RUNNER" run --frontend sdl -l 2 -r TRRA00002

    local menu_ok=0
    for _ in $(seq 1 180); do
        if [ -f "$VITA_DATA/managed.log" ] && grep -qE 'Vita: drew (main menu|menu frame)' "$VITA_DATA/managed.log" 2>/dev/null; then
            menu_ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    if [ "$menu_ok" -eq 1 ]; then
        sleep 2
        local win
        win="$(bash "$RUNNER" windows | awk '/960/{print $1; exit}')"
        for _ in 1 2 3; do
            [ -n "$win" ] || break
            bash "$RUNNER" exec env LD_LIBRARY_PATH="$ROOT/tools/xdotool/usr/lib64" \
                "$ROOT/tools/xdotool/usr/bin/xdotool" windowfocus --sync "$win" keydown x >/dev/null 2>&1 || true
            sleep 0.2
            bash "$RUNNER" exec env LD_LIBRARY_PATH="$ROOT/tools/xdotool/usr/lib64" \
                "$ROOT/tools/xdotool/usr/bin/xdotool" keyup x >/dev/null 2>&1 || true
            sleep 1.5
        done
    fi

    local world_ok=0
    for _ in $(seq 1 60); do
        if [ -f "$VITA_DATA/managed.log" ] && grep -q 'Vita: drew gameplay frame' "$VITA_DATA/managed.log" 2>/dev/null; then
            world_ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised|The app exited' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    sleep 0.5
    bash "$RUNNER" screenshot "$OUT_DIR/gxm-window.png" >/dev/null 2>&1 || true
    cp -f "$VITA3K_LOG" "$OUT_DIR/gxm.log" || true
    [ -f "$VITA_DATA/launcher.log" ] && cp -f "$VITA_DATA/launcher.log" "$OUT_DIR/gxm-launcher.log" || true
    [ -f "$VITA_DATA/managed.log" ] && cp -f "$VITA_DATA/managed.log" "$OUT_DIR/managed.log" || true
    [ -f "$VITA_DATA/client-crashlog.txt" ] && cp -f "$VITA_DATA/client-crashlog.txt" "$OUT_DIR/client-crashlog.txt" || true
    bash "$RUNNER" stop
    trap - EXIT

    if [ "$world_ok" -ne 1 ]; then
        printf 'ERROR: World did not reach "Vita: drew gameplay frame" (see %s/gxm.log and %s/managed.log)\n' "$OUT_DIR" "$OUT_DIR" >&2
        exit 1
    fi
}

if [ "$CASE" = "world" ]; then
    if [ "$SKIP_GXM" -eq 0 ]; then
        run_world_gxm_leg
    fi
    [ -f "$OUT_DIR/gxm-window.png" ] || { printf 'ERROR: missing %s/gxm-window.png\n' "$OUT_DIR" >&2; exit 2; }
    python3 - "$OUT_DIR/gxm-window.png" "$OUT_DIR/gxm.png" "$OUT_DIR/report.txt" "$OUT_DIR/managed.log" <<'PY'
import math, os, subprocess, sys

path_win, path_gxm, path_report, path_log = sys.argv[1:5]
size = subprocess.check_output(
    ["ffprobe", "-v", "error", "-select_streams", "v:0",
     "-show_entries", "stream=width,height", "-of", "csv=s=x:p=0", path_win], text=True
).strip()
ww, wh = map(int, size.split("x"))
raw = subprocess.check_output(
    ["ffmpeg", "-v", "error", "-i", path_win, "-frames:v", "1",
     "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
)
rw, rh = 960, 544
ox, oy = max(0, (ww - rw) // 2), max(0, wh - rh - 58)
if ww == rw and wh == rh:
    ox, oy = 0, 0
r_gxm = bytearray(rw * rh * 3)
for y in range(rh):
    s = ((oy + y) * ww + ox) * 3
    r_gxm[y * rw * 3:(y + 1) * rw * 3] = raw[s:s + rw * 3]
subprocess.run(
    ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
     "-s", f"{rw}x{rh}", "-i", "-", path_gxm], input=bytes(r_gxm), check=True
)

def region_stats(x0, y0, x1, y1):
    colors = set()
    lums = []
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * rw + x) * 3
            r, g, b = r_gxm[i], r_gxm[i + 1], r_gxm[i + 2]
            colors.add((r >> 3, g >> 3, b >> 3))
            lums.append(0.299 * r + 0.587 * g + 0.114 * b)
    mean = sum(lums) / len(lums)
    std = math.sqrt(sum((v - mean) ** 2 for v in lums) / len(lums))
    return len(colors), mean, std

full_c, full_m, full_s = region_stats(0, 0, rw, rh)
sky_c, sky_m, sky_s = region_stats(0, 0, rw, 160)
tiles_c, tiles_m, tiles_s = region_stats(100, 300, 860, 520)
player_c, player_m, player_s = region_stats(420, 220, 540, 340)
hud_c, hud_m, hud_s = region_stats(0, 0, 460, 90)
log_ok = os.path.isfile(path_log) and ("Vita: drew gameplay frame" in open(path_log, errors="ignore").read())

checks = [
    ("non_empty_frame", full_c >= 64 and full_s > 10.0, f"colors={full_c} std={full_s:.2f}"),
    ("sky_region", sky_c >= 8 and sky_m > 20.0, f"colors={sky_c} mean_lum={sky_m:.2f}"),
    ("tiles_region", tiles_c >= 16 and tiles_s > 8.0, f"colors={tiles_c} std={tiles_s:.2f}"),
    ("player_region", player_c >= 12 and player_s > 8.0, f"colors={player_c} std={player_s:.2f}"),
    ("hud_region", hud_c >= 12 and hud_s > 8.0, f"colors={hud_c} std={hud_s:.2f}"),
    ("managed_log_world", log_ok, "Vita: drew gameplay frame"),
]
lines = ["GXM Visual Oracle Structural Report — Case: world"]
failed = 0
for name, ok, info in checks:
    status = "PASS" if ok else "FAIL"
    if not ok:
        failed += 1
    lines.append(f"  [{status}] {name}: {info}")
report = "\n".join(lines) + "\n"
open(path_report, "w", encoding="utf-8").write(report)
print(report, end="")
sys.exit(1 if failed else 0)
PY
    exit $?
fi

if [ "$CASE" = "menu" ]; then
    if [ "$SKIP_GXM" -eq 0 ]; then
        run_menu_gxm_leg
    fi
    [ -f "$OUT_DIR/gxm-window.png" ] || { printf 'ERROR: missing %s/gxm-window.png\n' "$OUT_DIR" >&2; exit 2; }
    python3 - "$OUT_DIR/gxm-window.png" "$OUT_DIR/gxm.png" "$OUT_DIR/report.txt" "$OUT_DIR/managed.log" <<'PY'
import math, os, subprocess, sys

path_win, path_gxm, path_report, path_log = sys.argv[1:5]
size = subprocess.check_output(
    ["ffprobe", "-v", "error", "-select_streams", "v:0",
     "-show_entries", "stream=width,height", "-of", "csv=s=x:p=0", path_win], text=True
).strip()
ww, wh = map(int, size.split("x"))
raw = subprocess.check_output(
    ["ffmpeg", "-v", "error", "-i", path_win, "-frames:v", "1",
     "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
)
rw, rh = 960, 544
ox, oy = max(0, (ww - rw) // 2), max(0, wh - rh - 58)
if ww == rw and wh == rh:
    ox, oy = 0, 0
r_gxm = bytearray(rw * rh * 3)
for y in range(rh):
    s = ((oy + y) * ww + ox) * 3
    r_gxm[y * rw * 3:(y + 1) * rw * 3] = raw[s:s + rw * 3]
subprocess.run(
    ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
     "-s", f"{rw}x{rh}", "-i", "-", path_gxm], input=bytes(r_gxm), check=True
)

def region_stats(x0, y0, x1, y1):
    colors = set()
    lums = []
    bright = 0
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * rw + x) * 3
            r, g, b = r_gxm[i], r_gxm[i + 1], r_gxm[i + 2]
            colors.add((r >> 3, g >> 3, b >> 3))
            lum = 0.299 * r + 0.587 * g + 0.114 * b
            lums.append(lum)
            if lum > 160:
                bright += 1
    mean = sum(lums) / len(lums)
    std = math.sqrt(sum((v - mean) ** 2 for v in lums) / len(lums))
    return len(colors), mean, std, bright

full_c, full_m, full_s, _ = region_stats(0, 0, rw, rh)
sky_c, sky_m, sky_s, _ = region_stats(0, 20, rw, 140)
logo_c, logo_m, logo_s, logo_b = region_stats(200, 20, 760, 180)
menu_c, menu_m, menu_s, menu_b = region_stats(260, 200, 700, 460)
log_ok = True
if os.path.isfile(path_log):
    txt = open(path_log, errors="ignore").read()
    log_ok = ("Vita: drew menu frame" in txt) or ("Vita: drew main menu" in txt)

checks = [
    ("non_empty_frame", full_c >= 32 and full_s > 10.0, f"colors={full_c} std={full_s:.2f}"),
    ("sky_region", sky_c >= 8 and sky_m > 15.0, f"colors={sky_c} mean_lum={sky_m:.2f}"),
    ("logo_region", logo_c >= 16 and logo_s > 10.0, f"colors={logo_c} std={logo_s:.2f}"),
    ("menu_text_region", menu_s > 12.0 and menu_b > 10, f"std={menu_s:.2f} bright_px={menu_b}"),
    ("managed_log_menu", log_ok, "Vita: drew menu frame / main menu"),
]
lines = ["GXM Visual Oracle Structural Report — Case: menu"]
failed = 0
for name, ok, info in checks:
    status = "PASS" if ok else "FAIL"
    if not ok:
        failed += 1
    lines.append(f"  [{status}] {name}: {info}")
report = "\n".join(lines) + "\n"
open(path_report, "w", encoding="utf-8").write(report)
print(report, end="")
sys.exit(1 if failed else 0)
PY
    exit $?
fi

run_host_ref() {
    local ref_exe="$OUT_DIR/HostReference.exe"
    local ref_rgb="$OUT_DIR/ref.rgb"
    local ref_png="$OUT_DIR/ref.png"
    printf '==> Generating host CPU reference for %s\n' "$CASE"
    dotnet "$CSC" -nologo -noconfig -nostdlib -unsafe \
        -r:"$MONO_HOST_BCL/mscorlib.dll" \
        -out:"$ref_exe" "$SCENE_SRC" "$HOST_REF_SRC"
    MONO_PATH="$MONO_HOST_BCL" LD_LIBRARY_PATH="$MONO_HOST_NATIVE${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
        "$MONO_HOST" --config "$MONO_HOST_CONFIG" "$ref_exe" "$ref_rgb"
    ffmpeg -y -v error -f rawvideo -pix_fmt rgb24 -s 960x544 -i "$ref_rgb" "$ref_png"
    rm -f "$ref_rgb"
}

run_gxm_leg() {
    mkdir -p "$VITA_DATA/managed" "$VITA_DATA/mono/4.5"
    cp -f "$MONO_BCL/mscorlib.dll" "$VITA_DATA/mono/4.5/mscorlib.dll"
    cp -f "$FXB_SRC" "$VITA_DATA/managed/${CASE}.fxb"

    local launch_file="$VITA_DATA/launch.txt"
    local launch_bak=""
    [ -f "$launch_file" ] && launch_bak="$(cat "$launch_file")"
    ORACLE_LAUNCH_FILE="$launch_file"
    ORACLE_LAUNCH_BAK="$launch_bak"

    cleanup() {
        bash "$RUNNER" stop >/dev/null 2>&1 || true
        if [ -n "${ORACLE_LAUNCH_BAK:-}" ]; then
            printf '%s\n' "$ORACLE_LAUNCH_BAK" > "$ORACLE_LAUNCH_FILE"
        elif [ -n "${ORACLE_LAUNCH_FILE:-}" ]; then
            rm -f "$ORACLE_LAUNCH_FILE"
        fi
    }
    trap cleanup EXIT

    local runtime_dir="$OUT_DIR/runtime-gxm"
    mkdir -p "$runtime_dir"
    dotnet "$CSC" -nologo -noconfig -nostdlib -unsafe -define:GXM_ORACLE \
        -r:"$MONO_BCL/mscorlib.dll" \
        -out:"$VITA_DATA/managed/BootProbe.exe" "$SCENE_SRC" "$PROBE_SRC"
    printf 'BootProbe.exe\n' > "$launch_file"

    RUNTIME_GXM_PROBE=1 RUNTIME_GXM_XNA_EFFECT=1 RUNTIME_KUBRIDGE=0 RUNTIME_MIXED_AOT=0 \
        RUNTIME_OUTPUT="$runtime_dir" bash "$ROOT/tools/build-runtime.sh"

    local vpk="$runtime_dir/terraria-runtime.vpk"
    local done_file="$VITA_DATA/oracle-done.txt"
    rm -f "$done_file"

    printf '==> Running native GXM leg in Vita3K virtual display\n'
    bash "$RUNNER" run --frontend sdl -l 2 "$vpk"

    local ok=0
    for _ in $(seq 1 120); do
        if [ -f "$done_file" ] && grep -qF "gxm" "$done_file" 2>/dev/null; then
            ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.25
    done

    sleep 0.5
    # Move virtual cursor to top-left corner (5,5) outside the Vita3K window.
    bash "$RUNNER" click 5 5 >/dev/null 2>&1 || true
    sleep 0.1
    bash "$RUNNER" screenshot "$OUT_DIR/gxm-window.png" || true
    cp -f "$VITA3K_LOG" "$OUT_DIR/gxm.log" || true
    [ -f "$VITA_DATA/launcher.log" ] && cp -f "$VITA_DATA/launcher.log" "$OUT_DIR/gxm-launcher.log" || true
    bash "$RUNNER" stop
    trap - EXIT
    cleanup

    if [ "$ok" -ne 1 ]; then
        printf 'ERROR: GXM leg did not complete (see %s/gxm.log)\n' "$OUT_DIR" >&2
        exit 1
    fi
}

run_menu_gxm_leg() {
    mkdir -p "$VITA_DATA"
    rm -f "$VITA_DATA/managed.log" "$VITA_DATA/launcher.log"
    cleanup_menu() {
        bash "$RUNNER" stop >/dev/null 2>&1 || true
    }
    trap cleanup_menu EXIT

    printf '==> Booting Terraria (TRRA00002) in Vita3K virtual display for menu case\n'
    bash "$RUNNER" run --frontend sdl -l 2 -r TRRA00002

    local ok=0
    for _ in $(seq 1 180); do
        if [ -f "$VITA_DATA/managed.log" ] && grep -qE 'Vita: drew (main menu|menu frame)' "$VITA_DATA/managed.log" 2>/dev/null; then
            ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    sleep 0.5
    bash "$RUNNER" screenshot "$OUT_DIR/gxm-window.png" || true
    cp -f "$VITA3K_LOG" "$OUT_DIR/gxm.log" || true
    [ -f "$VITA_DATA/launcher.log" ] && cp -f "$VITA_DATA/launcher.log" "$OUT_DIR/gxm-launcher.log" || true
    [ -f "$VITA_DATA/managed.log" ] && cp -f "$VITA_DATA/managed.log" "$OUT_DIR/managed.log" || true
    bash "$RUNNER" stop
    trap - EXIT

    if [ "$ok" -ne 1 ]; then
        printf 'ERROR: Menu did not reach "Vita: drew main menu" (see %s/gxm.log)\n' "$OUT_DIR" >&2
        exit 1
    fi
}

run_world_gxm_leg() {
    mkdir -p "$VITA_DATA"
    rm -f "$VITA_DATA/managed.log" "$VITA_DATA/launcher.log"
    cleanup_world() {
        bash "$RUNNER" stop >/dev/null 2>&1 || true
    }
    trap cleanup_world EXIT

    printf '==> Booting Terraria (TRRA00002) in Vita3K virtual display for world case\n'
    bash "$RUNNER" run --frontend sdl -l 2 -r TRRA00002

    local menu_ok=0
    for _ in $(seq 1 180); do
        if [ -f "$VITA_DATA/managed.log" ] && grep -qE 'Vita: drew (main menu|menu frame)' "$VITA_DATA/managed.log" 2>/dev/null; then
            menu_ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    if [ "$menu_ok" -eq 1 ]; then
        sleep 2
        local win
        win="$(bash "$RUNNER" windows | awk '/960/{print $1; exit}')"
        for _ in 1 2 3; do
            [ -n "$win" ] || break
            bash "$RUNNER" exec env LD_LIBRARY_PATH="$ROOT/tools/xdotool/usr/lib64" \
                "$ROOT/tools/xdotool/usr/bin/xdotool" windowfocus --sync "$win" keydown x >/dev/null 2>&1 || true
            sleep 0.2
            bash "$RUNNER" exec env LD_LIBRARY_PATH="$ROOT/tools/xdotool/usr/lib64" \
                "$ROOT/tools/xdotool/usr/bin/xdotool" keyup x >/dev/null 2>&1 || true
            sleep 1.5
        done
    fi

    local world_ok=0
    for _ in $(seq 1 60); do
        if [ -f "$VITA_DATA/managed.log" ] && grep -q 'Vita: drew gameplay frame' "$VITA_DATA/managed.log" 2>/dev/null; then
            world_ok=1
            break
        fi
        if grep -qE 'SIGSEGV|Unhandled|FATAL|ExceptionRaised|The app exited' "$VITA3K_LOG" 2>/dev/null; then
            break
        fi
        sleep 0.5
    done

    sleep 0.5
    bash "$RUNNER" screenshot "$OUT_DIR/gxm-window.png" >/dev/null 2>&1 || true
    cp -f "$VITA3K_LOG" "$OUT_DIR/gxm.log" || true
    [ -f "$VITA_DATA/launcher.log" ] && cp -f "$VITA_DATA/launcher.log" "$OUT_DIR/gxm-launcher.log" || true
    [ -f "$VITA_DATA/managed.log" ] && cp -f "$VITA_DATA/managed.log" "$OUT_DIR/managed.log" || true
    [ -f "$VITA_DATA/client-crashlog.txt" ] && cp -f "$VITA_DATA/client-crashlog.txt" "$OUT_DIR/client-crashlog.txt" || true
    bash "$RUNNER" stop
    trap - EXIT

    if [ "$world_ok" -ne 1 ]; then
        printf 'ERROR: World did not reach "Vita: drew gameplay frame" (see %s/gxm.log and %s/managed.log)\n' "$OUT_DIR" "$OUT_DIR" >&2
        exit 1
    fi
}

if [ "$CASE" = "world" ]; then
    if [ "$SKIP_GXM" -eq 0 ]; then
        run_world_gxm_leg
    fi
    [ -f "$OUT_DIR/gxm-window.png" ] || { printf 'ERROR: missing %s/gxm-window.png\n' "$OUT_DIR" >&2; exit 2; }
    python3 - "$OUT_DIR/gxm-window.png" "$OUT_DIR/gxm.png" "$OUT_DIR/report.txt" "$OUT_DIR/managed.log" <<'PY'
import math, os, subprocess, sys

path_win, path_gxm, path_report, path_log = sys.argv[1:5]
size = subprocess.check_output(
    ["ffprobe", "-v", "error", "-select_streams", "v:0",
     "-show_entries", "stream=width,height", "-of", "csv=s=x:p=0", path_win], text=True
).strip()
ww, wh = map(int, size.split("x"))
raw = subprocess.check_output(
    ["ffmpeg", "-v", "error", "-i", path_win, "-frames:v", "1",
     "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
)
rw, rh = 960, 544
ox, oy = max(0, (ww - rw) // 2), max(0, wh - rh - 58)
if ww == rw and wh == rh:
    ox, oy = 0, 0
r_gxm = bytearray(rw * rh * 3)
for y in range(rh):
    s = ((oy + y) * ww + ox) * 3
    r_gxm[y * rw * 3:(y + 1) * rw * 3] = raw[s:s + rw * 3]
subprocess.run(
    ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
     "-s", f"{rw}x{rh}", "-i", "-", path_gxm], input=bytes(r_gxm), check=True
)

def region_stats(x0, y0, x1, y1):
    colors = set()
    lums = []
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * rw + x) * 3
            r, g, b = r_gxm[i], r_gxm[i + 1], r_gxm[i + 2]
            colors.add((r >> 3, g >> 3, b >> 3))
            lums.append(0.299 * r + 0.587 * g + 0.114 * b)
    mean = sum(lums) / len(lums)
    std = math.sqrt(sum((v - mean) ** 2 for v in lums) / len(lums))
    return len(colors), mean, std

full_c, full_m, full_s = region_stats(0, 0, rw, rh)
sky_c, sky_m, sky_s = region_stats(0, 0, rw, 160)
tiles_c, tiles_m, tiles_s = region_stats(100, 300, 860, 520)
player_c, player_m, player_s = region_stats(420, 220, 540, 340)
hud_c, hud_m, hud_s = region_stats(0, 0, 460, 90)
log_ok = os.path.isfile(path_log) and ("Vita: drew gameplay frame" in open(path_log, errors="ignore").read())

checks = [
    ("non_empty_frame", full_c >= 64 and full_s > 10.0, f"colors={full_c} std={full_s:.2f}"),
    ("sky_region", sky_c >= 8 and sky_m > 20.0, f"colors={sky_c} mean_lum={sky_m:.2f}"),
    ("tiles_region", tiles_c >= 16 and tiles_s > 8.0, f"colors={tiles_c} std={tiles_s:.2f}"),
    ("player_region", player_c >= 12 and player_s > 8.0, f"colors={player_c} std={player_s:.2f}"),
    ("hud_region", hud_c >= 12 and hud_s > 8.0, f"colors={hud_c} std={hud_s:.2f}"),
    ("managed_log_world", log_ok, "Vita: drew gameplay frame"),
]
lines = ["GXM Visual Oracle Structural Report — Case: world"]
failed = 0
for name, ok, info in checks:
    status = "PASS" if ok else "FAIL"
    if not ok:
        failed += 1
    lines.append(f"  [{status}] {name}: {info}")
report = "\n".join(lines) + "\n"
open(path_report, "w", encoding="utf-8").write(report)
print(report, end="")
sys.exit(1 if failed else 0)
PY
    exit $?
fi

if [ "$CASE" = "menu" ]; then
    if [ "$SKIP_GXM" -eq 0 ]; then
        run_menu_gxm_leg
    fi
    [ -f "$OUT_DIR/gxm-window.png" ] || { printf 'ERROR: missing %s/gxm-window.png\n' "$OUT_DIR" >&2; exit 2; }
    python3 - "$OUT_DIR/gxm-window.png" "$OUT_DIR/gxm.png" "$OUT_DIR/report.txt" "$OUT_DIR/managed.log" <<'PY'
import math, os, subprocess, sys

path_win, path_gxm, path_report, path_log = sys.argv[1:5]
size = subprocess.check_output(
    ["ffprobe", "-v", "error", "-select_streams", "v:0",
     "-show_entries", "stream=width,height", "-of", "csv=s=x:p=0", path_win], text=True
).strip()
ww, wh = map(int, size.split("x"))
raw = subprocess.check_output(
    ["ffmpeg", "-v", "error", "-i", path_win, "-frames:v", "1",
     "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
)
rw, rh = 960, 544
ox, oy = max(0, (ww - rw) // 2), max(0, wh - rh - 58)
if ww == rw and wh == rh:
    ox, oy = 0, 0
r_gxm = bytearray(rw * rh * 3)
for y in range(rh):
    s = ((oy + y) * ww + ox) * 3
    r_gxm[y * rw * 3:(y + 1) * rw * 3] = raw[s:s + rw * 3]
subprocess.run(
    ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
     "-s", f"{rw}x{rh}", "-i", "-", path_gxm], input=bytes(r_gxm), check=True
)

def region_stats(x0, y0, x1, y1):
    colors = set()
    lums = []
    bright = 0
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * rw + x) * 3
            r, g, b = r_gxm[i], r_gxm[i + 1], r_gxm[i + 2]
            colors.add((r >> 3, g >> 3, b >> 3))
            lum = 0.299 * r + 0.587 * g + 0.114 * b
            lums.append(lum)
            if lum > 160:
                bright += 1
    mean = sum(lums) / len(lums)
    std = math.sqrt(sum((v - mean) ** 2 for v in lums) / len(lums))
    return len(colors), mean, std, bright

full_c, full_m, full_s, _ = region_stats(0, 0, rw, rh)
sky_c, sky_m, sky_s, _ = region_stats(0, 20, rw, 140)
logo_c, logo_m, logo_s, logo_b = region_stats(200, 20, 760, 180)
menu_c, menu_m, menu_s, menu_b = region_stats(260, 200, 700, 460)
log_ok = True
if os.path.isfile(path_log):
    txt = open(path_log, errors="ignore").read()
    log_ok = ("Vita: drew menu frame" in txt) or ("Vita: drew main menu" in txt)

checks = [
    ("non_empty_frame", full_c >= 32 and full_s > 10.0, f"colors={full_c} std={full_s:.2f}"),
    ("sky_region", sky_c >= 8 and sky_m > 15.0, f"colors={sky_c} mean_lum={sky_m:.2f}"),
    ("logo_region", logo_c >= 16 and logo_s > 10.0, f"colors={logo_c} std={logo_s:.2f}"),
    ("menu_text_region", menu_s > 12.0 and menu_b > 10, f"std={menu_s:.2f} bright_px={menu_b}"),
    ("managed_log_menu", log_ok, "Vita: drew menu frame / main menu"),
]
lines = ["GXM Visual Oracle Structural Report — Case: menu"]
failed = 0
for name, ok, info in checks:
    status = "PASS" if ok else "FAIL"
    if not ok:
        failed += 1
    lines.append(f"  [{status}] {name}: {info}")
report = "\n".join(lines) + "\n"
open(path_report, "w", encoding="utf-8").write(report)
print(report, end="")
sys.exit(1 if failed else 0)
PY
    exit $?
fi

run_host_ref
if [ "$SKIP_GXM" -eq 0 ]; then
    run_gxm_leg
fi

[ -f "$OUT_DIR/gxm-window.png" ] || { printf 'ERROR: missing %s/gxm-window.png\n' "$OUT_DIR" >&2; exit 2; }

python3 - "$OUT_DIR/ref.png" "$OUT_DIR/gxm-window.png" "$OUT_DIR/gxm.png" \
    "$OUT_DIR/diff-map.png" "$OUT_DIR/report.txt" "$TOLERANCE" "$CASE" <<'PY'
import subprocess
import sys

path_ref, path_win, path_gxm, path_diff, path_report, tol_s, case_name = sys.argv[1:8]
tol = int(tol_s)

def read_rgb(path):
    size = subprocess.check_output(
        ["ffprobe", "-v", "error", "-select_streams", "v:0",
         "-show_entries", "stream=width,height", "-of", "csv=s=x:p=0", path],
        text=True,
    ).strip()
    w, h = map(int, size.split("x"))
    raw = subprocess.check_output(
        ["ffmpeg", "-v", "error", "-i", path, "-frames:v", "1",
         "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
    )
    return w, h, raw

rw, rh, r_ref = read_rgb(path_ref)
ww, wh, r_win = read_rgb(path_win)

# Crop exact 960x544 Vita framebuffer from the Vita3K SDL window capture.
# Locate the clear-color span at center row/col; fall back to (45, 65) if needed.
bg = (round(0.12 * 255), round(0.22 * 255), round(0.34 * 255))
def px_win(x, y):
    i = (y * ww + x) * 3
    return (r_win[i], r_win[i + 1], r_win[i + 2])

xs = [x for x in range(ww) if all(abs(px_win(x, wh // 2)[c] - bg[c]) <= 6 for c in range(3))]
ys = [y for y in range(wh) if all(abs(px_win(ww // 2, y)[c] - bg[c]) <= 6 for c in range(3))]
if xs and ys and (xs[-1] - xs[0] + 1) == rw and (ys[-1] - ys[0] + 1) == rh:
    ox, oy = xs[0], ys[0]
else:
    ox, oy = (ww - rw) // 2, wh - rh - 58
    if ox < 0 or oy < 0:
        raise SystemExit(f"Cannot crop {rw}x{rh} from window {ww}x{wh}")

r_gxm = bytearray(rw * rh * 3)
for y in range(rh):
    src_off = ((oy + y) * ww + ox) * 3
    dst_off = y * rw * 3
    r_gxm[dst_off:dst_off + rw * 3] = r_win[src_off:src_off + rw * 3]

subprocess.run(
    ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
     "-s", f"{rw}x{rh}", "-i", "-", path_gxm],
    input=bytes(r_gxm),
    check=True,
)

total_px = rw * rh
exact = 0
within_tol = 0
diff_px = 0
max_err = 0
abs_sum = 0
diff_rgb = bytearray(len(r_ref))

for i in range(0, len(r_ref), 3):
    dr = abs(r_ref[i] - r_gxm[i])
    dg = abs(r_ref[i + 1] - r_gxm[i + 1])
    db = abs(r_ref[i + 2] - r_gxm[i + 2])
    m = max(dr, dg, db)
    abs_sum += dr + dg + db
    if m > max_err:
        max_err = m
    if m == 0:
        exact += 1
    if m <= tol:
        within_tol += 1
        lum = (r_ref[i] + r_ref[i + 1] + r_ref[i + 2]) // 12
        diff_rgb[i] = lum
        diff_rgb[i + 1] = lum
        diff_rgb[i + 2] = lum
    else:
        diff_px += 1
        diff_rgb[i] = 255
        diff_rgb[i + 1] = min(255, m * 4) if m < 64 else 0
        diff_rgb[i + 2] = 255

subprocess.run(
    ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
     "-s", f"{rw}x{rh}", "-i", "-", path_diff],
    input=bytes(diff_rgb),
    check=True,
)

diff_pct = (diff_px * 100.0) / total_px
mae = abs_sum / (total_px * 3)
lines = [
    f"GXM Visual Oracle Report — Case: {case_name}",
    f"Reference:       Host CPU software evaluator ({rw}x{rh})",
    f"Tested:          Vita3K native SceGxm crop ({ox},{oy} {rw}x{rh} from {ww}x{wh})",
    f"Total pixels:    {total_px}",
    f"Tolerance:       <= {tol} per channel (0..255)",
    f"Exact match:     {exact} ({exact * 100.0 / total_px:.3f}%)",
    f"Within tol:      {within_tol} ({within_tol * 100.0 / total_px:.3f}%)",
    f"Differing px:    {diff_px} ({diff_pct:.4f}%)",
    f"Max channel err: {max_err}",
    f"Mean abs err:    {mae:.4f}",
    f"Diff map PNG:    {path_diff}",
]
report = "\n".join(lines) + "\n"
with open(path_report, "w", encoding="utf-8") as f:
    f.write(report)
print(report, end="")
PY

#!/usr/bin/env bash
# Automated QA capture & log verification on Vita3K's private virtual display.
# Never touches the user's real desktop session.
#
# Usage:
#   tools/gxm-qa-capture.sh run [options]
#   tools/gxm-qa-capture.sh snap <name> [--out <dir>]
#   tools/gxm-qa-capture.sh compare <dir_a> <dir_b>
#
# Run options:
#   --label <name>        Run label (default: gxm)
#   --out <dir>           Output directory (default: work/gxm-qa/<label>)
#   --title <id>          Installed Vita3K title ID (default: TRRA00002)
#   --vpk <path>          Run a VPK instead of an installed title ID
#   --profile             Ensure profile-frames marker exists before launch
#   --duration <sec>      Seconds to capture after menu/boot (default: 15)
#   --interval <sec>      Seconds between periodic screenshots (default: 5)
#   --boot-timeout <sec>  Max seconds to wait for main menu log (default: 45)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RUNNER="$ROOT/tools/vita3k-virtual.sh"
VITA_DATA_TERRARIA="$ROOT/work/vita3k-data/Vita3K/Vita3K/ux0/data/Terraria"
VITA3K_LOG="$ROOT/work/vita3k-virtual.log"

log()  { printf '==> %s\n' "$*"; }
die()  { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

scan_logs() {
    local out_dir="$1"
    local issues=0
    local patterns='SIGSEGV|Unhandled|FATAL|ALLOC FAILED|sceGxm.*(err|fail|invalid)|SceGxm.*(err|fail|invalid)'

    log "Scanning logs in $out_dir"
    for f in "$out_dir/vita3k-virtual.log" "$out_dir/launcher.log" "$out_dir/managed.log"; do
        [ -f "$f" ] || continue
        if grep -iEn "$patterns" "$f" > "$out_dir/$(basename "$f").errors.txt" 2>/dev/null; then
            local count
            count="$(wc -l < "$out_dir/$(basename "$f").errors.txt")"
            printf '  [WARN] %s: %s matching line(s) (see %s.errors.txt)\n' "$(basename "$f")" "$count" "$(basename "$f")"
            issues=$((issues + count))
        else
            rm -f "$out_dir/$(basename "$f").errors.txt"
            printf '  [OK]   %s: no fatal/GXM/alloc errors\n' "$(basename "$f")"
        fi
    done

    if [ -f "$out_dir/launcher.log" ]; then
        local mem_lines swap_lines
        mem_lines="$(grep -c 'MEM frame=' "$out_dir/launcher.log" || true)"
        swap_lines="$(grep -c 'SWAP frames=' "$out_dir/launcher.log" || true)"
        printf '  [INFO] launcher.log: %s MEM lines, %s SWAP blocks\n' "$mem_lines" "$swap_lines"
    fi
    if [ -f "$out_dir/managed.log" ]; then
        local prof_lines
        prof_lines="$(grep -c 'Vita: profile ' "$out_dir/managed.log" || true)"
        printf '  [INFO] managed.log: %s profile blocks\n' "$prof_lines"
        if [ "$prof_lines" -gt 0 ] && [ -f "$ROOT/tools/analyze-vita-profile.py" ]; then
            python3 "$ROOT/tools/analyze-vita-profile.py" "$(basename "$out_dir")=$out_dir" || true
        fi
    fi
    return 0
}

cmd_snap() {
    local name="${1:?usage: $0 snap <name> [--out <dir>]}"
    shift
    local out_dir="$ROOT/work/gxm-qa/manual"
    while [ $# -gt 0 ]; do
        case "$1" in
            --out) out_dir="$2"; shift 2 ;;
            *) die "unknown option for snap: $1" ;;
        esac
    done
    mkdir -p "$out_dir"
    bash "$RUNNER" screenshot "$out_dir/${name}.png"
}

cmd_compare() {
    local dir_a="${1:?usage: $0 compare <dir_a> <dir_b>}"
    local dir_b="${2:?usage: $0 compare <dir_a> <dir_b>}"
    [ -d "$dir_a" ] || die "missing directory: $dir_a"
    [ -d "$dir_b" ] || die "missing directory: $dir_b"

    python3 - "$dir_a" "$dir_b" <<'PY'
import glob
import os
import subprocess
import sys

dir_a, dir_b = sys.argv[1], sys.argv[2]
pngs_a = {os.path.basename(p): p for p in sorted(glob.glob(os.path.join(dir_a, "*.png")))}
pngs_b = {os.path.basename(p): p for p in sorted(glob.glob(os.path.join(dir_b, "*.png")))}
common = sorted(set(pngs_a) & set(pngs_b))

if not common:
    print("No matching PNG filenames to compare.")
    sys.exit(0)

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

print(f"{'Image':<28} {'Size':<12} {'MeanAbsDiff':>12} {'ChangedPx%':>12}")
print("-" * 68)
for name in common:
    wa, ha, ra = read_rgb(pngs_a[name])
    wb, hb, rb = read_rgb(pngs_b[name])
    if (wa, ha) != (wb, hb):
        print(f"{name:<28} {wa}x{ha} vs {wb}x{hb} (size mismatch)")
        continue
    total_px = wa * ha
    diff_sum = 0
    changed = 0
    for i in range(0, len(ra), 3):
        dr = abs(ra[i] - rb[i])
        dg = abs(ra[i + 1] - rb[i + 1])
        db = abs(ra[i + 2] - rb[i + 2])
        d = dr + dg + db
        if d > 6:
            changed += 1
        diff_sum += d
    mean_abs = diff_sum / (total_px * 3)
    changed_pct = (changed * 100.0) / total_px
    print(f"{name:<28} {wa}x{ha:<7} {mean_abs:12.3f} {changed_pct:11.2f}%")
PY

    if [ -f "$dir_a/managed.log" ] && [ -f "$dir_b/managed.log" ] && [ -f "$ROOT/tools/analyze-vita-profile.py" ]; then
        log "Profile comparison"
        python3 "$ROOT/tools/analyze-vita-profile.py" \
            "$(basename "$dir_a")=$dir_a" \
            "$(basename "$dir_b")=$dir_b" || true
    fi
}

cmd_run() {
    local label="gxm"
    local out_dir=""
    local title="TRRA00002"
    local vpk=""
    local use_profile=0
    local duration=15
    local interval=5
    local boot_timeout=45

    while [ $# -gt 0 ]; do
        case "$1" in
            --label) label="$2"; shift 2 ;;
            --out) out_dir="$2"; shift 2 ;;
            --title) title="$2"; shift 2 ;;
            --vpk) vpk="$2"; shift 2 ;;
            --profile) use_profile=1; shift ;;
            --duration) duration="$2"; shift 2 ;;
            --interval) interval="$2"; shift 2 ;;
            --boot-timeout) boot_timeout="$2"; shift 2 ;;
            *) die "unknown option: $1" ;;
        esac
    done

    [ -n "$out_dir" ] || out_dir="$ROOT/work/gxm-qa/$label"
    mkdir -p "$out_dir" "$VITA_DATA_TERRARIA"

    if [ "$use_profile" -eq 1 ]; then
        touch "$VITA_DATA_TERRARIA/profile-frames"
    fi

    cleanup() {
        bash "$RUNNER" stop >/dev/null 2>&1 || true
    }
    trap cleanup EXIT

    local args=(run --frontend sdl -l 2)
    if [ -n "$vpk" ]; then
        args+=("$vpk")
    else
        args+=(-r "$title")
    fi

    log "Starting Vita3K on private virtual display ($label)"
    bash "$RUNNER" "${args[@]}"

    local waited=0 menu_seen=0
    while [ "$waited" -lt "$boot_timeout" ]; do
        if [ -f "$VITA_DATA_TERRARIA/managed.log" ] && grep -q 'Vita: drew main menu' "$VITA_DATA_TERRARIA/managed.log" 2>/dev/null; then
            menu_seen=1
            break
        fi
        sleep 1
        waited=$((waited + 1))
    done

    if [ "$menu_seen" -eq 1 ]; then
        log "Main menu reached in ${waited}s"
    else
        log "Boot timeout (${boot_timeout}s) reached without 'Vita: drew main menu'; capturing current state"
    fi

    bash "$RUNNER" screenshot "$out_dir/01-boot-menu.png" || true

    local elapsed=0 step=2
    while [ "$elapsed" -lt "$duration" ]; do
        sleep "$interval"
        elapsed=$((elapsed + interval))
        local tag
        tag="$(printf '%02d-frame-%03ds.png' "$step" "$elapsed")"
        bash "$RUNNER" screenshot "$out_dir/$tag" || true
        step=$((step + 1))
    done

    log "Stopping Vita3K cleanly"
    bash "$RUNNER" stop
    trap - EXIT

    for src in "$VITA3K_LOG" "$VITA_DATA_TERRARIA/launcher.log" "$VITA_DATA_TERRARIA/managed.log"; do
        if [ -f "$src" ]; then
            cp -f "$src" "$out_dir/$(basename "$src")"
        fi
    done

    scan_logs "$out_dir"
    log "QA capture complete: $out_dir"
}

case "${1:-}" in
    run) shift; cmd_run "$@" ;;
    snap) shift; cmd_snap "$@" ;;
    compare) shift; cmd_compare "$@" ;;
    *)
        sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'
        exit 1
        ;;
esac

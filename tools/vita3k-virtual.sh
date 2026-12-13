#!/usr/bin/env bash
# Runs Vita3K on a private headless Mutter display.
# No window is ever created on the user's real session.
#
# Commands:
#   start                 start the headless Mutter display
#   stop                  stop Vita3K and the headless display
#   status                show display, PIDs and visible windows
#   run [vita3k args...]  start Mutter (if needed) and Vita3K with args
#   windows               list visible windows on the virtual display
#   screenshot [file]     capture the largest visible app window (PNG)
#   click <x> <y>         click at virtual-screen coordinates
#   key <keys...>         send keys (xdotool syntax)
#   type <text...>        type text
#   exec <cmd...>         run a host command with the virtual DISPLAY set
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/env.sh"
if [ -n "${VITA3K_VIRTUAL_APP:-}" ]; then
    VITA3K_APP="$VITA3K_VIRTUAL_APP"
elif [ -x "$ROOT/work/runtime/vita3k-current/AppDir/AppRun" ]; then
    VITA3K_APP="$ROOT/work/runtime/vita3k-current/AppDir/AppRun"
fi

VIRTUAL_WORK="${VITA3K_VIRTUAL_WORK:-$ROOT/work}"
RUNTIME="$VIRTUAL_WORK/display-runtime"
VITA_DATA="$VIRTUAL_WORK/vita3k-data"
MUTTER_LOG="$RUNTIME/mutter.log"
MUTTER_PID_FILE="$RUNTIME/mutter.pid"
MUTTER_XDG_FILE="$RUNTIME/mutter.xdg"
VITA3K_PID_FILE="$RUNTIME/vita3k.pid"
VITA3K_LOG="$VIRTUAL_WORK/vita3k-virtual.log"
SCREEN_ENV="$RUNTIME/display.env"
MUTTER_XDG_RUNTIME=""
XDO="$ROOT/tools/xdotool/usr/bin/xdotool"
XDO_LIB="$ROOT/tools/xdotool/usr/lib64"

log()  { printf '==> %s\n' "$*"; }
die()  { printf 'ERROR: %s\n' "$*" >&2; exit 1; }
host() {
    if command -v flatpak-spawn >/dev/null 2>&1; then
        flatpak-spawn --host "$@"
    else
        "$@"
    fi
}
host_env() {
    if command -v flatpak-spawn >/dev/null 2>&1; then
        flatpak-spawn --host env "$@"
    else
        env "$@"
    fi
}
have_host() { host sh -c "command -v $1 >/dev/null 2>&1"; }

[ -x "$VITA3K_APP" ] || die "Vita3K is not installed. Run: make setup"
[ -x "$XDO" ] || die "xdotool is not installed. Run: tools/install-virtual.sh"

mkdir -p "$RUNTIME" "$VITA_DATA/Vita3K/Vita3K/ux0/data"
chmod 700 "$RUNTIME"

start_mutter() {
    if [ -f "$MUTTER_PID_FILE" ] && [ -f "$SCREEN_ENV" ]; then
        # shellcheck source=/dev/null
        source "$SCREEN_ENV"
        if host kill -0 "$(cat "$MUTTER_PID_FILE")" 2>/dev/null && xdo getdisplaygeometry >/dev/null 2>&1; then
            return 0
        fi
    fi

    have_host mutter || die "mutter is not available on the host"
    have_host dbus-run-session || die "dbus-run-session is not available on the host"

    mkdir -p "$RUNTIME"
    chmod 700 "$RUNTIME"
    rm -f "$MUTTER_PID_FILE" "$VITA3K_PID_FILE" "$SCREEN_ENV"
    # Wayland socket paths must fit in sockaddr_un, including the XDG prefix.
    MUTTER_XDG_RUNTIME="$(host mktemp -d /tmp/vita3k-xdg.XXXXXXXX)"
    printf '%s\n' "$MUTTER_XDG_RUNTIME" > "$MUTTER_XDG_FILE"
    : > "$MUTTER_LOG"

    log "Starting headless Mutter (1280x720)"
    host sh -c "cd '$ROOT' || exit; nohup setsid env XDG_RUNTIME_DIR='$MUTTER_XDG_RUNTIME' HOME='$HOME' dbus-run-session -- mutter --headless --wayland --virtual-monitor 1280x720 > '$MUTTER_LOG' 2>&1 & echo \$! > '$MUTTER_PID_FILE'"

    local display_number="" auth=""
    for _ in $(seq 1 60); do
        display_number="$(sed -n 's/.*Using public X11 display \(:[0-9]*\).*/\1/p' "$MUTTER_LOG" | head -1)"
        auth="$(host sh -c 'for file in "$1"/.mutter-Xwaylandauth.*; do
            if [ -f "$file" ]; then printf "%s\n" "$file"; break; fi
        done' sh "$MUTTER_XDG_RUNTIME")"
        if [ -n "$display_number" ] && [ -n "$auth" ]; then break; fi
        sleep 0.2
    done
    [ -n "$display_number" ] || die "Mutter did not create an X11 display (see $MUTTER_LOG)"
    [ -n "$auth" ] || die "Mutter did not create an Xauthority file (see $MUTTER_LOG)"

    printf 'DISPLAY_NUM=%q\nAUTH=%q\nMUTTER_XDG_RUNTIME=%q\n' \
        "$display_number" "$auth" "$MUTTER_XDG_RUNTIME" > "$SCREEN_ENV"
    # shellcheck source=/dev/null
    source "$SCREEN_ENV"
    for _ in $(seq 1 40); do
        if xdo getdisplaygeometry >/dev/null 2>&1; then
            log "Virtual X11 display: $DISPLAY_NUM"
            return 0
        fi
        sleep 0.2
    done
    die "Cannot connect to virtual X11 display $DISPLAY_NUM (see $MUTTER_LOG)"
}

stop_vita3k() {
    if [ -f "$VITA3K_PID_FILE" ]; then
        local pid
        pid="$(cat "$VITA3K_PID_FILE")"
        host sh -c "kill -TERM -$pid 2>/dev/null || kill -TERM $pid 2>/dev/null || true; sleep 1; kill -KILL -$pid 2>/dev/null || kill -KILL $pid 2>/dev/null || true"
        rm -f "$VITA3K_PID_FILE"
    fi
}

stop_mutter() {
    if [ -f "$SCREEN_ENV" ]; then
        # shellcheck source=/dev/null
        source "$SCREEN_ENV"
    fi
    if [ -f "$MUTTER_PID_FILE" ]; then
        local pid
        pid="$(cat "$MUTTER_PID_FILE")"
        host sh -c "kill -TERM -$pid 2>/dev/null || kill -TERM $pid 2>/dev/null || true; sleep 1; kill -KILL -$pid 2>/dev/null || kill -KILL $pid 2>/dev/null || true"
        rm -f "$MUTTER_PID_FILE"
    fi
    if [ -f "$MUTTER_XDG_FILE" ]; then
        MUTTER_XDG_RUNTIME="$(cat "$MUTTER_XDG_FILE")"
        rm -f "$MUTTER_XDG_FILE"
    fi
    if [ -n "${MUTTER_XDG_RUNTIME:-}" ]; then
        host rm -rf -- "$MUTTER_XDG_RUNTIME"
    fi
    rm -f "$SCREEN_ENV"
}

start_vita3k() {
    start_mutter
    stop_vita3k

    log "Starting Vita3K on $DISPLAY_NUM: ${*:-<GUI>}"
    host sh -c '
        cd "$1" || exit
        log_file="$2"
        pid_file="$3"
        shift 3
        nohup setsid env -i "$@" > "$log_file" 2>&1 &
        echo "$!" > "$pid_file"
    ' sh "$ROOT" "$VITA3K_LOG" "$VITA3K_PID_FILE" \
        HOME="$HOME" PATH=/usr/bin:/bin DISPLAY="$DISPLAY_NUM" XAUTHORITY="$AUTH" \
        XDG_RUNTIME_DIR="$MUTTER_XDG_RUNTIME" XDG_DATA_HOME="$VITA_DATA" \
        XDG_CONFIG_HOME="$VITA_DATA/config" XDG_CACHE_HOME="$VITA_DATA/cache" \
        SDL_VIDEODRIVER=x11 QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME=none QT_OPENGL=software \
        MANGOHUD=0 VKBASALT=0 "$VITA3K_APP" -B "${VITA3K_RENDERER:-OpenGL}" "$@"
}

xdo() {
    host_env DISPLAY="$DISPLAY_NUM" XAUTHORITY="$AUTH" LD_LIBRARY_PATH="$XDO_LIB" "$XDO" "$@"
}

require_screen() {
    [ -f "$SCREEN_ENV" ] || die "virtual display is not running. Run: $0 start"
    # shellcheck source=/dev/null
    source "$SCREEN_ENV"
}

visible_windows() {
    xdo search --onlyvisible --name '.*' 2>/dev/null || true
}

list_windows() {
    require_screen
    local id name geo
    for id in $(visible_windows); do
        name="$(xdo getwindowname "$id" 2>/dev/null || true)"
        geo="$(xdo getwindowgeometry --shell "$id" 2>/dev/null | tr '\n' ' ' || true)"
        printf '%s | %s | %s\n' "$id" "$name" "$geo"
    done
}

pick_window() {
    require_screen
    local best="" best_area=0 id name geo w h area
    for id in $(visible_windows); do
        name="$(xdo getwindowname "$id" 2>/dev/null || true)"
        case "$name" in
            ""|"mutter guard window"|"Mutter") continue ;;
        esac
        geo="$(xdo getwindowgeometry --shell "$id" 2>/dev/null || true)"
        w="$(printf '%s\n' "$geo" | awk -F= '/^WIDTH=/{print $2}')"
        h="$(printf '%s\n' "$geo" | awk -F= '/^HEIGHT=/{print $2}')"
        [ -n "$w" ] && [ -n "$h" ] || continue
        area=$((w * h))
        if [ "$area" -gt "$best_area" ]; then
            best="$id"
            best_area="$area"
        fi
    done
    [ -n "$best" ] || return 1
    printf '%s\n' "$best"
}

screenshot() {
    require_screen
    local file="${1:-$ROOT/work/vita3k-screen.png}" id
    id="$(pick_window)" || die "no visible app window to capture (run a graphical app first)"
    have_host ffmpeg || die "ffmpeg is not available on the host"
    host_env DISPLAY="$DISPLAY_NUM" XAUTHORITY="$AUTH" ffmpeg -y -loglevel error \
        -f x11grab -draw_mouse 0 -window_id "$id" -i "$DISPLAY_NUM" -frames:v 1 -update 1 "$file"
    printf '%s\n' "$file"
}

usage() {
    sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
}

case "${1:-status}" in
    start)
        start_mutter
        ;;
    stop)
        stop_vita3k
        stop_mutter
        log "Stopped"
        ;;
    status)
        if [ ! -f "$SCREEN_ENV" ]; then
            echo "virtual display: stopped"
            exit 0
        fi
        # shellcheck source=/dev/null
        source "$SCREEN_ENV"
        echo "virtual display: $DISPLAY_NUM"
        echo "xauthority:      $AUTH"
        [ -f "$VITA3K_PID_FILE" ] && echo "Vita3K PID:      $(cat "$VITA3K_PID_FILE")" || echo "Vita3K PID:      not running"
        echo "windows:"
        list_windows | sed 's/^/  /'
        ;;
    run)
        shift
        start_vita3k "$@"
        log "Vita3K log: $VITA3K_LOG"
        ;;
    windows)
        list_windows
        ;;
    screenshot)
        shift
        screenshot "$@"
        ;;
    click)
        shift
        [ $# -eq 2 ] || die "usage: $0 click <x> <y>"
        require_screen
        xdo mousemove "$1" "$2" click 1
        ;;
    key)
        shift
        require_screen
        xdo key --clearmodifiers "$@"
        ;;
    type)
        shift
        require_screen
        xdo type --clearmodifiers --delay 20 "$*"
        ;;
    exec)
        shift
        require_screen
        host_env DISPLAY="$DISPLAY_NUM" XAUTHORITY="$AUTH" "$@"
        ;;
    -h|--help|help)
        usage
        ;;
    *)
        die "unknown command: $1 (use --help)"
        ;;
esac

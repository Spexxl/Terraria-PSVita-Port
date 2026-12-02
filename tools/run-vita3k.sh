#!/usr/bin/env bash
# Opens Vita3K with project-local data.
# Passes all arguments to Vita3K; use --host under Flatpak if the GUI fails.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/env.sh"

# Delegate automated/headless runs to the private virtual display.
if [ "${1:-}" = "--virtual" ]; then
    shift
    exec "$ROOT/tools/vita3k-virtual.sh" run "$@"
fi

APP="${VITA3K_VISIBLE_APP:-$ROOT/tools/vita3k/AppRun}"
if [ ! -x "$APP" ]; then
    echo "ERROR: Vita3K is not installed. Run: make setup" >&2
    exit 1
fi

mkdir -p "$VITA3K_DATA_HOME" \
    "$ROOT/work/vita3k-data/config" \
    "$ROOT/work/vita3k-data/cache"
export XDG_DATA_HOME="$VITA3K_DATA_HOME"
export XDG_CONFIG_HOME="$ROOT/work/vita3k-data/config"
export XDG_CACHE_HOME="$ROOT/work/vita3k-data/cache"

if [ "${1:-}" = "--host" ]; then
    shift
    command -v flatpak-spawn >/dev/null 2>&1 || {
        echo "ERROR: flatpak-spawn is not available" >&2
        exit 1
    }
    exec flatpak-spawn --host env \
        XDG_DATA_HOME="$VITA3K_DATA_HOME" \
        XDG_CONFIG_HOME="$ROOT/work/vita3k-data/config" \
        XDG_CACHE_HOME="$ROOT/work/vita3k-data/cache" \
        "$APP" "$@"
fi

if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -z "${DISPLAY:-}" ] && [ -z "${QT_QPA_PLATFORM:-}" ]; then
    echo "WARNING: no display; using QT_QPA_PLATFORM=offscreen (the GUI will not appear)." >&2
    export QT_QPA_PLATFORM=offscreen
fi

exec "$APP" "$@"

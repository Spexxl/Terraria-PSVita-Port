#!/usr/bin/env bash
# Checks the development environment and reports what is missing.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/env.sh"
# shellcheck source=/dev/null
source "$ROOT/tools/versions.env"

ok_count=0
miss_count=0
warn_count=0

ok()   { printf '  [OK]   %s\n' "$*"; ok_count=$((ok_count + 1)); }
miss() { printf '  [MISS] %s\n' "$*"; miss_count=$((miss_count + 1)); }
warn() { printf '  [WARN] %s\n' "$*"; warn_count=$((warn_count + 1)); }

printf 'Terraria PS Vita environment\n'
printf 'Project: %s\n\n' "$ROOT"

printf 'Required tools:\n'
for cmd in git python3 curl tar xz make gcc cmake ninja; do
    if command -v "$cmd" >/dev/null 2>&1; then
        ok "$cmd: $(command -v "$cmd")"
    else
        miss "$cmd"
    fi
done

if command -v dotnet >/dev/null 2>&1; then
    ver="$(dotnet --version 2>/dev/null || true)"
    major="${ver%%.*}"
    if [ -n "$ver" ] && [ "${major:-0}" -ge 8 ]; then
        ok "dotnet: $ver"
    else
        miss "dotnet >= 8 (found: ${ver:-none})"
    fi
else
    miss "dotnet >= 8"
fi

if command -v ilspycmd >/dev/null 2>&1; then
    ok "$(ilspycmd --version 2>/dev/null | head -1)"
else
    miss "ilspycmd"
fi

printf '\nVitaSDK:\n'
if [ -x "$VITASDK/bin/arm-vita-eabi-gcc" ]; then
    ok "arm-vita-eabi-gcc: $(arm-vita-eabi-gcc --version | head -1)"
else
    miss "arm-vita-eabi-gcc (VitaSDK)"
fi
for tool in vita-elf-create vita-make-fself vita-pack-vpk vita-mksfoex vdpm; do
    command -v "$tool" >/dev/null 2>&1 && ok "$tool" || miss "$tool"
done
if [ -f "$VITASDK/arm-vita-eabi/lib/libvitaGL.a" ] && [ -f "$VITASDK/arm-vita-eabi/lib/libSDL3.a" ]; then
    ok "vitaGL + SDL3 libraries"
else
    miss "vitaGL/SDL3 libraries (run make setup)"
fi

printf '\nVita3K:\n'
if [ -x "$VITA3K_APP" ] && "$VITA3K_APP" -v >/dev/null 2>&1; then
    ok "Vita3K: $("$VITA3K_APP" -v 2>/dev/null | head -1)"
else
    miss "Vita3K (tools/vita3k)"
fi
if [ -n "$(find "$VITA3K_DATA_HOME/Vita3K/Vita3K/vs0" -type f -print -quit 2>/dev/null)" ]; then
    ok "Vita3K system firmware installed"
else
    warn "Vita3K firmware not installed (run make install-firmware)"
fi
if [ -n "$(find "$VITA3K_DATA_HOME/Vita3K/Vita3K/sa0" -type f -print -quit 2>/dev/null)" ]; then
    ok "Vita3K font package installed"
else
    warn "Vita3K font package not installed (run make install-firmware)"
fi
if [ -d /dev/dri ] && [ -n "$(ls -A /dev/dri 2>/dev/null)" ]; then
    ok "/dev/dri available"
else
    warn "/dev/dri missing: Vita3K may fall back to software"
fi
if ls /usr/share/vulkan/icd.d/*.json >/dev/null 2>&1; then
    ok "Vulkan ICD(s): $(ls /usr/share/vulkan/icd.d/*.json 2>/dev/null | xargs -n1 basename | tr '\n' ' ')"
else
    warn "no Vulkan ICD found"
fi
if [ -n "${WAYLAND_DISPLAY:-}" ] || [ -n "${DISPLAY:-}" ]; then
    ok "display: ${WAYLAND_DISPLAY:-$DISPLAY}"
else
    warn "no WAYLAND_DISPLAY/DISPLAY: the Vita3K GUI will not open"
fi

printf '\nVirtual display:\n'
for cmd in mutter dbus-run-session ffmpeg; do
    if flatpak-spawn --host sh -c "command -v $cmd >/dev/null 2>&1" 2>/dev/null; then
        ok "$cmd (host)"
    else
        warn "$cmd missing on the host"
    fi
done
if [ -x "$ROOT/tools/xdotool/usr/bin/xdotool" ] && [ -f "$ROOT/tools/xdotool/usr/lib64/libxdo.so.3" ]; then
    ok "xdotool (local)"
else
    warn "xdotool missing (run make install-virtual)"
fi
if [ -f "$ROOT/work/display-runtime/display.env" ] \
    && flatpak-spawn --host sh -c "pgrep -f '[m]utter --headless --wayland --virtual-monitor 1280x720' >/dev/null 2>&1" 2>/dev/null; then
    ok "headless Mutter running (make vita3k-screenshot / make vita3k-stop)"
else
    warn "headless Mutter not running (make vita3k-virtual)"
fi

printf '\nGame and references:\n'
GAME_DIR="${TERRARIA_GAME_DIR:-$ROOT/game/Terraria}"
if [ -f "$GAME_DIR/Terraria.exe" ]; then
    ok "user Terraria: $GAME_DIR"
else
    warn "Terraria not found at $GAME_DIR (see game/README.md)"
fi
if [ -f "$ROOT/external/terraria-decomp/_src/Terraria.csproj" ]; then
    commit="$(git -C "$ROOT/external/terraria-decomp" rev-parse --short HEAD 2>/dev/null || echo '?')"
    ok "reference source: commit $commit"
else
    warn "reference source missing (make fetch-reference)"
fi
if [ -x "$MONO_CROSS" ]; then
    ok "Mono cross AOT: $("$MONO_CROSS" --version 2>/dev/null | head -1)"
else
    warn "reference toolchain missing (make fetch-toolchain)"
fi
if [ -f "$MONO_BCL/mscorlib.dll" ]; then
    ok "reference Mono BCL: $MONO_BCL"
else
    warn "reference BCL missing"
fi

printf '\nSummary: %d ok, %d warning(s), %d missing\n' "$ok_count" "$warn_count" "$miss_count"
[ "$miss_count" -eq 0 ]

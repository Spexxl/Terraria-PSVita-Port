#!/usr/bin/env bash
# Installs/verifies the project-local tools. Idempotent.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/versions.env"

log()  { printf '==> %s\n' "$*"; }
warn() { printf 'WARNING: %s\n' "$*" >&2; }
die()  { printf 'ERROR: %s\n' "$*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

usage() {
    cat <<'EOF'
Usage: tools/install.sh [options]

  --with-reference-source      clone the decompiled reference source
  --with-reference-toolchain   download the reference Mono/FNA toolchain (Stardew)
  --all                        both options above
  -h, --help                   show this help

The Vita3K firmware and the Terraria copy are NOT downloaded; they belong to the user.
EOF
}

WITH_SOURCE=0
WITH_TOOLCHAIN=0
for arg in "$@"; do
    case "$arg" in
        --with-reference-source)    WITH_SOURCE=1 ;;
        --with-reference-toolchain) WITH_TOOLCHAIN=1 ;;
        --all)                      WITH_SOURCE=1; WITH_TOOLCHAIN=1 ;;
        -h|--help)                  usage; exit 0 ;;
        *)                          die "unknown argument: $arg" ;;
    esac
done

for cmd in curl git python3 tar xz make gcc; do
    have "$cmd" || die "required tool not found: $cmd"
done

mkdir -p "$ROOT/tools/downloads" "$ROOT/tools/bin" "$ROOT/work"

# ---------------------------------------------------------------------------
# .NET 8 SDK
# ---------------------------------------------------------------------------
DOTNET_BIN=""
if have dotnet; then
    DOTNET_BIN="$(command -v dotnet)"
elif [ -x "$ROOT/tools/dotnet/dotnet" ]; then
    DOTNET_BIN="$ROOT/tools/dotnet/dotnet"
elif [ -x "$HOME/dotnet/dotnet" ]; then
    DOTNET_BIN="$HOME/dotnet/dotnet"
fi

DOTNET_MAJOR=0
if [ -n "$DOTNET_BIN" ]; then
    DOTNET_MAJOR="$("$DOTNET_BIN" --version 2>/dev/null | cut -d. -f1 || echo 0)"
fi

if [ -z "$DOTNET_BIN" ] || [ "${DOTNET_MAJOR:-0}" -lt 8 ]; then
    log "Installing .NET SDK $DOTNET_CHANNEL into tools/dotnet"
    INSTALLER="$ROOT/tools/downloads/dotnet-install.sh"
    [ -f "$INSTALLER" ] || curl -fsSL https://dot.net/v1/dotnet-install.sh -o "$INSTALLER"
    bash "$INSTALLER" --channel "$DOTNET_CHANNEL" --install-dir "$ROOT/tools/dotnet" --no-path
    DOTNET_BIN="$ROOT/tools/dotnet/dotnet"
fi

[ -x "$DOTNET_BIN" ] || die "dotnet is not available"
DOTNET_ROOT="$(cd "$(dirname "$DOTNET_BIN")" && pwd)"
export DOTNET_ROOT
export PATH="$DOTNET_ROOT:$PATH"
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
log "dotnet: $("$DOTNET_BIN" --version) ($DOTNET_ROOT)"

# ---------------------------------------------------------------------------
# ILSpyCmd (decompiler)
# ---------------------------------------------------------------------------
ILSPY="$ROOT/tools/bin/ilspycmd"
if [ -x "$ILSPY" ] && "$ILSPY" --version 2>/dev/null | grep -q "$ILSPYCMD_VERSION"; then
    log "ilspycmd already installed: $ILSPYCMD_VERSION"
else
    log "Installing ilspycmd $ILSPYCMD_VERSION"
    rm -f "$ILSPY"
    if ! "$DOTNET_BIN" tool install ilspycmd --tool-path "$ROOT/tools/bin" \
            --version "$ILSPYCMD_VERSION" --no-cache; then
        "$DOTNET_BIN" tool update ilspycmd --tool-path "$ROOT/tools/bin" \
            --version "$ILSPYCMD_VERSION" --no-cache \
            || die "failed to install ilspycmd (see the message above)"
    fi
fi
ILSPY_VERSION="$("$ILSPY" --version 2>/dev/null)"
ILSPY_VERSION="${ILSPY_VERSION%%$'\n'*}"
printf '%s\n' "$ILSPY_VERSION"

# ---------------------------------------------------------------------------
# VitaSDK
# ---------------------------------------------------------------------------
VITASDK="$ROOT/tools/vitasdk"
if [ ! -x "$VITASDK/bin/arm-vita-eabi-gcc" ]; then
    if [ -e "$VITASDK" ]; then
        die "tools/vitasdk exists but is incomplete; remove the directory and run again"
    fi
    log "Installing VitaSDK $VITASDK_CHANNEL into tools/vitasdk"
    BOOTSTRAP="$ROOT/tools/downloads/vitasdk-bootstrap.sh"
    curl -fsSL \
        "https://raw.githubusercontent.com/vitasdk/vdpm/$VITASDK_BOOTSTRAP_COMMIT/bootstrap-vitasdk.sh" \
        -o "$BOOTSTRAP"
    printf '%s  %s\n' "$VITASDK_BOOTSTRAP_SHA256" "$BOOTSTRAP" | sha256sum -c - >/dev/null \
        || die "VitaSDK bootstrap checksum mismatch"
    VITASDK_CHANNEL="$VITASDK_CHANNEL" VITASDK="$VITASDK" bash "$BOOTSTRAP"
fi

export VITASDK
export PATH="$VITASDK/bin:$PATH"
command -v vdpm >/dev/null || die "vdpm not found in VitaSDK"

log "VitaSDK packages: $VITASDK_PACKAGES"
# --noconfirm avoids the pacman prompt; --needed keeps the operation idempotent.
vdpm pacman -- --noconfirm --needed -S $VITASDK_PACKAGES >/dev/null

for lib in libvitaGL.a libSDL3.a; do
    [ -f "$VITASDK/arm-vita-eabi/lib/$lib" ] || die "missing VitaSDK library: $lib"
done
log "arm-vita-eabi-gcc: $(arm-vita-eabi-gcc --version | head -1)"

# ---------------------------------------------------------------------------
# Vita3K (extracted AppImage, no FUSE dependency)
# ---------------------------------------------------------------------------
VITA3K_APP="$ROOT/tools/vita3k/AppRun"
if [ -x "$VITA3K_APP" ]; then
    log "Vita3K already installed: $("$VITA3K_APP" -v 2>/dev/null | head -1)"
else
    log "Downloading and extracting Vita3K"
    APPIMAGE="$ROOT/tools/downloads/Vita3K-x86_64.AppImage"
    [ -f "$APPIMAGE" ] || curl -fL --retry 3 -o "$APPIMAGE" "$VITA3K_APPIMAGE_URL"
    if [ -n "${VITA3K_APPIMAGE_SHA256:-}" ]; then
        printf '%s  %s\n' "$VITA3K_APPIMAGE_SHA256" "$APPIMAGE" | sha256sum -c - >/dev/null \
            || die "Vita3K checksum mismatch"
    fi
    chmod +x "$APPIMAGE"
    TMP="$ROOT/tools/downloads/vita3k-extract"
    rm -rf "$TMP"
    mkdir -p "$TMP"
    ( cd "$TMP" && "$APPIMAGE" --appimage-extract >/dev/null )
    [ -x "$TMP/squashfs-root/AppRun" ] || die "Vita3K extraction failed"
    rm -rf "$ROOT/tools/vita3k"
    mv "$TMP/squashfs-root" "$ROOT/tools/vita3k"
    rmdir "$TMP" 2>/dev/null || true
fi
VITA3K_VERSION="$("$VITA3K_APP" -v 2>/dev/null)"
VITA3K_VERSION="${VITA3K_VERSION%%$'\n'*}"
[ -n "$VITA3K_VERSION" ] || die "Vita3K does not run"

# ---------------------------------------------------------------------------
# Optional references
# ---------------------------------------------------------------------------
if [ "$WITH_SOURCE" -eq 1 ]; then
    bash "$ROOT/tools/fetch-reference.sh"
fi
if [ "$WITH_TOOLCHAIN" -eq 1 ]; then
    bash "$ROOT/tools/fetch-reference-toolchain.sh"
fi

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
cat <<EOF

Environment ready.

  dotnet       $("$DOTNET_BIN" --version)
  ilspycmd     $ILSPY_VERSION
  VitaSDK      $VITASDK ($VITASDK_CHANNEL)
  Vita3K       $VITA3K_VERSION
  Vita3K data  $ROOT/work/vita3k-data

Next steps:
  1. make check
  2. make smoke
  3. Install the Vita3K firmware (you provide the PSVUPDAT.PUP):
       tools/run-vita3k.sh --firmware /path/to/PSVUPDAT.PUP
  4. Put your Terraria copy in game/Terraria/ (see game/README.md)
EOF

#!/usr/bin/env bash
# Downloads the official Sony PS Vita firmware and font package, verifies them and
# (with --install) installs them into the project-local Vita3K data directory.
# The PUP files are Sony's; they are never committed or redistributed.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/env.sh"
# shellcheck source=/dev/null
source "$ROOT/tools/versions.env"

SYSTEM="$ROOT/work/firmware/PSVUPDAT.PUP"
FONT="$ROOT/work/firmware/PSP2UPDATFont.PUP"

log() { printf '==> %s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

INSTALL=0
[ "${1:-}" = "--install" ] && INSTALL=1

mkdir -p "$ROOT/work/firmware"

download() {
    local url="$1" dest="$2"
    if [ -f "$dest" ]; then
        log "Using cached $(basename "$dest")"
        return
    fi
    log "Downloading $(basename "$dest")"
    curl -fL --retry 3 -o "$dest.part" "$url"
    mv "$dest.part" "$dest"
}

download "$PSVITA_FIRMWARE_URL" "$SYSTEM"
download "$PSVITA_FONT_URL" "$FONT"

log "Verifying checksums"
printf '%s  %s\n' "$PSVITA_FIRMWARE_SHA256" "$SYSTEM" | sha256sum -c - >/dev/null \
    || die "system firmware checksum mismatch"
printf '%s  %s\n' "$PSVITA_FONT_SHA512" "$FONT" | sha512sum -c - >/dev/null \
    || die "font package checksum mismatch"

printf '  system %s: %s\n' "$PSVITA_FIRMWARE_VERSION" "$(sha256sum "$SYSTEM" | cut -d' ' -f1)"
printf '  font   %s: %s\n' "$PSVITA_FONT_VERSION" "$(sha512sum "$FONT" | cut -d' ' -f1 | cut -c1-32)..."
printf '  files: %s\n' "$ROOT/work/firmware"

if [ "$INSTALL" -eq 1 ]; then
    [ -x "$VITA3K_APP" ] || die "Vita3K is not installed. Run: make setup"
    mkdir -p "$ROOT/work/vita3k-data/config" "$ROOT/work/vita3k-data/cache"
    log "Installing system firmware $PSVITA_FIRMWARE_VERSION"
    QT_QPA_PLATFORM=offscreen "$ROOT/tools/run-vita3k.sh" --firmware "$SYSTEM"
    log "Installing font package $PSVITA_FONT_VERSION"
    QT_QPA_PLATFORM=offscreen "$ROOT/tools/run-vita3k.sh" --firmware "$FONT"
fi

VS0="$ROOT/work/vita3k-data/Vita3K/Vita3K/vs0"
SA0="$ROOT/work/vita3k-data/Vita3K/Vita3K/sa0"
if [ -n "$(find "$VS0" -type f -print -quit 2>/dev/null)" ]; then
    log "System firmware installed ($(find "$VS0" -type f | wc -l) files in vs0)"
else
    log "System firmware not installed yet (run: tools/fetch-firmware.sh --install)"
fi
if [ -n "$(find "$SA0" -type f -print -quit 2>/dev/null)" ]; then
    log "Font package installed ($(find "$SA0" -type f | wc -l) files in sa0)"
fi

cat <<EOF

Firmware files:
  $SYSTEM
  $FONT

Install into Vita3K:
  tools/fetch-firmware.sh --install
  # or: make install-firmware

LEGAL NOTICE: these are Sony system files. Keep them local; do not redistribute
them or commit them to the repository.
EOF

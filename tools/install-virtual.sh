#!/usr/bin/env bash
# Installs the host-side tools needed by tools/vita3k-virtual.sh without root.
# Uses Fedora RPMs (xdotool + libxdo) and extracts them into tools/xdotool.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$ROOT/tools/xdotool"
RPMS="$ROOT/tools/downloads/rpms"
XDO="$DEST/usr/bin/xdotool"

log() { printf '==> %s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }
host() { flatpak-spawn --host "$@"; }

command -v flatpak-spawn >/dev/null 2>&1 || die "flatpak-spawn is not available"
for cmd in mutter dbus-run-session ffmpeg; do
    host sh -c "command -v $cmd >/dev/null 2>&1" \
        || die "host tool missing: $cmd"
done
host sh -c 'command -v dnf rpm2cpio cpio >/dev/null 2>&1' \
    || die "host needs dnf, rpm2cpio and cpio"

if [ -x "$XDO" ] && [ -f "$DEST/usr/lib64/libxdo.so.3" ]; then
    log "xdotool already installed in tools/xdotool"
else
    mkdir -p "$RPMS" "$DEST"
    log "Downloading xdotool and libxdo RPMs"
    host dnf download --disablerepo='*' --enablerepo=fedora \
        --destdir="$RPMS" xdotool libxdo
    log "Extracting RPMs into tools/xdotool"
    host sh -c "cd '$DEST' && rpm2cpio '$RPMS'/xdotool-*.x86_64.rpm | cpio -idmu >/dev/null 2>&1"
    host sh -c "cd '$DEST' && rpm2cpio '$RPMS'/libxdo-*.x86_64.rpm | cpio -idmu >/dev/null 2>&1"
fi

[ -x "$XDO" ] || die "xdotool binary missing after extraction"
[ -f "$DEST/usr/lib64/libxdo.so.3" ] || die "libxdo.so.3 missing after extraction"
log "xdotool: $(host env LD_LIBRARY_PATH="$DEST/usr/lib64" "$XDO" --version)"
log "Virtual display tools are ready."

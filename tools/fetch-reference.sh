#!/usr/bin/env bash
# Clones/updates the decompiled source used only as a study reference.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/versions.env"

DEST="$ROOT/external/terraria-decomp"
mkdir -p "$ROOT/external"

if [ -d "$DEST/.git" ]; then
    echo "==> Updating reference in $DEST"
    git -C "$DEST" fetch --depth 1 origin "$TERRARIA_DECOMP_COMMIT"
else
    echo "==> Cloning $TERRARIA_DECOMP_REPO"
    rm -rf "$DEST"
    git clone --filter=blob:none --no-checkout "$TERRARIA_DECOMP_REPO" "$DEST"
    git -C "$DEST" fetch --depth 1 origin "$TERRARIA_DECOMP_COMMIT"
fi

git -C "$DEST" checkout --detach "$TERRARIA_DECOMP_COMMIT"
HEAD="$(git -C "$DEST" rev-parse HEAD)"
[ "$HEAD" = "$TERRARIA_DECOMP_COMMIT" ] || {
    echo "ERROR: unexpected commit: $HEAD" >&2
    exit 1
}
[ -f "$DEST/_src/Terraria.csproj" ] || {
    echo "ERROR: _src/Terraria.csproj not found" >&2
    exit 1
}

echo
echo "Reference ready: $DEST"
echo "  commit: $HEAD"
echo "  size: $(du -sh "$DEST" | cut -f1)"
echo
echo "LEGAL NOTICE: this repository contains third-party code/binaries."
echo "Use it for local study only. Do not copy game code into this project"
echo "and do not redistribute it. The copy used by the port must be yours."

#!/usr/bin/env bash
# Downloads the reference native toolchain from the Stardew Valley port
# (Mono 6.14 + FNA3D/FAudio/SDL3/vitaGL). Research bootstrap only; do not redistribute.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/versions.env"

FORCE=0
[ "${1:-}" = "--force" ] && FORCE=1

DEST="$ROOT/external/stardew-toolchain/toolchain"
ZIP="$ROOT/tools/downloads/StardewVitaBuilder-$STARDEW_BUILDER_TAG.zip"
mkdir -p "$ROOT/tools/downloads" "$ROOT/external/stardew-toolchain"

if [ -x "$DEST/mono/bin/mono-sgen" ] && [ "$FORCE" -eq 0 ]; then
    echo "==> Reference toolchain already installed: $DEST"
else
    echo "==> Downloading StardewVitaBuilder $STARDEW_BUILDER_TAG"
    [ -f "$ZIP" ] || curl -fL --retry 3 -o "$ZIP" "$STARDEW_BUILDER_URL"
    printf '%s  %s\n' "$STARDEW_BUILDER_SHA256" "$ZIP" | sha256sum -c - >/dev/null \
        || { echo "ERROR: builder checksum mismatch" >&2; exit 1; }

    echo "==> Extracting $STARDEW_TOOLCHAIN_MEMBER"
    TMP="$ROOT/external/stardew-toolchain/.tmp"
    rm -rf "$TMP"
    mkdir -p "$TMP"
    python3 - "$ZIP" "$STARDEW_TOOLCHAIN_MEMBER" "$TMP/vita-toolchain-linux.zip" <<'PY'
import sys, zipfile
src, member, out = sys.argv[1:4]
with zipfile.ZipFile(src) as z:
    with z.open(member) as f, open(out, "wb") as g:
        g.write(f.read())
PY
    rm -rf "$DEST"
    mkdir -p "$DEST"
    python3 - "$TMP/vita-toolchain-linux.zip" "$DEST" <<'PY'
import sys, zipfile
src, out = sys.argv[1:3]
with zipfile.ZipFile(src) as z:
    z.extractall(out)
PY
    rm -rf "$TMP"
fi

[ -x "$DEST/mono/bin/mono-sgen" ] || { echo "ERROR: mono-sgen missing" >&2; exit 1; }
chmod +x "$DEST/mono/bin/mono-sgen"
echo "  $("$DEST/mono/bin/mono-sgen" --version 2>/dev/null | head -1)"
echo "  BCL: $DEST/mono/lib/mono/4.5"
echo "  libs: $(ls "$DEST/lib" | wc -l) files"
echo
echo "WARNING: third-party toolchain (Stardew Valley port). Local research use."
echo "Licenses in $DEST/licenses/. Do not publish modified copies."

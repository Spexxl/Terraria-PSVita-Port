#!/usr/bin/env bash
# Builds a minimal homebrew and packages a VPK. Validates VitaSDK -> VPK.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
# shellcheck source=/dev/null
source "$ROOT/tools/env.sh"

for cmd in arm-vita-eabi-gcc vita-elf-create vita-make-fself vita-mksfoex vita-pack-vpk; do
    command -v "$cmd" >/dev/null 2>&1 || {
        echo "ERROR: $cmd not found. Run: make setup" >&2
        exit 1
    }
done

OUT="$HERE/build"
rm -rf "$OUT"
mkdir -p "$OUT/sce_sys"

echo "==> generating icon0.png"
python3 "$HERE/make-icon.py" "$OUT/sce_sys/icon0.png"

echo "==> compiling hello.elf"
arm-vita-eabi-gcc -O2 -Wall -Wextra -Wl,-q \
    -o "$OUT/hello.elf" "$HERE/main.c"

echo "==> generating velf/eboot"
vita-elf-create "$OUT/hello.elf" "$OUT/hello.velf"
vita-make-fself -c "$OUT/hello.velf" "$OUT/eboot.bin"

echo "==> generating param.sfo"
vita-mksfoex -d ATTRIBUTE2=12 \
    -s TITLE_ID=TRRA00001 \
    -s APP_VER=00.01 \
    "Terraria Vita Smoke" "$OUT/param.sfo"

echo "==> packaging VPK"
vita-pack-vpk \
    -s "$OUT/param.sfo" \
    -b "$OUT/eboot.bin" \
    -a "$OUT/sce_sys/icon0.png=sce_sys/icon0.png" \
    "$OUT/hello-vita.vpk"

python3 - "$OUT/hello-vita.vpk" <<'PY'
import sys, zipfile
path = sys.argv[1]
with zipfile.ZipFile(path) as z:
    names = set(z.namelist())
    for required in ("sce_sys/param.sfo", "eboot.bin", "sce_sys/icon0.png"):
        if required not in names:
            raise SystemExit(f"ERROR: {required} missing from the VPK")
    print(f"VPK ok: {path} ({len(names)} entries, {__import__('os').path.getsize(path)} bytes)")
PY

echo
echo "Ready: $OUT/hello-vita.vpk"
echo "To run in Vita3K (with firmware installed):"
echo "  tools/run-vita3k.sh \"$OUT/hello-vita.vpk\""

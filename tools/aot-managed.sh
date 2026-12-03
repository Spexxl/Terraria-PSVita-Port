#!/usr/bin/env bash
# Compile the three port assemblies to ARM objects. This is a compiler check,
# not a complete runtime/BCL link or a bootable VPK.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
source "$ROOT/tools/env.sh"
VITA_WORK="${VITA_WORK:-$ROOT/work/vita-managed}"
MONO_EXTRA_BCL="${MONO_EXTRA_BCL:-$ROOT/external/mono-6.14.1/usr/lib/mono/4.5}"
MANAGED="$VITA_WORK/src/Terraria/bin/Release/net472"
AOT_MODE="${VITA_AOT_MODE:-full}"
case "$AOT_MODE" in
    full) OUT="$VITA_WORK/aot"; AOT_FLAGS="full,static,asmonly,nodebug" ;;
    mixed) OUT="$VITA_WORK/aot-mixed"; AOT_FLAGS="static,asmonly,nodebug" ;;
    *) echo "ERROR: VITA_AOT_MODE must be full or mixed" >&2; exit 1 ;;
esac

for tool in arm-vita-eabi-gcc arm-vita-eabi-nm python3 grep; do
    command -v "$tool" >/dev/null || { echo "ERROR: missing $tool" >&2; exit 1; }
done
if [ ! -x "$MONO_CROSS" ] || [ ! -f "$MONO_BCL/mscorlib.dll" ]; then
    echo 'ERROR: run make fetch-toolchain first' >&2
    exit 1
fi
if [ ! -f "$VITA_WORK/src/.vita-profile" ] || [ ! -f "$MANAGED/Terraria.exe" ]; then
    echo 'ERROR: run make build-vita-managed first (or set VITA_WORK)' >&2
    exit 1
fi
if [ ! -d "$MONO_EXTRA_BCL" ]; then
    echo 'ERROR: set MONO_EXTRA_BCL to a complete Mono implementation BCL (not reference assemblies)' >&2
    exit 1
fi
mkdir -p "$OUT"
rm -f "$OUT/summary.json"
export MONO_DEBUG=explicit-null-checks
export MONO_GC_PARAMS=major=marksweep
# The runtime-matched mscorlib/System always take precedence over the extra BCL.
export MONO_PATH="$MANAGED:$MONO_BCL:$MONO_EXTRA_BCL"
"$MONO_CROSS" --version > "$OUT/compiler.txt"

for name in FNA ReLogic Terraria; do
    extension=dll
    if [ "$name" = Terraria ]; then extension=exe; fi
    assembly="$MANAGED/$name.$extension"
    if [ ! -f "$assembly" ]; then echo "ERROR: missing $assembly" >&2; exit 1; fi
    rm -f "$OUT/$name.s" "$OUT/$name.o"
    echo "==> $AOT_MODE AOT: $name"
    if ! "$MONO_CROSS" \
        "--aot=$AOT_FLAGS,print-skipped-methods,mtriple=armv7-vita-eabi,outfile=$OUT/$name.s" \
        "$assembly" > "$OUT/$name.log" 2>&1; then
        cat "$OUT/$name.log" >&2
        exit 1
    fi
    # Mono can exit successfully while skipping methods. Such output cannot be
    # accepted as full AOT, even if an assembly file was produced.
    python3 - "$OUT/$name.log" <<'PY'
import pathlib, re, sys
log = pathlib.Path(sys.argv[1]).read_text()
counts = re.findall(r"^Compiled: (\d+)/(\d+)\s*$", log, re.M)
if len(counts) != 1 or counts[0][0] != counts[0][1] or re.search(
    r"Unable to compile method|Could not (?:load|resolve)|AOT restriction", log
):
    print(log, file=sys.stderr)
    raise SystemExit("ERROR: incomplete AOT; see " + sys.argv[1])
print("    Compiled: " + "/".join(counts[0]))
PY
    python3 "$ROOT/tools/prepare-arm-aot.py" "$OUT/$name.s" "$OUT/$name.arm.s" "$name"
    # This Mono emits ARM machine bytes. VitaSDK defaults to Thumb; mixing Thumb
    # branch instructions with these bytes corrupts even objects that assemble.
    if ! arm-vita-eabi-gcc -marm -march=armv7-a -mfpu=neon -mfloat-abi=hard \
        -c "$OUT/$name.arm.s" -o "$OUT/$name.o" > "$OUT/$name.assemble.log" 2>&1; then
        tail -20 "$OUT/$name.assemble.log" >&2
        exit 1
    fi
    arm-vita-eabi-nm -g "$OUT/$name.o" > "$OUT/$name.symbols"
    if ! grep -Eq " mono_aot_module_${name}_info$" "$OUT/$name.symbols"; then
        echo "ERROR: missing AOT registration symbol for $name" >&2
        exit 1
    fi
done

python3 - "$OUT" "$MANAGED" "$MONO_BCL" "$MONO_EXTRA_BCL" "$AOT_MODE" <<'PY'
import hashlib, json, pathlib, re, sys
out, managed, bcl, extra = map(pathlib.Path, sys.argv[1:5])
mode = sys.argv[5]
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
assemblies = []
for name in ("FNA", "ReLogic", "Terraria"):
    counts = re.search(r"^Compiled: (\d+)/(\d+)\s*$", (out / (name + ".log")).read_text(), re.M)
    assemblies.append({
        "name": name, "compiled": int(counts[1]), "total": int(counts[2]),
        "assemblySha256": sha(managed / (name + (".exe" if name == "Terraria" else ".dll"))),
        "objectSha256": sha(out / (name + ".o")),
        "registrationSymbol": "mono_aot_module_" + name + "_info",
    })
report = {
    "target": "armv7-vita-eabi", "mode": ("full," if mode == "full" else "") + "static,asmonly,nodebug",
    "profile": mode,
    "compiler": (out / "compiler.txt").read_text(),
    "runtimeBcl": str(bcl), "mscorlibSha256": sha(bcl / "mscorlib.dll"),
    "extraBcl": str(extra), "assemblies": assemblies,
    "scope": "Three managed port assemblies only; dependencies/BCL AOT, native link and runtime validation remain."
}
(out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
print("ARM objects and AOT report: " + str(out))
PY

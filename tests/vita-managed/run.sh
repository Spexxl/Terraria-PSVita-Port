#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/tools/env.sh"
MONO_HOST="${MONO_HOST:-$ROOT/external/mono-6.14.1/usr/bin/mono-sgen}"
MONO_HOST_BCL="${MONO_HOST_BCL:-$ROOT/external/mono-6.14.1/usr/lib/mono/4.5}"
MONO_HOST_CONFIG="${MONO_HOST_CONFIG:-$ROOT/external/mono-6.14.1/etc/mono/config}"
MONO_HOST_NATIVE="${MONO_HOST_NATIVE:-$ROOT/external/mono-6.14.1/usr/lib64}"
if [ ! -x "$MONO_HOST" ] || [ ! -f "$MONO_HOST_BCL/mscorlib.dll" ]; then
    echo 'ERROR: set MONO_HOST and MONO_HOST_BCL to a full host Mono installation' >&2
    exit 1
fi
if [ ! -f "$ROOT/work/vita-managed/src/Terraria/bin/Release/net472/Terraria.exe" ]; then
    echo 'ERROR: run make build-vita-managed first' >&2
    exit 1
fi
dotnet build "$ROOT/tests/vita-managed/VitaManagedChecks.csproj" -c Release -v minimal
python3 "$ROOT/tests/vita-managed/test-arm-aot.py"
python3 "$ROOT/tests/vita-managed/test-analyze-profile.py"
SANDBOX="$(mktemp -d "$ROOT/work/vita-managed-checks.XXXXXX")"
trap 'rm -rf "$SANDBOX"' EXIT
cd "$SANDBOX"
MONO_PATH="$MONO_HOST_BCL:$ROOT/work/vita-managed/src/Terraria/bin/Release/net472" \
    LD_LIBRARY_PATH="$MONO_HOST_NATIVE${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    "$MONO_HOST" --config "$MONO_HOST_CONFIG" \
    "$ROOT/tests/vita-managed/bin/Release/net472/VitaManagedChecks.exe"

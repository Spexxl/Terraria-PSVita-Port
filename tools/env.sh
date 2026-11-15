#!/usr/bin/env bash
# Project-local environment. Use: source tools/env.sh
# Does not fail if a tool is not installed yet.

if [ -n "${TERRARIA_VITA_ENV_LOADED:-}" ]; then
    return 0 2>/dev/null || exit 0
fi
TERRARIA_VITA_ENV_LOADED=1

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PROJECT_ROOT

# .NET: prefer the SDK installed by the project, then the user/host one.
if [ -x "$PROJECT_ROOT/tools/dotnet/dotnet" ]; then
    DOTNET_ROOT="$PROJECT_ROOT/tools/dotnet"
elif [ -x "$HOME/dotnet/dotnet" ]; then
    DOTNET_ROOT="$HOME/dotnet"
fi
if [ -n "${DOTNET_ROOT:-}" ]; then
    export DOTNET_ROOT
    case ":$PATH:" in
        *":$DOTNET_ROOT:"*) ;;
        *) PATH="$DOTNET_ROOT:$PATH" ;;
    esac
fi

VITASDK="$PROJECT_ROOT/tools/vitasdk"
VITA3K_APP="$PROJECT_ROOT/tools/vita3k/AppRun"
VITA3K_DATA_HOME="$PROJECT_ROOT/work/vita3k-data"
MONO_CROSS="$PROJECT_ROOT/external/stardew-toolchain/toolchain/mono/bin/mono-sgen"
MONO_BCL="$PROJECT_ROOT/external/stardew-toolchain/toolchain/mono/lib/mono/4.5"

export VITASDK VITA3K_APP VITA3K_DATA_HOME MONO_CROSS MONO_BCL
export DOTNET_CLI_TELEMETRY_OPTOUT=1
export DOTNET_NOLOGO=1

for dir in "$PROJECT_ROOT/tools/bin" "$VITASDK/bin"; do
    case ":$PATH:" in
        *":$dir:"*) ;;
        *) PATH="$dir:$PATH" ;;
    esac
done
export PATH

unset dir

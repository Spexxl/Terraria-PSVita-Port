#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source "$ROOT/tools/env.sh"
MOJO="$ROOT/external/mojoshader-gxm"
REV=d4b40d87737d770fd62f256f9e718a65d223504f
OUT="$ROOT/work/gxm-effects"
CONTENT="${GXM_EFFECT_CONTENT:-$ROOT/game/Terraria/Content}"
mkdir -p "$OUT"
BUILD=$(mktemp -d "$OUT/build.XXXXXXXX")
trap 'rm -rf -- "$BUILD"' EXIT

if [[ ! -d "$MOJO/.git" ]]; then
    git init -q "$BUILD/mojoshader"
    git -C "$BUILD/mojoshader" fetch -q --depth=1 https://github.com/icculus/mojoshader.git "$REV"
    git -C "$BUILD/mojoshader" checkout -q --detach FETCH_HEAD
    mv -T "$BUILD/mojoshader" "$MOJO"
fi
if [[ "$(git -C "$MOJO" rev-parse HEAD)" != "$REV" ]]; then
    printf 'MojoShader checkout does not match %s\n' "$REV" >&2
    exit 1
fi

printf '#define MOJOSHADER_VERSION 0\n#define MOJOSHADER_CHANGESET "%s"\n' "$REV" > "$BUILD/mojoshader_version.h"
profiles=(D3D BYTECODE GLSL GLSL120 GLSLES GLSLES3 ARB1 ARB1_NV METAL SPIRV GLSPIRV)
defines=()
for profile in "${profiles[@]}"; do defines+=("-DSUPPORT_PROFILE_$profile=0"); done
# The HLSL emitter is independent of the D3D11 device backend. Compile the
# parser and emitter directly so the host build needs no D3D11 or OpenGL SDK.
cc -std=gnu99 -O2 -DMOJOSHADER_EFFECT_SUPPORT "${defines[@]}" -I "$MOJO" -I "$BUILD" \
    "$ROOT/tools/gxm-effects/inspect.c" "$MOJO/mojoshader.c" "$MOJO/mojoshader_common.c" \
    "$MOJO/mojoshader_effects.c" "$MOJO/profiles/mojoshader_profile_hlsl.c" \
    "$MOJO/profiles/mojoshader_profile_common.c" -lm -o "$BUILD/inspect"

dotnet build "$ROOT/tools/gxm-effects/Extract.csproj" -c Release --artifacts-path "$BUILD/dotnet" -v quiet
extract="$BUILD/dotnet/bin/Extract/release/Extract.dll"
mkdir "$BUILD/report"
for name in SpriteEffect PixelShader ScreenShader TileShader; do
    printf 'Inspecting %s\n' "$name"
    mkdir "$BUILD/report/$name"
    if [[ "$name" == SpriteEffect ]]; then
        effect="$ROOT/external/fna/src/Graphics/Effect/StockEffects/FXB/SpriteEffect.fxb"
    else
        effect="$BUILD/$name.fxb"
        dotnet "$extract" "$CONTENT/$name.xnb" "$effect"
    fi
    "$BUILD/inspect" "$effect" "$BUILD/report/$name" > "$BUILD/report/$name/passes.tsv"
    while IFS=$'\t' read -r kind id stage entry _; do
        [[ "$kind" == stage ]] || continue
        case "$stage" in
            vertex) profile=vert ;;
            fragment) profile=frag ;;
            *) printf 'Unrecognized shader stage: %s\n' "$stage" >&2; exit 1 ;;
        esac
        prefix="$BUILD/report/$name/$id"
        if ! glslangValidator -D -V --auto-map-bindings --auto-map-locations --hlsl-iomap \
            -S "$profile" -e "$entry" -o "$prefix.spv" "$prefix.hlsl" > "$BUILD/glslang.log" 2>&1; then
            cat "$BUILD/glslang.log" >&2
            exit 1
        fi
    done < "$BUILD/report/$name/passes.tsv"
    (cd "$BUILD/report/$name" && sha256sum -- *.dx9 > stages.sha256)
    cp "$effect" "$BUILD/report/$name/effect.fxb"
    awk -F '\t' '$1 == "stage" {stages++} $1 == "pass" {passes++}
                  END {printf "  %d stages compiled to SPIR-V, %d passes\n", stages, passes}' "$BUILD/report/$name/passes.tsv"
done

# Publish only after every effect has been parsed and its stages emitted.
rm -rf -- "$OUT/report"
mv "$BUILD/report" "$OUT/report"
printf 'Local effect report: %s\n' "$OUT/report"

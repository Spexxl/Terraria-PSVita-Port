#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="$ROOT/work/gxm-effects"
BUILD=$(mktemp -d "$OUT/compiler.XXXXXXXX")
trap 'rm -rf -- "$BUILD"' EXIT

fetch() {
    local dir="$ROOT/external/$1-gxm" url="$2" rev="$3"
    if [[ ! -d "$dir/.git" ]]; then
        git init -q "$BUILD/$1"
        git -C "$BUILD/$1" fetch -q --depth=1 "$url" "$rev"
        git -C "$BUILD/$1" checkout -q --detach FETCH_HEAD
        mv -T "$BUILD/$1" "$dir"
    fi
    [[ "$(git -C "$dir" rev-parse HEAD)" == "$rev" ]] || {
        printf '%s does not match the probe revision %s\n' "$dir" "$rev" >&2
        return 1
    }
}

fetch open-shacccg https://github.com/frangarcj/open-shacccg.git 26da8ebc44717147d002c60d4a80cd6604aace7f
fetch spirv-cross https://github.com/KhronosGroup/SPIRV-Cross.git 1a6169566c73d3da552748fc372fe2bbb856e46e
fetch spirv-headers https://github.com/KhronosGroup/SPIRV-Headers.git ad9184e76a66b1001c29db9b0a3e87f646c64de0
fetch spirv-tools https://github.com/KhronosGroup/SPIRV-Tools.git 0539c81f69a3daeb706fd3477dca61435b475156
spirv_tools="$ROOT/external/spirv-tools-gxm"
cross="$ROOT/external/spirv-cross-gxm"
shacc="$ROOT/external/open-shacccg-gxm"
headers="$ROOT/external/spirv-headers-gxm/include"

# Tracked shacc typed-path patches (the checkout itself is gitignored).
# One patch per commit under tools/gxm-effects/patches/.
for patch in "$ROOT/tools/gxm-effects/patches"/*.patch; do
    [[ -e "$patch" ]] || continue
    if git -C "$shacc" apply --check "$patch" 2>/dev/null; then
        git -C "$shacc" apply "$patch"
    elif git -C "$shacc" apply --reverse --check "$patch" 2>/dev/null; then
        : # Already applied in this checkout.
    else
        printf 'Cannot apply shacc patch %s\n' "$patch" >&2
        exit 1
    fi
done

cmake -S "$cross" -B "$BUILD/cross" -DCMAKE_BUILD_TYPE=Release -DSPIRV_CROSS_CLI=OFF -DSPIRV_CROSS_ENABLE_TESTS=OFF
cmake --build "$BUILD/cross" --target spirv-cross-core --parallel 6
mkdir "$BUILD/include"
ln -s "$cross" "$BUILD/include/spirv_cross"
cmake -S "$shacc" -B "$BUILD/shacc" -DCMAKE_BUILD_TYPE=Release -DOPENSHACCG_BUILD_TESTS=OFF \
    -DOPENSHACCG_ENABLE_SPIRV_CROSS=ON "-DCMAKE_CXX_FLAGS=-include array -I'$headers'" \
    -DOPENSHACCG_SPIRV_CROSS_INCLUDE_DIR="$BUILD/include" \
    -DOPENSHACCG_SPIRV_CROSS_CORE_LIBRARY="$BUILD/cross/libspirv-cross-core.a"
cmake --build "$BUILD/shacc" --target openshacccg_core --parallel 6
c++ -std=c++17 -I "$shacc/include" "$ROOT/tools/gxm-effects/compile-stage.cpp" \
    "$BUILD/shacc/libopenshacccg_core.a" "$BUILD/cross/libspirv-cross-core.a" -o "$BUILD/compile-stage"

# The shacc typed path only accepts optimized SPIR-V for most stages, so
# build spirv-opt from the vendored SPIRV-Tools unless one is provided.
opt="${GXM_SPIRV_OPT:-}"
if [[ -z "$opt" ]]; then
    cmake -S "$spirv_tools" -B "$BUILD/tools" -DCMAKE_BUILD_TYPE=Release -DSPIRV_WERROR=OFF \
        "-DSPIRV-Headers_SOURCE_DIR=$ROOT/external/spirv-headers-gxm" > /dev/null
    cmake --build "$BUILD/tools" --target spirv-opt --parallel 6 > /dev/null
    opt="$BUILD/tools/tools/spirv-opt"
fi
mkdir "$BUILD/results"
failed=0
for table in "$OUT/report"/*/passes.tsv; do
    effect_dir="${table%/*}"
    result="$BUILD/results/${effect_dir##*/}"
    mkdir -p "$result"
    while IFS=$'\t' read -r kind id stage entry _; do
        [[ "$kind" == stage ]] || continue
        module="$effect_dir/$id.spv"
        if [[ -n "$opt" ]]; then
            "$opt" -O "$module" -o "$BUILD/opt.spv"
            module="$BUILD/opt.spv"
        fi
        if "$BUILD/compile-stage" "$stage" "$entry" "$module" "$result/$id.gxp" > "$result/$id.log" 2>&1; then
            printf '%s\t%s\tok\n' "${effect_dir##*/}" "$id"
        else
            printf '%s\t%s\tunsupported\n' "${effect_dir##*/}" "$id"
            failed=$((failed + 1))
        fi
    done < "$table"
done > "$BUILD/results/coverage.tsv"

rm -rf -- "$OUT/compiler-report"
mv "$BUILD/results" "$OUT/compiler-report"
awk -F '\t' '{total[$1]++; if ($3 == "ok") ok[$1]++}
            END {for (e in total) printf "%s: %d/%d stages compile\n", e, ok[e]+0, total[e]}' \
    "$OUT/compiler-report/coverage.tsv" | sort
printf '%s stages rejected. Diagnostics: %s\n' "$failed" "$OUT/compiler-report"
# Measurement must stay green while coverage is partial. With
# GXM_COMPILER_STRICT=1, require the priority stages for the native
# runtime switch (SpriteEffect vertex/fragment and the ScreenShader
# Default/Invert/Tower/MonoFix fragments) to compile.
if [[ "${GXM_COMPILER_STRICT:-0}" == 1 ]]; then
    strict_failed=0
    for want in "SpriteEffect 3" "SpriteEffect 4" \
                "ScreenShader 1" "ScreenShader 4" "ScreenShader 9" "ScreenShader 10"; do
        if ! grep -qP "^${want%% *}\t${want##* }\tok$" "$OUT/compiler-report/coverage.tsv"; then
            printf 'STRICT: %s does not compile\n' "$want" >&2
            strict_failed=1
        fi
    done
    test "$strict_failed" -eq 0
fi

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
cross="$ROOT/external/spirv-cross-gxm"
shacc="$ROOT/external/open-shacccg-gxm"
headers="$ROOT/external/spirv-headers-gxm/include"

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

# When available, compare lowering after SPIR-V optimization as well.
opt="${GXM_SPIRV_OPT:-$(command -v spirv-opt || true)}"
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
printf '%s stages rejected. Diagnostics: %s\n' "$failed" "$OUT/compiler-report"
test "$failed" -eq 0

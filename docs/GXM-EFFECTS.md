# Native GXM effects: inventory, compiler coverage and fallbacks

Updated 13/dez/2026 on `port/scegxm-native` (Phase 2).

## What the game actually uses

Only four XNA effects matter for the native renderer. They are extracted
from the game content by `tools/gxm-effects/inspect-effects.sh` into
`work/gxm-effects/report/` (gitignored) as MojoShader HLSL, DX9 bytecode
(`.dx9`) and SPIR-V (`.spv`) per stage.

| Effect | Passes | Stages | Real usage |
| --- | --- | --- | --- |
| SpriteEffect | 1 (`SpriteBatch`) | vertex 3, fragment 4 | FNA stock effect behind every `SpriteBatch` draw: world, HUD, menus. Highest priority. |
| ScreenShader | 27 | 27 fragment-only | Full-screen filters (`Filters.Scene`). Passes are situation-driven: `FilterGraveyard`, `FilterSepia`, `FilterNoir`, `FilterBloodMoon`, `FilterTower*`, `FilterInvert`. `MonoFix` is the pass our probe/fixture selects today. |
| PixelShader | 64 | 70 (68 fragment, 2 passes with vertex stages) | Dyes/armor shaders (`GameShaders.Armor*`), water surface (`WaterProcessor`), misc object shaders. Common when dyed equipment is worn; water passes run whenever water is on screen. |
| TileShader | 45 | 45 fragment-only | Magic paint coating per paint id (`TilePaintSystemV2.ConvertPaintIdToTileShaderIndex`). Only active on painted tiles. |

All four effects also share the same `Default` fragment math
(`texel * vertexColor`) in their first pass under different DX9 entry
names. The device recognizes those four bytecodes directly (see
"Fallbacks" below).

## Compiler coverage (shacc SPIR-V -> GXP)

Measure with `make probe-gxm-compiler` (builds spirv-opt from the
vendored SPIRV-Tools, optimizes with `-O`, then compiles every stage
with the shacc typed path). Fresh baseline after that change:

```
PixelShader:  0/70 stages compile
ScreenShader: 1/27 stages compile
SpriteEffect: 0/2 stages compile
TileShader:   0/45 stages compile
```

The single stage that compiles is ScreenShader stage 10 (`MonoFix`),
which is just `output = uniforms_float4[0]` plus a preshader.

Four tracked adapter patches are applied by `probe-compiler.sh` from
`tools/gxm-effects/patches/` (one per commit): separate image/sampler
registration (001), float4 literal constants (002), `float4[N]`
uniform arrays (003) and per-lane `OpCompositeInsert` (004). None of
them regressed the baseline; each moved the priority stages further
down the typed path. Current diagnostics (with `spirv-opt -O`):

- SpriteEffect 3 (vertex): reaches USSE lowering, fails with
  `typed vertex varying semantic is unknown`.
- SpriteEffect 4 / ScreenShader 1: reach the generic arithmetic
  lowering, which rejects samplers outright.
- ScreenShader 4: same generic-sampler wall.
- ScreenShader 9: fails FMul operand resolution in the adapter.

The original three limitations behind those diagnostics:

1. `multiple varying stores are not supported yet` (vertex backend):
   SpriteEffect vertex writes position (four dot products), a color
   varying and a texcoord varying. The backend accepts exactly one
   varying passthrough and one matrix-shaped position expression.
2. `portable fragment uniforms must be float4` /
   `used uniform member type is unsupported by Typed IR`:
   scalar and `float3` uniforms (most pass parameters) are rejected;
   only a single `float4` array uniform shape is validated.
3. `Typed IR adapter could not resolve an OpLoad source` /
   `requires float4 operands`: entry-point struct inputs copied to
   locals and swizzled `float2`/`float3` arithmetic are outside the
   adapter subset. This rejects even the trivial `sample * color`
   fragment stages when fed through glslang.

## What already runs from Mono

`make test-gxm-managed-effect` applies the game's original
`ScreenShader.fxb` and `SpriteEffect.fxb` (plus `PixelShader` and
`TileShader`) through the Mono probe in Vita3K and pixel-checks the
capture:

- `SpriteEffect` pass 0: recognized by DX9 bytecode; the preshader
  transform is fed to the packed pipeline.
- `ScreenShader` pass 0 (`Default`): passthrough (packed pipeline).
- `ScreenShader` pass 9 (`MonoFix`): fragment is the shacc-compiled
  stage-10 GXP; constants come from MojoShader preshader evaluation.
- `PixelShader`/`TileShader` pass 0 (`Default`): passthrough.

`make test-gxm-compiled-effect` additionally draws with the
stage-10 GXP bound directly as the clear fragment program.

## Fallbacks, in order

1. **Passthrough recognition** (done): stages whose math is exactly
   `texel * vertexColor` route through the packed pipeline. Extend
   the bytecode table in `launcher/gxm/fna3d-effect.c` (+ fixtures in
   `tools/build-runtime.sh`) whenever another stage is a pure
   passthrough under a different name.
2. **Manual native equivalents** (partially done): recognize a stage
   by DX9 bytecode and evaluate its parameters with the MojoShader
   preshader, then feed a small parametric native fragment program.
   `MonoFix` is the template, and `SpriteEffect` is now covered
   end to end this way (general planar affine MatrixTransform,
   atlas subrects, premultiplied draws; see the managed probe).
   `FilterInvert` and PixelShader `ColorOnly` were analyzed for
   decomposition over the existing programs and do not decompose:
   Invert needs `tex*(1-2k)+k`, whose negative factor at k=1 cannot
   be expressed through vertex-color tints or the four blend
   variants, and ColorOnly needs the texel alpha splat the sprite
   fragment does not compute. Both need a real post-sample fragment
   program, so they wait for the oracle-validated shacc experiment
   in (3) instead of hand-written GXP. `FilterSepia`/`FilterNoir`
   additionally need the noise texture in slot 1..2.
3. **Patches to the shacc typed path**, persisted as tracked patch
   files under `tools/gxm-effects/patches/` and applied by
   `probe-compiler.sh` (the `external/open-shacccg-gxm` checkout is
   gitignored). Patches 001-004 above cover the adapter side
   (separate samplers, float4 literals, float4 uniform arrays,
   per-lane inserts). Two walls remain, and both need new
   oracle-validated profiles rather than relaxations:

   - Fragment: the generic arithmetic path rejects samplers, and
     `compile_fragment_arithmetic_machine` has no sampler interface
     to configure a texture unit with. Supporting
     sample-plus-arithmetic requires a new profile whose GXP image
     layout (texcoord attribute, texunit flags, sampler parameter)
     matches Sony's allocator; the existing `TextureTint2D` profile
     only covers uniform tint with texcoord at attribute 0.
   - Vertex: varyings need known semantics, but glslang drops the
     HLSL `: COLOR0`/`: TEXCOORD0` annotations (only `Location`
     survives, with MojoShader names like `m_v0`/`m_oD0`), and the
     generic profile emits exactly one varying. SpriteEffect needs
     COLOR + TEXCOORD plus a dot-product-composed position.

   Per the routing decision, no further typed-path patches until a
   single delimited experiment is validated against the A/B
   GXM-vs-vitaGL oracle; the adapter patches above stay because
   they do not regress and the next experiment will need them.

   Re-measure with `make probe-gxm-compiler` after each patch.
   `GXM_COMPILER_STRICT=1` fails unless the priority stages
   (SpriteEffect 3/4, ScreenShader 1/4/9/10) all compile.

Until a stage compiles or has an equivalent, `FNA3D_ApplyEffect`
rejects it with `ENOTSUP` instead of drawing garbage: the game would
fail that pass loudly rather than silently, which is the correct
gate for the Phase 3 runtime switch.

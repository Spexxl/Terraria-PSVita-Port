# XNA effects for the Vita GXM backend

Run `make inspect-gxm-effects` with the local PC content, the FNA source,
the .NET SDK, a host C compiler and `glslangValidator`. Set
`GXM_EFFECT_CONTENT` if the content is outside `game/Terraria/Content`.
The first run fetches a pinned MojoShader revision. The tool reads FNA's
stock `SpriteEffect.fxb` and the three XNA 4 effect XNBs in the local content.
It validates and decompresses the XNBs using FNA's LZX decoder.

`work/gxm-effects/report` contains the original DX9 stages, their SHA-256
identities, the MojoShader HLSL translation and the compiled SPIR-V modules.
`passes.tsv` maps each technique and pass to explicit shader object indices.
An index of `-1` means the pass does not explicitly bind that stage. A native
effect application must account for that when retaining the current stages.
The report also records the shader entry point and counts of uniforms and
samplers. Work directories used during extraction and compilation are
removed automatically. All files derived from game content stay under `work`.

`make probe-gxm-compiler` tries to lower every intermediate to GXP using pinned
open-shacccg and SPIRV-Cross revisions. It runs `spirv-opt -O` when available,
or you can supply a path via `GXM_SPIRV_OPT`. Read the per-stage diagnostics
and `coverage.tsv` in `work/gxm-effects/compiler-report`. The command returns a
failure status if any stage is rejected. A generated GXP is still an unverified
compiler result until its parameter binding, stage linkage and output have
been tested in Vita3K. The game runtime does not load these files yet.

On the current local content, the host pipeline compiled 144 stages (137 distinct
DX9 binaries) to SPIR-V. Of 137 passes, 130 omit an explicit vertex shader. The
unoptimized GXP probe rejected all 144 stages. With SPIRV-Tools optimization,
it emitted GXP for ScreenShader object 10 and rejected 143 stages, including
both SpriteEffect stages. Frequent remaining failures involve uniform arrays
and unresolved loads in the typed lowering path.

`make test-gxm-compiled-effect` uses ScreenShader object 10 (the MonoFix
fragment stage) in the native fixture in place of its solid-color fragment
shader. The fixture supplies the same color uniform and vertex program while
checking six pixels in a private Vita3K display. This verifies a stage from
the local effect with a compatible vertex program, outside the game's effect
selection and rendering paths.

`make test-gxm-managed-effect` instead loads the original extracted `effect.fxb`
through the FNA3D Mono interface. It selects the MonoFix pass, sets several
effect parameters, runs the original preshader and draws indexed quads using
the existing vertex program and the compiled fragment stage. It checks that
changing the effect parameters changes the output even when the vertex tints
are white. This opt-in build matches the input stage by its exact DX9 bytes;
it rejects passes without a matching GXP instead of drawing with a substitute.
There is also an explicit native mapping for the two exact stock FNA
`SpriteEffect` stages. It uses the SDK's existing native sprite programs for
position transformation, texture sampling and vertex-color modulation. The
mapping supports planar affine transforms on a device without depth testing;
the original FNA matrix constants are transposed into the native WVP layout.
It does not depend on compiling the stock DX9 stages with open-shacccg.
The fixture checks that MonoFix inherits a translated SpriteEffect matrix,
then applies SpriteEffect again and checks a premultiplied-alpha draw.
Other XNA effect stages still need a native implementation and validation.

`make clean-gxm` removes both reports and the probe VPKs and captures.

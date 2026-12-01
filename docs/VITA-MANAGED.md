# FNA / Vita managed bring-up

This profile builds the user's Terraria 1.4.5.8 and ReLogic against **FNA**, applies the
Vita services and entry point, and checks full AOT generation for the three port
assemblies. It does not yet produce a bootable game VPK.

## Commands

```bash
make build-vita-managed       # extract, decompile, patch, overlay, build, verify
make rebuild-vita-managed     # reapply profile and build the existing tree
make test-vita-managed        # execute service/assembly checks with host Mono
make aot-managed             # generate and assemble ARMv7 AOT objects
```

The default output is `work/vita-managed`, separate from the XNA reference build in
`work/phase1` and from older experiments in `work/phase2`. A Vita tree cannot be reused
for a baseline build without `--vita`; use another work directory for the baseline.

To supply another managed FNA binary or build directory:

```bash
make build-vita-managed ARGS='--fna /absolute/path/FNA.dll --work work/my-vita'
VITA_WORK="$PWD/work/my-vita" make aot-managed
```

The host test runner currently checks the default `work/vita-managed` tree.

## Local prerequisites

In addition to the Phase 1 tools/game references, supply:

- **FNA.dll**, default `external/fna/bin/Release/net472/FNA.dll`. The local bootstrap
  is FNA assembly version **26.10.0.0**. Its upstream source commit has not been
  established; the builder records the actual DLL SHA-256 in `vita-profile.json`.
  This does not yet pin a compatible FNA/native library set. No FNA source is changed
  by this profile. Use `--fna` to provide a separately built compatible binary.
- **Mono cross compiler and minimal BCL** from `make fetch-toolchain` (6.14.1).
- **Additional implementation BCL** for AOT dependency resolution, default
  `external/mono-6.14.1/usr/lib/mono/4.5`. Override with `MONO_EXTRA_BCL`.
  The local full host Mono installation was already present; it is not downloaded by
  setup. Framework reference assemblies are not a substitute for implementation DLLs.
- **Host Mono** for the service tests. The runner defaults to the same local 6.14.1
  installation. Overrides: `MONO_HOST`, `MONO_HOST_BCL`, `MONO_HOST_CONFIG`,
  `MONO_HOST_NATIVE` (the directory with `libmono-native.so`). The explicit config and
  native path allow this extracted installation to work without installing it globally.

The full host BCL and the cross runtime's minimal BCL have different `mscorlib.dll`
hashes. AOT searches the runtime-matched minimal BCL first and uses the full BCL only
for missing dependencies. Successful cross compilation does **not** establish that this
combination runs correctly on Vita; selecting and validating the complete target BCL
remains open.

## Implemented behavior

- Both projects target AnyCPU and reference FNA. Terraria uses a project reference to
  the rebuilt ReLogic; original embedded DLLs and the Windows assembly resolver are
  excluded. Dependencies are loaded from disk by the future native launcher.
- `Platform.Current` selects `PlatformType.Vita`. ReLogic's Windows platform/IME source
  is excluded, and its resulting DLL has no WinForms or Drawing reference.
- Storage resolves to `ux0:data/Terraria`; content resolves to
  `ux0:data/Terraria/Content`. Removed saves move to uniquely named files/directories
  under `Trash`, preserving colliding names.
- The console window service uses FNA's window bounds. Clipboard storage is local to
  the process. Text input forwards FNA/SDL events and detaches handlers on disposal;
  an on-screen keyboard and candidate composition are not implemented yet.
- `VitaLaunch` replaces `WindowsLaunch`, `IsFna=true`, `IsXna=false`, and the startup
  path selects `SocialMode.None`. The friends-menu call tolerates the absent module.
- Forced JIT/static-constructor preloading, asset watching and desktop RGB startup/
  updates are disabled. Saved desktop settings cannot re-enable the asset watcher.
- `.fx` source readers fail explicitly; vanilla precompiled `.xnb` effects retain the
  normal FNA loading path. Message boxes log and return a non-affirmative result for
  questions.
- WindowsBase is removed: malformed-world errors use `InvalidDataException`, and the
  inactive WeGame dispatcher uses `SynchronizationContext` instead of WPF.
- Creative-power registration adds a reference-type constraint. All registered powers
  are classes; this avoids the cross compiler's failing generic value-type wrapper.

## Patches and checks

`patches/vita-managed.json` contains exact source replacements with reasons and expected
occurrence counts. The builder validates all replacements before writing source files,
accepts an already-applied patch, and fails if the expected text changes. This avoids
silently dropping a compatibility fix after a game/decompiler change. New implementations
are copied from `overlay/vita` into the generated projects.

The builder checks PE metadata after compilation: FNA must be referenced, XNA and
WindowsBase must be absent, ReLogic must have no Forms/Drawing dependency, and Terraria
must not embed original managed DLLs. `vita-profile.json` fingerprints the FNA binary
and patch manifest used for the build.

The 25 host checks exercise save preservation, directory recycling, clipboard handling,
platform identity, IME replacement/disposal, FNA flags, preload completion, entry-point
selection, dependencies, dialog behavior and rejection of runtime shader compilation.
They do not initialize SDL or run the game loop.

The AOT script rejects skipped methods even when Mono exits successfully, assembles the
output with VitaSDK, verifies each `mono_aot_module_*_info` registration symbol and
writes `aot/summary.json` with input/object hashes and method counts. Partial failures
leave diagnostic logs but no success summary.

Verified with the local bootstrap:

| Assembly | Compiled methods | ARM registration symbol |
|---|---:|---|
| FNA | 9,355 / 9,355 | `mono_aot_module_FNA_info` |
| ReLogic | 2,148 / 2,148 | `mono_aot_module_ReLogic_info` |
| Terraria | 32,518 / 32,518 | `mono_aot_module_Terraria_info` |

Both managed projects compile with zero errors. The XNA baseline also still builds.
An incompatible source edit was rejected without changing any source file; attempting
to build a Vita tree as the baseline was also rejected.

Mono emits ARM instruction bytes, so assembly explicitly uses `-marm` instead of
VitaSDK's default Thumb mode. The large Terraria output also exceeds GAS's immediate
range for local branches. `tools/prepare-arm-aot.py` renames branch targets to unique
hidden global aliases, preserving instruction bytes/layout while retaining ELF branch
relocations for the linker. A synthetic 40 MB branch test verifies this behavior and
rejects missing labels. **Final link placement and Mono's branch-based method-address
table still require validation**; object generation alone does not prove these ranges
are valid in an executable, particularly if the linker inserts veneers.

## Remaining runtime work

Terraria still references **System.Windows.Forms/System.Drawing** through desktop window
management and screenshot capture code. Steam/WeGame/RGB implementations and their
managed references still compile, although their startup paths are disabled. Remove or
adapt these before final dependency selection. No cross-compiled BCL or dependency
objects are linked by `make aot-managed`.

The C launcher, Mono initialization, static native import registration, complete BCL/
dependency AOT, asset staging, VPK packaging, shader/audio validation and Vita3K game boot
remain pending. The existing C-only smoke VPK is still the emulator-validated executable.

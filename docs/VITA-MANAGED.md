# FNA / Vita managed bring-up

This profile builds the user's Terraria 1.4.5.8 and ReLogic against **FNA**, applies the
Vita services and entry point, and packages a native launcher that runs the managed
game build in Vita3K. Cross AOT remains a separate build check.

## Commands

For an experimental hardware build, install a compatible bythos14 kubridge
v0.3.1_hotfix first, then build a separate runtime without changing the Vita3K
build:

```sh
RUNTIME_KUBRIDGE=1 RUNTIME_MIXED_AOT=1 RUNTIME_OUTPUT="$PWD/work/runtime-kubridge" make runtime-vpk
```

This build imports kubridge's executable-memory functions and checks the Mono
allocator backend before initialization. VM-domain fallback permits only its
opening thread to write executable memory and is unsuitable for the game's
worker threads on real hardware. Cleanup stops Mono before releasing those
arenas; abnormal termination and hardware stability still require validation.
The hardware build reserves a 256 MiB newlib heap and a 24 MiB vitaGL RAM pool by
default. A 232 MiB heap exhausted managed memory while allocating a small world
on hardware, so keep the heap while raising the graphics pool from 8 MiB. Override
these budgets with `RUNTIME_HEAP_MIB` and `RUNTIME_VITAGL_RAM_POOL_MB`. If vitaGL
cannot allocate GPU-mapped memory, the launcher logs the request size and
remaining pool capacity.

Generate the optional asset index from the player's installed PC copy and copy
it to `ux0:data/Terraria/Content.vita-index` beside the `Content` directory. This
avoids walking the full XNB tree on the Vita at startup. Regenerate the index
when the base content changes. The Vita3K staging script generates it automatically.

```sh
python3 tools/build-vita-content-index.py game/Terraria/Content work/runtime-kubridge/Content.vita-index
```

```bash
make build-vita-managed       # extract, decompile, patch, overlay, build, verify
make rebuild-vita-managed     # reapply profile and build the existing tree
make test-vita-managed        # execute service/assembly checks with host Mono
make aot-managed             # generate and assemble ARMv7 AOT objects
make runtime-vpk             # link and package the native runtime
make vita3k-mono-probe       # test managed startup and storage in Vita3K
make vita3k-game             # stage and run the game build in Vita3K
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
  the rebuilt ReLogic. The native launcher loads managed dependencies from disk.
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
- The menu draws at 960×544. The profile defers desktop texture preloading, skips
  world-only startup work, and streams the original XNB fonts in blocks. It retains
  the first font page and pages with Latin or Cyrillic glyphs and common punctuation.
  Other writing systems require further font work.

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

A selective mixed-mode experiment compiled and linked FNA and ReLogic without the
`full` AOT option and registered both modules before Mono initialization. Mono's
AOT trace confirmed methods from both assemblies were used. Vita3K reached a small
world and accepted movement. Its first 300 profiled gameplay frames averaged 76.8 ms
with a 4.07 s maximum, compared with 72.3 ms and 4.08 s in an earlier JIT run.
These are single runs with varying assets and do not establish a performance gain.
The full-AOT objects are rejected by the normal mixed JIT runtime. Linking the
Terraria object with FNA and ReLogic also produced R_ARM_CALL range overflows in
method-address tables. The selective experiment remains separate from the normal
launcher and does not establish hardware compatibility.

A later mixed-mode experiment also generated Terraria (20,200 methods) and linked
all three assemblies by placing each module's method-address table alongside its
code in a dedicated linker section. Mono's debug trace confirmed Terraria AOT
methods were used. Vita3K reached the small world and movement worked. Its first
300 gameplay frames averaged 58.1 ms with a 773 ms maximum, followed by averages
of 52.4 and 52.1 ms. Asset selection, state and emulator conditions vary across
runs, so these numbers need repeated controlled measurements. The first experimental
link produced an RWX segment. The opt-in build now marks method tables read-only
and verifies the linked executable has separate RX and RW segments. The larger
executable's memory accounting and behavior on hardware still require validation.

`tools/verify-arm-aot-branches.py` checks the linked ELF's preserved ARM branch
relocations against their encoded destinations. It validated 6,973 FNA, 1,132
ReLogic and 21,038 Terraria method branches in this experimental build. A modified
branch was rejected. With `profile-frames` present, `launcher.log` reports swap
timings, Mono heap and free Vita memory pools after 300 presentations or on the
first presentation after five seconds. `managed.log` uses the same limits for
gameplay frames and includes time between presentations in `cycle_mean`. The
`CLOCK` line in `launcher.log` records the startup clock requests and readbacks.
The managed profile also records recipe setup and GC time, world decoding,
liquid settling and time from world selection to the first gameplay draw.
One emulator run reported 49 MiB free user memory in the world with AOT, and a separate JIT run
reported 37 MiB. The AOT executable is substantially larger and emulator accounting
of executable memory has not been validated against physical Vita hardware.

To build the experimental mixed AOT launcher after `make rebuild-vita-managed`:

```bash
VITA_AOT_MODE=mixed make aot-managed
RUNTIME_MIXED_AOT=1 make runtime-vpk
```

The build checks the managed assemblies, AOT object hashes and runtime `mscorlib`
before linking, marks the method-address sections read-only, and verifies linked
method branches. A Vita3K run with this RX layout reached a small world and accepted
movement. The first 300 gameplay frames averaged 56.5 ms with a 727 ms maximum in
one run. The generated VPK still requires locally staged managed assemblies, BCL,
Terraria content and the PSM shader compiler. Hardware validation remains pending.

## Run in Vita3K

The runtime links the Mono, SDL3, FNA3D, FAudio and vitaGL libraries from the local
reference toolchain. It also uses the Vita GL and native import glue objects from that
toolchain. The launcher and staging scripts live in this repository.

Install the project-local Vita3K firmware and virtual display tools. Then use the
following from the repository root, substituting the path to your local PSM shader
compiler module. [vitaGL prerequisites](https://github.com/Rinnegatamante/vitaGL)

```bash
make fetch-toolchain
make build-vita-managed
make runtime-vpk
python3 tools/stage-vita3k.py --shader /path/to/libshacccg.suprx
make vita3k-game
```

The staging script copies the runtime and BCL into the project-local Vita3K filesystem
and links `Content` to the local game installation recorded by the builder. The VPK
contains the launcher, title metadata and icon. Logs are in `work/vita3k-virtual.log`
and `work/vita3k-data/Vita3K/Vita3K/ux0/data/Terraria/{launcher,managed}.log`.
Set `VITA3K_VIRTUAL_APP` to the absolute path of another extracted Vita3K `AppRun`
to test a different emulator build with the same local game data.

The game uses Mono JIT in Vita3K. The interpreter probe writes `Probe/result.txt`
under the Terraria data directory. Game audio is disabled during this bring-up.

Vita3K 4487-900a3ea2 renders the main menu with the Vita startup profile. The
menu omits the changing landscape layers to reduce texture memory and draw calls;
the sky, logo and menu remain visible. Build 4343-7c431436 can crash with a full
graphics ring buffer on the first menu draw. To run another extracted emulator on
the visible desktop, set `VITA3K_VISIBLE_APP` to its `AppRun` path before running
`tools/run-vita3k.sh --host --frontend sdl -l 2 -r TRRA00002` (omit `--host`
outside Flatpak). To log the backbuffer and display state,
create an empty `trace-graphics` file in the Terraria data directory and restart.

## Remaining runtime work

Terraria still references **System.Windows.Forms/System.Drawing** through desktop window
management and screenshot capture code. Steam/WeGame/RGB implementations and their
managed references still compile, although their startup paths are disabled. Remove or
adapt these before final dependency selection. No cross-compiled BCL or dependency
objects are linked by `make aot-managed`.

The launcher still needs game-wide AOT, audio, multiplayer checks and validation
on PS Vita hardware. The Vita profile defers recipe and shop setup and disables
the desktop screenshot capture mode.

Vita3K 4487-900a3ea2 generated and saved a 4200×1200 world with seed 851974277.
The port now loads that world from Single Player through the player and world
selection menus and accepts gamepad movement. The verified settings use Trippy
lighting with backgrounds and the minimap disabled.
World sizes beyond small and other graphics settings have yet to be verified.

The tile grid stores compact cells in batches, keeping writable tile references
without allocating one object per tile. Texture uploads and local world files are
streamed to limit temporary allocations. The launcher reserves 304 MiB for its
newlib heap and 8 MiB of main RAM for vitaGL, leaving room for Mono JIT blocks.
World generation still streams and validates the save before making it available.

# Porting notes

Analysis based on the decompiled reference source
(`external/terraria-decomp`, commit `a9cc280`) and on the ports used as a blueprint.

## Terraria 1.4.5.8 inventory

| Item | Count |
|---|---|
| `.cs` files | 1,550 |
| Files using `Microsoft.Xna` | 723 |
| Files using `ReLogic` | 316 |
| `SpriteBatch` references | 226 |
| `Effect` references | 290 |
| `RenderTarget2D` references | 16 |
| Files using `SoundEffect` | 12 |
| Files using `System.Windows.Forms` | 6 |
| Files using `Steamworks` | 18 |
| Files using `System.Threading` | 34 |
| Files using `Reflection.Emit` | 2 |
| `ContentManager` | 1 file |
| `Texture2D.FromStream` | 1 file |

## Verified game copy

The user's Steam copy (app `105600`) is linked as `game/Terraria`:

- `Terraria.exe`: 26,597,888 bytes, SHA-256
  `960a03bff6050cf7be16dfc1a7b19e10fc2c4f8f835a6a3b135a50dd9e6ba2f3`, version
  **1.4.5.8** (confirmed from the assembly metadata).
- The managed dependencies (`ReLogic.dll`, Newtonsoft.Json, Steamworks.NET, CsvHelper,
  Ionic.Zip.CF, MP3Sharp, NVorbis, ...) are **embedded as manifest resources** inside
  `Terraria.exe`. There is no separate `ReLogic.dll` in the folder. The builder must
  extract these resources before decompiling/building.
- `Content/` is ~817 MB. It contains `.xnb` assets, compiled shader `.xnb` files, XACT
  `Sound Bank.xsb` / `TerrariaMusic.xgs`, and `Wave Bank.xwb` (495,773,696 bytes).
- The Wave Bank must be streamed; loading it into RAM is not viable.
- The decompilation reference contains extracted copies under `_build/`/`_refs/`, but the
  builder must use the user's own executable and verify the extracted hashes.

## Original project

The original project is `net472`, `PlatformTarget=x86`, `LangVersion=14.0`,
`UseWindowsForms=true`, with references to:

- `Microsoft.Xna.Framework`, `.Game`, `.Graphics`, `.Content.Pipeline`, `.Xact`;
- `ReLogic`, `Steamworks.NET`, `RailSDK.Net`, `SteelSeriesEngineWrapper`;
- `Newtonsoft.Json`, `CsvHelper`, `Ionic.Zip.CF`, `MP3Sharp`, `NVorbis`;
- `System.Windows.Forms`, `System.Drawing`, `WindowsBase`, `System.Runtime.Serialization`.

### Native imports

| DLL | Uses | Note |
|---|---|---|
| `nfd` | 8 | file dialog (WinForms/native) |
| `kernel32.dll` | 8 | paths/timing/console |
| `Pdh.dll` | 6 | Windows performance counters |
| `user32.dll` | 5 | message box/focus |
| `libX11` | 4 | original Linux support |
| `dbghelp.dll` | 2 | crash dumps |
| `CoreGraphics` | 1 | original macOS support |
| `msvcrt` | 1 | C runtime |

These imports need stubs or removal in the Vita build.

### Paths and saves

- `Main.SavePath` is the root for saves, captures, resource packs and workshop.
- `Terraria.Initializers.AssetInitializer` uses `Main.SavePath` for resource packs.
- `AchievementManager` uses `SocialAPI.Achievements.GetSavePath()`.
- There is no direct `Environment.GetFolderPath(MyDocuments)` use in the source; the path
  comes from `Main`/`Program` initialization.
- On the Vita everything should go to `ux0:data/Terraria/` (or a subfolder), with `/`
  separators.

### Content and shaders

- Only 1 file uses `ContentManager`; the main asset loading probably goes through
  `ReLogic` and game-specific code. This must be confirmed in practice.
- `Texture2D.FromStream` appears once, so most assets should be `.xnb`.
- `Effect` appears 290 times; MojoShader/FNA3D/vitaGL will have work to do with FX.
- `SpriteBatch` is the main 2D rendering path (a good sign for FNA).

### Reflection/AOT

- `Reflection.Emit` in 2 files (the game's clone/test code).
- `ReLogic.Reflection.IdDictionary` and `TypeInstanceCollection` use reflection.
- Newtonsoft.Json deserializes types by reflection; full AOT needs metadata preservation
  or prejit.
- `DeepCloning`/`DeepCloneCodegen` (in `Terraria.Testing.Cloning`) generate dynamic IL;
  if used at runtime, they need an interpreted fallback or removal.

## Phase 1 baseline verified

The builder (`builder/`) runs the full local pipeline:

- extracts **100** embedded manifest resources, including **10 managed assemblies**
  (`ReLogic`, Newtonsoft.Json, Steamworks.NET, CsvHelper, Ionic.Zip.CF, MP3Sharp,
  NVorbis, System.ValueTuple, RailSDK.Net, SteelSeriesEngineWrapper);
- the extracted `ReLogic.dll` is byte-identical to the reference copy except for four
  trailing zero bytes;
- decompiles `Terraria.exe` + `ReLogic.dll` to 1,716 `.cs` files (~41 MB);
- applies one ILSpy 9.1 fix (a duplicated `out var` in `TileDrawing.cs`);
- builds `ReLogic` with **0 errors/1 warning** and `Terraria` with **0 errors/695
  warnings** on Linux (net472).

Commands:

```bash
make extract
make decompile
make build-managed
make rebuild-managed
```

The build output is `work/phase1/src/Terraria/bin/Release/net472/Terraria.exe`
(24 MB) plus dependencies. This is the managed baseline; FNA/Vita patches, the full
Mono BCL, AOT and the launcher are still pending.

## Blueprint: Stardew Valley Enhanced Vita

The Stardew port is the closest reference (C#/.NET + XNA-like + Vita):

- **Source**: decompiles the user's copy with ILSpy, applies patches and builds.
- **Runtime**: static Mono 6.14.1 (`libmonosgen-2.0.a`) + BCL 4.5.
- **AOT**: `mono-sgen --aot=static,asmonly,nodebug,mtriple=armv7-vita-eabi`, with
  `MONO_DEBUG=explicit-null-checks` and `MONO_GC_PARAMS=major=marksweep`.
- **Graphics**: FNA + FNA3D + MojoShader + SDL3 + vitaGL.
- **Audio**: FAudio + SDL3 + XACT banks.
- **Link**: C launcher + AOT objects + `libFNA3D`, `libmojoshader`, `libFAudio`,
  `libSDL3`, `libvitaGL`, `libvitanative`, `libmonosgen-2.0`, `libmono-profiler-aot`,
  `libvitashim`, Vita stubs.
- **Memory**: `ATTRIBUTE2=12` (365 MiB), 444 MHz CPU, 16 MB GC nursery.
- **Assets**: `ux0:data/StardewValley`, Content copied from the user's copy.
- **Selective AOT**: method profile; per-frame code stays JIT-compiled (in their case),
  because AOT is ~2x slower for hot code. For Terraria, start with full AOT and measure.

The reference toolchain is in `external/stardew-toolchain/toolchain` and serves as a
bootstrap. The port's own code is "all rights reserved"; do not copy its patches or
launcher. Use the ideas, component licenses and documentation.

## Enabling the FNA path in ReLogic

`ReLogic.dll` **already contains** the FNA path used by the Linux/macOS builds:

- `ReLogic.OS.Linux.LinuxPlatform` / `ReLogic.OS.OSX.OsxPlatform`;
- `ReLogic.OS.Base.SDLWindowService`, `Clipboard`, `PathService`;
- `ReLogic.Localization.IME.FnaIme` and `UnsupportedPlatformIme`.

The Windows build, however, hardcodes `Platform.Current = new WindowsPlatform()` and
`Program.IsXna = true` / `Program.IsFna = false`. The activation plan is:

1. **Platform**: add `PlatformType.Vita` and a `VitaPlatform : Platform` (mirroring
   `LinuxPlatform`), registering:
   - `VitaPathService`: `GetStoragePath()` returns `ux0:data` (so `Program.SavePath`
     becomes `ux0:data/Terraria` automatically);
   - `VitaClipboard`: in-memory clipboard (or no-op);
   - `VitaWindowService`: no-op on top of `SDLWindowService`;
   - `UnsupportedPlatformIme` in the constructor and `FnaIme`/`VitaIme` in
     `InitializeClientServices`.
   There is no `switch` on `PlatformType` in the code; adding the value is safe.
   `Platform.IsWindows`/`IsLinux` stay false, avoiding X11/`xdg-open` paths.
2. **Entry point**: `WindowsLaunch.Main` uses `DllImport("Kernel32")` and
   `SetConsoleCtrlHandler`. Replace it with a `VitaLaunch.Main` that calls
   `Program.LaunchGame(args)` (or patch `WindowsLaunch`).
3. **FNA flags**: at boot, set `Program.IsFna = true` and `Program.IsXna = false` (the
   `LoadContent_TryEnteringHiDef` path already handles FNA).
4. **ForceLoad**: `Main.OnEnginePreload += StartForceLoad` creates a thread that calls
   `ForceJITOnAssembly` with `MethodHandle.GetFunctionPointer()` for **every** method when
   `Program.IsMono`. Under full AOT this may force JIT or crash. Patch: skip
   `StartForceLoad`/`ForceJITOnAssembly` on Vita (or set `Main.SkipAssemblyLoad`/
   QuickLaunch).
5. **Asset watcher**: `Setting_AssetFileWatcherEnabled` starts as `true`, and
   `Main.LoadContent` calls `Assets.EnableAssetWatcher()`, which uses
   `FileSystemWatcher` (inotify). It does not exist on the Vita: disable the default
   and/or make `EnableAssetWatcher` a no-op.
6. **SocialAPI**: `SocialAPI.Initialize()` defaults to `SocialMode.Steam` for a normal
   game. Steamworks.NET does not exist on the Vita. Patch it to `SocialMode.None`; most
   uses are null-safe (`Cloud`, `Achievements`, `Network`, `Workshop`, `DLCs`). The
   `SocialAPI.Friends.OpenJoinInterface()` site (`Main.cs:71176`) needs a guard/stub.
   Later we can add Vita modules (trophies/cloud) without Steam.
7. **IME**: `ReLogic.Native.dll` is only used by `WindowsIme`. With
   `FnaIme`/`UnsupportedPlatformIme` (or a `VitaIme` through SceIme) we do not need it.
   `FnaIme` already registers key listeners, but `OnCharCallback` is not wired in the
   decompiled code; for names/chat, plan a custom IME.
8. **RGB peripherals**: `ChromaInitializer` checks `Platform.IsWindows`; with the
   `VitaPlatform` the path is skipped. The Razer/Logitech/Corsair/SteelSeries DLLs stay
   out of the build.
9. **Assets**: `AssetPathHelper.CleanPath` converts `\` to the native separator;
   `PngReader` uses `Texture2D.FromStream`; `XnbReader` uses `ContentManager` — both
   should work with FNA. `AsyncAssetLoader` is created with
   `maxCreationsPerTransfer = 20`; reduce it on Vita to control memory/CPU.
10. **Paths**: `Main.SavePath => Program.SavePath`; the path service resolves
    `ux0:data/Terraria`. The launcher should set the cwd to `ux0:data/Terraria` (or
    equivalents) so `ContentManager` finds `Content/`.

## Shaders: vanilla `.xnb` vs. `FxReader`

The Steam content ships **compiled** shader files:

```text
Content/PixelShader.xnb
Content/TileShader.xnb
Content/ScreenShader.xnb
```

They have the XNB magic, platform `w`, version 5 and LZX compression (flags `0x80`).
`AssetInitializer` registers `XnbReader` for `.xnb`, `PngReader` for `.png` and
`Terraria.Testing.FxReader` for `.fx`. FNA's `Effect`/XNB loader plus MojoShader should
handle the compiled `.xnb` effects; **no HLSL compiler is needed for the vanilla game**.

`FxReader` is only used for `.fx` source files (custom resource packs). It reads the file
as HLSL text and calls `EffectProcessor` from `Microsoft.Xna.Framework.Content.Pipeline` at
runtime:

```csharp
CompiledEffectContent compiled = new EffectProcessor().Process(
    new EffectContent { EffectCode = effectCode },
    new DummyPipelineContext()); // TargetPlatform.Windows, profile Reach
return new Effect(graphicsDevice, compiled.GetEffectCode());
```

FNA does not compile HLSL. For Vita, stub or replace the `.fx` reader; it is not a boot
blocker for the vanilla game. If resource packs are supported later, precompile the `.fx`
files at build time and load the bytecode.

MojoShader → vitaGL compatibility with the vanilla `.xnb` effects still needs testing;
some effects may require fixes or rewrites.

## Alternative: vita-mono-port (MIT)

`Duro02/vita-mono-port` is an independent Mono 6.12 port to the Vita:

- runtime in interpreter mode (JIT is not yet viable on hardware);
- MIT launcher and shims;
- BCL, `System.Native`, `pthread`, GC and filesystem with several documented bugs;
- great material for the launcher and for understanding Mono's limits on the Vita;
- not the chosen runtime (6.12 interpreted vs. 6.14 AOT), but its shim solutions and
  launcher are useful references.

## Reddit guide

The "How to Port Games to Vita" guide is an AI-agent workflow (Claude/VitaSDK) that points
to:

- VitaSDK for building VPKs;
- `psp2-tooling` for hardware debugging/profiling;
- `365-TOOL` dev modules (Sony; do not redistribute);
- `vita-agent-use` for console automation.

It is not a technical specification for the port, but it confirms the iteration loop. In
this project, Vita3K replaces hardware in the initial phase.

## Known gap: full Mono BCL

Update: a full host Mono 6.14.1 BCL is available locally and is used as a fallback for
the managed profile's AOT compiler checks. It is not yet a selected/validated Vita BCL;
its mscorlib differs from the reference toolchain. See [VITA-MANAGED.md](VITA-MANAGED.md)
for the search order and runtime limitations.

The reference toolchain includes only 8 BCL assemblies (`mscorlib`, `System`,
`System.Core`, `System.Xml`, `System.Numerics`, `System.Configuration`,
`System.Security`, `Mono.Security`). They are enough for the hello world and for Stardew,
but Terraria uses more:

- `System.Drawing` (3 files);
- `System.Windows.Forms` (6 files; will be replaced/stubbed);
- `System.Net` / sockets;
- `System.Runtime.Serialization`;
- `System.Data` and other dependencies of the game libraries.

Options for Phase 1/2:

1. build the Mono host 6.14.1 from the same source used by the toolchain (the public
   release does not include the full BCL);
2. use the full Mono 6.12 BCL with the 6.14.1 runtime and validate compatibility
   (mscorlib 4.0.0.0; test AOT + runtime);
3. eliminate/stub the unused APIs (WinForms, RGB peripherals, etc.) and keep the minimal
   BCL.

`builder --managed-only` and the reference inventory will tell exactly which assemblies
are missing. Do not assume the minimal BCL is enough for the full game.

## Matched native library versions

The reference toolchain (FNA3D, FAudio, SDL3, vitaGL 76f43e6, Mono 6.14.1) is a matched
set. VitaSDK has `vitaGL` r1488 (`2bdbe89`). Mixing the two vitaGL/FNA3D versions tends
to produce link or shader bugs. Pick one set and rebuild everything if you need to switch.

## Risks and experiments

### 1. Memory (critical)

Large world: 6,400 × 1,800 = 11.52 million tiles. The original allocates one object per
tile. Strategies:

- measure the real consumption of a small world in Vita3K;
- replace `Tile[,]` with arrays of structs/POD;
- compress empty tiles;
- load sections on demand;
- reduce textures/atlases and use BC3;
- GC parameters and avoid per-frame allocations.

### 2. Assets and audio

- The managed dependencies are embedded in `Terraria.exe`; extract and verify them first.
- Measure `Content/` size and peak RAM during loading.
- `Wave Bank.xwb` is 495 MB: stream it through FAudio/XACT, never load it whole.
- Check the `.xnb` effect files with FNA/MojoShader/vitaGL.

### 3. Shaders

- Vanilla shaders are compiled `.xnb`; test them through FNA's effect loader.
- Stub/remove `FxReader` for `.fx` resource packs (runtime HLSL compilation is not
  available on Vita).
- Catalog any effect that fails in MojoShader/vitaGL and prepare fallbacks.

### 4. AOT/reflection

- Run the game with full AOT and capture `MissingMethodException`/
  `ExecutionEngineException`.
- Create an assembly/method prejit list.
- Evaluate an interpreter fallback for dynamic parts.

### 5. Threading

- Map ReLogic threads (`FastParallel`, `AsyncActionDispatcher`).
- Test with 2/3 cores in Vita3K.
- Avoid `ThreadPool`/GC STW during gameplay.

### 6. Input/UI

- Map keyboard/mouse to the controller.
- Scale the UI from 1920×1080 to 960×544.
- Virtual keyboard for text.

## Current decision

Proceed with **FNA + Mono 6.14 AOT**, using the reference toolchain as a bootstrap and
writing our own patches/launcher. The Phase 1 baseline is complete: firmware/fonts are
installed, the game copy is verified, the builder extracts and decompiles both assemblies,
and the managed projects build with 0 errors on Linux. The separate FNA/Vita profile
now builds patched ReLogic/Terraria, supplies platform services and checks cross AOT.
Next: validated target BCL/dependencies, removal of remaining desktop dependencies,
the native launcher/link and the VPK pipeline. See [VITA-MANAGED.md](VITA-MANAGED.md).

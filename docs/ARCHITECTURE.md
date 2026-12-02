# Port architecture

## Overview

The port does not rewrite Terraria: it **decompiles the user's copy**, replaces the XNA
layer with FNA, applies platform patches and recompiles the IL to ARMv7 through Mono AOT.
The result is a static `eboot.bin` + VPK, with the original assets in `ux0:data/Terraria`.

```text
┌─────────────────────────────────────────────────────────────────────┐
│  User copy (Steam/GOG)                                              │
│  Terraria.exe (embedded managed DLLs) · Content/                    │
└───────────────┬─────────────────────────────────────────────────────┘
                │ ILSpy (pinned version/settings)
                ▼
┌─────────────────────────────────────────────────────────────────────┐
│  Managed source tree                                                │
│  Terraria.cs / ReLogic.* / dependencies                             │
└───────────────┬─────────────────────────────────────────────────────┘
                │ patches + overlay (this repository)
                ▼
┌─────────────────────────────────────────────────────────────────────┐
│  Adapted source                                                     │
│  XNA → FNA · WinForms/Steam → stubs · paths → ux0: · input → Vita   │
└───────────────┬─────────────────────────────────────────────────────┘
                │ dotnet build (net40/net45)
                ▼
┌─────────────────────────────────────────────────────────────────────┐
│  Managed assemblies                                                 │
│  Terraria.exe · ReLogic.dll (extracted) · FNA.dll · BCL             │
└───────────────┬─────────────────────────────────────────────────────┘
                │ mono-sgen --aot=static,asmonly,mtriple=armv7-vita-eabi
                ▼
┌─────────────────────────────────────────────────────────────────────┐
│  ARM objects + AOT images                                           │
└───────────────┬─────────────────────────────────────────────────────┘
                │ arm-vita-eabi-gcc + static libraries
                ▼
┌─────────────────────────────────────────────────────────────────────┐
│  C launcher                                                         │
│  heap/stack · Mono init · AOT register · FS · input · audio · log   │
└───────────────┬─────────────────────────────────────────────────────┘
                │ vita-elf-create → vita-make-fself → vita-mksfoex
                ▼
┌─────────────────────────────────────────────────────────────────────┐
│  Terraria.vpk + ux0:data/Terraria/                                  │
└───────────────┬─────────────────────────────────────────────────────┘
                ▼
        Vita3K  →  hardware
```

Development runs use a private headless Mutter display (`tools/vita3k-virtual.sh`) so
Vita3K never opens a window on the user's desktop. Screenshots and input are automated
with ffmpeg/xdotool; the firmware is installed into the project-local Vita3K.

## Components

### 1. Managed game code (not versioned)

- `Terraria.exe`: main assembly; uses XNA 4.0, WinForms in 6 files, Steamworks in 18,
  and `DllImport` for `nfd`, `user32`, `kernel32`, `Pdh`, `dbghelp` and X11.
- **Embedded managed dependencies**: `ReLogic.dll`, `Newtonsoft.Json`, `Steamworks.NET`,
  `CsvHelper`, `Ionic.Zip.CF`, `MP3Sharp`, `NVorbis`, `RailSDK.Net`,
  `SteelSeriesEngineWrapper` and others are stored as manifest resources inside
  `Terraria.exe`. The builder must extract them from the user's executable first.
- `ReLogic.dll`: proprietary helper library (assets, threading, utilities, RGB
  peripherals). It must be decompiled and patched after extraction.
- Assets: the user's `Content/` folder (~817 MB: `.xnb`, `.xwb`, `.xsb`, `.xgs`).

None of this is committed. The local builder extracts, decompiles and assembles it.

### 2. FNA / FNA3D / SDL3 / vitaGL

FNA provides the `Microsoft.Xna.Framework.*` namespaces with the same API used by the
game. That avoids rewriting 723 files.

One advantage: **ReLogic already has an FNA/Linux path** (`LinuxPlatform`, `OSXPlatform`,
`FnaIme`, `SDLWindowService`). The Windows build hardcodes
`Platform.Current = new WindowsPlatform()`; the port adds a `VitaPlatform` (with
`VitaPathService` → `ux0:data`) and enables `Program.IsFna`. That reduces platform work
and avoids inventing a layer from scratch.

- **FNA**: C# layer (input, content, audio, game loop).
- **FNA3D**: C graphics backend; translates XNA calls to the chosen backend.
- **MojoShader**: translates XNA/FX shader bytecode to GLSL.
- **SDL3**: window, input, audio, threading; has a Vita backend.
- **vitaGL**: OpenGL/GLES implementation on top of the Vita's GXM.
- **FAudio**: XACT implementation used by FNA.

The Stardew port uses exactly this stack; it is the starting point. The vitaGL/FNA3D/
FAudio patches must be ours (or upstreamed), not copied from someone else's port.

### 3. Mono 6.14.1

- Static `libmonosgen-2.0.a` runtime built for `arm-vita-eabi`.
- **Full AOT** with `mono-sgen --aot=static,asmonly,nodebug,mtriple=armv7-vita-eabi`.
- No JIT in the first phase: it simplifies bring-up and avoids instruction-cache issues.
- SGen with a tuned `nursery-size` and `no-concurrent-sweep` (the Vita lacks some
  primitives the concurrent sweep expects).
- Cooperative suspension; newlib `pthread`; shims for missing syscalls.

AOT was already validated in this environment with a hello world (`Compiled: 4/4`).

### 4. Native launcher

A C program that:

1. configures the heap (`_newlib_heap_size_user`), main thread stack and clocks;
2. initializes Mono and points `mono_set_dirs` at `ux0:data/Terraria` (not `MONO_PATH`,
   which breaks on the `:` in `ux0:`);
3. registers the AOT images (`vita_aot_modules`);
4. redirects save/config paths to `ux0:data/Terraria`;
5. initializes video/input/audio and enters the managed `Main`;
6. writes logs to a file and handles crashes.

References: the MIT launcher from `vita-mono-port` and the Stardew launcher (for study
only). Ours will be written in this repository.

### 5. Assets and saves

- Assets in `ux0:data/Terraria/Content/`, copied from the user's copy.
- Saves/config in `ux0:data/Terraria/`.
- `Main.SavePath` and `AssetInitializer` must be patched for these paths.
- No assets inside the VPK (the VPK stays small and legal).

## Memory budget

| Resource | Size |
|---|---|
| MAIN with `ATTRIBUTE2=12` | ~365 MiB |
| CDRAM (video) | ~112 MiB |
| main stack | 4 MiB |
| newlib heap | 320 MiB |
| Mono SGen nursery | 4 MiB within the heap |
| vitaGL pool | remainder (to be tuned) |

The original allocates one `Tile` object per tile. A small world needs 5.04 million
tiles and a medium world needs 11.52 million. The Vita profile allocates minimap
columns as exploration data appears, avoiding a 19 MiB upfront allocation for a
small world. Measure the remaining memory pools on PS Vita hardware before
treating an emulator run as a hardware budget check.

Possible strategies for reducing tile memory further:

- flat tile arrays/structs instead of objects;
- compress empty tiles;
- load by sections;
- reduce textures and use atlases/BC3;
- avoid per-frame allocations and force GC between screens.

## Input and UI

- Map keyboard/mouse to the Vita controller (sticks, d-pad, buttons, touch).
- The handheld has no L2/R2/L3/R3; use combinations or touch.
- Original UI at 1920×1080 → 960×544; test scaling and legibility.
- Vita virtual keyboard for character/world names and chat.

## Audio

- FAudio implements XACT; the user's `.xwb`/`.xsb` banks are streamed.
- `Content/Wave Bank.xwb` is 495 MB; it must never be loaded whole into RAM.
- The Vita audio backend (SceAudio) is used through SDL3/FAudio; validate latency and
  crackle in Vita3K and then on hardware.

## Shaders

- Vanilla Terraria ships compiled `.xnb` effects (`PixelShader.xnb`, `TileShader.xnb`,
  `ScreenShader.xnb`); they go through FNA's XNB/effect loader and MojoShader.
- `Terraria.Testing.FxReader` only handles `.fx` source files (resource packs) and uses
  the XNA Content Pipeline at runtime; stub or replace it on Vita.
- MojoShader translates effect bytecode to GLSL; vitaGL compiles at runtime (or from
  cache). Problematic shaders may need manual rewrites.
- Vita3K emulates GXM; a shader that works in the emulator may fail on hardware.

## Threading

- Cooperative Mono + ReLogic's `AsyncActionDispatcher`/`FastParallel`.
- The Vita has 3 cores for games; map threads and avoid oversubscription.
- Test GC/thread-pool deadlocks in Vita3K and on hardware.

## Distribution

- Repository: builder + patches + docs. No game code/assets.
- Future release: a builder that runs against the user's copy (like the Stardew port),
  not a ready-made VPK containing Re-Logic content.
- Firmware, `libshacccg.suprx` and Sony modules never enter the repository.

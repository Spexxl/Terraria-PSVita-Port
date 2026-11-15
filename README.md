# Terraria 1.4.5.8 for PS Vita

Unofficial port of **Terraria 1.4.5.8** (PC, .NET Framework 4.7.2 / XNA 4.0) to the
**PlayStation Vita**, developed and debugged first in the **Vita3K** emulator.
Hardware validation comes only after the game is stable in the emulator.

> **Legal notice**
>
> This repository does **not** contain game code, assets, textures, music, Terraria
> binaries, Sony firmware, keys or proprietary modules. It contains only scripts,
> patches, documentation and build tooling.
>
> To use the port you need a **legitimate copy of Terraria** (Steam/GOG) and must extract
> the files from your own installation. The Vita3K firmware is also the user's
> responsibility.
>
> Terraria © Re-Logic. PlayStation Vita © Sony. This project is not affiliated with,
> endorsed or sponsored by Re-Logic or Sony.

## Status

**Phase 0 — development environment: complete.**

Done:

- [x] Project structure and `.gitignore`/`.gitattributes`
- [x] .NET 8 SDK available (host: 8.0.427)
- [x] ILSpyCmd 9.1 for decompilation
- [x] VitaSDK 2026.08 + `vitaGL`, `sdl3`, `vitaShaRK`, `SceShaccCgExt`, `libmathneon`
- [x] Portable Vita3K with project-local data in `work/vita3k-data`
- [x] Decompiled reference source (pinned commit)
- [x] Reference Mono 6.14 + FNA3D/FAudio/SDL3/vitaGL toolchain
- [x] Mono cross AOT validated (`Compiled: 4/4`, `mono_aot_module_*` symbol)
- [x] Smoke-test VPK (`make smoke`) installed in Vita3K (`ux0/app/TRRA00001`);
      boot still waits for firmware

Not ready yet (depends on you or later phases):

- [ ] Your Terraria copy in `game/Terraria/` — no Steam installation detected
- [ ] Vita3K firmware (`PSVUPDAT.PUP`) + font package
- [ ] Builder that decompiles and assembles the game
- [ ] Mono launcher for Terraria
- [ ] Game boot in Vita3K

## Technical target

| Item | Value |
|---|---|
| Game | Terraria 1.4.5.8 (PC) |
| Original runtime | .NET Framework 4.7.2, x86, XNA Framework 4.0 |
| Console | PS Vita (PCH-1000/2000), ARM Cortex-A9, 4 cores (3 for games) |
| Display | 960×544, 60 Hz |
| Memory | ~365 MiB MAIN with `ATTRIBUTE2=12` + ~112 MiB CDRAM |
| Initial emulator | Vita3K (Vulkan or OpenGL) |
| Port runtime | Static Mono 6.14.1 + AOT |
| Graphics | FNA + FNA3D + MojoShader + SDL3 + vitaGL |
| Audio | FAudio (XACT) + SDL3 |

## How the port works

```text
Your Terraria 1.4.5.8 copy (Steam/GOG)
        │
        ├─ Terraria.exe + ReLogic.dll + Content/
        ▼
ILSpy decompilation (pinned version and settings)
        ▼
Port patches (XNA→FNA, WinForms/Steam stubs, paths, input, memory, audio)
        ▼
dotnet build (net40/net45, IL)
        ▼
Mono 6.14.1 cross AOT (ARMv7)  ──►  .o objects
        ▼
C launcher + static FNA3D/FAudio/SDL3/vitaGL/Mono
        ▼
vita-elf-create → vita-make-fself → vita-mksfoex → vita-pack-vpk
        ▼
ux0:data/Terraria (assets) + Terraria.vpk
        ▼
Vita3K  ──►  real PS Vita (later phase)
```

The repository stores **only** patches, the builder, the launcher and documentation.
No game data is committed; the builder runs on the user's machine against their own copy.

## Getting started

```bash
# 1. Install/verify everything local
make setup

# 2. Show the environment status
make check

# 3. Build the smoke-test VPK
make smoke

# 4. Open Vita3K (project-local data in work/vita3k-data)
make vita3k

# 5. Research references (optional; already downloaded in this environment)
make fetch-reference
make fetch-toolchain
```

### Vita3K firmware

The emulator needs the official Sony firmware. Download `PSVUPDAT.PUP` from the
[official PS Vita system software page](https://www.playstation.com/en-us/support/hardware/psvita/system-software/)
and install the font package as well. Then:

```bash
# Install firmware and open the emulator
tools/run-vita3k.sh --firmware /path/to/PSVUPDAT.PUP

# Or from the GUI: File → Install Firmware
make vita3k
```

Details in [docs/VITA3K.md](docs/VITA3K.md).

### Your Terraria copy

The future builder will look for the installation in `game/Terraria/` (or accept
`--game`). Put only files from your legal copy there:

```text
game/Terraria/
  Terraria.exe
  ReLogic.dll
  Content/
  ...
```

See [game/README.md](game/README.md). The Steam app ID is `105600`; the version must be
**1.4.5.8**.

## Installed tools

| Tool | Version | Path |
|---|---|---|
| .NET SDK | 8.0.427 (host) | `$HOME/dotnet` |
| ILSpyCmd | 9.1.0.7988 | `tools/bin/ilspycmd` |
| VitaSDK | 2026.08 | `tools/vitasdk` |
| arm-vita-eabi-gcc | 15.2.0 | `tools/vitasdk/bin` |
| vitaGL | r1488 | VitaSDK |
| SDL3 | 3.4.16 | VitaSDK |
| Vita3K | v0.2.1 4343-7c431436 | `tools/vita3k` |
| Mono cross AOT (reference) | 6.14.1 | `external/stardew-toolchain/toolchain/mono/bin/mono-sgen` |

The environment runs inside the VS Code Flatpak (Freedesktop SDK 25.08). Heavy tools live
inside the project and are ignored by Git. If the Vita3K GUI fails inside the sandbox, use
`tools/run-vita3k.sh --host ...`.

## Repository layout

```text
.
├── README.md
├── Makefile
├── docs/                 architecture, roadmap, toolchain, Vita3K, research
├── tools/                install/check/env/run-vita3k + pinned versions
├── smoke/hello-vita/     minimal VPK that validates the VitaSDK chain
├── game/                 your Terraria copy (Git-ignored)
├── external/             reference sources/toolchains (Git-ignored)
├── patches/              port patches (phase 1+)
├── overlay/              new files (VitaPlatform, VitaLaunch, stubs)
├── builder/              .NET builder (phase 1+)
└── work/                 Vita3K data and builds (Git-ignored)
```

## Technical decisions

- **FNA instead of reimplementing XNA**: Terraria uses XNA 4.0 in 723 files. FNA is
  API-compatible and has already been used in another commercial C# Vita port
  (Stardew Valley), with FNA3D + vitaGL + FAudio. ReLogic already ships a Linux/FNA path
  (`LinuxPlatform`, `FnaIme`), which will be enabled by a `VitaPlatform`.
- **Mono AOT instead of JIT**: the Vita allows executable memory, but full AOT simplifies
  bring-up and avoids instruction-cache problems. The cross AOT compiler was validated in
  this environment.
- **Decompile the user's copy**: the repository does not redistribute game code. The
  builder applies patches to the local decompilation.
- **Vita3K first**: faster iteration, logs and screenshots without hardware; final
  validation (clocks, real memory, shaders, plugins) happens on the console.

## Main risks

1. **Memory**: a large world has ~11.5 million tiles, each individually allocated in the
   original. That does not fit in ~365 MiB. Tile storage will have to be redesigned and
   per-frame allocations reduced.
2. **AOT + reflection**: Newtonsoft.Json, `Reflection.Emit` and ReLogic's dynamic loading
   may require prejit, an interpreter fallback or patches.
3. **Shaders**: Terraria's `FxReader` compiles HLSL at runtime through the XNA Content
   Pipeline, which FNA does not have. The `.fx` files (`PixelShader`, `TileShader`,
   `ScreenShader`) will have to be precompiled at build time and loaded as effect
   bytecode; this is the main technical blocker after the runtime.
4. **Audio**: XACT/FAudio and `.xwb` banks need streaming and a Vita audio backend.
5. **ReLogic.dll**: proprietary helper library; it must be decompiled from the user's copy
   and patched as well.
6. **Legal**: no game binaries, assets or firmware may be published. Any release will be a
   builder/patches that the user runs against their own copy.

Details in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and
[docs/PORTING-NOTES.md](docs/PORTING-NOTES.md).

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — how the port is assembled
- [docs/ROADMAP.md](docs/ROADMAP.md) — phases and checklist
- [docs/TOOLCHAIN.md](docs/TOOLCHAIN.md) — tools, versions and reinstallation
- [docs/VITA3K.md](docs/VITA3K.md) — emulator, firmware, logs and commands
- [docs/PORTING-NOTES.md](docs/PORTING-NOTES.md) — source analysis and risks
- [docs/RESEARCH.md](docs/RESEARCH.md) — links and reference projects

## References

- [Terraria 1.4.5.8 decomp/recomp](https://github.com/11NU0/Terraria-1.4.5.8-decomp-recomp) — code reference
- [Stardew Valley Enhanced Vita](https://github.com/rikujoukoro/stardew-valley-enhanced-vita) — C#/FNA/Mono port blueprint
- [VitaSDK](https://github.com/vitasdk) — official toolchain
- [Vita3K](https://vita3k.org/) — emulator
- [vita-port-skill](https://github.com/Yannis100/vita-port-skill) — porting guide (MIT)
- [vita-mono-port](https://github.com/Duro02/vita-mono-port) — Mono on Vita (MIT)
- [Reddit guide](https://www.reddit.com/r/VitaPiracy/comments/1xs4oeh/guide_how_to_port_games_to_vita/) — AI-agent workflow

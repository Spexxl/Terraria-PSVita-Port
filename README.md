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
> the files from your own installation. Official Sony firmware is downloaded from Sony's
> servers by `tools/fetch-firmware.sh` into `work/firmware`; it is never committed or
> redistributed.
>
> Terraria © Re-Logic. PlayStation Vita © Sony. This project is not affiliated with,
> endorsed or sponsored by Re-Logic or Sony.

## Status

**Phase 0 — development environment: complete.**
**Phase 1 baseline — extraction, decompilation and managed build: complete.**
**Phase 2 — the Vita runtime starts the Terraria game loop in Vita3K.**

Done:

- [x] Project structure and `.gitignore`/`.gitattributes`
- [x] .NET 8 SDK available (host: 8.0.427)
- [x] ILSpyCmd 9.1 for decompilation
- [x] VitaSDK 2026.08 + `vitaGL`, `sdl3`, `vitaShaRK`, `SceShaccCgExt`, `libmathneon`
- [x] Portable Vita3K with project-local data in `work/vita3k-data`
- [x] Decompiled reference source (pinned commit)
- [x] Reference Mono 6.14 + FNA3D/FAudio/SDL3/vitaGL toolchain
- [x] Mono cross AOT validated (`Compiled: 4/4`, `mono_aot_module_*` symbol)
- [x] Smoke-test VPK (`make smoke`) booted on Vita3K and wrote
      `hello-vita: toolchain ok`
- [x] Official Sony 3.74 firmware + 3.73 font package installed in the
      project-local Vita3K
- [x] Terraria 1.4.5.8 copy detected and verified (Steam install linked as
      `game/Terraria`)
- [x] Private headless Mutter display with xdotool input and ffmpeg screenshots
- [x] Builder extracts 100 embedded resources, including `ReLogic.dll` and all managed
      dependencies
- [x] Builder decompiles `Terraria.exe` + `ReLogic.dll` (1,716 `.cs`, ~41 MB)
- [x] Managed baseline builds on Linux: `ReLogic` 0 errors/1 warning,
      `Terraria` 0 errors/695 warnings
- [x] Separate FNA/Vita managed build, patched ReLogic project reference, Vita services
      and portable managed entry point (0 build errors)
- [x] Exact, repeatable source patches + overlay; no embedded original DLLs in the
      Vita assembly
- [x] 25 host Mono service/assembly checks + ARM branch relocation regression test
- [x] Full AOT and ARM objects: FNA 9,355/9,355, ReLogic 2,148/2,148,
      Terraria 32,518/32,518 methods (native link/boot still pending)
- [x] Native runtime VPK, static FNA libraries and managed startup probe in Vita3K

Not ready yet (later phases):

- [ ] Full Mono BCL and AOT pipeline for the game assemblies
- [ ] Audio, world loading and gameplay validation

The verified copy is the Steam 1.4.5.8 build: `Terraria.exe` is 26.6 MB and embeds the
managed dependencies (`ReLogic.dll`, Newtonsoft.Json, Steamworks.NET, ...), so the game
folder has no separate `ReLogic.dll`. `Content/` is ~817 MB, including a 495 MB
`Wave Bank.xwb` that will need streaming.

## Phase 1 builder

```bash
make extract           # embedded resources only
make decompile         # resources + decompilation
make build-managed     # resources + decompilation + managed build
make rebuild-managed   # managed build only (existing tree)
make build-vita-managed # separate FNA/Vita profile in work/vita-managed
make test-vita-managed  # Vita service checks using host Mono
make aot-managed       # full AOT + ARM objects for the three port assemblies
make runtime-vpk       # link the local Vita runtime and package its launcher
make vita3k-game       # stage your game build and run it on the virtual display
```

The builder writes to `work/phase1` (Git-ignored): extracted DLLs in `deps/`, decompiled
projects in `src/`, and the managed build in `src/Terraria/bin/Release/net472/`. It fixes
one known ILSpy 9.1 artifact automatically. See [builder/README.md](builder/README.md).

The Vita profile uses local FNA/Mono dependencies and keeps the XNA baseline separate.
See [docs/VITA-MANAGED.md](docs/VITA-MANAGED.md) for prerequisites, shader compiler
staging and instructions to run the game build in Vita3K.

## Technical target

| Item | Value |
|---|---|
| Game | Terraria 1.4.5.8 (PC) |
| Original runtime | .NET Framework 4.7.2, x86, XNA Framework 4.0 |
| Console | PS Vita (PCH-1000/2000), ARM Cortex-A9, 4 cores (3 for games) |
| Display | 960×544, 60 Hz |
| Memory | ~365 MiB MAIN with `ATTRIBUTE2=12` + ~112 MiB CDRAM |
| Initial emulator | Vita3K (Vulkan or OpenGL) |
| Port runtime | Static Mono 6.14.1 JIT in Vita3K; AOT for hardware remains in progress |
| Graphics | FNA + FNA3D + MojoShader + SDL3 + vitaGL |
| Audio | FAudio (XACT) + SDL3 |

## How the port works

```text
Your Terraria 1.4.5.8 copy (Steam/GOG)
        │
        ├─ Terraria.exe (embedded managed DLLs) + Content/
        ▼
ILSpy decompilation (pinned version and settings)
        ▼
Port patches (XNA→FNA, platform services, paths, input and memory)
        ▼
dotnet build (net472, IL)  ──►  optional Mono ARMv7 cross-AOT objects
        ▼
C launcher + static FNA3D/FAudio/SDL3/vitaGL/Mono
        ▼
vita-elf-create → vita-make-fself → vita-mksfoex → vita-pack-vpk
        ▼
ux0:data/Terraria (managed assemblies and local assets) + terraria-runtime.vpk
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

# 4. Download and install the official Sony firmware + fonts
make install-firmware

# 5. Install the headless-display input tools
make install-virtual

# 6. Open Vita3K on the real display
make vita3k

# 7. Research references (optional; already downloaded in this environment)
make fetch-reference
make fetch-toolchain
```

For headless runs (no window on your desktop):

```bash
tools/vita3k-virtual.sh start
tools/vita3k-virtual.sh run -r TRRA00001
tools/vita3k-virtual.sh screenshot work/shot.png
tools/vita3k-virtual.sh stop
```

### Vita3K firmware

```bash
make install-firmware
```

This downloads the official Sony **3.74** `PSVUPDAT.PUP` and the **3.73** font package
`PSP2UPDAT.PUP` from Sony's servers, verifies their SHA-256/SHA-512, and installs them
into the project-local Vita3K. The files stay in `work/firmware` and are never committed.

The manual path is still available:

```bash
tools/fetch-firmware.sh            # download + verify only
tools/fetch-firmware.sh --install  # download + install
tools/run-vita3k.sh --firmware /path/to/PSVUPDAT.PUP
```

Details in [docs/VITA3K.md](docs/VITA3K.md).

### Headless virtual display

`tools/vita3k-virtual.sh` starts a private headless Mutter compositor (1280×720) with its
own XDG runtime, so Vita3K never opens a window on your session. It also provides
screenshots and input automation:

```bash
tools/vita3k-virtual.sh start
tools/vita3k-virtual.sh run -r TRRA00001     # direct-run a game
tools/vita3k-virtual.sh windows
tools/vita3k-virtual.sh screenshot work/shot.png
tools/vita3k-virtual.sh click 640 360
tools/vita3k-virtual.sh key Return
tools/vita3k-virtual.sh type "hello"
tools/vita3k-virtual.sh stop
```

`make install-virtual` downloads and extracts the xdotool/libxdo RPMs into
`tools/xdotool` without root. The regular `make vita3k` still uses your real display.

### Your Terraria copy

The verified Steam copy is linked locally:

```text
game/Terraria -> /home/sll/.local/share/Steam/steamapps/common/Terraria
```

The builder will use it (or another path passed with `--game`). The game folder contains
`Terraria.exe` (1.4.5.8, with the managed dependencies embedded) and `Content/`; there is
no separate `ReLogic.dll`.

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
| Vita3K firmware | 3.74 | `work/vita3k-data/Vita3K/Vita3K/vs0` |
| Vita3K font package | 3.73 | `work/vita3k-data/Vita3K/Vita3K/sa0` |
| xdotool | 3.20211022.1 | `tools/xdotool/usr/bin/xdotool` |
| Mono cross AOT (reference) | 6.14.1 | `external/stardew-toolchain/toolchain/mono/bin/mono-sgen` |

The environment runs inside the VS Code Flatpak (Freedesktop SDK 25.08). Heavy tools live
inside the project and are ignored by Git. For automation, use
`tools/vita3k-virtual.sh`; the regular GUI can fall back to `tools/run-vita3k.sh --host ...`.

## Repository layout

```text
.
├── README.md
├── Makefile
├── docs/                 architecture, roadmap, toolchain, Vita3K, research
├── tools/                install/check/env/run-vita3k/virtual/firmware scripts
├── smoke/hello-vita/     minimal VPK that validates the VitaSDK chain
├── game/                 your Terraria copy (Git-ignored; symlink)
├── external/             reference sources/toolchains (Git-ignored)
├── patches/              port patches (phase 1+)
├── overlay/              new files (VitaPlatform, VitaLaunch, stubs)
├── builder/              Phase 1 builder (extract/decompile/build)
└── work/                 firmware, Vita3K data, virtual display, builds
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
3. **Assets/shaders**: vanilla shaders are already compiled `.xnb` files
   (`PixelShader.xnb`, `TileShader.xnb`, `ScreenShader.xnb`) and go through FNA's XNB
   effect loader. `FxReader` only matters for `.fx` resource-pack files and can be
   stubbed. MojoShader/vitaGL compatibility still needs testing.
4. **Dependencies**: the Vita profile now uses the built/patched ReLogic and excludes
   embedded original DLLs. Remaining desktop framework and social SDK dependencies
   still need removal/adaptation before the final runtime link.
5. **Audio**: `Content/Wave Bank.xwb` is 495 MB; it must be streamed, not loaded into RAM,
   through FAudio/XACT.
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
- [docs/VITA-MANAGED.md](docs/VITA-MANAGED.md) — FNA/Vita managed build and AOT checks
- [docs/RESEARCH.md](docs/RESEARCH.md) — links and reference projects

## References

- [Terraria 1.4.5.8 decomp/recomp](https://github.com/11NU0/Terraria-1.4.5.8-decomp-recomp) — code reference
- [Stardew Valley Enhanced Vita](https://github.com/rikujoukoro/stardew-valley-enhanced-vita) — C#/FNA/Mono port blueprint
- [VitaSDK](https://github.com/vitasdk) — official toolchain
- [Vita3K](https://vita3k.org/) — emulator
- [vita-port-skill](https://github.com/Yannis100/vita-port-skill) — porting guide (MIT)
- [vita-mono-port](https://github.com/Duro02/vita-mono-port) — Mono on Vita (MIT)
- [Reddit guide](https://www.reddit.com/r/VitaPiracy/comments/1xs4oeh/guide_how_to_port_games_to_vita/) — AI-agent workflow

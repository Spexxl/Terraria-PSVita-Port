# Research and references

## Project and game code

- [Terraria 1.4.5.8 decomp/recomp](https://github.com/11NU0/Terraria-1.4.5.8-decomp-recomp)
  — decompiled and fixed C# source; used only as a local reference.
  It contains game binaries in the repository itself; **do not** use them as a legal copy.
- [TerrariaVita-Editor](https://github.com/valentinbreiz/TerrariaVita-Editor)
  — character editor for the official Vita Terraria; not a 1.4 port.

No existing Terraria 1.4 Vita port was found (the official Vita release is 1.2.x). The
route is a new port.

## Reference ports

- [Stardew Valley Enhanced Vita](https://github.com/rikujoukoro/stardew-valley-enhanced-vita)
  — C#/.NET + FNA + Mono port to the Vita. Main blueprint.
- [vita-mono-port](https://github.com/Duro02/vita-mono-port) (MIT)
  — Mono 6.12 on the Vita, launcher, shims and bug notes; a great runtime reference.
- [VitaMonoLoader](https://github.com/GrapheneCt/VitaMonoLoader)
  — standalone Mono loader based on Unity's official Vita support.
- [Shepherd](https://github.com/waterdonkey2014/shepherd) (MIT)
  — .NET 8/Mono + vitaGL runtime for Unity games on the Vita; advanced reference for
  AOT/JIT, assets and audio.
- [vita-port-skill](https://github.com/Yannis100/vita-port-skill) (MIT)
  — porting skill with references for toolchain, vitaGL, memory, debugging and console
  automation.

## Tools

- [VitaSDK](https://github.com/vitasdk) — official toolchain (ARM GCC, vita-elf-create,
  vita-make-fself, vita-pack-vpk, vdpm).
- [Vita3K](https://vita3k.org/) — emulator; [quickstart](https://vita3k.org/quickstart).
- [vitaGL](https://github.com/Rinnegatamante/vitaGL) — OpenGL/GLES on GXM.
- [FNA](https://github.com/FNA-XNA/FNA) — XNA 4.0-compatible implementation.
- [FNA3D](https://github.com/FNA-XNA/FNA3D) — FNA graphics backend.
- [FAudio](https://github.com/FNA-XNA/FAudio) — XACT implementation.
- [SDL3](https://github.com/libsdl-org/SDL) — window/input/audio/threading.
- [MojoShader](https://github.com/icculus/mojoshader) — shader translation.
- [ILSpy](https://github.com/icsharpcode/ILSpy) — decompiler.

## Debug and automation (hardware, later phase)

- [Grarak/psp2-tooling](https://github.com/Grarak/psp2-tooling) — hardware
  profiling/debugging (firmware 3.65; non-redistributable dev modules).
- [shoui520/vita-agent-use](https://github.com/shoui520/vita-agent-use) — console
  screenshot/input/deploy automation.
- [vitacompanion](https://github.com/devnoname120/vitacompanion) — FTP/shell on the Vita.
- [NoTrpDrm](https://github.com/Rinnegatamante/NoTrpDrm) — trophies on hardware.
- [kubridge](https://github.com/bythos14/kubridge) — kernel plugin required by Mono
  runtimes.
- [ShaRKF00D](https://github.com/OsirizX/ShaRKF00D) — extracts `libshacccg.suprx` on the
  Vita itself (Sony file; do not redistribute).

## Reddit guide

- [How to Port Games to Vita](https://www.reddit.com/r/VitaPiracy/comments/1xs4oeh/guide_how_to_port_games_to_vita/)
  — Claude + VitaSDK + psp2-tooling + vita-agent-use workflow. Reddit blocks anonymous
  access; the content was read through the public Arctic Shift archive.

## Terms and warnings

- **Firmware**: download it from Sony's official page; do not redistribute.
- **Sony modules** (`libshacccg.suprx`, `os0:kd`, etc.): proprietary; never in the repo.
- **Terraria/ReLogic**: proprietary; the repository contains no code/assets.
- **vitaGL (LGPL-3.0)**: static linking requires providing the corresponding source and
  allowing relinking; see `docs/TOOLCHAIN.md`.

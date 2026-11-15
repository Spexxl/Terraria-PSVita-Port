# Toolchain

## What is installed

| Tool | Version | Path | Origin |
|---|---|---|---|
| .NET SDK | 8.0.427 | `$HOME/dotnet` | host (Fedora) |
| ILSpyCmd | 9.1.0.7988 | `tools/bin/ilspycmd` | NuGet (`dotnet tool`) |
| VitaSDK | 2026.08 | `tools/vitasdk` | official `vitasdk.org` channel |
| ARM GCC | 15.2.0 | `tools/vitasdk/bin/arm-vita-eabi-gcc` | VitaSDK |
| vitaGL | r1488 (2bdbe89) | VitaSDK | `vdpm` |
| SDL3 | 3.4.16 | VitaSDK | `vdpm` |
| vitaShaRK | 1.7 | VitaSDK | `vdpm` |
| SceShaccCgExt | 1.0.1 | VitaSDK | `vdpm` |
| libmathneon | r11 | VitaSDK | `vdpm` |
| Vita3K | v0.2.1 4343-7c431436 | `tools/vita3k` | continuous release |
| Mono cross AOT | 6.14.1 | `external/stardew-toolchain/toolchain/mono/bin/mono-sgen` | reference toolchain |
| Mono BCL (reference) | 6.14.1 | `external/stardew-toolchain/toolchain/mono/lib/mono/4.5` | reference toolchain |
| FNA3D/FAudio/SDL3/vitaGL (reference) | — | `external/stardew-toolchain/toolchain/lib` | reference toolchain |

The decompiled reference source is in `external/terraria-decomp` at commit
`a9cc280d9e8c5319e0114314ecbba4bf4f65b8da`.

The native libraries in the reference toolchain form a **matched set**: `libFNA3D.a`,
`libFAudio.a`, `libSDL3.a`, `libvitaGL.a` and `libmonosgen-2.0.a` were built together. The
reference `libvitaGL.a` is from commit `76f43e6`, while the VitaSDK `vitaGL` package is
`r1488` (`2bdbe89`). Do not mix libraries from the two sets without rebuilding; pick one
set and keep it consistent.

The reference BCL is **minimal** (8 assemblies): `mscorlib`, `System`, `System.Core`,
`System.Xml`, `System.Numerics`, `System.Configuration`, `System.Security` and
`Mono.Security`. Terraria uses more (`System.Drawing`, `System.Net`,
`System.Runtime.Serialization`, etc.). Obtaining/building the full Mono 6.14.1 BCL is a
Phase 1/2 task; see `docs/PORTING-NOTES.md`.

## Installation

```bash
make setup
```

`tools/install.sh` is idempotent:

1. uses the host .NET 8 if present; otherwise installs it into `tools/dotnet`;
2. installs `ilspycmd` into `tools/bin`;
3. downloads the official VitaSDK bootstrap (pinned commit and SHA-256), installs it into
   `tools/vitasdk` and adds the graphics packages;
4. downloads the Vita3K AppImage and extracts it into `tools/vita3k` (no FUSE
   dependency);
5. optionally downloads the references (`--all`).

```bash
# optional references
bash tools/install.sh --with-reference-source
bash tools/install.sh --with-reference-toolchain

# or
make fetch-reference
make fetch-toolchain
```

## Per-session environment

```bash
source tools/env.sh
```

Exports:

- `PROJECT_ROOT`
- `VITASDK`, and `PATH` with `tools/vitasdk/bin` and `tools/bin`
- `VITA3K_APP`, `VITA3K_DATA_HOME`
- `MONO_CROSS`, `MONO_BCL`
- `DOTNET_ROOT` (when found)

## Pinned versions

`tools/versions.env` centralizes the versions. Highlights:

- **ILSpyCmd 9.1**: the 11.x line targets .NET 10; the host has .NET 8. The future builder
  will use `ICSharpCode.Decompiler` as a library and may pin another version.
- **VitaSDK 2026.08**: current channel; the bootstrap downloads signed packages.
- **Mono 6.14.1**: reference toolchain from the Stardew port. It already contains the
  cross AOT compiler, a minimal BCL and native libraries (FNA3D, FAudio, SDL3, vitaGL,
  Mono). It is a research bootstrap; for distribution, rebuild from upstream.

## Pending: shader compiler

`Terraria.Testing.FxReader` compiles `.fx` at runtime with the **XNA Content Pipeline**
(`EffectProcessor`). FNA does not compile HLSL; it loads effect bytecode. For the port,
the shaders (`PixelShader`, `TileShader`, `ScreenShader`, ...) must be precompiled at
build time.

No tool for that is installed yet. Options to evaluate in Phase 3:

- a Windows helper with XNA Game Studio/DirectX SDK (`fxc.exe`) running the game's own
  `Microsoft.Xna.Framework.Content.Pipeline`;
- `fxc.exe` through Wine;
- a custom pipeline that produces FX bytecode compatible with MojoShader/FNA.

This is the main technical blocker after the runtime. Do not confuse it with MojoShader:
MojoShader translates DX9 bytecode to GLSL, it does not compile HLSL.

## Flatpak / sandbox

The terminal runs inside the `com.visualstudio.code` Flatpak (Freedesktop SDK 25.08), but
it has access to the host, network, `/dev/dri` and display sockets. Consequences:

- there is no `apt/dnf` inside the sandbox; install everything into `tools/` or use
  `flatpak-spawn --host`;
- the host .NET (`$HOME/dotnet`) is visible and compatible;
- the Vita3K AppImage is extracted; if the GUI fails inside the sandbox, run:
  `tools/run-vita3k.sh --host ...`;
- the firmware and the game copy remain the user's files.

## Mono AOT validation

The cross compiler was tested with a hello world:

```bash
mono-sgen \
  --aot=static,asmonly,nodebug,mtriple=armv7-vita-eabi,outfile=hello.s \
  hello.exe
```

Expected output:

```text
Mono Ahead of Time compiler - compiling assembly ...
Compiled: 4/4
Output file: 'hello.s'
Linking symbol: 'mono_aot_module_hello_info'.
```

Required environment variables (the compiler was built without the concurrent
collector):

```bash
MONO_DEBUG=explicit-null-checks
MONO_GC_PARAMS=major=marksweep
MONO_PATH=<BCL 4.5>
```

## Licenses and distribution

- **VitaSDK**: components under their own licenses (mostly permissive).
- **Vita3K**: GPLv2.
- **ILSpy**: MIT.
- **Mono**: MIT (parts BSD).
- **FNA/FNA3D/FAudio/SDL3/MojoShader**: zlib.
- **vitaGL**: LGPL-3.0; if statically linked into a distributed binary, you must provide
  the corresponding source and allow relinking. The reference toolchain includes the
  source of the vitaGL it used (`lib/licenses/vitaGL-*-source.tar.xz`).
- **Terraria/ReLogic**: proprietary; never redistribute.
- **Sony firmware/modules**: proprietary; never redistribute.

This repository does not distribute game binaries or third-party build artifacts.

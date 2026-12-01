# Roadmap

## Phase 0 — Environment (complete)

- [x] Repository structure, `.gitignore`, `.gitattributes`
- [x] .NET 8 SDK, ILSpyCmd
- [x] VitaSDK 2026.08 + vitaGL + SDL3 + vitaShaRK + SceShaccCgExt + libmathneon
- [x] Vita3K with project-local data
- [x] Decompiled reference source (pinned commit)
- [x] Reference Mono 6.14 + FNA3D/FAudio/SDL3/vitaGL toolchain
- [x] Mono AOT validated
- [x] Smoke-test VPK (booted on Vita3K; wrote `hello-vita: toolchain ok`)
- [x] Official Sony 3.74 firmware + 3.73 font package installed
- [x] Terraria 1.4.5.8 copy detected, linked and verified
- [x] Private headless Mutter display + xdotool/ffmpeg automation

## Phase 1 — Baseline and builder

Goal: prove that the user's copy decompiles and builds, and that the dependency inventory
is correct.

- [x] Obtain the legal Terraria 1.4.5.8 copy (`game/Terraria/`)
- [x] Verify version/hash of `Terraria.exe`; inspect `Content/`
- [x] Extract the embedded managed dependencies from `Terraria.exe` (100 resources,
      10 assemblies)
- [x] Verify extracted `ReLogic.dll` and other assembly hashes (content matches the
      reference; reference files have four extra zero bytes)
- [x] Create `builder/` (.NET 8) with:
  - [x] game copy discovery/validation
  - [x] embedded-resource extraction
  - [x] decompilation of `Terraria.exe` + extracted `ReLogic.dll` with pinned ILSpy
  - [x] repeatable Vita source patches + overlay application (`--vita`)
  - [x] managed build `net472`
  - [ ] asset staging
- [x] Compile the decompiled code against XNA references on Linux (managed only):
      `ReLogic` 0 errors/1 warning, `Terraria` 0 errors/695 warnings
- [ ] Define the full Mono BCL (6.14.1 build or 6.12 fallback) and validate with AOT
- [x] Produce the first builder output (`work/phase1`, ~41 MB of source)
- [x] List every XNA/WinForms/Steam/native import that needs a patch

Phase 1 baseline is complete. A separate FNA/Vita managed profile now compiles and
checks the platform services; see [VITA-MANAGED.md](VITA-MANAGED.md). The complete target
BCL, native launcher and linked AOT/VPK pipeline remain pending.

## Phase 2 — Runtime bring-up

Goal: FNA and Mono running on the Vita (through Vita3K) with small tests.

- [ ] Choose the FNA version and document the commit
- [ ] Build FNA/FNA3D/FAudio/SDL3 for ARMv7/Vita
- [ ] Write the C launcher (heap, stack, Mono init, AOT, FS, log)
- [x] Managed `VitaPlatform` + path/clipboard/window/SDL text services
      (native on-screen keyboard remains pending)
- [x] `VitaLaunch` (no `kernel32`) and `IsFna`/`IsXna` flags
- [x] Skip `StartForceLoad`/`ForceJITOnAssembly` in full AOT
- [x] Disable `AssetFileWatcher` on Vita
- [x] `SocialMode.None` + guard for `SocialAPI.Friends`
- [x] Host Mono service/assembly checks and ARM relocation regression test
- [x] Full AOT generation + ARM objects for FNA, ReLogic and Terraria
      (complete BCL/dependency AOT and executable link remain pending)
- [ ] Test 1: C# hello world AOT + launcher → VPK → Vita3K
- [ ] Test 2: FNA sprite/texture + input → VPK → Vita3K
- [ ] Test 3: FAudio/XACT + sound → VPK → Vita3K
- [ ] Measure memory and boot time

## Phase 3 — Terraria boot

Goal: reach the title screen/main menu in Vita3K.

- [x] Replace XNA references with FNA in the separate managed Vita profile
- [ ] Stubs for WinForms, Steamworks, RailSDK, SteelSeries, `nfd`, `user32`, `kernel32`
- [x] Extract and patch `ReLogic.dll`; Terraria uses the rebuilt project
- [x] Default storage/content paths to `ux0:data/Terraria` (runtime validation pending)
- [ ] Validate the vanilla `.xnb` effects through FNA/MojoShader/vitaGL
- [x] Reject `FxReader` runtime compilation for `.fx` resource packs
- [ ] AOT all required assemblies
- [ ] Link the VPK with assets from the user's copy
- [ ] Fix the initial boot crash
- [ ] Reach the logo/main menu
- [ ] Controller input and UI scaling

## Phase 4 — Playable world

Goal: create/load a small world and play in Vita3K.

- [ ] Generate a small world
- [ ] Render tiles, background, lighting
- [ ] Inventory, crafting, basic NPCs
- [ ] Save/load
- [ ] Audio: stream `Wave Bank.xwb` (495 MB) through FAudio/XACT
- [ ] Measure FPS/memory and optimize
- [ ] Redesign tile storage to fit memory
- [ ] Evaluate medium/large worlds

## Phase 5 — Hardening and hardware

- [ ] Problematic shaders/rewrites/cache
- [ ] Stable threading/GC
- [ ] Virtual keyboard, touch, options
- [ ] Test in Vita3K with Vulkan and OpenGL
- [ ] Test on a real PS Vita (kubridge, libshacccg, logs)
- [ ] Hardware clock/memory profile
- [ ] Final packaging and install README
- [ ] Distributable builder (without Re-Logic content)

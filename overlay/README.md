# Overlay

**New** files that do not exist in the decompiled tree and are added by the builder after
the patches. Nothing here contains game code; these are port implementations.

## Implemented Vita profile

`overlay/vita/ReLogic/ReLogic.OS.Vita` provides the Vita platform, path, clipboard,
window and SDL text-input services. `overlay/vita/Terraria/Vita` provides the managed
entry point, log-only dialogs and the unsupported runtime `.fx` reader. The builder
copies these **new** files to its generated projects with `--vita`; the patch/profile
excludes the original Windows entry point and replaced readers/dialogs from compilation.

See [../docs/VITA-MANAGED.md](../docs/VITA-MANAGED.md).

## Future content

```text
overlay/
  game/
    ReLogic.OS.Vita/
      VitaPlatform.cs
      VitaPathService.cs
      VitaClipboard.cs
      VitaWindowService.cs
      VitaIme.cs
    Terraria/
      VitaLaunch.cs          # entry point without kernel32
      VitaSocial.cs          # social stubs/modules
    ...
  fna/
    ...                      # backend patches/files, if needed
```

## Rules

- New code written by us, without copying proprietary code.
- Must compile together with the decompiled tree and the patches.
- The builder applies: decompilation → patches → overlay → build.
- No game assets/binaries.

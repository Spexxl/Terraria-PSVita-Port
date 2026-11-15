# Your Terraria copy

This folder is **Git-ignored** and lets the builder locate your legitimate Terraria
installation. Nothing here is uploaded to the repository.

## Expected layout

```text
game/Terraria/
  Terraria.exe
  Terraria.exe.config
  ReLogic.dll
  Newtonsoft.Json.dll
  Steamworks.NET.dll
  CsvHelper.dll
  Ionic.Zip.CF.dll
  MP3Sharp.dll
  NVorbis.dll
  Content/
    Images/...
    Sounds/...
    Music/...
    ...
```

The future builder will also accept another path:

```bash
dotnet run --project builder -- --game "/path/to/Terraria"
# or
TERRARIA_GAME_DIR="/path/to/Terraria" make build
```

## Requirements

- Version **1.4.5.8** (PC). The Steam app ID is `105600`.
- **Windows** files (`Terraria.exe`). On Linux, install with Proton/Steam Play or use the
  Windows depot; the game must download the Windows binaries.
- Do not use the binaries from the decompilation repository as a "game copy". They are
  third-party reference material; your copy must come from your own purchase.

## What the builder will check

- existence of `Terraria.exe`, `ReLogic.dll` and `Content/`;
- assembly version (1.4.5.8);
- known hashes (when defined);
- presence of assets and managed dependencies.

If the version does not match, the builder stops with a clear message.

## Legal

Terraria © Re-Logic. You must own a legitimate license for the game. Do not redistribute
these files, in whole or in part, or include them in VPKs/releases.

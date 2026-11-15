# Your Terraria copy

This folder is **Git-ignored** and lets the builder locate your legitimate Terraria
installation. Nothing here is uploaded to the repository.

## Current verified copy

The Steam install is linked locally:

```text
game/Terraria -> /home/sll/.local/share/Steam/steamapps/common/Terraria
```

It is Terraria **1.4.5.8** (app ID `105600`). `Terraria.exe` is 26,597,888 bytes and embeds
the managed dependencies (`ReLogic.dll`, Newtonsoft.Json, Steamworks.NET, CsvHelper,
Ionic.Zip.CF, MP3Sharp, NVorbis, ...) as manifest resources. There is no separate
`ReLogic.dll` in the folder.

## Expected layout

```text
game/Terraria/
  Terraria.exe          # 1.4.5.8, embedded managed DLLs
  TerrariaServer.exe
  Content/
    Images/...          # .xnb
    Sounds/...          # .xnb
    Fonts/...           # .xnb
    PixelShader.xnb
    TileShader.xnb
    ScreenShader.xnb
    Sound Bank.xsb
    TerrariaMusic.xgs
    Wave Bank.xwb       # 495 MB, must be streamed
  ...
```

The builder will also accept another path:

```bash
dotnet run --project builder -- --game "/path/to/Terraria"
# or
TERRARIA_GAME_DIR="/path/to/Terraria" make build
```

## Requirements

- Version **1.4.5.8** (PC, Windows files). The Steam app ID is `105600`.
- On Linux, install with Proton/Steam Play or download the Windows depot; the builder
  needs `Terraria.exe`, not the native Linux build.
- Do not use the binaries from the decompilation repository as a "game copy". They are
  third-party reference material; your copy must come from your own purchase.

## What the builder will check

- existence of `Terraria.exe` and `Content/`;
- assembly version (1.4.5.8) and SHA-256
  (`960a03bff6050cf7be16dfc1a7b19e10fc2c4f8f835a6a3b135a50dd9e6ba2f3` on this copy);
- embedded managed resources (`ReLogic.dll` and the other dependencies);
- presence of assets, shaders and XACT banks.

If the version does not match, the builder stops with a clear message.

## Legal

Terraria © Re-Logic. You must own a legitimate license for the game. Do not redistribute
these files, in whole or in part, or include them in VPKs/releases.

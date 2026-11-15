# Builder (planned)

The builder is the tool that runs on the user's machine, takes the **local** Terraria
1.4.5.8 copy, decompiles it, applies the port patches and assembles the VPK. It is not
implemented yet; this folder will hold the .NET project when Phase 1 starts.

## Planned CLI

```bash
dotnet run --project builder -c Release -- \
  --game "/path/to/Terraria" \
  --work work/build \
  --out work/out
```

Planned options:

| Option | Purpose |
|---|---|
| `--game <dir>` | user copy folder |
| `--work <dir>` | build tree (decompilation, patches, AOT) |
| `--out <dir>` | output (`ux0/data/Terraria` + `.vpk`) |
| `--decompile-only` | stop after decompilation |
| `--managed-only` | build managed assemblies only (no AOT/VPK) |
| `--no-vpk` | stop before packaging |
| `--keep-work` | do not clean the intermediate tree |

## Steps

1. Validate the game copy (version, files, hashes).
2. Decompile `Terraria.exe`, `ReLogic.dll` and dependencies with a pinned ILSpy.
3. Apply `patches/` and `overlay/`.
4. Build the assemblies (`dotnet build`, `net40`/`net45`).
5. AOT with `mono-sgen` for ARMv7.
6. Compile the C launcher and link the static libraries.
7. Package the VPK and copy the assets to `ux0/data/Terraria`.
8. Produce a report (versions, hashes, size, warnings).

## Rules

- No game code/binaries are committed or redistributed.
- The builder must be reproducible: versions and hashes live in `tools/versions.env`.
- The launcher and patches live in this repository; the game code comes from the user.

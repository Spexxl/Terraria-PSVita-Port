# Builder

Phase 1 builder for the Terraria PS Vita port. It runs on the user's machine, reads the
local Terraria copy, extracts the embedded managed assemblies, decompiles them, and builds
the managed projects.

## What it does

1. Validates the game copy (`Terraria.exe` version, SHA-256, required files).
2. Extracts the embedded manifest resources from `Terraria.exe` (100 resources on the
   verified 1.4.5.8 copy), including `ReLogic.dll` and the other managed dependencies.
3. Decompiles `Terraria.exe` and the extracted `ReLogic.dll` with ILSpy 9.1.
4. Applies one known ILSpy 9.1 fix (the duplicated `out var` in `TileDrawing.cs`).
5. Presents the generated projects as `net472` with the .NET Framework reference
   assemblies and XNA references.
6. Optionally builds `ReLogic` and `Terraria` with `dotnet build`.

## Commands

```bash
# via Make
make extract           # embedded resources only
make decompile         # resources + decompilation
make build-managed     # resources + decompilation + managed build
make rebuild-managed   # managed build only (existing tree)
make build-vita-managed # separate FNA/Vita managed profile
make rebuild-vita-managed
make test-vita-managed
make aot-managed       # ARM objects, not a linked runtime/VPK

# or direct
dotnet run --project builder -c Release -- --help
dotnet run --project builder -c Release -- --decompile-only
dotnet run --project builder -c Release -- --managed-only
dotnet run --project builder -c Release -- --build-only
```

Options:

| Option | Purpose |
|---|---|
| `--game <folder>` | Terraria folder (default: `game/Terraria` or `TERRARIA_GAME_DIR`) |
| `--work <folder>` | build tree (default: `work/phase1`) |
| `--refs <folder>` | XNA/reference assemblies (default: `external/terraria-decomp/_refs`) |
| `--vita` | apply the FNA/Vita profile (default work tree: `work/vita-managed`) |
| `--fna <file>` | managed FNA binary (default: `external/fna/bin/Release/net472/FNA.dll`) |
| `--extract-only` | extract embedded resources and stop |
| `--list-resources` | extract/list resources and stop |
| `--decompile-only` | extract + decompile, no build |
| `--managed-only` | extract + decompile + managed build |
| `--build-only` | build the existing decompiled tree |
| `--force` | continue when the version/hash differs |

## Output

```text
work/phase1/
├── deps/                         # extracted manifest resources
│   ├── ReLogic.dll
│   ├── Newtonsoft.Json.dll
│   ├── Steamworks.NET.dll
│   └── ...
├── resources.json                # extraction report
└── src/
    ├── Directory.Build.props
    ├── ReLogic/                  # decompiled ReLogic + csproj
    └── Terraria/                 # decompiled Terraria + csproj
        └── bin/Release/net472/   # built Terraria.exe, ReLogic.dll, dependencies
```

`work/` is Git-ignored. No game code or binaries are committed.

## Verified results

- 100 embedded resources extracted; 10 managed assemblies, including `ReLogic.dll`.
- The extracted `ReLogic.dll` content matches the reference copy (the reference files just
  have four trailing zero bytes).
- 1,716 `.cs` files / ~41 MB decompiled.
- `ReLogic` builds with **0 errors, 1 warning**.
- `Terraria` builds with **0 errors, 695 warnings** (mostly obsolete/dead-code
  warnings).
- The only decompiler artifact fixed automatically is the duplicated `out var` in
  `Terraria.GameContent.Drawing/TileDrawing.cs`.

## References

- XNA reference assemblies: `external/terraria-decomp/_refs` (local reference only; not
  distributed). Override with `--refs`.
- .NET Framework 4.7.2 reference assemblies:
  `~/.nuget/packages/microsoft.netframework.referenceassemblies.net472/1.0.3/build/.NETFramework/v4.7.2`
  (restored by the builder's `Directory.Build.props`).

## FNA/Vita profile

`--vita` applies checked replacements from `patches/vita-managed.json`, copies the new
files from `overlay/vita`, replaces XNA with FNA, references the rebuilt ReLogic project,
and checks the resulting assemblies. Reapplying the same profile is supported. A source
patch mismatch stops the build. The XNA baseline's behavior is unchanged.

See [../docs/VITA-MANAGED.md](../docs/VITA-MANAGED.md) for local prerequisites, behavior,
tests, AOT checks and remaining platform dependencies.

## Limitations / next steps

- The **baseline** references the extracted original ReLogic; `--vita` uses its rebuilt
  project instead.
- Complete BCL/dependency AOT, native launcher/link and VPK packaging remain pending.
- The managed Vita profile still has inactive Terraria desktop/capture dependencies;
  compilation and host checks do not establish game boot on Vita3K.

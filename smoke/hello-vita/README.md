# Smoke test: hello-vita

Minimal homebrew that validates the **VitaSDK → ELF → VELF → SELF → param.sfo → VPK**
chain.

- Title: `Terraria Vita Smoke`
- Title ID: `TRRA00001`
- `ATTRIBUTE2=12` (365 MiB MAIN budget, used in future tests)
- Writes `ux0:data/terraria-vita/smoke.txt` and prints to the console.

## Build

```bash
make smoke
# or
bash smoke/hello-vita/build.sh
```

Output: `smoke/hello-vita/build/hello-vita.vpk`.

## Run in Vita3K

Vita3K firmware must be installed (`docs/VITA3K.md`). Then:

```bash
tools/run-vita3k.sh smoke/hello-vita/build/hello-vita.vpk
```

The VPK is installed and executed. In console mode:

```bash
tools/run-vita3k.sh -z -r TRRA00001
```

The file appears at:

```text
work/vita3k-data/Vita3K/Vita3K/ux0/data/terraria-vita/smoke.txt
```

If the VPK installs but the app does not start, check the Vita3K log
(`find work/vita3k-data -iname 'Vita3K.log'`) to see whether the firmware is complete.
Without firmware, the VPK installs to `ux0/app/TRRA00001` but never executes.

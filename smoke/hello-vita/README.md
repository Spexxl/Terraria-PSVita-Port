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

Firmware and fonts are installed with `make install-firmware`. Then:

```bash
# Private headless display (no window on your desktop)
tools/vita3k-virtual.sh run -r TRRA00001

# Real display
tools/run-vita3k.sh smoke/hello-vita/build/hello-vita.vpk
```

The app writes:

```text
work/vita3k-data/Vita3K/Vita3K/ux0/data/terraria-vita/smoke.txt
```

The verified headless run wrote:

```text
hello-vita: toolchain ok
```

If the file appears, the VPK → install → run chain works. The emulator keeps running after
the smoke app exits; stop it with `tools/vita3k-virtual.sh stop`.

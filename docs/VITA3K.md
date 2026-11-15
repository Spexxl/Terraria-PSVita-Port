# Vita3K

Vita3K is the initial execution target. It lets us install VPKs, read logs and iterate
without hardware. It does **not** replace PS Vita validation: clocks, real memory, shaders
and plugins can only be confirmed on the console.

## Isolated data

The wrapper sets `XDG_DATA_HOME` to the project:

```text
work/vita3k-data/
└── Vita3K/
    └── Vita3K/
        ├── ux0/
        ├── vs0/
        ├── Vita3K.log
        └── ...
```

This keeps the emulator from mixing firmware/games with the rest of your home directory.

## Firmware

Vita3K needs the official Sony firmware (and the font package).

1. Download `PSVUPDAT.PUP` from the
   [official PS Vita system software page](https://www.playstation.com/en-us/support/hardware/psvita/system-software/).
2. Install it from the GUI (`File → Install Firmware`) or from the CLI:

```bash
tools/run-vita3k.sh --firmware /path/to/PSVUPDAT.PUP
```

3. Install the font package as well (the official quickstart mentions a separate package;
   without it some system text may have no font).

The firmware is not included in this repository and must not be redistributed.

### Symptoms of missing/incomplete firmware

- the app installs but does not start;
- black screen on the LiveArea;
- system module errors in the log;
- text without fonts.

Check `work/vita3k-data/Vita3K/Vita3K/Vita3K.log` (or find it with
`find work/vita3k-data -iname 'Vita3K.log'`).

## Backends

- **Vulkan** (recommended): `-B Vulkan`.
- **OpenGL**: `-B OpenGL` (useful to compare driver bugs).
- The environment has Vulkan (Mesa, including lavapipe) and `/dev/dri`, so the Vulkan
  backend should work; if not, try OpenGL.

## Useful commands

```bash
# Open the GUI
tools/run-vita3k.sh

# Install and run a VPK
tools/run-vita3k.sh smoke/hello-vita/build/hello-vita.vpk

# Run an installed app by Title ID
tools/run-vita3k.sh -r TRRA00001

# Console mode (logs in the terminal)
tools/run-vita3k.sh -z -r TRRA00001

# Detailed log (TRACE)
tools/run-vita3k.sh -l 0 -r TRRA00001

# Force Vulkan/OpenGL and fullscreen
tools/run-vita3k.sh -B Vulkan -F -r TRRA00001

# If the GUI fails inside the Flatpak sandbox
tools/run-vita3k.sh --host
```

The CLI also accepts a positional path to install/run a `.vpk`, `.zip` or content folder.
`--help` lists every option.

## Smoke test

`make smoke` produces `smoke/hello-vita/build/hello-vita.vpk`.

```bash
tools/run-vita3k.sh smoke/hello-vita/build/hello-vita.vpk
```

The app writes:

```text
work/vita3k-data/Vita3K/Vita3K/ux0/data/terraria-vita/smoke.txt
```

If the file appears, the VPK → install → run chain works.

Without firmware, the VPK still **installs** (Vita3K copies the app to
`ux0/app/TRRA00001`), but the app does not start. Install the firmware before testing
boot.

## Controls

Keyboard/mouse work by default; SDL3 controllers also work. The rear touchpad is mapped
to the right mouse button. The final port mapping will be the Vita controller (sticks,
d-pad, buttons, touch).

## Emulator limitations

- Vita3K performance is not hardware performance.
- Some GXM shaders and memory behaviors differ from the console.
- Kernel plugins (`kubridge`, `NoTrpDrm`, `libshacccg.suprx`) only exist on hardware;
  Vita3K implements what it needs internally.
- Stability and memory tests must be repeated on the PS Vita.

## Logs and debugging

- Main log: find `Vita3K.log` under `work/vita3k-data`:

  ```bash
  find work/vita3k-data -iname 'Vita3K.log'
  ```

- `-l 0` (TRACE) for more detail.
- `-A` archives a copy of the log per Title ID.
- In `-z` mode, output also goes to the terminal.
- For guest crashes, look for the last `ERROR`/`CRITICAL` and the Title ID in the log.

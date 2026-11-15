# Vita3K

Vita3K is the initial execution target. It lets us install VPKs, read logs and iterate
without hardware. It does **not** replace PS Vita validation: clocks, real memory, shaders
and plugins can only be confirmed on the console.

## Isolated data

The wrapper sets `XDG_DATA_HOME`, `XDG_CONFIG_HOME` and `XDG_CACHE_HOME` to the project:

```text
work/vita3k-data/
├── Vita3K/Vita3K/          # VitaFS: ux0, vs0, sa0, os0, ...
├── config/Vita3K/          # config.yml
└── cache/Vita3K/           # vita3k.log, shader caches
```

This keeps the emulator from mixing firmware/games with the rest of your home directory.

## Firmware

```bash
make install-firmware
```

`tools/fetch-firmware.sh --install` downloads the official Sony files, verifies their
hashes and installs them:

| Package | Version | File | Installed to |
|---|---|---|---|
| System firmware | 3.74 | `PSVUPDAT.PUP` | `vs0/` + `os0/` |
| Font package | 3.73 | `PSP2UPDAT.PUP` | `sa0/` |

The files stay in `work/firmware` and are never committed or redistributed. The direct
Sony URLs and hashes are pinned in `tools/versions.env`.

Manual alternatives:

```bash
tools/fetch-firmware.sh            # download + verify only
tools/run-vita3k.sh --firmware work/firmware/PSVUPDAT.PUP
tools/run-vita3k.sh --firmware work/firmware/PSP2UPDATFont.PUP
```

The official Sony system software page is
[here](https://www.playstation.com/en-us/support/hardware/psvita/system-software/).

### Symptoms of missing/incomplete firmware

- the app installs but does not start;
- black screen on the LiveArea;
- system module errors in the log;
- text without fonts.

Check `work/vita3k-data/cache/Vita3K/vita3k.log` (or find it with
`find work/vita3k-data -iname 'vita3k.log'`).

## Backends

- **Vulkan** (recommended): `-B Vulkan`.
- **OpenGL**: `-B OpenGL` (useful to compare driver bugs).
- The environment has Vulkan (Mesa, including lavapipe) and `/dev/dri`, so the Vulkan
  backend should work; if not, try OpenGL.

## Virtual display (headless)

`tools/vita3k-virtual.sh` runs Vita3K on a private headless Mutter compositor
(1280×720) with its own XDG runtime. No window ever appears on your desktop. It also
provides screenshots and input automation.

```bash
tools/vita3k-virtual.sh start
tools/vita3k-virtual.sh run -r TRRA00001     # direct-run a title
tools/vita3k-virtual.sh windows
tools/vita3k-virtual.sh screenshot work/shot.png
tools/vita3k-virtual.sh click 640 360
tools/vita3k-virtual.sh key Return
tools/vita3k-virtual.sh type "hello"
tools/vita3k-virtual.sh stop
```

`make install-virtual` downloads and extracts xdotool/libxdo into `tools/xdotool` without
root. Screenshots use ffmpeg window capture; the X root is black because Mutter composites
off-screen, so the script captures the visible app window instead.

Notes:

- Direct-run mode (`-r TITLEID`) boots games and writes guest output correctly.
- The Qt **main GUI** has quirks under headless Mutter (welcome/update dialogs and hidden
  windows). The script is intended for game runs, not for clicking through the library.
- `tools/run-vita3k.sh --virtual ...` delegates to the same session.
- The normal `make vita3k` still uses your real display.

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

# Automated/headless run on the private display
tools/run-vita3k.sh --virtual -r TRRA00001
```

The CLI also accepts a positional path to install/run a `.vpk`, `.zip` or content folder.
`--help` lists every option.

## Smoke test

`make smoke` produces `smoke/hello-vita/build/hello-vita.vpk`.

```bash
# real display
tools/run-vita3k.sh smoke/hello-vita/build/hello-vita.vpk

# private headless display (recommended for automation)
tools/vita3k-virtual.sh run -r TRRA00001
```

The app writes:

```text
work/vita3k-data/Vita3K/Vita3K/ux0/data/terraria-vita/smoke.txt
```

The verified run wrote `hello-vita: toolchain ok`. If the file appears, the
VPK → install → run chain works.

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

- Main log: find `vita3k.log` under `work/vita3k-data`:

  ```bash
  find work/vita3k-data -iname 'vita3k.log'
  ```

- `-l 0` (TRACE) for more detail.
- `-A` archives a copy of the log per Title ID.
- In `-z` mode, output also goes to the terminal.
- For guest crashes, look for the last `ERROR`/`CRITICAL` and the Title ID in the log.

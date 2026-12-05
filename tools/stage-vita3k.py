#!/usr/bin/env python3
"""Stage local user content/runtime dependencies into the isolated emulator FS."""
import argparse
import json
import pathlib
import shutil
import subprocess
import sys
import zipfile

root = pathlib.Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--probe", action="store_true")
parser.add_argument("--shader", type=pathlib.Path, help="local libshacccg.suprx from the PSM runtime")
args = parser.parse_args()
vita_fs = root / "work/vita3k-data/Vita3K/Vita3K"
fs = vita_fs / "ux0"
data = fs / "data/Terraria"
managed = data / "managed"
bcl = data / "mono/4.5"
build_work = root / "work/vita-managed"
build = build_work / "src/Terraria/bin/Release/net472"
probe = root / "smoke/mono-vita/bin/Release/net472/BootProbe.exe"
shader = vita_fs / "ur0/data/libshacccg.suprx"
minimal = root / "external/stardew-toolchain/toolchain/mono/lib/mono/4.5"
extra = root / "external/mono-6.14.1/usr/lib/mono/4.5"
vpk = root / "work/runtime/terraria-runtime.vpk"
if not vpk.is_file() or not (minimal / "mscorlib.dll").is_file():
    raise SystemExit("Run make fetch-toolchain and make runtime-vpk first")
if args.probe:
    if not probe.is_file():
        raise SystemExit("Run make vita3k-mono-probe to build the managed probe")
else:
    if not (build / "Terraria.exe").is_file():
        raise SystemExit("Run make build-vita-managed first")
    if not (extra / "System.Drawing.dll").is_file():
        raise SystemExit("Missing the local Mono 6.14.1 implementation BCL used by the game")
    if not shader.is_file() and not args.shader:
        raise SystemExit("Stage your PSM shader compiler with --shader /path/to/libshacccg.suprx")
    game = json.loads((build_work / "resources.json").read_text())["game"]["folder"]
    content = (pathlib.Path(game) / "Content").resolve(strict=True)
    target = data / "Content"
    if (target.exists() or target.is_symlink()) and target.resolve() != content:
        raise SystemExit("Existing emulator Content differs; inspect " + str(target))

managed.mkdir(parents=True, exist_ok=True)
bcl.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(vpk) as archive:
    for entry in ("eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png"):
        archive.extract(entry, fs / "app/TRRA00002")
if args.shader:
    shader.parent.mkdir(parents=True, exist_ok=True)
    if args.shader.resolve(strict=True) != shader.resolve():
        shutil.copyfile(args.shader, shader)
for directory in (extra, minimal):
    for file in directory.glob("*.dll"):
        if file.is_file():
            shutil.copyfile(file, bcl / file.name)
if args.probe:
    shutil.copyfile(probe, managed / probe.name)
else:
    for file in build.iterdir():
        if file.suffix in (".exe", ".dll", ".config"):
            shutil.copyfile(file, managed / file.name)
    if not target.is_symlink() and not target.exists():
        target.symlink_to(content, target_is_directory=True)
    subprocess.run([sys.executable, root / "tools/build-vita-content-index.py",
                    content, data / "Content.vita-index"], check=True)
(data / "launch.txt").write_text("BootProbe.exe\n" if args.probe else "Terraria.exe\n")
print("Staged", "Mono probe" if args.probe else "Terraria", "at", data)

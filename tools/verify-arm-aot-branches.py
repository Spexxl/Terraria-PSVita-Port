#!/usr/bin/env python3
"""Verify that linked ARM AOT method branches still point to their targets."""
import argparse
import collections
import pathlib
import re
import struct
import subprocess

BRANCH = re.compile(
    r"^([0-9a-fA-F]+)\s+\S+\s+R_ARM_(?:CALL|JUMP24)\s+"
    r"([0-9a-fA-F]+)\s+((FNA|ReLogic|Terraria)_aot_(?:Lm_[0-9a-f]+|method_addresses))\b"
)


def verify(path, readelf):
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x01\x01":
        raise ValueError("Expected a little-endian ELF32 executable")
    phoff = struct.unpack_from("<I", data, 28)[0]
    phsize, phnum = struct.unpack_from("<HH", data, 42)
    segments = []
    for index in range(phnum):
        kind, offset, address, _, size, _, flags, _ = struct.unpack_from(
            "<IIIIIIII", data, phoff + index * phsize
        )
        if kind == 1:
            if flags & 3 == 3:
                raise ValueError("AOT executable has a writable and executable segment")
            segments.append((address, address + size, offset))

    process = subprocess.Popen([readelf, "-rW", str(path)], stdout=subprocess.PIPE, text=True)
    counts = collections.Counter()
    failures = []
    for line in process.stdout:
        match = BRANCH.match(line)
        if not match:
            continue
        address, target = int(match[1], 16), int(match[2], 16)
        for start, end, offset in segments:
            if start <= address and address + 4 <= end:
                instruction = struct.unpack_from("<I", data, offset + address - start)[0]
                break
        else:
            raise ValueError(f"Branch at {address:#x} is outside file-backed segments")
        displacement = instruction & 0xffffff
        if displacement & 0x800000:
            displacement -= 0x1000000
        actual = (address + 8 + (displacement << 2)) & 0xffffffff
        if instruction & 0x0e000000 != 0x0a000000 or actual != target:
            if len(failures) < 10:
                failures.append(f"{match[3]} at {address:#x} targets {actual:#x}, expected {target:#x}")
        counts[match[4]] += 1
    if process.wait() != 0:
        raise ValueError("readelf failed")
    if set(counts) != {"FNA", "ReLogic", "Terraria"}:
        raise ValueError(f"Missing AOT method relocations: {dict(counts)}")
    if failures:
        raise ValueError("Unexpected method branch targets:\n" + "\n".join(failures))
    return counts


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=pathlib.Path)
    parser.add_argument("--readelf", default="arm-vita-eabi-readelf")
    args = parser.parse_args()
    counts = verify(args.executable, args.readelf)
    print("Validated direct ARM AOT branches:", ", ".join(f"{name}={counts[name]}" for name in sorted(counts)))

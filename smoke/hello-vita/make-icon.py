#!/usr/bin/env python3
"""Generate a 128x128 indexed icon0.png accepted by the Vita installer."""
import struct
import sys
import zlib

W = H = 128


def chunk(kind: bytes, data: bytes) -> bytes:
    body = struct.pack(">I", len(data)) + kind + data
    return body + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def main(path: str) -> None:
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        for x in range(W):
            r = 24 + (x * 2) % 200
            g = 32 + (y * 2) % 200
            b = 64 + ((x + y) * 2) % 190
            if (x // 16 + y // 16) % 2 == 0:
                r, g, b = min(r + 24, 255), min(g + 24, 255), min(b + 24, 255)
            raw.append((r & 0xE0) | ((g & 0xE0) >> 3) | (b >> 6))

    palette = bytearray()
    for i in range(256):
        palette.extend((((i >> 5) & 7) * 255 // 7,
                        ((i >> 2) & 7) * 255 // 7,
                        (i & 3) * 255 // 3))

    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 3, 0, 0, 0))
        + chunk(b"PLTE", bytes(palette))
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as f:
        f.write(png)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: make-icon.py <output.png>")
    main(sys.argv[1])

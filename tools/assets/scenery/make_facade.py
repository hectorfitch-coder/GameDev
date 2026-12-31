#!/usr/bin/env python3
"""Writes facade.png, the tileable wall of the far-off towers: 8 by 8 windows of concrete and dark glass.

Alpha marks the lit windows. About a third are lit, spread so that the small mipmaps average to an even tone.
Run: python make_facade.py   (writes beside this script)
"""

import os
import random
import struct
import zlib

WINDOWS = 8
CELL = 64
SIZE = WINDOWS * CELL
MULLION = 6    # concrete at each side of a window
SLAB = 11      # and above and below it
# Unreal's import replaces the colour of fully clear pixels, so unlit pixels keep a little alpha.
UNLIT = 4

CONCRETE = (128, 123, 114)
GLASS = (34, 46, 60)
WARM = (132, 108, 74)


def lit_windows(rng):
    """One lit window in every block of two by two, and a second in five of the sixteen blocks."""
    blocks = [(x, y) for y in range(0, WINDOWS, 2) for x in range(0, WINDOWS, 2)]
    doubled = set(rng.sample(blocks, 5))
    lit = set()
    for x, y in blocks:
        cells = [(x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1)]
        lit.update(rng.sample(cells, 2 if (x, y) in doubled else 1))
    return lit


def shade(colour, by):
    return tuple(max(0, min(255, c + by)) for c in colour)


def picture():
    rng = random.Random(8)
    lit = lit_windows(rng)
    tone = {(x, y): rng.randint(-6, 6) for y in range(WINDOWS) for x in range(WINDOWS)}
    rows = []
    for py in range(SIZE):
        row = bytearray()
        wy, cy = divmod(py, CELL)
        for px in range(SIZE):
            wx, cx = divmod(px, CELL)
            glass = MULLION <= cx < CELL - MULLION and SLAB <= cy < CELL - SLAB
            # A thin frame down the middle of each window.
            frame = glass and abs(cx - CELL // 2) < 2
            alpha = UNLIT
            if glass and not frame:
                if (wx, wy) in lit:
                    colour = shade(WARM, tone[(wx, wy)] * 2)
                    alpha = 255
                else:
                    colour = shade(GLASS, tone[(wx, wy)])
            else:
                colour = shade(CONCRETE, rng.randint(-5, 5) - (30 if frame else 0))
            row += bytes(colour) + bytes([alpha])
        rows.append(bytes(row))
    return rows


def write_png(path, rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0)
    body = zlib.compress(b"".join(b"\x00" + row for row in rows), 9)
    with open(path, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", body) + chunk(b"IEND", b""))


if __name__ == "__main__":
    write_png(os.path.join(os.path.dirname(os.path.abspath(__file__)), "facade.png"), picture())

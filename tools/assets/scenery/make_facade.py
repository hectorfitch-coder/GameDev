#!/usr/bin/env python3
"""Writes facade.png, the tileable wall of the far-off towers: 32 by 32 windows of concrete and dark glass.

Alpha is how brightly a window is lit. The colours hardly show which are, so that by day the wall looks even.
Run: python make_facade.py   (writes beside this script)
"""

import os
import random
import struct
import zlib

WINDOWS = 32
CELL = 32
SIZE = WINDOWS * CELL
MULLION = 3    # concrete at each side of a window
SLAB = 6      # and above and below it
# Unreal's import replaces the colour of fully clear pixels, so unlit pixels keep a little alpha.
UNLIT = 4

CONCRETE = (128, 123, 114)
GLASS = (34, 46, 60)
LIT_GLASS = (44, 52, 60)


def lit_windows(rng):
    """How brightly each lit window glows, 0 to 1. Offices are lit in runs along a floor, and some floors not at all."""
    lit = {}
    for y in range(WINDOWS):
        share = rng.choice((0.0, 0.15, 0.25, 0.35, 0.45, 0.6))
        x = 0
        while x < WINDOWS:
            run = rng.randint(1, 4)
            if rng.random() < share:
                glow = rng.uniform(0.35, 1.0)
                for along in range(x, min(x + run, WINDOWS)):
                    lit[(along, y)] = min(1.0, glow * rng.uniform(0.85, 1.1))
            x += run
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
            frame = glass and abs(cx - CELL // 2) < 1
            alpha = UNLIT
            if glass and not frame:
                if (wx, wy) in lit:
                    colour = shade(LIT_GLASS, tone[(wx, wy)])
                    alpha = max(UNLIT, round(255 * lit[(wx, wy)]))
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

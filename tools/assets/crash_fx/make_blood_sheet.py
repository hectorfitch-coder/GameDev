"""
make_blood_sheet.py: draws the sheet of blood shapes that the crash effects use.

    python3 make_blood_sheet.py <out.png> [--cell 256]

First-party and seeded: no photograph or borrowed picture is used. Four by four cells, one channel of thickness in
the alpha and the same in the colour channels:

    row 0  round splats, as a drop makes that falls straight down
    row 1  splats thrown towards +X: a body with streaks and droplets ahead of it
    row 2  fine spatter, thrown towards +X
    row 3  two pools, then two smears along X

Shapes follow how real drops land: the faster and flatter, the longer, with the tail pointing the way it flew.
"""

import argparse
import os
import struct
import sys
import zlib

import numpy as np

COLUMNS = ROWS = 4


def write_png(path, rgba):
    """8-bit RGBA, by hand so that only numpy is needed."""
    height, width = rgba.shape[:2]
    rows = np.zeros((height, 1 + width * 4), np.uint8)
    rows[:, 1:] = rgba.reshape(height, -1)

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))

    with open(path, "wb") as handle:
        handle.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows.tobytes(), 9)) + chunk(b"IEND", b""))


class Cell:
    """A field that liquid shapes are added to. Where shapes meet they run together, as wet drops do."""

    def __init__(self, size, rng):
        axis = (np.arange(size) + 0.5) / size * 2.0 - 1.0
        self.x, self.y = np.meshgrid(axis, axis)
        self.field = np.zeros((size, size))
        self.rng = rng

    def blob(self, cx, cy, radius, stretch=1.0, angle=0.0, strength=1.0):
        """An ellipse. The field is 1 at its rim and rises inwards."""
        dx, dy = self.x - cx, self.y - cy
        c, s = np.cos(angle), np.sin(angle)
        along, across = (dx * c + dy * s) / (radius * stretch), (-dx * s + dy * c) / radius
        self.field += strength * np.exp(-np.log(2.0) * 1.5 * (along ** 2 + across ** 2 - 1.0))

    def streak(self, cx, cy, angle, length, width):
        """Tapers from `width` to a point, with a bead at the end."""
        steps = max(6, int(length / max(width, 1e-3) * 2.0))
        for i in range(steps):
            t = i / (steps - 1)
            w = width * (1.0 - 0.75 * t)
            self.blob(cx + np.cos(angle) * length * t, cy + np.sin(angle) * length * t, w, 1.3, angle, 0.5)
        self.blob(cx + np.cos(angle) * length, cy + np.sin(angle) * length, width * 0.55, 1.5, angle)

    def finish(self, noise_amount=0.16):
        """Thickness from 0 to 1: a firm edge, and thicker towards the middle."""
        size = self.field.shape[0]
        ragged = self.field * (1.0 + noise_amount * smooth_noise(self.rng, size, 14))
        edge = np.clip((ragged - 0.85) / 0.35, 0.0, 1.0)
        edge = edge * edge * (3.0 - 2.0 * edge)
        deep = np.clip(np.log1p(np.maximum(ragged - 1.0, 0.0)) / np.log(4.0), 0.0, 1.0)
        out = edge * (0.55 + 0.45 * deep)
        # Nothing may touch the cell's border, or it would show in the next cell.
        border = np.clip((1.0 - np.maximum(np.abs(self.x), np.abs(self.y))) / 0.06 - 0.3, 0.0, 1.0)
        return out * border


def smooth_noise(rng, size, cells):
    """Value noise in -1 to 1, with a finer octave."""
    def octave(n):
        grid = rng.uniform(-1.0, 1.0, (n + 1, n + 1))
        at = np.linspace(0.0, n, size, endpoint=False)
        i = at.astype(int)
        f = at - i
        f = f * f * (3.0 - 2.0 * f)
        a = grid[np.ix_(i, i)] * (1 - f)[None, :] + grid[np.ix_(i, i + 1)] * f[None, :]
        b = grid[np.ix_(i + 1, i)] * (1 - f)[None, :] + grid[np.ix_(i + 1, i + 1)] * f[None, :]
        return a * (1 - f)[:, None] + b * f[:, None]
    return 0.65 * octave(cells) + 0.35 * octave(cells * 3)


def splat(cell):
    rng = cell.rng
    radius = rng.uniform(0.26, 0.34)
    for _ in range(7):
        a, d = rng.uniform(0, 2 * np.pi), rng.uniform(0.0, 0.16)
        cell.blob(np.cos(a) * d, np.sin(a) * d, radius * rng.uniform(0.55, 0.9), rng.uniform(1.0, 1.4), a, 0.5)
    count = rng.integers(11, 18)
    for i in range(count):
        a = 2 * np.pi * (i + rng.uniform(-0.35, 0.35)) / count
        if rng.random() < 0.7:
            cell.streak(np.cos(a) * radius, np.sin(a) * radius, a, rng.uniform(0.06, 0.3), rng.uniform(0.018, 0.045))
        for _ in range(rng.integers(0, 4)):
            d = radius + 0.12 + rng.exponential(0.14)
            b = a + rng.normal(0.0, 0.12)
            if d < 0.88:
                cell.blob(np.cos(b) * d, np.sin(b) * d, rng.uniform(0.008, 0.03), rng.uniform(1.0, 1.9), b)


def thrown(cell):
    rng = cell.rng
    for _ in range(6):
        cell.blob(rng.uniform(-0.62, -0.3), rng.normal(0.0, 0.07), rng.uniform(0.09, 0.17), rng.uniform(1.3, 2.2),
                  rng.normal(0.0, 0.15), 0.6)
    for _ in range(rng.integers(9, 14)):
        a = rng.normal(0.0, 0.3)
        cell.streak(rng.uniform(-0.45, -0.15), rng.normal(0.0, 0.1), a, rng.uniform(0.2, 0.75), rng.uniform(0.015, 0.05))
    for _ in range(rng.integers(35, 60)):
        d = rng.uniform(0.1, 1.45)
        a = rng.normal(0.0, 0.3)
        x, y = -0.55 + np.cos(a) * d, np.sin(a) * d
        if max(abs(x), abs(y)) < 0.88:
            cell.blob(x, y, rng.uniform(0.007, 0.026) * (1.25 - 0.4 * d), rng.uniform(1.3, 3.2), a)


def spatter(cell):
    rng = cell.rng
    for _ in range(rng.integers(130, 190)):
        a = rng.normal(0.0, 0.42)
        d = 1.75 * rng.beta(1.6, 2.0)
        x, y = -0.85 + np.cos(a) * d, np.sin(a) * d
        size = min(0.034, 0.006 + rng.exponential(0.0065))
        if max(abs(x), abs(y)) < 0.9:
            cell.blob(x, y, size, rng.uniform(1.0, 2.6), a)


def pool(cell):
    rng = cell.rng
    for _ in range(16):
        a, d = rng.uniform(0, 2 * np.pi), 0.44 * np.sqrt(rng.random())
        cell.blob(np.cos(a) * d, np.sin(a) * d, rng.uniform(0.16, 0.3), rng.uniform(1.0, 1.5), rng.uniform(0, np.pi), 0.6)
    for _ in range(rng.integers(5, 10)):
        a, d = rng.uniform(0, 2 * np.pi), rng.uniform(0.66, 0.86)
        cell.blob(np.cos(a) * d, np.sin(a) * d, rng.uniform(0.01, 0.035), 1.2, a)


def smear(cell):
    """Dragged along X: broken lines that run the whole length, so that pieces join."""
    rng = cell.rng
    size = cell.field.shape[0]
    lines = np.interp(np.linspace(0, 1, size), np.linspace(0, 1, 34), rng.uniform(0.15, 1.0, 34))
    lines *= np.interp(np.linspace(0, 1, size), np.linspace(0, 1, 90), rng.uniform(0.55, 1.1, 90))
    across = np.clip((0.8 - np.abs(cell.y)) / 0.35, 0.0, 1.0)
    along = np.array([np.interp(np.linspace(0, 1, size), np.linspace(0, 1, 7), rng.uniform(0.7, 1.15, 7)) for _ in range(12)])
    rows = np.linspace(0, 11, size)
    low = rows.astype(int).clip(0, 10)
    along = along[low] * (1 - (rows - low))[:, None] + along[low + 1] * (rows - low)[:, None]
    grain = 1.0 + 0.3 * smooth_noise(rng, size, 24)
    thick = lines[:, None] * across * along * grain
    edge = np.clip((thick - 0.3) / 0.3, 0.0, 1.0)
    fade = np.clip((1.0 - np.abs(cell.x)) / 0.12, 0.0, 1.0)
    border = np.clip((1.0 - np.abs(cell.y)) / 0.06 - 0.3, 0.0, 1.0)
    return edge * (0.45 + 0.4 * np.clip(thick, 0, 1)) * fade * border


def build(cell_size):
    sheet = np.zeros((ROWS * cell_size, COLUMNS * cell_size))
    for row in range(ROWS):
        for column in range(COLUMNS):
            cell = Cell(cell_size, np.random.default_rng(1000 + row * 10 + column))
            if row == 3 and column >= 2:
                thickness = smear(cell)
            else:
                (splat, thrown, spatter, pool)[row](cell)
                thickness = cell.finish()
            sheet[row * cell_size:(row + 1) * cell_size, column * cell_size:(column + 1) * cell_size] = thickness
    return sheet


def main(argv=None):
    parser = argparse.ArgumentParser(prog="make_blood_sheet.py")
    parser.add_argument("out")
    parser.add_argument("--cell", type=int, default=256)
    args = parser.parse_args(argv)
    grey = np.round(np.clip(build(args.cell), 0.0, 1.0) * 255.0).astype(np.uint8)
    write_png(args.out, np.repeat(grey[:, :, None], 4, axis=2))
    print(f"wrote {os.path.basename(args.out)}: {grey.shape[1]} x {grey.shape[0]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

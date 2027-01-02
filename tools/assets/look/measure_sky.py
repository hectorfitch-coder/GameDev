"""Measures a long-lat Radiance .hdr sky: where its sun is and how bright it is. Standard library only.

  python measure_sky.py sky_1k.hdr
"""

import math
import sys


def read_hdr(path):
    """Width, height and rows of (r, g, b, e) bytes, top row first."""
    with open(path, "rb") as f:
        data = f.read()
    end = data.index(b"\n\n") + 2
    if not data.startswith(b"#?") or b"32-bit_rle_rgbe" not in data[:end]:
        raise ValueError(f"{path} is not a Radiance RGBE file")
    line_end = data.index(b"\n", end)
    size = data[end:line_end].split()
    if size[0] != b"-Y" or size[2] != b"+X":
        raise ValueError(f"{path} has an unusual orientation: {size}")
    height, width = int(size[1]), int(size[3])
    at = line_end + 1
    rows = []
    for _ in range(height):
        if data[at:at + 2] != b"\x02\x02" or (data[at + 2] << 8 | data[at + 3]) != width:
            raise ValueError(f"{path} is not run-length encoded in the usual way")
        at += 4
        channels = []
        for _ in range(4):
            channel = bytearray()
            while len(channel) < width:
                count = data[at]
                if count > 128:
                    channel += data[at + 1:at + 2] * (count - 128)
                    at += 2
                else:
                    channel += data[at + 1:at + 1 + count]
                    at += 1 + count
            if len(channel) != width:
                raise ValueError(f"{path} has a broken row")
            channels.append(channel)
        rows.append(channels)
    return width, height, rows


SUN_CONTRAST = 10000.0  # a real sun is over 90000 times as bright as its sky, the brightest star 210 (UVDSWorldLook uses it too)


def measure(path):
    """sun_u (0 to 1 across the picture), sun_elevation in degrees, mean and clamp in the picture's own units.

    mean is the light the sky gives a flat surface, divided by pi, with everything brighter than clamp (the sun's
    disc, or a town's glow) held at clamp, because the game's own sun gives that light.
    """
    width, height, rows = read_hdr(path)
    pixels = []  # luminance, cosine-weighted solid angle, column, row
    for y in range(height // 2):
        zenith = math.pi * (y + 0.5) / height
        weight = math.sin(zenith) * math.cos(zenith)
        red, green, blue, exponent = rows[y]
        for x in range(width):
            scale = math.ldexp(1.0, exponent[x] - 136) if exponent[x] else 0.0
            pixels.append(((0.2126 * red[x] + 0.7152 * green[x] + 0.0722 * blue[x]) * scale, weight, x, y))
    by_light = sorted(p[0] for p in pixels)
    median = by_light[len(by_light) // 2]
    # Without a sun, what stands out is the glow of a town or a star, which would be too bright against a night sky.
    clamp = (16.0 if by_light[-1] > SUN_CONTRAST * median else 4.0) * median
    total = sum(p[1] for p in pixels)
    mean = sum(min(p[0], clamp) * p[1] for p in pixels) / total

    # The brightest pixels within ten degrees of the very brightest, so that a cloud elsewhere doesn't pull it away.
    peak = max(pixels)
    near = 10.0 / 360.0 * width
    column = row = light = 0.0
    for value, _, x, y in pixels:
        offset = (x - peak[2] + width / 2) % width - width / 2
        if value >= 0.5 * peak[0] and abs(offset) <= near and abs(y - peak[3]) <= near:
            column += offset * value
            row += y * value
            light += value
    return {
        "sun_u": ((peak[2] + column / light + 0.5) / width) % 1.0,
        "sun_elevation": 90.0 - 180.0 * (row / light + 0.5) / height,
        "sun_contrast": peak[0] / median if median > 0.0 else 0.0,
        "mean": mean,
        "clamp": clamp,
    }


if __name__ == "__main__":
    for name in sys.argv[1:]:
        print(name, measure(name))

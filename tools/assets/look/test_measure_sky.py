"""Measures made-up skies whose answers are known. Plain asserts."""

import math
import os
import tempfile

from measure_sky import SUN_CONTRAST, measure


def rgbe(value):
    if value <= 0.0:
        return (0, 0, 0, 0)
    mantissa, exponent = math.frexp(value)
    byte = min(255, int(mantissa * 256.0))
    return (byte, byte, byte, exponent + 128)


def write(path, width, height, light, runs):
    with open(path, "wb") as f:
        f.write(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y %d +X %d\n" % (height, width))
        for y in range(height):
            row = [rgbe(light(x, y)) for x in range(width)]
            f.write(bytes((2, 2, width >> 8, width & 255)))
            for c in range(4):
                channel = [p[c] for p in row]
                x = 0
                while x < width:
                    run = 1
                    while runs and x + run < width and run < 127 and channel[x + run] == channel[x]:
                        run += 1
                    f.write(bytes((128 + run, channel[x])) if run > 2 else bytes((1, channel[x])))
                    x += run if run > 2 else 1


def check(sun_x, runs, light_there=20000.0, clamp=8.0):
    width, height, sun_y = 256, 128, 32  # 45 degrees up

    def light(x, y):
        offset = (x - sun_x + width // 2) % width - width // 2
        if y >= height // 2:
            return 0.0
        return light_there if abs(offset) <= 1 and abs(y - sun_y) <= 1 else 0.5

    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "sky.hdr")
        write(path, width, height, light, runs)
        got = measure(path)
    assert abs(got["sun_u"] - (sun_x + 0.5) / width) < 0.002, got
    assert abs(got["sun_elevation"] - (90.0 - 180.0 * 32.5 / height)) < 0.1, got
    assert got["clamp"] == clamp, got
    assert 0.5 <= got["mean"] < 0.52, got  # the sun's disc adds next to nothing
    assert (got["sun_contrast"] > SUN_CONTRAST) == (light_there > 10000.0), got


if __name__ == "__main__":
    check(100, True)
    check(100, False)
    check(0, True)  # the sun across the picture's edge
    check(100, True, light_there=100.0, clamp=2.0)  # a star, not a sun
    print("passed")

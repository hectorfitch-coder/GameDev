"""
describe_sounds.py: measures the finished WAVs, for checking them without listening.

    python describe_sounds.py <folder>

One line per file: length, loudest moment, time to fall 20 dB after it, spectral centroid at the
loudest moment and over the whole file, share of energy in four bands, and for loops how much the
level moves about.
"""

import os
import sys

import numpy as np

import make_sounds as ms

BANDS = ((20, 150), (150, 800), (800, 4000), (4000, 20000))


def centroid(x):
    power = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    hz = np.fft.rfftfreq(len(x), 1 / ms.SR)
    return float(np.sum(hz * power) / max(np.sum(power), 1e-20)), power, hz


def describe(path, loop):
    x = ms.read_wav(path)
    block = ms.n_of(0.01)
    level = np.sqrt(np.mean(x[:len(x) // block * block].reshape(-1, block) ** 2, axis=1))
    top = int(np.argmax(level))
    # The last moment within 20 dB of the loudest, so that a second hit counts as part of the sound.
    ring = (int(np.flatnonzero(level > level[top] * 0.1)[-1]) - top) * 0.01
    at = max(0, top * block - block)
    first, _, _ = centroid(x[at:at + ms.n_of(0.05)])
    whole, power, hz = centroid(x)
    shares = [100 * np.sum(power[(hz >= a) & (hz < b)]) / np.sum(power) for a, b in BANDS]
    line = (f"{os.path.basename(path)[:-4]:22s} {len(x) / ms.SR:5.2f} s  peak at {top * 0.01:4.2f}  ring {ring:4.2f}  "
            f"centroid {first:5.0f}/{whole:5.0f} Hz  bands " + " ".join(f"{s:3.0f}" for s in shares))
    if loop:
        long_block = ms.n_of(0.1)
        steps = np.sqrt(np.mean(x[:len(x) // long_block * long_block].reshape(-1, long_block) ** 2, axis=1))
        line += f"  level sd {np.std(20 * np.log10(np.maximum(steps, 1e-6))):.1f} dB"
    return line


def main():
    recipes = ms.load_recipes(os.path.join(ms.HERE, "recipes.json"))
    for job in ms.jobs_from(recipes):
        path = os.path.join(sys.argv[1], job["name"] + ".wav")
        if os.path.exists(path):
            print(describe(path, job["loop"]))


if __name__ == "__main__":
    main()

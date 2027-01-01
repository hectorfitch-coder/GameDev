"""
decode_flac.py: turns the FLAC recordings into WAVs that make_sounds.py can read.

    blender --background --python-exit-code 1 --python decode_flac.py -- <work folder> [--sources <flac folder>]

Run inside Blender because its `aud` module is the only FLAC decoder on the PC.
The recordings are only read as audio data; nothing in that folder is run.
"""

import argparse
import os
import struct
import sys

import aud
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))


def write_float_wav(path, data, rate):
    """Float keeps every bit of a 24-bit recording, quiet ones included."""
    channels = data.shape[1]
    body = np.ascontiguousarray(data, "<f4").tobytes()
    header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(body), b"WAVE", b"fmt ", 16,
                         3, channels, rate, rate * 4 * channels, 4 * channels, 32, b"data", len(body))
    with open(path, "wb") as handle:
        handle.write(header + body)


def main():
    # Blender keeps its own arguments before "--".
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    parser = argparse.ArgumentParser(prog="decode_flac.py")
    parser.add_argument("work", help="folder for the WAVs")
    parser.add_argument("--sources", default=os.path.join(HERE, "sources", "audio"), help="folder of FLACs")
    args = parser.parse_args(argv)

    names = sorted(n for n in os.listdir(args.sources) if n.lower().endswith(".flac"))
    if not names:
        sys.exit(f"error: no FLAC files in {args.sources}")
    os.makedirs(args.work, exist_ok=True)
    failed = []
    for name in names:
        try:
            sound = aud.Sound(os.path.join(args.sources, name))
            data = np.asarray(sound.data(), dtype=np.float32)
            rate = int(round(sound.specs[0]))
            if data.ndim == 1:
                data = data[:, None]
            if not len(data):
                raise ValueError("no samples")
        except Exception as error:  # aud raises its own types; report them all and carry on
            failed.append(name)
            print(f"FAILED {name}: {error}", file=sys.stderr)
            continue
        write_float_wav(os.path.join(args.work, os.path.splitext(name)[0] + ".wav"), data, rate)
        print(f"decoded {name}: {len(data) / rate:.2f} s, {rate} Hz, {data.shape[1]} channel(s)")
    if failed:
        sys.exit(f"error: {len(failed)} of {len(names)} files could not be decoded")


main()

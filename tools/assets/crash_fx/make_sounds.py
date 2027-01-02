"""
make_sounds.py: builds every crash, vehicle and interface sound from recipes.json.

    python make_sounds.py --sources <wav folder> --out <folder> [--only NAME] [--allow-missing]

Standard library and NumPy only, because that is all the PC has. Recordings are read as data;
everything with no licensed recording is synthesised here. Same input gives the same bytes.
"""

import argparse
import json
import math
import os
import re
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

import numpy as np

SR = 48000
HERE = os.path.dirname(os.path.abspath(__file__))
LOOP_CROSS = 0.35  # seconds of tail folded into the head of a synthesised or layered loop
CEILING = 10.0 ** (-1.15 / 20.0)  # a little under -1 dBFS, to leave room for dither
UI_PREFIX = "UI_"


class RecipeError(Exception):
    pass


# --------------------------------------------------------------------------- files

def read_wav(path):
    """Mono float at 48 kHz. Parsed by hand because the wave module rejects float WAVs."""
    with open(path, "rb") as handle:
        data = handle.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise RecipeError(f"{path} is not a WAV file")
    fmt = pcm = None
    pos = 12
    while pos + 8 <= len(data):
        tag, size = data[pos:pos + 4], struct.unpack_from("<I", data, pos + 4)[0]
        body = data[pos + 8:pos + 8 + size]
        if tag == b"fmt ":
            fmt = body
        elif tag == b"data":
            pcm = body
        pos += 8 + size + (size & 1)
    if fmt is None or pcm is None:
        raise RecipeError(f"{path} has no fmt or data chunk")
    kind, channels, rate = struct.unpack_from("<HHI", fmt)
    bits = struct.unpack_from("<H", fmt, 14)[0]
    if kind == 0xFFFE:  # extensible: the real format starts the GUID
        kind = struct.unpack_from("<H", fmt, 24)[0]
    pcm = pcm[:len(pcm) - len(pcm) % (channels * bits // 8)]
    if kind == 3 and bits == 32:
        x = np.frombuffer(pcm, "<f4").astype(np.float64)
    elif kind == 1 and bits == 16:
        x = np.frombuffer(pcm, "<i2") / 32768.0
    elif kind == 1 and bits == 24:
        b = np.frombuffer(pcm, np.uint8).reshape(-1, 3).astype(np.int32)
        x = (((b[:, 0] << 8) | (b[:, 1] << 16) | (b[:, 2] << 24)) >> 8) / 8388608.0
    elif kind == 1 and bits == 32:
        x = np.frombuffer(pcm, "<i4") / 2147483648.0
    else:
        raise RecipeError(f"{path}: unsupported WAV format {kind}, {bits} bit")
    x = np.nan_to_num(x.reshape(-1, channels).mean(axis=1))
    if rate != SR:
        x = resample(x, rate / SR)
    return x


def write_wav(path, x, seed):
    rng = np.random.default_rng(seed)
    dither = rng.random(len(x)) - rng.random(len(x))  # triangular, one step either way
    ints = np.clip(np.round(x * 32767.0 + dither), -32768, 32767).astype("<i2")
    body = ints.tobytes()
    header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(body), b"WAVE", b"fmt ", 16,
                         1, 1, SR, SR * 2, 2, 16, b"data", len(body))
    with open(path, "wb") as handle:
        handle.write(header + body)


def find_source(folder, source_id):
    """The WAV for a Freesound id, or None if it has not been decoded."""
    if not folder or not os.path.isdir(folder):
        return None
    pattern = re.compile(rf"fs_{int(source_id)}(?!\d).*\.wav$", re.IGNORECASE)
    hits = sorted(n for n in os.listdir(folder) if pattern.match(n))
    if len(hits) > 1:
        raise RecipeError(f"source {source_id} matches several files: {', '.join(hits)}")
    return os.path.join(folder, hits[0]) if hits else None


# --------------------------------------------------------------------------- signal processing

def n_of(seconds):
    return int(round(seconds * SR))


def times(n):
    return np.arange(n) / SR


def fft_size(n):
    return 1 << max(1, int(math.ceil(math.log2(n))))


def convolve(x, h):
    size = fft_size(len(x) + len(h) - 1)
    return np.fft.irfft(np.fft.rfft(x, size) * np.fft.rfft(h, size), size)[:len(x) + len(h) - 1]


def biquad_coefficients(kind, hz, q=0.7071, gain_db=0.0):
    """The usual audio cookbook filters, as (b, a) with a[0] = 1."""
    w = 2.0 * math.pi * min(hz, SR * 0.49) / SR
    cw, alpha = math.cos(w), math.sin(w) / (2.0 * q)
    a = [1.0 + alpha, -2.0 * cw, 1.0 - alpha]
    if kind == "hp":
        b = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2]
    elif kind == "lp":
        b = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2]
    elif kind == "bp":
        b = [alpha, 0.0, -alpha]
    elif kind == "highshelf":
        amp = 10.0 ** (gain_db / 40.0)
        root = 2.0 * math.sqrt(amp) * alpha
        b = [amp * ((amp + 1) + (amp - 1) * cw + root), -2 * amp * ((amp - 1) + (amp + 1) * cw),
             amp * ((amp + 1) + (amp - 1) * cw - root)]
        a = [(amp + 1) - (amp - 1) * cw + root, 2 * ((amp - 1) - (amp + 1) * cw),
             (amp + 1) - (amp - 1) * cw - root]
    else:
        raise ValueError(kind)
    return [v / a[0] for v in b], [v / a[0] for v in a]


_IMPULSES = {}


def impulse(kind, hz, q, gain_db):
    """A biquad's impulse response, run once in Python until it has died away."""
    key = (kind, hz, q, gain_db)
    if key not in _IMPULSES:
        (b0, b1, b2), (_, a1, a2) = biquad_coefficients(kind, hz, q, gain_db)
        radius = max(abs(np.roots([1.0, a1, a2])))
        n = int(min(SR, max(64, math.log(1e-7) / math.log(max(radius, 1e-3)))))
        h = [0.0] * n
        y1 = y2 = 0.0
        for i in range(n):
            y = (b0 if i == 0 else b1 if i == 1 else b2 if i == 2 else 0.0) - a1 * y1 - a2 * y2
            h[i] = y
            y1, y2 = y, y1
        _IMPULSES[key] = np.array(h)
    return _IMPULSES[key]


def biquad(x, kind, hz, q=0.7071, gain_db=0.0):
    """Causal IIR filtering by convolution, since there is no SciPy and a sample loop is too slow."""
    return convolve(x, impulse(kind, hz, q, gain_db))[:len(x)]


def band(x, low=None, high=None, order=1):
    for _ in range(order):
        if low:
            x = biquad(x, "hp", low)
        if high:
            x = biquad(x, "lp", high)
    return x


def read_at(x, pos, ratio):
    """x at fractional sample positions: windowed sinc, so pitched sources do not alias at `ratio` or below."""
    cutoff = min(1.0, 1.0 / ratio) * 0.97
    half = int(math.ceil(16 / cutoff))
    out = np.empty(len(pos))
    padded = np.concatenate([np.zeros(half), x, np.zeros(half + 2)])
    offsets = np.arange(-half + 1, half + 1)
    for start in range(0, len(pos), 16384):
        part = pos[start:start + 16384]
        base = np.floor(part).astype(np.int64)
        d = offsets[None, :] - (part - base)[:, None]
        kernel = cutoff * np.sinc(cutoff * d) * (0.5 + 0.5 * np.cos(np.pi * d / half))
        out[start:start + len(part)] = np.sum(padded[base[:, None] + offsets[None, :] + half] * kernel, axis=1)
    return out


def resample(x, ratio):
    """Read x at `ratio` input samples per output sample."""
    if abs(ratio - 1.0) < 1e-12:
        return x.copy()
    return read_at(x, np.arange(int((len(x) - 1) / ratio) + 1) * ratio, ratio)


def ramp(n):
    """0 to 1 as a raised cosine."""
    return 0.5 - 0.5 * np.cos(np.pi * np.arange(n) / max(n - 1, 1))


def fade(x, fade_in, fade_out):
    x = x.copy()
    a = min(len(x), n_of(fade_in))
    b = min(len(x), n_of(fade_out))
    if a:
        x[:a] *= ramp(a)
    if b:
        x[-b:] *= ramp(b)[::-1]
    return x


def normalise(x):
    peak = np.max(np.abs(x)) if len(x) else 0.0
    return x / peak if peak > 1e-12 else x


def add_at(out, x, start):
    end = min(len(out), start + len(x))
    if end > start >= 0:
        out[start:end] += x[:end - start]


def oversample(x, circular, factor=4):
    """A higher rate, to see the peaks between samples."""
    pad = 0 if circular else 256
    y = np.concatenate([np.zeros(pad), x, np.zeros(pad)])
    size = len(y) if circular else fft_size(len(y))
    spectrum = np.fft.rfft(y, size)
    up = np.fft.irfft(spectrum, size * factor) * factor
    return up[pad * factor:(pad + len(x)) * factor]


def true_peak(x, circular):
    return float(max(np.max(np.abs(oversample(x, circular, 8))), np.max(np.abs(x))))


def moving(x, half, function, circular):
    mode = "wrap" if circular else "edge"
    padded = np.pad(x, half, mode=mode)
    return function(np.lib.stride_tricks.sliding_window_view(padded, 2 * half + 1), axis=1)


def limit(x, circular):
    """Turns down only the moments that would go over the ceiling."""
    up = np.abs(oversample(x, circular)).reshape(-1, 4).max(axis=1)
    peaks = np.maximum(up, np.abs(x))
    peaks = np.maximum(peaks, np.maximum(np.roll(peaks, 1), np.roll(peaks, -1)))
    need = np.minimum(1.0, CEILING / np.maximum(peaks, 1e-12))
    if need.min() >= 1.0:
        return x
    half = min(240, (len(x) - 1) // 4)
    # Minimum first, then a mean no wider than it, so the smoothed gain never exceeds what is needed.
    held = moving(need, half, np.min, circular)
    padded = np.pad(held, (half + 1, half), mode="wrap" if circular else "edge")
    total = np.cumsum(padded)
    gain = (total[2 * half + 1:] - total[:-(2 * half + 1)]) / (2 * half + 1)
    return x * np.minimum(gain, 1.0)


def k_weight(x, circular):
    """Roughly how loud it sounds: less bass, a lift above 1.5 kHz."""
    lead = np.tile(x, int(math.ceil(n_of(0.5) / len(x))))[-n_of(0.5):] if circular else x[:0]
    y = np.concatenate([lead, x])
    y = biquad(biquad(y, "highshelf", 1681.0, 0.7071, 4.0), "hp", 38.0, 0.5)
    return y[len(lead):]


def loudness(x, circular=False):
    """Gated short-term RMS in dB: 50 ms blocks, ignoring those 20 dB below the loudest."""
    y = k_weight(x, circular)
    block, hop = n_of(0.05), n_of(0.0125)
    if len(y) < block:
        y = np.concatenate([y, np.zeros(block - len(y))])
    total = np.concatenate([[0.0], np.cumsum(y * y)])
    starts = np.arange(0, len(y) - block + 1, hop)
    power = (total[starts + block] - total[starts]) / block
    keep = power[power >= max(power.max() * 0.01, 1e-9)]
    return 10.0 * math.log10(max(keep.mean() if len(keep) else 0.0, 1e-12))


# --------------------------------------------------------------------------- loops

def make_loop(x, length, cross):
    """Folds the tail into the head. Equal power for unrelated noise; where the two match (an engine
    cut to whole cycles) the gains are eased towards linear, or the join would swell by 3 dB."""
    head, tail = x[:cross], x[length:length + cross]
    scale = math.sqrt(float(np.dot(head, head) * np.dot(tail, tail)))
    rho = max(0.0, min(1.0, float(np.dot(head, tail)) / scale)) if scale > 0 else 0.0
    theta = 0.5 * np.pi * np.arange(cross) / cross
    up, down = np.sin(theta), np.cos(theta)
    norm = np.sqrt(1.0 + 2.0 * rho * up * down)
    out = x[:length].copy()
    out[:cross] = (head * up + tail * down) / norm
    return out


def level_loop(x, strength=0.9):
    """Evens out slow swells so that the level either side of the join agrees."""
    half = min(n_of(0.15), len(x) // 3)
    padded = np.pad(x * x, (half + 1, half), mode="wrap")
    total = np.cumsum(padded)
    power = (total[2 * half + 1:] - total[:-(2 * half + 1)]) / (2 * half + 1)
    floor = max(float(power.mean()), 1e-12)
    return x * (floor / np.maximum(power, floor * 0.05)) ** (0.5 * strength)


def tone_near(x, low_hz, high_hz):
    """The strongest tone in a range. An engine's firing shows as one even when its cylinders are uneven."""
    size = 1 << 18
    x = x[:size]
    power = np.abs(np.fft.rfft((x - np.mean(x)) * np.hanning(len(x)), size))
    first, last = int(low_hz * size / SR), int(math.ceil(high_hz * size / SR)) + 1
    return (first + int(np.argmax(power[first:last]))) * SR / size


def steady_revs(x, given, target):
    """Resamples an engine whose revs drift so that it fires at `target` Hz throughout."""
    window, hop = min(n_of(0.4), len(x)), n_of(0.1)
    centres, rates = [], []
    guess = tone_near(x, given * 0.9, given * 1.1)
    for start in range(0, len(x) - window + 1, hop):
        centres.append(start + window / 2)
        rates.append(tone_near(x[start:start + window], guess * 0.9, guess * 1.1))
    padded = np.pad(rates, 2, mode="edge")  # a median drops the odd window that finds another tone
    rates = np.median(np.lib.stride_tricks.sliding_window_view(padded, 5), axis=1)
    fired = np.cumsum(np.interp(np.arange(len(x)), centres, rates)) / SR
    count = int((fired[-1] - fired[0]) * SR / target)
    pos = np.interp(fired[0] + np.arange(count) * target / SR, fired, np.arange(len(x)))
    return read_at(x, pos, target / float(np.min(rates)))


def extend(x, seconds, rng):
    """A longer texture from a short one: overlapping pieces from random places, at equal power."""
    x = level_loop(x)
    piece = min(n_of(0.4), len(x) * 2 // 3) // 2 * 2
    hop = piece // 2
    window = np.sin(np.pi * (np.arange(piece) + 0.5) / piece)
    out = np.zeros(n_of(seconds) + piece)
    last = -piece
    for start in range(0, len(out) - piece + 1, hop):
        for _ in range(8):  # not the same place twice running, which would ring
            at = int(rng.integers(0, len(x) - piece + 1))
            if abs(at - last) > (len(x) - piece) // 4:
                break
        last = at
        out[start:start + piece] += x[at:at + piece] * window
    return out[hop:hop + n_of(seconds)]


# --------------------------------------------------------------------------- synthesis

def noise(rng, n, low=None, high=None, order=1):
    return band(rng.standard_normal(n), low, high, order)


def decay(n, tau, attack=0.0005):
    t = times(n)
    return np.exp(-t / tau) * np.minimum(1.0, t / attack)


def modal(rng, n, partials, spread=0.02):
    """A struck object: decaying partials, listed as (Hz, amplitude, decay time)."""
    t = times(n)
    out = np.zeros(n)
    for hz, amp, tau in partials:
        hz *= 1.0 + spread * rng.uniform(-1.0, 1.0)
        if hz < SR * 0.45:
            out += amp * np.exp(-t / tau) * np.sin(2 * np.pi * hz * t + rng.uniform(0, 2 * np.pi))
    return out * np.minimum(1.0, t / 0.0004)


def sheet_metal(rng, n, base, count, tau):
    """Plate modes are inharmonic and crowd together upwards; the high ones die first."""
    partials = []
    hz = base
    for k in range(count):
        partials.append((hz, 1.0 / (1.0 + 0.08 * k), tau / (1.0 + 0.15 * k)))
        hz *= rng.uniform(1.17, 1.46)
    return modal(rng, n, partials)


def sweep(n, start_hz, end_hz, rate):
    t = times(n)
    phase = 2 * np.pi * (end_hz * t + (start_hz - end_hz) * (1.0 - np.exp(-t * rate)) / rate)
    return np.sin(phase)


def grains(rng, n, count, onset_low, onset_high, make):
    """Scattered small events, thicker at the start."""
    out = np.zeros(n)
    for _ in range(count):
        u = rng.random()
        add_at(out, make() * (1.0 - 0.6 * u), n_of(onset_low + (onset_high - onset_low) * u ** 1.6))
    return out


def ping(rng, low, high, tau_low, tau_high):
    tau = rng.uniform(tau_low, tau_high)
    hz = math.exp(rng.uniform(math.log(low), math.log(high)))
    return modal(rng, n_of(tau * 6), [(hz, 1.0, tau), (hz * rng.uniform(1.4, 2.1), 0.45, tau * 0.6)])


def synth_explosion(rng, variant):
    n = n_of(3.4)
    crack = normalise(noise(rng, n, 900.0)) * decay(n, 0.018) * 1.2
    blast = normalise(noise(rng, n, 150.0, 2500.0)) * decay(n, 0.2, 0.003) * 1.5  # what small speakers hear
    body = normalise(noise(rng, n, 50.0, 500.0)) * decay(n, 0.42, 0.01) * 0.9
    rumble = normalise(noise(rng, n, 35.0, 220.0))
    wander = 1.0 + 0.5 * normalise(noise(rng, n, None, 6.0, 2))
    rumble *= decay(n, 0.95, 0.08) * wander * 0.5
    sub = sweep(n, 95.0 - 8 * variant, 34.0, 5.0) * decay(n, 0.4, 0.004) * 0.45
    debris = grains(rng, n, 90, 0.15, 2.0,
                    lambda: normalise(noise(rng, n_of(0.02), 1200.0, 6500.0)) * decay(n_of(0.02), 0.004)) * 0.2
    return np.tanh(1.3 * (crack + blast + body + sub)) + rumble + debris


def synth_blowout(rng, variant):
    n = n_of(0.85)
    pop = normalise(noise(rng, n, 300.0, 9000.0)) * decay(n, 0.008, 0.0001)
    thump = sweep(n, 230.0 - 30 * variant, 58.0, 30.0) * decay(n, 0.05)
    air = normalise(noise(rng, n, 1800.0, 7500.0)) * decay(n, 0.13, 0.004) * 0.45
    out = pop * 1.6 + thump * 0.7 + air
    at = 0.09
    for k in range(4):  # the loose carcass slaps the arch as the wheel turns
        m = n_of(0.09)
        add_at(out, normalise(noise(rng, m, 70.0, 700.0)) * decay(m, 0.018, 0.002) * 0.35 * 0.7 ** k, n_of(at))
        at += rng.uniform(0.07, 0.1) * (1.0 + 0.2 * k)
    return out


def synth_lowboom(rng, variant):
    n = n_of(1.6)
    start = 68.0 - 8 * variant
    tone = sweep(n, start, 33.0, 4.0) + 0.25 * sweep(n, start * 1.9, 66.0, 6.0) * decay(n, 0.2)
    air = normalise(noise(rng, n, 22.0, 90.0, 2))
    return tone * decay(n, 0.32, 0.012) + air * decay(n, 0.25, 0.02) * 0.45


def synth_fire(rng, _variant):
    n = n_of(6.6)
    flicker = 1.0 + 0.35 * normalise(noise(rng, n, 0.5, 7.0))
    roar = normalise(noise(rng, n, 55.0, 420.0)) * flicker * 0.45
    hiss = normalise(noise(rng, n, 1500.0, 6000.0)) * (1.0 + 0.5 * normalise(noise(rng, n, 1.0, 12.0))) * 0.2
    out = roar + hiss
    for _ in range(190):
        m = n_of(rng.uniform(0.002, 0.008))
        low = rng.uniform(900.0, 3500.0)
        snap = normalise(noise(rng, m, low, low * 2.2)) * decay(m, m / SR / 4, 0.0002)
        add_at(out, snap * 1.1 * rng.random() ** 2, int(rng.integers(0, n - m)))
    for _ in range(14):  # wood-like pops with a little pitch to them
        add_at(out, ping(rng, 350.0, 1100.0, 0.004, 0.012) * 0.3, int(rng.integers(0, n - n_of(0.1))))
    return out


def synth_road(rng, _variant):
    n = n_of(6.6)
    rumble = normalise(noise(rng, n, 45.0, 260.0))
    roar = normalise(noise(rng, n, 300.0, 1400.0))
    hum = normalise(biquad(rng.standard_normal(n), "bp", 210.0, 3.0))
    grit = normalise(noise(rng, n, 2000.0, 6000.0))
    return rumble * 0.6 + roar * 0.3 + hum * 0.25 + grit * 0.05


def synth_truck(rng, rpm, seconds):
    """Six-cylinder diesel: one thud and clatter per firing, ringing the block and exhaust."""
    firing = rpm / 20.0
    cycles = 6 * max(1, int(round(seconds * firing / 6)))  # whole engine cycles, so it repeats exactly
    n = int(round(cycles * SR / firing))
    m = n_of(0.12)
    cylinder = 1.0 + 0.09 * rng.uniform(-1.0, 1.0, 6)  # no two cylinders alike
    pulses = np.zeros(n)
    clatter = np.zeros(n)
    tick_length = n_of(min(0.006, 0.4 / firing))
    hard = 0.6 if rpm < 1000 else 0.35
    body = modal(rng, m, [(62, 0.8, 0.022), (118, 0.7, 0.018), (205, 0.55, 0.012),
                          (390, 0.3, 0.007), (710, 0.18, 0.005)], 0.0)
    thud = np.sin(2 * np.pi * times(m) * min(1.0 / 0.012, firing * 1.3)) * decay(m, 0.3 / firing)
    for k in range(cycles):
        at = k * SR / firing
        tick = noise(rng, tick_length, 1500.0, 5000.0) * decay(tick_length, tick_length / SR / 4, 0.0002)
        for buffer, piece in ((pulses, (body + thud) * cylinder[k % 6]), (clatter, tick * cylinder[(k + 2) % 6])):
            index = (int(round(at)) + np.arange(len(piece))) % n
            np.add.at(buffer, index, piece)
    total = n + n_of(LOOP_CROSS)  # so the finished loop is exactly n long
    repeated = np.resize(normalise(pulses) + normalise(clatter) * hard * 0.45, total)
    breath = normalise(noise(rng, total, 180.0, 1600.0)) * (0.1 if rpm < 1000 else 0.22)
    return repeated + breath


def synth_panel(rng, variant):
    """A loose panel: it lands, then slaps down once or twice more."""
    n = n_of(1.0)
    out = np.zeros(n)
    base = (150.0, 210.0, 270.0, 185.0)[variant % 4]
    at, amp = 0.0, 1.0
    for _ in range(3):
        m = n - n_of(at)
        hit = (normalise(sheet_metal(rng, m, base, 14, 0.2))
               + normalise(noise(rng, m, 700.0, 6000.0)) * decay(m, 0.012) * 0.8)
        add_at(out, hit * amp, n_of(at))
        at += rng.uniform(0.1, 0.19)
        amp *= 0.5
    return out


def synth_wheel(rng, variant):
    n = n_of(0.9)
    out = np.zeros(n)
    at, amp = 0.0, 1.0
    for _ in range(3):
        m = n - n_of(at)
        rubber = sweep(m, 150.0 - 20 * variant, 62.0, 25.0) * decay(m, 0.07, 0.003)
        rim = modal(rng, m, [(520, 0.22, 0.09), (1370, 0.14, 0.06), (2480, 0.07, 0.035)])
        add_at(out, (rubber + rim + noise(rng, m, 100.0, 900.0) * decay(m, 0.02) * 0.25) * amp, n_of(at))
        at += 0.24 * amp ** 0.5 + rng.uniform(0.0, 0.03)
        amp *= 0.55
    return out


def synth_debris(rng, variant):
    """Bits of metal, plastic and grit coming to rest."""
    n = n_of(1.7)
    metal = grains(rng, n, 45 + 8 * variant, 0.0, 1.3, lambda: ping(rng, 700.0, 6000.0, 0.008, 0.04))
    grit = grains(rng, n, 130, 0.0, 1.4,
                  lambda: normalise(noise(rng, n_of(0.012), 900.0, 7000.0)) * decay(n_of(0.012), 0.0025))
    return metal * 0.5 + grit * 0.4


def synth_thud(rng, variant):
    """Concrete taking a blow: a short low knock with no ring to it."""
    n = n_of(0.6)
    knock = sweep(n, 120.0 - 12 * variant, 52.0, 22.0) * decay(n, 0.07, 0.002)
    slab = normalise(noise(rng, n, 70.0, 600.0, 2)) * decay(n, 0.05, 0.001)
    return knock + slab * 0.8


def synth_grit(rng, variant):
    """Chips and dust shaken off the face of it."""
    n = n_of(0.9)
    return grains(rng, n, 70 + 10 * variant, 0.01, 0.65,
                  lambda: normalise(noise(rng, n_of(0.014), 500.0, 3000.0)) * decay(n_of(0.014), 0.003))


def synth_bodyhit(rng, variant):
    """A person struck: a dull low thud and a short soft crunch, with no ring and little high up."""
    n = n_of(0.36)
    thud = sweep(n, 140.0 - 18 * variant, 70.0, 30.0) * decay(n, 0.055, 0.003)
    flesh = normalise(noise(rng, n, 70.0, 420.0, 2)) * decay(n, 0.045, 0.002) * 0.7
    crunch = grains(rng, n, 14 + 3 * variant, 0.004, 0.07,
                    lambda: normalise(noise(rng, n_of(0.012), 300.0, 2200.0, 2)) * decay(n_of(0.012), 0.003, 0.001))
    return thud + flesh + normalise(crunch) * 0.35 * decay(n, 0.09)


def synth_wind(rng, _variant):
    """Air rushing past: soft broad noise with slow gusts and no tones."""
    period = n_of(3.5)
    n = period + n_of(LOOP_CROSS)  # so the finished loop is exactly one period
    rush = normalise(noise(rng, n, 90.0, 1500.0, 2))
    buffet = normalise(noise(rng, n, 30.0, 220.0, 2))
    # Gusts that repeat with the loop, level across the join.
    turn = 2.0 * np.pi * times(n) * SR / period
    gust = 1.0 + 0.2 * np.cos(turn) + 0.1 * np.cos(2.0 * turn)
    return (rush + buffet * 0.5) * gust


def synth_rumble(rng, variant):
    """A crash heard from far off: a low thud and the echoes that trail after it."""
    n = n_of(1.9 + 0.4 * variant)
    thud = sweep(n, 75.0 - 10 * variant, 36.0, 9.0) * decay(n, 0.16, 0.01)
    tail = normalise(noise(rng, n, 30.0, 260.0, 2)) * decay(n, 0.5, 0.12)
    echoes = grains(rng, n, 14, 0.1, 1.2,
                    lambda: normalise(noise(rng, n_of(0.16), 50.0, 350.0, 2)) * decay(n_of(0.16), 0.05, 0.02))
    return thud + tail * 0.6 + echoes * 0.25


def synth_hotmetal(rng, variant):
    """One tick or ping of metal shrinking as it cools."""
    seconds, base, tau = ((0.06, 3900.0, 0.006), (0.14, 2600.0, 0.022), (0.23, 1850.0, 0.04))[variant]
    n = n_of(seconds)
    body = modal(rng, n, [(base, 1.0, tau), (base * 1.57, 0.55, tau * 0.7), (base * 2.31, 0.3, tau * 0.45)])
    click = normalise(noise(rng, n, 2500.0, 9000.0)) * decay(n, 0.0012, 0.0001) * 0.5
    return normalise(body) + click


def synth_horn(rng, _variant):
    """A disc horn stuck on: two notes with the hard edge of the disc striking its stop."""
    period = n_of(2.0)
    n = period + n_of(LOOP_CROSS)
    t = times(n)
    out = np.zeros(n)
    for hz, amp in ((400.0, 1.0), (500.0, 0.9)):  # whole cycles in the loop
        note = np.zeros(n)
        for k in range(1, int(8000.0 / hz) + 1):
            # The disc and its trumpet ring near 2.8 kHz.
            ring = 1.0 + 2.5 * math.exp(-((k * hz - 2800.0) / 900.0) ** 2)
            note += np.sin(2.0 * np.pi * k * hz * t + rng.uniform(0.0, 2.0 * np.pi)) * ring / k
        out += normalise(note) * amp
    return np.tanh(2.2 * normalise(out))


# Interface cues are all in D major. Partial ratios are those of a small struck bar, not a sine beep.
NOTES = {"D3": 146.83, "D4": 293.66, "A4": 440.0, "D5": 587.33, "F#5": 739.99, "A5": 880.0,
         "D6": 1174.66, "F#6": 1479.98, "A6": 1760.0}


def chime(rng, name, seconds, tau, richness):
    hz = NOTES[name]
    partials = [(hz, 1.0, tau), (hz * 2.76, 0.22 * richness, tau * 0.3),
                (hz * 5.40, 0.09 * richness, tau * 0.15), (hz * 2.0, 0.18 * richness, tau * 0.6)]
    n = n_of(seconds)
    strike = noise(rng, n, 2500.0, 9000.0) * decay(n, 0.003, 0.0002) * 0.05 * richness
    return modal(rng, n, partials, 0.0) + strike


def phrase(rng, seconds, notes):
    out = np.zeros(n_of(seconds))
    for at, name, amp, tau, richness in notes:
        add_at(out, chime(rng, name, seconds - at, tau, richness) * amp, n_of(at))
    return out


def synth_ui(rng, cue):
    if cue == "CountdownTick":
        n = n_of(0.1)
        wood = modal(rng, n, [(1174.66, 1.0, 0.014), (2930.0, 0.4, 0.007), (4700.0, 0.2, 0.004)], 0.0)
        return wood + noise(rng, n, 2000.0, 8000.0) * decay(n, 0.002, 0.0002) * 0.25
    if cue == "BlastReady":
        return phrase(rng, 0.8, [(0.0, "A4", 0.8, 0.12, 1.0), (0.13, "D5", 1.0, 0.22, 1.2),
                                 (0.13, "A5", 0.5, 0.22, 1.2)])
    if cue == "TargetHit":
        out = phrase(rng, 0.7, [(0.0, "A5", 1.0, 0.14, 1.6), (0.035, "D6", 0.8, 0.18, 1.6)])
        n = len(out)
        return out + sheet_metal(rng, n, 640.0, 9, 0.08) * 0.18
    if cue == "ResultNone":
        return phrase(rng, 0.7, [(0.0, "D4", 1.0, 0.16, 0.3)])
    if cue == "ResultBronze":
        return phrase(rng, 1.0, [(0.0, "D5", 0.9, 0.18, 0.7), (0.14, "A5", 1.0, 0.25, 0.7)])
    if cue == "ResultSilver":
        return phrase(rng, 1.4, [(0.0, "D5", 0.8, 0.2, 1.0), (0.12, "F#5", 0.85, 0.22, 1.0),
                                 (0.24, "A5", 1.0, 0.38, 1.0), (0.24, "D4", 0.4, 0.35, 0.8)])
    if cue == "ResultGold":
        return phrase(rng, 1.9, [(0.0, "D5", 0.75, 0.22, 1.2), (0.11, "F#5", 0.8, 0.25, 1.2),
                                 (0.22, "A5", 0.85, 0.3, 1.2), (0.36, "D6", 1.0, 0.55, 1.3),
                                 (0.36, "F#5", 0.5, 0.5, 1.2), (0.36, "D4", 0.55, 0.5, 1.0)])
    if cue == "ResultPlatinum":
        notes = [(0.0, "D5", 0.7, 0.25, 1.4), (0.09, "F#5", 0.75, 0.28, 1.4), (0.18, "A5", 0.8, 0.3, 1.4),
                 (0.27, "D6", 0.85, 0.4, 1.5), (0.4, "F#6", 0.9, 0.7, 1.6), (0.4, "A5", 0.55, 0.75, 1.4),
                 (0.4, "D5", 0.5, 0.75, 1.3), (0.4, "D3", 0.6, 0.7, 1.0), (0.4, "A4", 0.4, 0.7, 1.0)]
        notes += [(0.55 + 0.11 * k, name, 0.22, 0.2, 1.8)
                  for k, name in enumerate(("A6", "D6", "F#6", "A6", "D6", "A6", "F#6"))]
        return phrase(rng, 2.45, notes)
    if cue == "MenuMove":
        n = n_of(0.09)
        return modal(rng, n, [(NOTES["D5"], 1.0, 0.016), (NOTES["D5"] * 2.76, 0.25, 0.006)], 0.0)
    if cue == "MenuSelect":
        return phrase(rng, 0.3, [(0.0, "A4", 0.8, 0.05, 0.6), (0.055, "D5", 1.0, 0.07, 0.8)])
    if cue == "MenuBack":
        return phrase(rng, 0.3, [(0.0, "D5", 0.8, 0.05, 0.5), (0.055, "A4", 1.0, 0.07, 0.5)])
    if cue == "ScoreTick":
        n = n_of(0.05)
        return modal(rng, n, [(NOTES["A5"], 1.0, 0.008), (NOTES["A5"] * 2.76, 0.2, 0.003)], 0.0)
    if cue == "MedalLand":
        # A heavy disc set down on wood: the knock, its weight, and a little ring.
        n = n_of(0.6)
        weight = sweep(n, 150.0, 62.0, 22.0) * decay(n, 0.09, 0.002)
        knock = normalise(noise(rng, n, 250.0, 1800.0, 2)) * decay(n, 0.012, 0.0005)
        ring = phrase(rng, 0.6, [(0.0, "D5", 1.0, 0.1, 1.4), (0.0, "A5", 0.5, 0.08, 1.4)])
        return normalise(weight) + knock * 0.5 + normalise(ring) * 0.22
    if cue == "AimWon":
        return phrase(rng, 0.9, [(0.0, "D5", 0.8, 0.14, 1.1), (0.08, "A5", 0.9, 0.16, 1.1),
                                 (0.16, "D6", 1.0, 0.28, 1.2)])
    raise RecipeError(f"no interface cue called {cue}")


SYNTHS = {
    "explosion": synth_explosion, "blowout": synth_blowout, "lowboom": synth_lowboom,
    "fire": synth_fire, "road": synth_road, "panel": synth_panel, "wheel": synth_wheel,
    "debris": synth_debris, "thud": synth_thud, "grit": synth_grit,
    "wind": synth_wind, "rumble": synth_rumble,
    "hotmetal": synth_hotmetal, "horn": synth_horn, "bodyhit": synth_bodyhit,
    "truck_idle": lambda rng, _v: synth_truck(rng, 600.0, 4.0),
    "truck_high": lambda rng, _v: synth_truck(rng, 1900.0, 4.0),
}


# --------------------------------------------------------------------------- recipes

def load_recipes(path):
    with open(path, encoding="utf-8") as handle:
        return json.load(handle)


def jobs_from(recipes):
    """One job per output file, in a stable order."""
    jobs = []
    for bank, info in recipes["banks"].items():
        for i, layers in enumerate(info["variants"]):
            jobs.append(dict(name=f"SFX_{bank}_{i + 1:02d}", bank=bank, variant=i, layers=layers,
                             loudness=info["loudness"], loop=info.get("loop", False), level=info.get("level", True),
                             engine=info.get("engine")))
    for cue, info in recipes["ui"]["cues"].items():
        jobs.append(dict(name=UI_PREFIX + cue, bank=cue, variant=0, layers=info["layers"],
                         loudness=info.get("loudness", recipes["ui"]["loudness"]), loop=False, engine=None,
                         max_seconds=info.get("max_seconds")))
    return jobs


def null_fields(job):
    needed = ["start", "length"] + (["firing_hz"] if job["engine"] else [])
    return [(layer["source"], key) for layer in job["layers"] if "source" in layer
            for key in needed if layer.get(key) is None]


def null_message(problems):
    lines = ["Cut points are still missing in the recipe file. Fill in these nulls (seconds; firing_hz in Hz):"]
    for name, source_id, key in problems:
        lines.append(f"  {name}: source {source_id}: \"{key}\": null")
    if any(key == "firing_hz" for _, _, key in problems):
        lines.append("firing_hz is how often the recorded engine fires: its rpm / 30 for a four-cylinder, / 15 for a V8.")
    return "\n".join(lines)


# --------------------------------------------------------------------------- building one file

def cut(path, layer):
    x = read_wav(path)
    start, length = n_of(layer["start"]), n_of(layer["length"])
    if start < 0 or length <= 0 or start + length > len(x):
        raise RecipeError(f"{os.path.basename(path)}: cut {layer['start']}+{layer['length']} s is outside "
                          f"the {len(x) / SR:.2f} s recording")
    return x[start:start + length]


def shape_layer(x, layer):
    x = normalise(x)  # so that gains mean the same for quiet and loud recordings
    x = band(x, layer.get("highpass"), layer.get("lowpass"))
    return fade(x, layer.get("fade_in", 0.0), layer.get("fade_out", 0.0))


def render_layers(job, sources):
    pieces = []
    for index, layer in enumerate(job["layers"]):
        # Seeded from what the sound is, so --only builds the same bytes as a full run.
        rng = np.random.default_rng(zlib.crc32(f"{job['name']}/{index}".encode()))
        if "source" in layer:
            x = cut(find_source(sources, layer["source"]), layer)
            x = resample(x, layer.get("pitch", 1.0))
            if "extend" in layer:
                x = extend(x, layer["extend"], rng)
        elif layer["synth"] == "ui":
            x = synth_ui(rng, job["bank"])
        else:
            x = SYNTHS[layer["synth"]](rng, job["variant"])
        x = shape_layer(x, layer) * layer.get("gain", 1.0)
        pieces.append((n_of(layer.get("delay", 0.0)), x))
    # A loop stops with its shortest layer, or it would thin out part of the way round.
    out = np.zeros((min if job["loop"] else max)(d + len(x) for d, x in pieces))
    for delay, x in pieces:
        add_at(out, x, delay)
    return out


def engine_loop(job, sources):
    """Retunes a recording so that it fires at the reference rpm, and keeps a whole number of firings."""
    layer = job["layers"][0]
    target = job["engine"]["rpm"] * job["engine"]["cylinders"] / 120.0
    x = cut(find_source(sources, layer["source"]), layer)
    x = shape_layer(x, dict(highpass=layer.get("highpass"), lowpass=layer.get("lowpass")))
    x = steady_revs(x, float(layer["firing_hz"]), target)
    cross_cycles = max(2, int(round(0.2 * target)))
    cycles = int((len(x) - 1) * target / SR) - cross_cycles
    if cycles < max(8, cross_cycles):
        raise RecipeError(f"{job['name']}: the cut is too short, give it a longer length")
    length = int(round(cycles * SR / target))
    cross = int(round(cross_cycles * SR / target))
    return level_loop(make_loop(x, length, cross))  # recordings drift


def finish(x, job):
    """Trim, fade, remove DC, set the loudness and keep under the ceiling."""
    loop = job["loop"]
    if not loop:
        x = x - np.mean(x)
        x = biquad(x, "hp", 20.0)
        loud = np.flatnonzero(np.abs(x) > np.max(np.abs(x)) * 10 ** (-66 / 20))
        x = x[loud[0]:loud[-1] + 1]
        if job.get("max_seconds"):
            x = x[:int(job["max_seconds"] * SR)]
        window = fade(np.ones(len(x)), 0.002, 0.010)
        x = x * window
    else:
        window = np.ones(len(x))

    def centre(y):
        return y - window * (np.sum(y) / np.sum(window))  # keeps faded ends at zero

    x = centre(x)
    target = job["loudness"]
    gain = 10 ** ((target - loudness(x, loop)) / 20.0)
    for _ in range(12):  # limiting takes some loudness back, so home in on the target
        y = centre(limit(x * gain, loop))
        error = target - loudness(y, loop)
        if abs(error) < 0.15:
            break
        gain *= 10 ** (error / 20.0)
    peak = true_peak(y, loop)
    if peak > CEILING:
        y = y * (CEILING / peak)
    reached = loudness(y, loop)
    if abs(reached - target) > 0.45:
        raise RecipeError(f"{job['name']}: only reached {reached:.1f} dB of {target} dB without clipping; "
                          "lower the bank's loudness or pick a less spiky cut")
    return y


def build(job, sources, out_dir):
    try:
        if job["engine"]:
            x = engine_loop(job, sources)
        else:
            x = render_layers(job, sources)
            if job["loop"]:
                cross = min(n_of(LOOP_CROSS), len(x) // 4)
                x = make_loop(x, len(x) - cross, cross)
                if job.get("level", True):  # off where the swells are meant, as in gusts of wind
                    x = level_loop(x)
        y = finish(x, job)
        write_wav(os.path.join(out_dir, job["name"] + ".wav"), y, zlib.crc32(job["name"].encode()))
        return job["name"], len(y) / SR, None
    except (RecipeError, OSError) as error:
        return job["name"], 0.0, str(error)


# --------------------------------------------------------------------------- command line

def main(argv=None):
    parser = argparse.ArgumentParser(description="Build the game's sounds from recipes.json.")
    parser.add_argument("--sources", required=True, help="folder of WAVs made by decode_flac.py")
    parser.add_argument("--out", required=True, help="folder to write the WAVs to")
    parser.add_argument("--only", action="append", help="a file (SFX_Explosion_01) or a whole bank (Explosion); repeatable")
    parser.add_argument("--allow-missing", action="store_true", help="succeed even if recordings are absent")
    parser.add_argument("--recipes", default=os.path.join(HERE, "recipes.json"))
    parser.add_argument("--jobs", type=int, default=0, help="parallel processes (0: one per core)")
    args = parser.parse_args(argv)

    jobs = jobs_from(load_recipes(args.recipes))
    if args.only:
        wanted = set(args.only)
        unknown = wanted - {j["name"] for j in jobs} - {j["bank"] for j in jobs}
        if unknown:
            print(f"error: nothing is called {', '.join(sorted(unknown))}", file=sys.stderr)
            return 2
        jobs = [j for j in jobs if j["name"] in wanted or j["bank"] in wanted]

    ready, missing, nulls = [], [], []
    try:
        for job in jobs:
            absent = sorted({l["source"] for l in job["layers"]
                             if "source" in l and not find_source(args.sources, l["source"])})
            if absent:
                missing.append((job["name"], absent))
                continue
            nulls += [(job["name"], s, k) for s, k in null_fields(job)]
            ready.append(job)
    except RecipeError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    if nulls:
        print("error: " + null_message(nulls), file=sys.stderr)
        return 2

    for name, absent in missing:
        print(f"skipped {name}: no recording for source {', '.join(map(str, absent))}")

    os.makedirs(args.out, exist_ok=True)
    workers = max(1, min(args.jobs or os.cpu_count() or 1, 61, len(ready) or 1))  # 61 is the Windows limit
    if workers == 1:
        results = [build(j, args.sources, args.out) for j in ready]
    else:
        with ProcessPoolExecutor(workers) as pool:
            results = list(pool.map(build, ready, [args.sources] * len(ready), [args.out] * len(ready)))

    failed = 0
    for name, seconds, error in results:
        if error:
            failed += 1
            print(f"FAILED {name}: {error}", file=sys.stderr)
        else:
            print(f"wrote {name}.wav ({seconds:.2f} s)")
    print(f"{len(results) - failed} written, {len(missing)} skipped, {failed} failed")
    if failed:
        return 1
    return 1 if missing and not args.allow_missing else 0


if __name__ == "__main__":
    sys.exit(main())

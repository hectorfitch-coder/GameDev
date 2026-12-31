"""
generate_crash_audio.py

Pure Python stdlib procedural DSP synthesizer generating 8 realistic vehicle crash,
glass, tyre screech, metal scrape, engine loop, and shockwave WAV files (44.1 kHz,
16-bit mono) under ue5/VehicleDestructionSandbox/Content/RawAudio/.
Zero copyrighted rips, zero third-party dependencies.
"""

import math
import os
import random
import struct
import wave

SR = 44100
OUT_DIR = r"c:\Users\hecto\code\vehicle-destruction-sandbox\ue5\VehicleDestructionSandbox\Content\RawAudio"


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def soft_limit(samples, peak_target=0.92):
    max_abs = max((abs(s) for s in samples), default=1.0)
    if max_abs < 1e-6:
        return samples
    gain = 1.6 / max_abs
    limited = [math.tanh(s * gain) for s in samples]
    lim_max = max((abs(s) for s in limited), default=1.0)
    scale = peak_target / max(lim_max, 1e-6)
    return [s * scale for s in limited]


def crossfade_loop(samples, fade_ms=80.0):
    n = len(samples)
    fade = min(int(SR * fade_ms * 0.001), n // 4)
    if fade <= 1:
        return samples
    out = list(samples)
    for i in range(fade):
        t = i / float(fade)
        # Equal-power crossfade tail into head for click-free looping.
        w_head = math.sin(t * math.pi * 0.5)
        w_tail = math.cos(t * math.pi * 0.5)
        out[i] = samples[i] * w_head + samples[n - fade + i] * w_tail
    return out[: n - fade]


def write_wav(name, samples):
    os.makedirs(OUT_DIR, exist_ok=True)
    samples = soft_limit(samples, 0.92)
    path = os.path.join(OUT_DIR, name)
    pcm = bytearray()
    for s in samples:
        ival = int(clamp(s, -1.0, 1.0) * 32767.0)
        pcm += struct.pack("<h", ival)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(pcm)
    kb = os.path.getsize(path) / 1024.0
    print(f"[audio] Wrote {name} ({len(samples)/SR:.2f}s, {kb:.1f} KB)")


def one_pole_lp(samples, cutoff_hz):
    dt = 1.0 / SR
    rc = 1.0 / (2.0 * math.pi * max(cutoff_hz, 20.0))
    alpha = dt / (rc + dt)
    y = 0.0
    out = [0.0] * len(samples)
    for i, x in enumerate(samples):
        y += alpha * (x - y)
        out[i] = y
    return out


def one_pole_hp(samples, cutoff_hz):
    lp = one_pole_lp(samples, cutoff_hz)
    return [x - l for x, l in zip(samples, lp)]


def make_crash_light():
    rng = random.Random(101)
    n = int(SR * 0.55)
    raw_noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    crunch_mid = one_pole_lp(one_pole_hp(raw_noise, 380.0), 2800.0)
    samples = [0.0] * n
    for i in range(n):
        t = i / SR
        env_pop = math.exp(-t * 32.0)
        env_plate = math.exp(-t * 14.0)
        env_crunch = math.exp(-t * 11.5)
        body = math.sin(2.0 * math.pi * (140.0 * math.exp(-t * 10.0) + 52.0) * t) * env_pop * 0.65
        plate = (
            math.sin(2.0 * math.pi * 180.0 * t) * 0.35
            + math.sin(2.0 * math.pi * 340.0 * t + 0.6) * 0.28
            + math.sin(2.0 * math.pi * 620.0 * t + 1.3) * 0.20
            + math.sin(2.0 * math.pi * 1180.0 * t + 0.2) * 0.12
        ) * env_plate
        crunch = crunch_mid[i] * env_crunch * 0.95
        samples[i] = (body + plate + crunch) * (1.0 - math.exp(-t * 450.0))
    write_wav("SFX_Crash_Light.wav", samples)


def make_crash_medium():
    rng = random.Random(202)
    n = int(SR * 0.95)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    crunch_band = one_pole_lp(one_pole_hp(noise, 220.0), 3600.0)
    debris_hi = one_pole_hp(noise, 2400.0)
    partials = [140.0, 238.0, 395.0, 610.0, 920.0, 1340.0, 1850.0]
    phases = [rng.uniform(0, 2 * math.pi) for _ in partials]
    samples = [0.0] * n
    sub_phase = 0.0
    for i in range(n):
        t = i / SR
        freq_sub = 55.0 + 35.0 * math.exp(-t * 12.0)
        sub_phase += 2.0 * math.pi * freq_sub / SR
        sub = math.sin(sub_phase) * math.exp(-t * 6.5) * 0.95

        tear = 0.0
        for idx, f in enumerate(partials):
            pitch_droop = 1.0 - 0.18 * (1.0 - math.exp(-t * 3.5))
            tear += math.sin(2.0 * math.pi * f * pitch_droop * t + phases[idx]) * (0.26 / (1.0 + idx * 0.28))
        tear *= math.exp(-t * 5.2)

        crunch = crunch_band[i] * (math.exp(-t * 6.8) * 1.15 + math.exp(-((t - 0.12) ** 2) / 0.004) * 0.55)
        rattle = 0.0
        if t > 0.18:
            rattle = debris_hi[i] * math.exp(-(t - 0.18) * 5.5) * (0.5 + 0.5 * math.sin(2.0 * math.pi * 23.0 * t)) * 0.42
        samples[i] = (sub + tear + crunch + rattle) * (1.0 - math.exp(-t * 500.0))
    write_wav("SFX_Crash_Medium.wav", samples)


def make_crash_heavy():
    rng = random.Random(303)
    n = int(SR * 1.65)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    low_crunch = one_pole_lp(one_pole_hp(noise, 90.0), 1900.0)
    hi_shred = one_pole_hp(noise, 1800.0)
    groan_freqs = [88.0, 134.0, 212.0, 318.0, 488.0, 742.0, 1120.0, 1680.0]
    phases = [rng.uniform(0, 2 * math.pi) for _ in groan_freqs]
    samples = [0.0] * n
    sub_phase = 0.0
    for i in range(n):
        t = i / SR
        # Deep 40 Hz impact drop + secondary slam at 0.26 s.
        f1 = 40.0 + 78.0 * math.exp(-t * 14.0)
        sub_phase += 2.0 * math.pi * f1 / SR
        sub = math.sin(sub_phase) * math.exp(-t * 4.2) * 1.25
        slam2 = math.sin(2.0 * math.pi * 58.0 * max(0.0, t - 0.26)) * math.exp(-((t - 0.26) ** 2) / 0.006) * 0.85

        # Violent sheet-metal buckling groan.
        groan = 0.0
        for idx, f in enumerate(groan_freqs):
            wobble = 1.0 - 0.24 * (1.0 - math.exp(-t * 2.4)) + 0.03 * math.sin(2.0 * math.pi * (6.0 + idx) * t)
            groan += math.sin(2.0 * math.pi * f * wobble * t + phases[idx]) * (0.28 / (1.0 + idx * 0.25))
        groan *= math.exp(-t * 2.8)

        burst1 = low_crunch[i] * math.exp(-t * 4.4) * 1.35
        burst2 = low_crunch[i] * math.exp(-((t - 0.24) ** 2) / 0.012) * 0.90
        clatter = 0.0
        if t > 0.30:
            clatter = hi_shred[i] * math.exp(-(t - 0.30) * 3.1) * (0.45 + 0.55 * abs(math.sin(2.0 * math.pi * 14.5 * t))) * 0.55

        samples[i] = (sub + slam2 + groan + burst1 + burst2 + clatter) * (1.0 - math.exp(-t * 600.0))
    write_wav("SFX_Crash_Heavy.wav", samples)


def make_glass_shatter():
    rng = random.Random(404)
    n = int(SR * 0.85)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    crack_hi = one_pole_hp(noise, 3200.0)
    samples = [0.0] * n
    for i in range(n):
        t = i / SR
        samples[i] = crack_hi[i] * math.exp(-t * 22.0) * 0.95

    # Cascade of crystalline shard pings (2.8 kHz - 11 kHz).
    for k in range(52):
        onset = int(SR * (0.01 + (k / 52.0) ** 1.35 * 0.58 + rng.uniform(0.0, 0.04)))
        if onset >= n:
            continue
        freq = rng.uniform(2800.0, 10800.0)
        decay = rng.uniform(28.0, 72.0)
        amp = rng.uniform(0.08, 0.26) * (1.0 - 0.45 * (onset / n))
        dur = min(int(SR * 0.14), n - onset)
        for j in range(dur):
            tj = j / SR
            samples[onset + j] += (math.sin(2.0 * math.pi * freq * tj) + 0.4 * math.sin(2.0 * math.pi * (freq * 1.47) * tj)) * math.exp(-tj * decay) * amp
    write_wav("SFX_Glass_Shatter.wav", samples)


def make_tyre_screech():
    rng = random.Random(505)
    n = int(SR * 1.88)
    noise = one_pole_lp(one_pole_hp([rng.uniform(-1.0, 1.0) for _ in range(n)], 1100.0), 4200.0)
    samples = [0.0] * n
    p1 = 0.0
    p2 = 0.0
    for i in range(n):
        t = i / SR
        grain = 0.65 + 0.35 * math.sin(2.0 * math.pi * 11.0 * t) + 0.22 * math.sin(2.0 * math.pi * 29.0 * t)
        fm1 = 780.0 + 38.0 * math.sin(2.0 * math.pi * 6.5 * t) + 18.0 * noise[i]
        fm2 = 1540.0 + 62.0 * math.sin(2.0 * math.pi * 9.2 * t + 0.8) + 28.0 * noise[i]
        p1 += 2.0 * math.pi * fm1 / SR
        p2 += 2.0 * math.pi * fm2 / SR
        squeal = (math.sin(p1) * 0.45 + math.sin(p2) * 0.38 + math.sin(p1 * 3.0) * 0.14) * grain
        samples[i] = squeal + noise[i] * 0.28
    write_wav("SFX_Tyre_Screech.wav", crossfade_loop(samples, 80.0))


def make_metal_scrape():
    rng = random.Random(606)
    n = int(SR * 1.88)
    raw = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    band = one_pole_lp(one_pole_hp(raw, 900.0), 4200.0)
    squeal_phase = 0.0
    samples = [0.0] * n
    for i in range(n):
        t = i / SR
        mod = 0.55 + 0.45 * math.sin(2.0 * math.pi * 18.0 * t) * math.sin(2.0 * math.pi * 3.7 * t)
        sf = 1120.0 + 260.0 * math.sin(2.0 * math.pi * 4.3 * t)
        squeal_phase += 2.0 * math.pi * sf / SR
        samples[i] = band[i] * (0.9 + 0.5 * mod) + math.sin(squeal_phase) * 0.24 * mod
    write_wav("SFX_Metal_Scrape.wav", crossfade_loop(samples, 80.0))


def make_engine_loop():
    rng = random.Random(707)
    n = int(SR * 1.58)
    rumble = one_pole_lp([rng.uniform(-1.0, 1.0) for _ in range(n)], 220.0)
    samples = [0.0] * n
    for i in range(n):
        t = i / SR
        f0 = 68.0
        harm = (
            math.sin(2.0 * math.pi * f0 * t) * 0.55
            + math.sin(2.0 * math.pi * (f0 * 2.0) * t + 0.3) * 0.38
            + math.sin(2.0 * math.pi * (f0 * 3.0) * t + 0.8) * 0.22
            + math.sin(2.0 * math.pi * (f0 * 4.0) * t + 1.4) * 0.14
            + math.sin(2.0 * math.pi * (f0 * 0.5) * t) * 0.30
        )
        pulse = 0.78 + 0.22 * math.sin(2.0 * math.pi * 17.0 * t)
        samples[i] = harm * pulse + rumble[i] * 0.45
    write_wav("SFX_Engine_Loop.wav", crossfade_loop(samples, 80.0))


def make_shockwave_boom():
    rng = random.Random(808)
    n = int(SR * 1.40)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    boom_lp = one_pole_lp(noise, 540.0)
    shrapnel_hi = one_pole_hp(noise, 2200.0)
    samples = [0.0] * n
    phase = 0.0
    for i in range(n):
        t = i / SR
        f_sub = 32.0 + 135.0 * math.exp(-t * 9.0)
        phase += 2.0 * math.pi * f_sub / SR
        sub = math.sin(phase) * math.exp(-t * 3.0) * 1.35
        blast = boom_lp[i] * math.exp(-t * 3.8) * 1.40
        ring = (math.sin(2.0 * math.pi * 412.0 * t) * 0.22 + math.sin(2.0 * math.pi * 785.0 * t) * 0.15) * math.exp(-t * 4.5)
        shrap = shrapnel_hi[i] * math.exp(-t * 7.5) * 0.55
        samples[i] = (sub + blast + ring + shrap) * (1.0 - math.exp(-t * 800.0))
    write_wav("SFX_Shockwave_Boom.wav", samples)


def make_tyre_blowout():
    rng = random.Random(909)
    n = int(SR * 0.45)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    bang_lp = one_pole_lp(noise, 1400.0)
    hiss_hp = one_pole_hp(noise, 2600.0)
    samples = [0.0] * n
    phase = 0.0
    for i in range(n):
        t = i / SR
        f = 52.0 + 180.0 * math.exp(-t * 28.0)
        phase += 2.0 * math.pi * f / SR
        pop = math.sin(phase) * math.exp(-t * 18.0) * 1.2
        bang = bang_lp[i] * math.exp(-t * 16.0) * 1.35
        hiss = hiss_hp[i] * math.exp(-t * 6.5) * 0.55
        samples[i] = (pop + bang + hiss) * (1.0 - math.exp(-t * 900.0))
    write_wav("SFX_Tyre_Blowout.wav", samples)


def make_fire_loop():
    rng = random.Random(1010)
    n = int(SR * 1.88)
    raw = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    roar = one_pole_lp(raw, 280.0)
    whoosh = one_pole_lp(one_pole_hp(raw, 260.0), 1100.0)
    samples = [0.0] * n
    for i in range(n):
        t = i / SR
        swell = 0.72 + 0.28 * math.sin(2.0 * math.pi * 2.1 * t) + 0.14 * math.sin(2.0 * math.pi * 5.7 * t + 0.6)
        samples[i] = (roar[i] * 1.35 + whoosh[i] * 0.62) * swell
    # Organic crackle pops.
    for _ in range(38):
        onset = rng.randint(0, n - int(SR * 0.02))
        amp = rng.uniform(0.25, 0.85)
        dur = rng.randint(int(SR * 0.002), int(SR * 0.009))
        for j in range(dur):
            tj = j / dur
            samples[onset + j] += rng.uniform(-1.0, 1.0) * (1.0 - tj) * amp
    write_wav("SFX_Fire_Loop.wav", crossfade_loop(samples, 80.0))


if __name__ == "__main__":
    make_crash_light()
    make_crash_medium()
    make_crash_heavy()
    make_glass_shatter()
    make_tyre_screech()
    make_metal_scrape()
    make_engine_loop()
    make_shockwave_boom()
    make_tyre_blowout()
    make_fire_loop()
    print("[audio] Done generating 10 WAV files in", OUT_DIR)

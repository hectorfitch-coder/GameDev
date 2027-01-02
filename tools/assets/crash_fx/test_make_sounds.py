"""
test_make_sounds.py: builds every sound from made-up recordings and checks the files.

    python test_make_sounds.py

Plain asserts, no test framework, standard library and NumPy only.
"""

import copy
import io
import json
import math
import os
import re
import struct
import sys
import tempfile
import time
import wave
from contextlib import redirect_stderr, redirect_stdout

import numpy as np

sys.dont_write_bytecode = True
import make_sounds as ms  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
HEADER = os.path.join(HERE, "..", "..", "..", "ue5", "VehicleDestructionSandbox", "Source", "VDSVehicles",
                      "Public", "VDSCrashFXSubsystem.h")
SUBSYSTEM = os.path.join(os.path.dirname(HEADER), "..", "Private", "VDSCrashFXSubsystem.cpp")
SR = 48000
CRASHES = (237375, 592388, 587443, 587442)
GLASS = (169601, 221528, 440773)
SCRAPES = (530075, 422437, 422431, 104348)
TYRES = (71741, 76806)
STEAM = (462922, 413475)
ENGINES = {391671: 140.0}  # made-up firing frequency of the fake
AT_LEAST = dict(CrashLight=4, CrashMedium=4, CrashHeavy=4, GlassBreak=4, PanelDrop=4, Crunch=3, DebrisTail=3,
                GlassTinkle=3, Explosion=3, LowBoom=2, WheelDrop=2, TyreBlowout=2, ScenicHit=4, Groan=3, CrashRumble=2,
                HotMetal=3, BodyHit=3)
LOOPS = ("TyreScreech", "MetalScrape", "FireLoop", "EngineIdle", "EngineLow", "EngineHigh",
         "TruckIdle", "TruckHigh", "RoadNoise", "WindLoop", "SteamHiss", "HornStuck")
FIRING = dict(EngineIdle=900 / 15, EngineLow=2600 / 30, EngineHigh=5000 / 30, TruckIdle=600 / 20,
              TruckHigh=1900 / 20)
MEDALS = ("None", "Bronze", "Silver", "Gold", "Platinum")


def save(path, x, rate=SR, channels=1, float32=False):
    x = np.repeat(x[:, None], channels, axis=1).ravel()
    if float32:
        body, kind, bits = x.astype("<f4").tobytes(), 3, 32
    else:
        body, kind, bits = (x * 32767).astype("<i2").tobytes(), 1, 16
    step = channels * bits // 8
    with open(path, "wb") as handle:
        handle.write(struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(body), b"WAVE", b"fmt ", 16, kind,
                                 channels, rate, rate * step, step, bits, b"data", len(body)) + body)


def fake_sources(folder):
    """Stand-ins with the right kind of shape: decaying bursts, bright clinks, hiss and firing pulses."""
    rng = np.random.default_rng(1)
    for i in CRASHES:
        t = np.arange(int(SR * 2.5)) / SR
        x = rng.standard_normal(len(t)) * np.exp(-t / 0.18) + np.sin(2 * np.pi * 90 * t) * np.exp(-t / 0.3)
        save(os.path.join(folder, f"fs_{i}_crash.wav"), x / np.abs(x).max() * 0.8, float32=True)
    for i in GLASS:
        t = np.arange(SR * 2) / SR
        x = np.diff(rng.standard_normal(len(t) + 1)) * np.exp(-t / 0.12)
        for _ in range(30):
            at = rng.uniform(0.05, 1.2)
            x += np.where(t > at, np.sin(2 * np.pi * rng.uniform(3000, 9000) * t) * np.exp(-(t - at).clip(0) / 0.03), 0)
        save(os.path.join(folder, f"fs_{i}.wav"), x / np.abs(x).max() * 0.6, channels=2)
    for n, i in enumerate(SCRAPES + TYRES):
        x = np.diff(rng.standard_normal(SR * 5 + 1))
        x *= 0.7 + 0.3 * np.sin(2 * np.pi * 1.3 * np.arange(len(x)) / SR)
        # One is nearly silent, as some of the real scrapes are.
        save(os.path.join(folder, f"fs_{i}_noise.wav"), x / np.abs(x).max() * (0.004 if n == 1 else 0.5),
             float32=True)
    for i in STEAM:
        x = ms.noise(rng, SR * 4, 2000.0, 9000.0, 2)
        save(os.path.join(folder, f"fs_{i}.wav"), x / np.abs(x).max() * 0.5, channels=2)
    for i, hz in ENGINES.items():
        rate = 44100
        t = np.arange(rate * 4) / rate
        turns = hz * (t + 0.04 / 2.5 * np.sin(2.5 * t))  # the revs drift by 4% either way
        x = sum(np.sin(2 * np.pi * k * turns + k) / k ** 0.5 for k in range(1, 9))
        x += 0.15 * rng.standard_normal(len(t))
        save(os.path.join(folder, f"fs_{i}_engine.wav"), x / np.abs(x).max() * 0.7, rate=rate)


def fill_cut_points(recipes):
    """Cuts that suit the made-up recordings, in place of the real ones."""
    filled = copy.deepcopy(recipes)
    for bank in filled["banks"].values():
        for layers in bank["variants"]:
            for layer in layers:
                if "source" not in layer:
                    continue
                layer["start"] = 0.0
                loop = bank.get("loop", False)
                layer["length"] = 3.0 if loop else 1.2
                if "firing_hz" in layer:
                    layer["firing_hz"] = round(ENGINES[layer["source"]] * 1.012, 2)  # roughly read, as in life
    return filled


def run(*argv):
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        code = ms.main(list(argv))
    return code, out.getvalue(), err.getvalue()


def load(path):
    with wave.open(path, "rb") as handle:
        assert (handle.getnchannels(), handle.getsampwidth(), handle.getframerate()) == (1, 2, SR), path
        frames = handle.readframes(handle.getnframes())
    return np.frombuffer(frames, "<i2") / 32768.0


def db(value):
    return 20 * math.log10(max(value, 1e-12))


def peak_between_samples(x, loop):
    """Eight times oversampled by zero padding, separately from the builder's own measure."""
    y = x if loop else np.concatenate([np.zeros(512), x, np.zeros(512)])
    spectrum = np.fft.rfft(y)
    return np.abs(np.fft.irfft(spectrum, len(y) * 8) * 8).max()


def best_period_hz(x, expected):
    """Where the loop, taken round its own join, best matches a shifted copy of itself."""
    power = np.abs(np.fft.rfft(x - x.mean())) ** 2
    power[np.fft.rfftfreq(len(x), 1 / SR) > 1500] = 0  # firing lives low; hiss only blurs the peak
    ac = np.fft.irfft(power, len(x))
    lags = np.arange(int(SR / (expected * 1.4)), int(SR / (expected * 0.7)) + 1)
    i = lags[int(np.argmax(ac[lags]))]
    a, b, c = ac[i - 1], ac[i], ac[i + 1]
    return SR / (i + 0.5 * (a - c) / (a - 2 * b + c)), ac[i] / ac[0]


def main():
    started = time.time()
    recipes = ms.load_recipes(os.path.join(HERE, "recipes.json"))

    # Every sound the C++ can ask for has a recipe.
    with open(HEADER, encoding="utf-8") as handle:
        header = handle.read()

    def enum(name):
        body = re.search(rf"enum class {name} : uint8\s*\{{(.*?)\}};", header, re.S).group(1)
        return [w for w in re.findall(r"^\s*(\w+)\s*,?", body, re.M) if w != "Count"]

    banks, cues = enum("EVDSSound"), enum("EVDSUICue")
    # LoadSoundBanks names each bank by its place in the enum, which nothing in the compiler checks.
    with open(SUBSYSTEM, encoding="utf-8") as handle:
        table = re.search(r"static const FBankName Names\[\] =\s*\{(.*?)\n\t\};", handle.read(), re.S).group(1)
    named = re.findall(r'\{\s*TEXT\("(\w+)"\)', table)
    assert named == banks, f"Names[] in LoadSoundBanks is not in the order of EVDSSound: {named}"
    assert len(banks) == 29 and len(cues) == 14, (banks, cues)
    assert set(recipes["banks"]) == set(banks), set(recipes["banks"]) ^ set(banks)
    assert set(recipes["ui"]["cues"]) == set(cues)
    for bank in banks:
        count = len(recipes["banks"][bank]["variants"])
        assert AT_LEAST.get(bank, 1) <= count <= 8, bank
        assert recipes["banks"][bank].get("loop", False) == (bank in LOOPS), bank
        if bank in LOOPS:
            assert count == 1, bank

    # Every cut is filled in, and only the recordings below are used.
    layers = [l for b in recipes["banks"].values() for v in b["variants"] for l in v if "source" in l]
    assert not any(ms.null_fields(j) for j in ms.jobs_from(recipes))
    assert {l["source"] for l in layers} == set(CRASHES + GLASS + SCRAPES + TYRES + STEAM) | set(ENGINES)
    with open(os.path.join(HERE, "sources", "SOURCES.json"), encoding="utf-8") as handle:
        recorded = {int(re.search(r"\d+", a["file"]).group()): a["seconds"] for a in json.load(handle)["audio"]}
    for layer in layers:
        assert layer["start"] + layer["length"] <= recorded[layer["source"]] + 0.01, f"cut past the end: {layer}"
    # A short hiss would be heard to repeat.
    assert all(l["length"] >= 7.0 for v in recipes["banks"]["SteamHiss"]["variants"] for l in v)
    # A groan is slow bending: it swells rather than strikes, and lasts 1.2 to 2 s.
    for variant in recipes["banks"]["Groan"]["variants"]:
        assert all(l["fade_in"] >= 0.06 and 0.4 <= l["pitch"] <= 0.6 and l["lowpass"] <= 1800 for l in variant)
        assert 1.2 <= max(l.get("delay", 0.0) + l["length"] / l["pitch"] for l in variant) <= 2.0

    with tempfile.TemporaryDirectory() as temp:
        sources, first, second, spare = (os.path.join(temp, n) for n in ("sources", "a", "b", "c"))
        os.makedirs(sources)
        fake_sources(sources)

        # A null cut point stops the run, saying which, before anything is written.
        blank = copy.deepcopy(recipes)
        blank["banks"]["CrashLight"]["variants"][0][0]["start"] = None
        blank["banks"]["EngineIdle"]["variants"][0][0]["firing_hz"] = None
        nulls = os.path.join(temp, "nulls.json")
        with open(nulls, "w", encoding="utf-8") as handle:
            json.dump(blank, handle)
        code, _, err = run("--sources", sources, "--out", spare, "--recipes", nulls)
        assert code != 0 and "SFX_CrashLight_01: source 237375: \"start\": null" in err, err
        assert "firing_hz" in err and not os.path.exists(spare)

        # Absent recordings are reported; only --allow-missing lets that pass.
        nothing = os.path.join(temp, "nothing")
        args = ("--sources", nothing, "--out", spare, "--only", "CrashLight", "--only", "UI_CountdownTick")
        code, out, _ = run(*args)
        assert code == 1 and "skipped SFX_CrashLight_01: no recording for source 237375" in out, out
        assert run(*args, "--allow-missing")[0] == 0
        assert os.listdir(spare) == ["UI_CountdownTick.wav"]

        filled = os.path.join(temp, "recipes.json")
        with open(filled, "w", encoding="utf-8") as handle:
            json.dump(fill_cut_points(recipes), handle)
        for folder in (first, second):
            code, out, err = run("--sources", sources, "--out", folder, "--recipes", filled)
            assert code == 0, out + err

        jobs = ms.jobs_from(recipes)
        assert sorted(os.listdir(first)) == sorted(j["name"] + ".wav" for j in jobs)
        for name in os.listdir(first):
            with open(os.path.join(first, name), "rb") as a, open(os.path.join(second, name), "rb") as b:
                assert a.read() == b.read(), f"{name} differs between two runs"

        # --only, in one process, gives the same bytes as the full parallel run.
        only = os.path.join(temp, "only")
        assert run("--sources", sources, "--out", only, "--recipes", filled, "--only", "SFX_Explosion_02",
                   "--jobs", "1")[0] == 0
        with open(os.path.join(only, "SFX_Explosion_02.wav"), "rb") as a, \
                open(os.path.join(first, "SFX_Explosion_02.wav"), "rb") as b:
            assert a.read() == b.read()

        levels, seconds = {}, {}
        worst_peak, worst_dc, worst_seam = -99.0, 0.0, 0.0
        for job in jobs:
            name, loop = job["name"], job["loop"]
            x = load(os.path.join(first, name + ".wav"))
            seconds[name] = len(x) / SR
            peak = db(peak_between_samples(x, loop))
            worst_peak, worst_dc = max(worst_peak, peak), max(worst_dc, abs(x.mean()))
            assert peak <= -1.0, f"{name}: true peak {peak:.2f} dBFS"
            assert abs(x.mean()) < 2e-4, f"{name}: DC {x.mean()}"
            level = ms.loudness(x, loop)
            levels.setdefault(name.rsplit("_", 1)[0] if name.startswith("SFX") else name, []).append(level)
            assert abs(level - job["loudness"]) <= 0.5, f"{name}: {level:.2f} dB, wanted {job['loudness']}"
            if loop:
                steps = np.abs(np.diff(x))
                seam = abs(x[0] - x[-1])
                limit = np.percentile(steps, 99.9)
                worst_seam = max(worst_seam, seam / limit)
                assert seam <= limit, f"{name}: jump {seam:.4f} across the join, limit {limit:.4f}"
                side = SR // 4
                change = db(np.sqrt(np.mean(x[:side] ** 2))) - db(np.sqrt(np.mean(x[-side:] ** 2)))
                assert abs(change) <= 1.0, f"{name}: level changes {change:.2f} dB across the join"
            else:
                assert np.abs(x[:4]).max() < 0.002 and np.abs(x[-24:]).max() < 0.002, f"{name}: not faded"
                assert np.abs(x[:240]).max() > 3e-5 and np.abs(x[-4800:]).max() > 1e-4, f"{name}: silence left in"
        for bank, values in levels.items():
            assert max(values) - min(values) <= 1.0, f"{bank}: variants differ by {max(values) - min(values):.2f} dB"

        for bank, hz in FIRING.items():
            x = load(os.path.join(first, f"SFX_{bank}_01.wav"))
            found, strength = best_period_hz(x, hz)
            assert abs(found / hz - 1) <= 0.01 and strength > 0.3, f"{bank}: fires at {found:.2f} Hz, not {hz:.2f}"
            assert abs(len(x) * hz / SR - round(len(x) * hz / SR)) < 0.02, f"{bank}: part of a firing cycle"

        # A barrier sounds duller than another car.
        def centroids(bank):
            found = []
            for job in (j for j in jobs if j["bank"] == bank):
                x = load(os.path.join(first, job["name"] + ".wav"))
                power = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
                found.append(np.sum(np.fft.rfftfreq(len(x), 1 / SR) * power) / np.sum(power))
            return found

        scenic, medium = centroids("ScenicHit"), centroids("CrashMedium")
        assert max(scenic) < min(medium), f"ScenicHit {max(scenic):.0f} Hz, CrashMedium {min(medium):.0f} Hz"
        assert max(centroids("CrashRumble")) < 500, centroids("CrashRumble")
        assert all(1.5 <= seconds[f"SFX_CrashRumble_{i:02d}"] <= 2.5 for i in (1, 2))
        assert 3.0 <= seconds["SFX_WindLoop_01"] <= 4.0
        wind = load(os.path.join(first, "SFX_WindLoop_01.wav"))
        power = np.abs(np.fft.rfft(wind)) ** 2
        hz = np.fft.rfftfreq(len(wind), 1 / SR)
        assert power[hz > 3000].sum() < 0.05 * power.sum(), "the wind does not fall away above 1.5 kHz"
        assert power.max() < 0.02 * power.sum(), "there is a tone in the wind"

        # The sounds of a wreck after a crash.
        def spectrum(name):
            x = load(os.path.join(first, name + ".wav"))
            return np.abs(np.fft.rfft(x)) ** 2, np.fft.rfftfreq(len(x), 1 / SR)

        assert 2.5 <= seconds["SFX_SteamHiss_01"] <= 3.0  # from the 3 s cuts of the made-up recordings
        power, hz = spectrum("SFX_SteamHiss_01")
        assert power[(hz >= 2000) & (hz <= 9000)].sum() > 0.85 * power.sum(), "the steam lost its hiss on the way through"
        assert all(0.04 <= seconds[f"SFX_HotMetal_{i:02d}"] <= 0.25 for i in (1, 2, 3))
        # A body struck: dull, and short.
        for i in (1, 2, 3):
            name = f"SFX_BodyHit_{i:02d}"
            power, hz = spectrum(name)
            assert 0.25 <= seconds[name] <= 0.4, (name, seconds[name])
            assert power[hz > 3000].sum() < 0.02 * power.sum() and power[hz < 300].sum() > 0.5 * power.sum(), name
        assert 1.9 <= seconds["SFX_HornStuck_01"] <= 2.1
        power, hz = spectrum("SFX_HornStuck_01")
        for note in (400, 500):
            assert power[np.abs(hz - note) < 2].sum() > 0.02 * power.sum(), f"the horn lacks its {note} Hz note"

        assert seconds["UI_CountdownTick"] <= 0.12
        medals = [seconds[f"UI_Result{m}"] for m in MEDALS]
        assert medals == sorted(medals) and medals[-1] <= 2.5, medals

        # Richer from None to Platinum: more separate frequencies sounding.
        richness = []
        for medal in MEDALS:
            x = load(os.path.join(first, f"UI_Result{medal}.wav"))
            s = np.abs(np.fft.rfft(x, 1 << 17))
            tops = np.flatnonzero((s[1:-1] > s[:-2]) & (s[1:-1] >= s[2:]) & (s[1:-1] > s.max() * 0.03))
            chosen = []
            for i in sorted(tops + 1, key=lambda i: -s[i]):
                if all(abs(i - j) > max(30, 0.03 * j) for j in chosen):
                    chosen.append(i)
            richness.append(len(chosen))
        assert richness == sorted(set(richness)), f"medal richness {richness}"

    print(f"ok: {len(jobs)} files built twice and identical; worst true peak {worst_peak:.2f} dBFS, "
          f"worst DC {worst_dc:.1e}, worst bank spread "
          f"{max(max(v) - min(v) for v in levels.values()):.2f} dB, worst seam step "
          f"{worst_seam:.2f} of the 99.9th percentile; medal richness {richness}; {time.time() - started:.1f} s")


if __name__ == "__main__":
    main()

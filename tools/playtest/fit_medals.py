#!/usr/bin/env python3
"""Fit medal thresholds from -VDSModeBot logs and run the checks in docs/game-modes.md.

Usage: fit_medals.py LOG [LOG ...]   or   fit_medals.py --self-test
A log may hold several groups of runs, from one launch or many; each mode and layout is reported on its own.
"""
import statistics
import sys

TAG = "[VDSModeBot] "
FIELDS = ("mode", "layout", "driver", "run", "seed", "score", "medal", "wrecks",
          "escapes", "blasts", "duration", "end_reason", "restart_seconds")
# "target" is 1 when the marked vehicle was wrecked. Older logs do not have it.
OPTIONAL = ("target",)
LAYOUTS = ("tbone", "sliproad", "pileup15", "gridlock30", "headon40", "convoy55", "stress100")
MODES = {"pileup": "PileUp", "rushhour": "RushHour", "roadblock": "Roadblock", "setpiece": "SetPiece"}
MIN_RUNS = 20


def parse(lines):
    runs = []
    for line in lines:
        _, tag, rest = line.partition(TAG)
        parts = rest.strip().split(",")
        if not tag or not len(FIELDS) <= len(parts) <= len(FIELDS) + len(OPTIONAL):
            continue
        row = dict(zip(FIELDS + OPTIONAL, parts))
        if row["mode"] not in MODES or row["layout"] not in LAYOUTS:
            continue
        try:
            for key in ("score", "duration", "restart_seconds"):
                row[key] = float(row[key])
        except ValueError:
            continue
        runs.append(row)
    return runs


def percentile(values, p):
    ordered = sorted(values)
    at = (len(ordered) - 1) * p / 100.0
    low = int(at)
    high = min(low + 1, len(ordered) - 1)
    return ordered[low] + (ordered[high] - ordered[low]) * (at - low)


def fitted_driver(runs):
    """The driver the thresholds come from: one steering for the marked vehicle, once it has run enough."""
    return "aim" if sum(1 for r in runs if r["driver"] == "aim") >= MIN_RUNS else "human"


def thresholds(runs):
    """Bronze, silver, gold, platinum from one mode and layout's runs, or None without any to fit."""
    fitted = [r["score"] for r in runs if r["driver"] == fitted_driver(runs)]
    if not fitted:
        return None
    return [round(percentile(fitted, 50)), round(percentile(fitted, 80)), round(percentile(fitted, 95)),
            round(max(r["score"] for r in runs) * 1.1)]


def checks(mode, runs):
    """(name, True/False, or None for not enough runs, measured) for each check in the spec."""
    by = {d: [r for r in runs if r["driver"] == d] for d in ("idle", "flat", "human", "noblast", "aim")}
    medals = thresholds(runs)
    human = by["human"]
    fitted = fitted_driver(runs)
    out = []

    def add(name, needs, measure):
        short = [f"{len(by[d])} {d}" for d in needs if len(by[d]) < MIN_RUNS]
        if short or medals is None:
            out.append((name, None, "not enough runs (" + ", ".join(short or ["0 " + fitted]) + ")"))
        else:
            passed, text = measure()
            out.append((name, passed, text))

    def idle():
        best = max(r["score"] for r in by["idle"])
        won = sum(1 for r in by["idle"] if r["score"] > 0 and r["score"] >= medals[0])
        return won == 0, f"{won} medals, best idle {best:.0f}, bronze {medals[0]}"

    def skill():
        ratio = medals[2] / medals[0] if medals[0] > 0 else 0.0
        return ratio >= 1.5, f"gold / bronze = {ratio:.2f}"

    def flat():
        share = sum(1 for r in by["flat"] if r["score"] > 0 and r["score"] >= medals[2]) / len(by["flat"])
        return share < 0.10, f"flat earns gold in {share:.0%}"

    def blast():
        with_blast = statistics.median(r["score"] for r in human)
        without = statistics.median(r["score"] for r in by["noblast"])
        gain = with_blast / without - 1.0 if without > 0 else 0.0
        return gain >= 0.15, f"human median {gain:+.0%} on noblast"

    def length():
        median = statistics.median(r["duration"] for r in human)
        longest = 105 if mode == "rushhour" else 75
        return 15 <= median <= longest, f"median {median:.1f} s (15 to {longest})"

    def cap():
        share = sum(1 for r in human if r["end_reason"] == "cap") / len(human)
        return share < 0.05, f"{share:.0%} end at the cap"

    def restart():
        slowest = max(r["restart_seconds"] for r in human)
        return slowest < 2.0, f"slowest restart {slowest:.2f} s"

    def aiming():
        aimed = statistics.median(r["score"] for r in by["aim"])
        straight = statistics.median(r["score"] for r in by["flat"])
        gain = aimed / straight - 1.0 if straight > 0 else 0.0
        return aimed > 0 and aimed >= 1.15 * straight, f"aim median {gain:+.0%} on flat"

    add("Doing nothing wins nothing", ("idle", fitted), idle)
    add("Skill matters", (fitted,), skill)
    add("No single obvious answer", ("flat", fitted), flat)
    if mode != "setpiece":
        add("The blast matters", ("human", "noblast"), blast)
    # Only Pile-Up marks a vehicle.
    if mode == "pileup":
        add("Aiming pays", ("aim", "flat"), aiming)
    add("Runs are short", ("human",), length)
    add("Runs end properly", ("human",), cap)
    add("Restart is quick", ("human",), restart)
    return out


def report(runs):
    lines = []
    for mode, layout in sorted({(r["mode"], r["layout"]) for r in runs},
                               key=lambda k: (list(MODES).index(k[0]), LAYOUTS.index(k[1]))):
        group = [r for r in runs if (r["mode"], r["layout"]) == (mode, layout)]
        human = sum(1 for r in group if r["driver"] == "human")
        lines.append(f"{mode} / {layout}: {len(group)} runs, {human} human")
        medals = thresholds(group)
        if medals:
            fitted = fitted_driver(group)
            count = sum(1 for r in group if r["driver"] == fitted)
            note = "" if count >= MIN_RUNS else "  (not enough runs)"
            if fitted == "aim":
                note = f"  (from {count} aim runs)" + note
            lines.append(f"  bronze {medals[0]}, silver {medals[1]}, gold {medals[2]}, platinum {medals[3]}{note}")
            values = ", ".join(f"{m}.0" for m in medals)
            lines.append(f"  {{ ChallengeMode::{MODES[mode]}, {LAYOUTS.index(layout)}, {{ {values} }} }},")
        for name, passed, text in checks(mode, group):
            verdict = "----" if passed is None else "PASS" if passed else "FAIL"
            lines.append(f"  [{verdict}] {name}: {text}")
    return "\n".join(lines)


def read_lines(path):
    with open(path, "rb") as handle:
        data = handle.read()
    encoding = "utf-16" if data[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8-sig"
    return data.decode(encoding, errors="replace").splitlines()


def self_test():
    def line(driver, run, score, duration=30.0, end="settled", mode="pileup"):
        return (f"LogTemp: Display: {TAG}{mode},tbone,{driver},{run},{run},{score},none,"
                f"3,0,1,{duration},{end},0.500")

    lines = [f"LogTemp: Display: {TAG}{','.join(FIELDS)}", "LogTemp: unrelated"]
    for i in range(21):
        lines.append(line("human", i, 1000 * i))
        lines.append(line("noblast", i, 500 * i))
        lines.append(line("idle", i, 0, 30.0, "no_crash"))
        lines.append(line("flat", i, 25000 if i < 5 else 100))
    runs = parse(lines)
    assert len(runs) == 84
    assert thresholds(runs) == [10000, 16000, 19000, 27500]
    result = {name: passed for name, passed, _ in checks("pileup", runs)}
    assert result == {"Aiming pays": None, "Doing nothing wins nothing": True, "Skill matters": True,
                      "No single obvious answer": False, "The blast matters": True,
                      "Runs are short": True, "Runs end properly": True, "Restart is quick": True}
    few = parse([line("human", 1, 5.0)])
    assert all(passed is None for _, passed, _ in checks("pileup", few))
    assert len(checks("setpiece", few)) == 6 and len(checks("pileup", few)) == 8
    # Too few aim runs leave the thresholds to human ones.
    scant = parse(lines + [line("aim", i, 90000) + ",1" for i in range(19)])
    assert thresholds(scant)[:3] == [10000, 16000, 19000]
    assert {name: passed for name, passed, _ in checks("pileup", scant)}["Skill matters"] is True
    # Enough aim runs give the thresholds, without any human ones, and are checked against flat.
    alone = parse([line("aim", i, 2000 * i) + ",1" for i in range(21)])
    assert {name: passed for name, passed, _ in checks("pileup", alone)}["Skill matters"] is True
    aimed = parse(lines + [line("aim", i, 2000 * i) + ",1" for i in range(21)])
    assert len(aimed) == 105 and aimed[-1]["target"] == "1" and "target" not in aimed[0]
    assert thresholds(aimed) == [20000, 32000, 38000, 44000]
    assert {name: passed for name, passed, _ in checks("pileup", aimed)}["Aiming pays"] is True
    poor = parse(lines + [line("aim", i, 100) + ",0" for i in range(21)])
    assert {name: passed for name, passed, _ in checks("pileup", poor)}["Aiming pays"] is False
    # One launch with several groups gives one log with them one after another.
    mixed = parse(lines + [line("human", 1, 7.0, mode="roadblock"), line("flat", 1, 3.0, mode="rushhour")] + lines[2:4])
    assert [text.split(":")[0] for text in report(mixed).splitlines() if not text.startswith(" ")] == [
        "pileup / tbone", "rushhour / tbone", "roadblock / tbone"]
    assert "not enough runs" in report(few)
    print("self-test passed")


def main(argv):
    if argv == ["--self-test"]:
        self_test()
        return 0
    if not argv:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    runs = parse(line for path in argv for line in read_lines(path))
    if not runs:
        print("No bot runs found.", file=sys.stderr)
        return 1
    print(report(runs))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

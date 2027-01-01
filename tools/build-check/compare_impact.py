"""Compare shader pipeline misses and the worst frame around the first impact.

Usage: python compare_impact.py <results folder of Test-Build.ps1> [<another> ...]

The game takes its impact picture at least 0.35 s after the first hit, so "near impact" is the last second before that
picture. The crash is from launch to the last picture. Frames that save a picture are left out of the times, but their
misses are counted. PSOMisses counts pipelines that were not ready when something had to be drawn.
"""
import csv
import re
import statistics
import sys
from datetime import datetime, timedelta
from pathlib import Path

NEAR = timedelta(seconds=1)


def stamp(lines, text):
    for line in lines:
        if text in line:
            return datetime.strptime(line[1:24], "%Y.%m.%d-%H.%M.%S:%f")
    return None


def number(row, column):
    try:
        return float(row[column])
    except (ValueError, IndexError):
        return 0.0


def read_run(log):
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    at, launch, impact, end = (stamp(lines, t) for t in ("Capture started", "Launching Driving Time", "Shot 3/4", "Shot 4/4"))
    table = log.with_suffix(".csv")
    if not (at and launch and impact and end and table.exists()):
        return None
    shots = [s for s in (stamp(lines, f"Shot {i}/4") for i in range(1, 5)) if s]
    with table.open(encoding="utf-8", errors="replace", newline="") as file:
        rows = list(csv.reader(file))
    head = rows[0]
    time = head.index("FrameTime")
    misses = [head.index(c) for c in ("PSO/PSOMisses", "PSO/PSOComputeMisses") if c in head]
    out = {"near": [], "crash": [], "near_misses": 0, "crash_misses": 0, "has_misses": bool(misses)}
    skip = 0
    for row in rows[2:]:  # the first frame includes starting the profiler
        ms = number(row, time)
        if ms <= 0:
            continue
        start, at = at, at + timedelta(milliseconds=ms)
        missed = sum(number(row, c) for c in misses)
        in_crash, near = start >= launch and at <= end, start >= impact - NEAR and start < impact
        out["crash_misses"] += missed * in_crash
        out["near_misses"] += missed * near
        if any(start <= s < at for s in shots):
            skip = 3
        if skip:
            skip -= 1
            continue
        if in_crash:
            out["crash"].append(ms)
        if near:
            out["near"].append(ms)
    return out if out["near"] and at >= end - NEAR else None


def main(folders):
    print("| Results | Test | Runs | Worst ms near impact (each run) | Worst ms in crash | Misses near impact | Misses in crash |")
    print("|---|---|---|---|---|---|---|")
    for folder in map(Path, folders):
        groups = {}
        for log in sorted(folder.glob("*.log")):
            groups.setdefault(re.sub(r"-\d+$", "", log.stem), []).append(read_run(log))
        for name, found in groups.items():
            runs = [r for r in found if r]
            if not runs:
                print(f"| {folder.name} | {name} | 0 of {len(found)} | - | - | - | - |")
                continue
            worst = [max(r["near"]) for r in runs]
            misses = lambda key: (f"{statistics.median(r[key] for r in runs):.0f} ({', '.join(f'{r[key]:.0f}' for r in runs)})"
                                  if all(r["has_misses"] for r in runs) else "not recorded")
            print(f"| {folder.name} | {name} | {len(runs)} of {len(found)} | {statistics.median(worst):.0f} ({', '.join(f'{w:.0f}' for w in worst)})"
                  f" | {statistics.median(max(r['crash']) for r in runs):.0f} | {misses('near_misses')} | {misses('crash_misses')} |")


if __name__ == "__main__":
    sys.exit(__doc__) if len(sys.argv) < 2 else main(sys.argv[1:])

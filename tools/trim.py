"""Levels the 100 instrument-strokes: reads build/real.txt (written by `build/probe real`: one stroke at velocity 100 through
the whole plugin, program 0, squeeze off) and rewrites src/hz_trim.h.

    python tools/trim.py        then rebuild the probe and run `real` again (twice is enough)

A single stroke should peak between about 0.35 and 0.55, well under the peak catcher, and the four strokes of one instrument
should be within 6 dB of each other to the ear (A-weighted, loudest 50 ms). Low, open and slap aim at one loudness, the
ghost 4 dB under it, as far as the peak limits allow.
"""
import math, re
from pathlib import Path

root = Path(__file__).resolve().parents[1]
LOW_PEAK, HIGH_PEAK = 0.36, 0.52
head = root / "src/hz_trim.h"
now = [[float(x.rstrip("f")) for x in m.split(",")] for m in re.findall(r"\{([0-9.f, ]+)\},", head.read_text())]
assert len(now) == 25
rows = {}
for line in (root / "build/real.txt").read_text().splitlines():
    i, s, pk, a = line.split("\t")
    rows.setdefault(int(i), {})[int(s)] = (20 * math.log10(float(pk) + 1e-9), float(a))
lo, hi = (20 * math.log10(v) for v in (LOW_PEAK, HIGH_PEAK))
worst = 0.0
for i, strokes in rows.items():
    per_peak = {s: a - pk for s, (pk, a) in strokes.items()}              # loudness a stroke makes for its peak
    target = min(per_peak[s] + hi for s in (0, 1, 2))
    loudest = max(per_peak[s] + min(hi, max(lo, target - per_peak[s])) for s in (0, 1, 2))
    for s, (pk, a) in strokes.items():
        want = min(hi, max(lo, (max(target - 4.0, loudest - 5.8) if s == 3 else target) - per_peak[s]))
        step = want - pk
        worst = max(worst, abs(step))
        now[i][s] = max(0.005, min(200.0, now[i][s] * 10 ** (step / 20)))
out = ["// Written by tools/trim.py from the probe's measurements: do not edit.", "#pragma once", "namespace hz {", "constexpr float trimOf[25][4] = {"]
out += ["    {%s}," % ", ".join("%.4ff" % v for v in row) for row in now] + ["};", "}"]
head.write_text("\n".join(out) + "\n", newline="\n")
print("trim: largest step %.1f dB" % worst)

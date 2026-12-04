"""Check a player trace (one CSV per screen) for skipped/repeated frames, clean joins and even cadence.

Usage: python -I check_trace.py <trace.screenN.csv> [frames_per_clip=320]
"""
import csv, sys
from collections import Counter

path = sys.argv[1]
n = int(sys.argv[2]) if len(sys.argv) > 2 else 320
rows = list(csv.DictReader(open(path)))
shown = []                     # (clipA, frameA, clipB, frameB, mix, refreshes it stayed)
for r in rows:
    key = (int(r["clipA"]), int(r["frameA"]), int(r["clipB"]), int(r["frameB"]), float(r["mix"]))
    if r["fresh"] == "1" or not shown:
        shown.append([*key, int(r["vsyncs"])])
    else:
        shown[-1][5] += int(r["vsyncs"])

problems, joins, fades = [], 0, 0
for prev, cur in zip(shown, shown[1:]):
    pa, pf, pb, pbf, pm, _ = prev
    ca, cf, cb, cbf, cm, _ = cur
    if cm > 0 or pm > 0:                       # fades: the incoming clip keeps its own pace (0, 1 or 2 steps)
        if cb >= 0 and pb == cb and not (0 <= cbf - pbf <= 2):
            problems.append(f"fade: incoming {cb} went {pbf} -> {cbf}")
        if pm > 0 and cm == 0 and ca == pb and pb >= 0 and not (1 <= cf - pbf <= 2):
            problems.append(f"after fade: {ca} went {pbf} -> {cf}")
        if cm > 0 and pm == 0 and cb >= 0:
            fades += 1
        continue
    if ca == pa and cf == pf + 1:
        continue
    if cf == 0 and pf == n - 1:
        joins += 1                              # loop repeat or seamless join
        continue
    problems.append(f"{pa}:{pf} -> {ca}:{cf}")

# Cadence: refreshes each frame stayed on screen (ignore the first and last frame of the run)
cad = Counter(s[5] for s in shown[1:-1])
print(f"{len(shown)} frames shown, {joins} seamless joins/repeats, {fades} fades")
print("refreshes per frame:", dict(sorted(cad.items())))
print(f"{len(problems)} problems")
for p in problems[:20]:
    print("  ", p)

"""Compare two screens' traces: how far apart their pictures are at the same moment, and when fades start.

Usage: python -I check_sync.py <trace.screen0.csv> <trace.screen1.csv> [hz0=179.845] [hz1=60] [fps=60]
Each row's image goes up about one refresh after it was drawn (t), so compare at t + one refresh.
"""
import bisect, csv, sys

p0, p1 = sys.argv[1], sys.argv[2]
hz = [float(sys.argv[3]) if len(sys.argv) > 3 else 179.845, float(sys.argv[4]) if len(sys.argv) > 4 else 60.0]
fps = float(sys.argv[5]) if len(sys.argv) > 5 else 60.0


def load(path, h):
    rows = [r for r in csv.DictReader(open(path)) if float(r["video"]) >= 0]
    return [(float(r["t"]) + 1 / h, float(r["video"]), float(r["mix"]), r["clipA"], r["clipB"]) for r in rows]


a, b = load(p0, hz[0]), load(p1, hz[1])
ta = [r[0] for r in a]
errs = []
for t, v, *_ in b:
    i = bisect.bisect_right(ta, t) - 1        # the leader's picture on screen at that moment
    if 0 <= i < len(a) and t - ta[i] < 0.05:
        errs.append((v - a[i][1]) * fps)
errs = errs[30:]                               # skip the start
if errs:
    big = sum(1 for e in errs if abs(e) > 1)
    print(f"sync: {len(errs)} images, mean {sum(errs) / len(errs):+.2f} frames, "
          f"mean |err| {sum(abs(e) for e in errs) / len(errs):.2f}, worst {max(errs, key=abs):+.2f}, over 1 frame: {big}")


def fades(rows):
    return [t for (t, _, m, *_), (_, _, pm, *_) in zip(rows[1:], rows) if m > 0 and pm == 0]


fa, fb = fades(a), fades(b)
print("fade starts, screen 0:", " ".join(f"{t - a[0][0]:.3f}" for t in fa))
print("fade starts, screen 1:", " ".join(f"{t - a[0][0]:.3f}" for t in fb))
if fa and fb and len(fa) == len(fb):
    print("fade start gaps (ms):", " ".join(f"{1000 * (y - x):+.0f}" for x, y in zip(fa, fb)))

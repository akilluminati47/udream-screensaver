"""Time one 1440p frame of a loop on the GPU at several quality settings, to pick the batch settings.

Usage: python -I time_settings.py <loop id> [time]
Writes work/time-<id>/<label>.png and prints seconds per frame for each setting.
"""
import os, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sheephd as s

sid = int(sys.argv[1])
t = int(sys.argv[2]) if len(sys.argv) > 2 else 100
work = Path(s.CONFIG["work"]) / f"time-{sid}"
work.mkdir(parents=True, exist_ok=True)
n = s.ORIG_FRAMES * s.CONFIG["fps"] // s.ORIG_FPS
if not (work / "seq.flam3").exists():
    s.build_sequence((sid, sid, sid), work, s.CONFIG["width"], s.CONFIG["height"], n)

SETTINGS = [  # label, overrides (None = the genome's own value)
    ("genome", {}),
    ("ss2", {"supersample": 2}),
    ("ss2-q1000", {"supersample": 2, "quality": 1000}),
    ("ss2-q500", {"supersample": 2, "quality": 500}),
    ("ss2-q1000-ts200", {"supersample": 2, "quality": 1000, "temporal_samples": 200}),
]
s.animate(work, t, t, quality=50)          # warm up: OpenCL compile
os.remove(work / f"f_{t:05d}.png")
for label, ov in SETTINGS:
    out = work / f"{label}.png"
    if out.exists():
        print(f"{label:18s} done already")
        continue
    t0 = time.time()
    s.animate(work, t, t, **ov)
    dt = time.time() - t0
    os.replace(work / f"f_{t:05d}.png", out)
    print(f"{label:18s} {dt:6.1f} s/frame  -> {n} frames {dt * n / 60:5.1f} min/clip", flush=True)

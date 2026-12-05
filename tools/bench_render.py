"""Time EmberAnimate settings on real dreams, and how close each one looks to the current settings.

  python -I bench_render.py <fractorium dir> <out dir> <id> [<id> ...] [--cases=base,ss1,...]

Renders 10 frames (file times 100-109) of each dream once per case, in one EmberAnimate call, and prints seconds
a frame and SSIM (luma) against the "base" case. "base-again" is base rendered twice: the chaos game differs every
run, so its SSIM is the noise floor; a case scoring about the same looks the same. Pause the render batch first:
it shares the GPU.
"""
import json, re, shutil, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sheephd as s

ARGS = [a for a in sys.argv[1:] if not a.startswith("--cases=")]
PICK = next((a[8:].split(",") for a in sys.argv[1:] if a.startswith("--cases=")), None)   # e.g. --cases=base,ss1
FR, OUT = Path(ARGS[0]), Path(ARGS[1])
IDS = [int(a) for a in ARGS[2:]]
s.CONFIG["fractorium"] = str(FR)
B, E = 100, 109
BASE = {"quality": 1000, "supersample": 2}
CASES = [  # label, render settings over BASE, extra flags
    ("base", {}, []),
    ("base-again", {}, []),
    ("ts200", {"ts": 200}, []),
    ("ts100", {"ts": 100}, []),
    ("ts50", {"ts": 50}, []),
    ("q500", {"quality": 500}, []),
    ("q500-ts100", {"quality": 500, "ts": 100}, []),
    ("q350-ts100", {"quality": 350, "ts": 100}, []),
    ("ss1", {"supersample": 1}, []),
    ("ss1-q500", {"supersample": 1, "quality": 500}, []),
    ("ss1-q350", {"supersample": 1, "quality": 350}, []),
    ("ss1-q500-ts100", {"supersample": 1, "quality": 500, "ts": 100}, []),
    ("sb0.1", {}, ["--sbpctth=0.1"]),
    ("sb0.25", {}, ["--sbpctth=0.25"]),
]
if PICK:   # base first: the others are compared with it
    CASES = [c for c in CASES if c[0] == "base"] + [c for c in CASES if c[0] in PICK and c[0] != "base"]


def ember(work, begin, end, opts, extra):
    cmd = [str(FR / "emberanimate.exe"), f"--in={work / 'seq.flam3'}", "--opencl", "--sp", "--device=0",
           f"--begin={begin}", f"--end={end + 1}", "--format=png", "--prefix=e_"]
    cmd += [f"--{k}={v}" for k, v in opts.items()] + extra
    t0 = time.time()
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    dt = time.time() - t0
    got = sorted(work.glob("e_*.png"))
    if r.returncode or len(got) != end - begin + 1:
        raise RuntimeError(f"{cmd}\n{r.returncode}: {len(got)} images\n{(r.stderr or r.stdout)[-800:]}")
    return dt


def ssim(a, b):
    r = subprocess.run([str(s.ffmpeg()), "-hide_banner", "-i", str(a), "-i", str(b), "-lavfi",
                        "[0]format=gray[a];[1]format=gray[b];[a][b]ssim", "-f", "null", "-"],
                       capture_output=True, text=True, errors="replace")
    m = re.search(r"All:([0-9.]+)", r.stderr)
    return float(m.group(1)) if m else float("nan")


def frames(d):
    return sorted(d.glob("e_*.png"), key=lambda p: int(p.stem[2:]))


def main():
    w, h, fps = s.CONFIG["width"], s.CONFIG["height"], s.CONFIG["fps"]
    n = s.ORIG_FRAMES * fps // s.ORIG_FPS
    cs = {c[0]: c for c in s.clips()}
    results = {}
    for sid in IDS:
        root = OUT / str(sid)
        seq = root / "seq"
        seq.mkdir(parents=True, exist_ok=True)
        if not (seq / "seq.flam3").exists():
            s.build_sequence(cs[sid], seq, w, h, n)
        # start-up: one tiny frame (OpenCL init, kernel build, file read)
        tiny = root / "tiny"
        shutil.rmtree(tiny, ignore_errors=True)
        tiny.mkdir()
        shutil.copy(seq / "seq.flam3", tiny)
        startup = ember(tiny, B, B, {"quality": 1, "supersample": 1}, [])
        print(f"\n{sid} ({'loop' if cs[sid][1] == cs[sid][2] else 'edge'}): start-up {startup:.2f} s", flush=True)
        res = {"startup": round(startup, 2)}
        for label, over, extra in CASES:
            d = root / label
            shutil.rmtree(d, ignore_errors=True)
            d.mkdir()
            shutil.copy(seq / "seq.flam3", d)
            opts = dict(BASE, **over)
            dt = ember(d, B, E, opts, extra)
            per = dt / (E - B + 1)
            sims = [] if label == "base" else [ssim(a, b) for a, b in
                                                zip(frames(root / "base")[::4], frames(d)[::4])]
            sim = sum(sims) / len(sims) if sims else 1.0
            mb = sum(p.stat().st_size for p in frames(d)) / len(frames(d)) / 1e6
            res[label] = {"s_frame": round(per, 2), "ssim": round(sim, 4), "png_mb": round(mb, 1)}
            print(f"  {label:12s} {per:5.2f} s/frame  SSIM {sim:.4f}  {mb:4.1f} MB/png", flush=True)
        results[sid] = res
    (OUT / "bench.json").write_text(json.dumps(results, indent=1))


main()

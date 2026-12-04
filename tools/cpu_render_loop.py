"""Render one loop sheep at HD on the CPU with the bundled flam3-animate (no Fractorium needed). Slow: hours.

Same frames as the sheep server (flam3 sheep_loop: spin animated xforms by 360*f/N), reframed to 16:9.
Resumable: renders in chunks and skips frames already on disk. Runs at below-normal priority.

Usage: python -I cpu_render_loop.py <id> [--width 2560 --height 1440 --fps 60 --quality 500 --supersample 2 --threads 16]
Output: out/mpeg/00248=<id>=<id>=<id>.avi (same name the screensaver uses)
"""
import argparse, math, os, re, subprocess, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FLAM3 = r"C:\Program Files (x86)\Electric Sheep\flam3-animate.exe"

ap = argparse.ArgumentParser()
ap.add_argument("id", type=int)
ap.add_argument("--width", type=int, default=2560)
ap.add_argument("--height", type=int, default=1440)
ap.add_argument("--fps", type=int, default=60)
ap.add_argument("--quality", type=float, default=500)
ap.add_argument("--supersample", type=int, default=2)
ap.add_argument("--threads", type=int, default=16)
ap.add_argument("--chunk", type=int, default=8)
ap.add_argument("--idle", action="store_true", help="idle priority: only uses CPU nothing else wants")
ap.add_argument("--after", help="wait for this file to exist before starting (queue behind another render)")
a = ap.parse_args()
if a.after:
    while not Path(a.after).exists():
        time.sleep(60)
PRIORITY = subprocess.IDLE_PRIORITY_CLASS if a.idle else subprocess.BELOW_NORMAL_PRIORITY_CLASS

n = 160 * a.fps // 30
work = ROOT / "work" / f"cpu-{a.id}"
work.mkdir(parents=True, exist_ok=True)
x = (ROOT / "genomes" / f"{a.id}.flam3").read_text(encoding="utf-8")
flames = re.findall(r"<flame .*?</flame>", x, re.S)
if len(flames) != 1:
    sys.exit("not a loop (needs exactly one flame)")
if "<motion" in x:
    sys.exit("has <motion> elements: this simple spin doesn't apply them; use Fractorium")
flame = re.sub(r"<edit.*</edit>\s*", "", flames[0], flags=re.S)

# reframe: keep the full original height, show more at the sides
tag = re.search(r"<flame [^>]*>", flame).group(0)
oh = int(re.search(r'size="\d+ (\d+)"', tag).group(1))
scale = float(re.search(r'scale="([^"]+)"', tag).group(1)) * a.height / oh
new = re.sub(r'size="[^"]+"', f'size="{a.width} {a.height}"', tag)
new = re.sub(r'scale="[^"]+"', f'scale="{scale:.9g}"', new)
new = re.sub(r'quality="[^"]+"', f'quality="{a.quality:g}"', new)
new = re.sub(r'supersample="[^"]+"', f'supersample="{a.supersample}"', new)
flame = flame.replace(tag, new, 1)


def spin(blend):
    """flam3_rotate: animated xforms' 2x2 part times [[cos, sin], [-sin, cos]]; final xform untouched."""
    phi = blend * 2 * math.pi
    cs, sn = math.cos(phi), math.sin(phi)

    def rot(m):
        t = m.group(0)
        an = re.search(r'animate="([^"]+)"', t)
        if an and float(an.group(1)) == 0:
            return t
        c = [float(v) for v in re.search(r'coefs="([^"]+)"', t).group(1).split()]
        nc = [cs * c[0] - sn * c[1], sn * c[0] + cs * c[1], cs * c[2] - sn * c[3], sn * c[2] + cs * c[3], c[4], c[5]]
        return re.sub(r'coefs="[^"]+"', 'coefs="' + " ".join(f"{v:.9g}" for v in nc) + '"', t)

    return re.sub(r"<xform [^>]*>", rot, flame)


seq = work / "seq.flam3"
if not seq.exists():
    out = ["<sequence>"]
    for f in range(-1, n + 1):          # file time t = f + 1 (no negative times)
        g = spin(f / n)
        out.append(re.sub(r'\btime="[^"]*"', f'time="{f + 1}"', g, count=1))
    out.append("</sequence>")
    seq.write_text("\n".join(out), encoding="utf-8")

env = dict(os.environ, **{"in": str(seq), "prefix": str(work) + "\\f_", "format": "png",
                          "nthreads": str(a.threads), "verbose": "0"})
t0 = time.time()
done0 = sum(1 for t in range(1, n + 1) if (work / f"f_{t:05d}.png").exists())
for start in range(1, n + 1, a.chunk):
    end = min(n, start + a.chunk - 1)
    if all((work / f"f_{t:05d}.png").exists() for t in range(start, end + 1)):
        continue
    env.update(begin=str(start), end=str(end))
    subprocess.run([FLAM3], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   creationflags=PRIORITY, check=True)
    done = sum(1 for t in range(1, n + 1) if (work / f"f_{t:05d}.png").exists())
    rate = (time.time() - t0) / max(1, done - done0)
    print(f"{done}/{n} frames, {rate:.0f} s/frame, about {rate * (n - done) / 3600:.1f} h left", flush=True)

dst = ROOT / "out" / "mpeg" / f"00248={a.id:05d}={a.id:05d}={a.id:05d}.avi"
dst.parent.mkdir(parents=True, exist_ok=True)
subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", str(a.fps), "-start_number", "1", "-i", str(work / "f_%05d.png"),
                "-frames:v", str(n), "-c:v", "libx264", "-preset", "slow", "-crf", "17",
                "-pix_fmt", "yuv420p", "-profile:v", "high",
                "-g", str(2 * a.fps), "-f", "avi", str(dst)], check=True)
print(f"wrote {dst}")

"""The site demo's dreams: two short clips cut from real renders in C:\\ProgramData\\uDream\\Dreams.

  preview.mp4  loop 32625 (its last 4 s), then the edge 32625 -> 32623 begins (3 s)      7.0 s
  walk.mp4     loop 32939, the edge 32939 -> 32961, the start of loop 32961             12.3 s

Cropped to the demo's 1280 x 800 screen (16:10), H.264, 60 fps, no sound. Posters are their first frames.
Needs ffmpeg with libx264 on PATH. Run: python tools/make_demo_clips.py
"""
import subprocess
from pathlib import Path

DREAMS = Path(r"C:\ProgramData\uDream\Dreams")
OUT = Path(__file__).resolve().parent.parent / "docs" / "dreams"
CLIPS = {
    "preview": [("32625", "32625", 1.3333, 5.3333), ("32625", "32623", 0, 3.0)],
    "walk": [("32939", "32939", 0, 5.3333), ("32939", "32961", 0, 5.3333), ("32961", "32961", 0, 1.6)],
}
CRF = "27"


def clip(a, b):
    return next(DREAMS.glob(f"*={a}={b}.avi"))


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for name, parts in CLIPS.items():
        cmd, chain = ["ffmpeg", "-v", "error", "-y"], []
        for i, (a, b, t0, t1) in enumerate(parts):
            cmd += ["-i", str(clip(a, b))]
            chain.append(f"[{i}:v]trim=start={t0}:end={t1},setpts=PTS-STARTPTS[v{i}]")
        joined = "".join(f"[v{i}]" for i in range(len(parts)))
        graph = ";".join(chain) + f";{joined}concat=n={len(parts)}:v=1:a=0,scale=-2:800:flags=lanczos,crop=1280:800[out]"
        mp4 = OUT / f"{name}.mp4"
        subprocess.run(cmd + ["-filter_complex", graph, "-map", "[out]", "-c:v", "libx264", "-preset", "slow",
                              "-crf", CRF, "-profile:v", "high", "-pix_fmt", "yuv420p", "-r", "60",
                              "-movflags", "+faststart", "-an", str(mp4)], check=True)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(mp4), "-frames:v", "1", "-q:v", "4",
                        str(OUT / f"{name}.jpg")], check=True)
        print(f"{mp4.name}: {mp4.stat().st_size / 2**20:.1f} MB")


if __name__ == "__main__":
    main()

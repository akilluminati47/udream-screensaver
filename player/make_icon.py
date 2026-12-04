"""Build src\\app.ico from icon\\udream.svg (rendered by headless Edge or Chrome), PNG entries 16-256 px.

Usage: python make_icon.py [--svg-only]   (writes icon\\udream.svg first; needs fontTools, OpenCV, Pillow)
Also writes icon\\udream-512.png for pages and posts.
"""
import struct, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image

HERE = Path(__file__).parent
sys.path.insert(0, str(HERE / "icon"))
import make_svg  # noqa: E402

SIZES = [256, 64, 48, 40, 32, 24, 20, 16]
BROWSERS = [r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Google\Chrome\Application\chrome.exe"]


def render(svg: Path, px: int, out: Path):
    """Screenshot the SVG at px x px with a transparent background (a throwaway browser profile)."""
    exe = next(b for b in BROWSERS if Path(b).exists())
    with tempfile.TemporaryDirectory() as prof:
        subprocess.run([exe, "--headless=new", "--disable-gpu", "--no-first-run", "--hide-scrollbars",
                        f"--user-data-dir={prof}", f"--force-device-scale-factor={px / 512}",
                        "--window-size=512,512", "--default-background-color=00000000",
                        f"--screenshot={out}", svg.resolve().as_uri()],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return Image.open(out).convert("RGBA")


def shrink(im: Image.Image, s: int) -> Image.Image:
    return im.convert("RGBa").resize((s, s), Image.LANCZOS).convert("RGBA")   # premultiplied, no dark fringes


def main():
    svg = HERE / "icon" / "udream.svg"
    svg.write_text(make_svg.svg(), encoding="utf-8")
    print(svg)
    if "--svg-only" in sys.argv:
        return
    with tempfile.TemporaryDirectory() as tmp:
        big = render(svg, 1024, Path(tmp) / "big.png")
    shrink(big, 512).save(HERE / "icon" / "udream-512.png")
    pngs = []
    for s in SIZES:
        tmp = HERE / "icon" / f".{s}.png"
        shrink(big, s).save(tmp, optimize=True)
        pngs.append(tmp.read_bytes())
        tmp.unlink()
    head = struct.pack("<HHH", 0, 1, len(SIZES))
    offset = len(head) + 16 * len(SIZES)
    entries = b""
    for s, data in zip(SIZES, pngs):
        entries += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    out = HERE / "src" / "app.ico"
    out.write_bytes(head + entries + b"".join(pngs))
    print(f"{out} ({out.stat().st_size // 1024} KB, {len(SIZES)} sizes)")


if __name__ == "__main__":
    main()

"""Builds the parts of the project page (docs/) that come from the app:

    docs/fonts.css               the Pixel font inlined as a data: URL (OFL-1.1, fonts/)
    docs/icon.png                the static icon (the title)
    docs/gpu-card.png, gpu-fan1.png, gpu-fan2.png
                                 the big GPU in layers, so the page can spin the fans (site.js); their places are
                                 written into index.html between /* gpu */ marks
    docs/og.png, og.gif          link previews (the GIF: the fans spin up and coast to a stop)
    docs/favicon.ico, apple-touch-icon.png
    docs/download/uDream-Setup.exe   from dist/ (python build_release.py first)
    and in index.html: the version, and Discord's component embed

    python make_site.py          (headless Edge or Chrome draws the SVG layers and the card)
"""
import base64
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from urllib.parse import quote

from PIL import Image

HERE = Path(__file__).resolve().parent
DOCS = HERE / "docs"
sys.path.insert(0, str(HERE / "player"))
sys.path.insert(0, str(HERE / "player" / "icon"))
import make_icon  # noqa: E402  (render: the SVG through the browser)
import make_svg  # noqa: E402   (FANS, HOLE: the fans' centres and size)

SITE = "https://udream-screensaver.pages.dev/"
GITHUB = "https://github.com/akilluminati47/udream-screensaver"
GITLAB = "https://gitlab.com/akilluminati247/udream-screensaver"
SCALE = 2   # layers at twice the SVG's 512 units


def version():
    return re.search(r'VALUE "FileVersion", "([\d.]+)"', (HERE / "player" / "src" / "app.rc").read_text()).group(1)


# ---------------------------------------------------------------- the GPU in layers

def layer_svg(svg, keep):
    """The icon with only the card (keep=None) or only one fan (keep="fan1"/"fan2") showing."""
    rule = ".fan{display:none}" if keep is None else f"svg>:not(defs):not(#{keep}){{display:none}}"
    return svg.replace("<defs>", f"<style>{rule}</style>\n  <defs>", 1)


def gpu_layers():
    svg = (HERE / "player" / "icon" / "udream.svg").read_text(encoding="utf-8")
    px = 512 * SCALE
    tmp = Path(tempfile.mkdtemp(prefix="udream-site-"))
    try:
        ims = {}
        for keep in (None, "fan1", "fan2"):
            f = tmp / f"{keep or 'card'}.svg"
            f.write_text(layer_svg(svg, keep), encoding="utf-8")
            ims[keep or "card"] = make_icon.render(f, px, tmp / f"{keep or 'card'}.png").copy()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    x0, y0, x1, y1 = ims["card"].getbbox()
    pad = 2 * SCALE
    box = (x0 - pad, y0 - pad, x1 + pad, y1 + pad)
    card = ims["card"].crop(box)
    card.save(DOCS / "gpu-card.png", optimize=True)
    css, fans = [], []
    for i, (cx, cy) in enumerate(make_svg.FANS, 1):
        im = ims[f"fan{i}"]
        bx = im.getbbox()
        c = (cx * SCALE, cy * SCALE)
        # the square's inner circle must hold every blade at any turn: radius = the farthest bbox corner
        r = math.ceil(max(math.hypot(x - c[0], y - c[1]) for x in (bx[0], bx[2]) for y in (bx[1], bx[3]))) + SCALE
        sq = im.crop((round(c[0] - r), round(c[1] - r), round(c[0] + r), round(c[1] + r)))
        sq.save(DOCS / f"gpu-fan{i}.png", optimize=True)
        fans.append((sq, (round(c[0] - r) - box[0], round(c[1] - r) - box[1])))
        w, h = box[2] - box[0], box[3] - box[1]
        css.append(f"#fan{i} {{ left: {100 * (c[0] - r - box[0]) / w:.3f}%; top: {100 * (c[1] - r - box[1]) / h:.3f}%; "
                   f"width: {100 * 2 * r / w:.3f}%; }}")
        # the small icon by the name: the same layers on the whole icon square, so it looks like icon.png
        css.append(f".mini .f{i} {{ left: {100 * (c[0] - r) / px:.3f}%; top: {100 * (c[1] - r) / px:.3f}%; "
                   f"width: {100 * 2 * r / px:.3f}%; }}")
    css.append(f".gpu {{ aspect-ratio: {card.width} / {card.height}; }}")
    css.append(f".mini .card {{ left: {100 * box[0] / px:.3f}%; top: {100 * box[1] / px:.3f}%; "
               f"width: {100 * (box[2] - box[0]) / px:.3f}%; }}")
    page = (DOCS / "index.html").read_text(encoding="utf-8")
    new, n = re.subn(r"(/\* gpu \*/\n).*?(\n/\* /gpu \*/)", lambda m: m.group(1) + "\n".join(css) + m.group(2), page,
                     flags=re.S)
    if n != 1:
        raise SystemExit("make_site: the /* gpu */ marks are missing from docs/index.html")
    (DOCS / "index.html").write_text(new, encoding="utf-8", newline="\n")
    return card, fans


# ---------------------------------------------------------------- link previews

CARD = """<style>html, body { margin: 0; width: 1200px; height: 630px; overflow: hidden; }
.card { position: absolute; inset: 0; overflow: hidden; font-family: "Segoe UI", system-ui, sans-serif;
        background: linear-gradient(180deg, #c6f3df, #dcefff 62%, #eef8ff); }
.arc { position: absolute; left: -12%; right: -12%; bottom: -1px; height: 120px; background: #fff;
       border-radius: 50% 50% 0 0 / 100% 100% 0 0; }
.pitch { position: absolute; left: 84px; top: 74px; width: 640px; }
.brand { display: flex; align-items: center; gap: 18px; font: 400 40px/1 "Pixel", monospace; color: #0b4a82;
         -webkit-font-smoothing: none; white-space: nowrap; }
.brand img { width: 64px; height: 64px; }
.lead { margin: 52px 0 0; font-weight: 300; font-size: 82px; line-height: 1.02; letter-spacing: -0.02em; color: #0b4a82; }
.tag { margin: 30px 0 0; font-size: 30px; color: #52708a; }
</style><div class="card"><div class="arc"></div><div class="pitch">
<div class="brand"><img src="icon.png" alt="">uDREAM SCREENSAVER</div>
<p class="lead">Your screens, dreaming in HD.</p><p class="tag">Free screensaver for Windows.</p></div></div>"""
GPU_BOX = (700, 170, 470)   # the GPU's left, top and width on the card


def shoot(body, w, h):
    """An HTML body (relative to docs/, with fonts.css) drawn by headless Edge or Chrome."""
    tmp = Path(tempfile.mkdtemp(prefix="udream-card-"))
    try:
        page, png = tmp / "page.html", tmp / "page.png"
        page.write_text(f'<!doctype html><meta charset="utf-8"><base href="{DOCS.as_uri()}/">'
                        f'<link rel="stylesheet" href="fonts.css">' + body, encoding="utf-8")
        exe = next(b for b in make_icon.BROWSERS if Path(b).exists())
        subprocess.run([exe, "--headless=new", "--disable-gpu", "--no-first-run", f"--user-data-dir={tmp / 'p'}",
                        "--hide-scrollbars", "--force-device-scale-factor=1", f"--window-size={w},{h}",
                        "--allow-file-access-from-files", "--virtual-time-budget=5000", f"--screenshot={png}",
                        page.as_uri()], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=300)
        size, deadline = -1, time.time() + 120   # the renderer writes the file after the launcher returns
        while time.time() < deadline:
            now = png.stat().st_size if png.exists() else -1
            if now > 0 and now == size:
                break
            size = now
            time.sleep(0.5)
        im = Image.open(png).convert("RGB")
        im.load()
        return im.crop((0, 0, w, h))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def gpu_on(bg, card, fans, angle):
    """The card picture with the GPU on it, its fans turned by angle degrees."""
    x, y, w = GPU_BOX
    k = w / card.width
    out = bg.convert("RGBA")
    big = Image.new("RGBA", card.size)
    big.alpha_composite(card)
    for sq, (fx, fy) in fans:
        big.alpha_composite(sq.rotate(-angle, resample=Image.BICUBIC), (fx, fy))
    small = big.convert("RGBa").resize((w, round(card.height * k)), Image.LANCZOS).convert("RGBA")
    out.alpha_composite(small, (x, y))
    return out.convert("RGB")


def share_images(card, fans):
    bg = shoot(CARD, 1200, 630)
    gpu_on(bg, card, fans, 0).save(DOCS / "og.png", optimize=True)
    # GIF: two turns that ease out to a stop, then a still moment; frame 0 and the end match, so it loops clean
    fps, spin, turns = 25, 3.2, 2
    n = round(fps * spin)
    frames = [gpu_on(bg, card, fans, 360 * turns * (1 - (1 - i / n) ** 3)) for i in range(n)]
    pal = frames[0].quantize(colors=255, method=Image.Quantize.MEDIANCUT)
    q = [f.quantize(palette=pal, dither=Image.Dither.NONE) for f in frames]
    q[0].save(DOCS / "og.gif", save_all=True, append_images=q[1:] + [q[0]], loop=0, optimize=True,
              duration=[1000 // fps] * n + [1400], disposal=1)
    touch = Image.new("RGB", (180, 180))
    for yy in range(180):   # the sky
        t = yy / 179
        a, b = (0xc6, 0xf3, 0xdf), (0xee, 0xf8, 0xff)
        touch.paste(tuple(round(a[j] + (b[j] - a[j]) * t) for j in range(3)), (0, yy, 180, yy + 1))
    icon = Image.open(HERE / "player" / "icon" / "udream-512.png").convert("RGBa").resize((156, 156), Image.LANCZOS)
    touch = touch.convert("RGBA")
    touch.alpha_composite(icon.convert("RGBA"), (12, 12))
    touch.convert("RGB").save(DOCS / "apple-touch-icon.png", optimize=True)
    ico = Image.open(HERE / "player" / "src" / "app.ico")
    sizes = [(16, 16), (32, 32), (48, 48)]
    ico.ico.getimage((48, 48)).convert("RGBA").save(DOCS / "favicon.ico", format="ICO", sizes=sizes,
                                                    append_images=[ico.ico.getimage(s).convert("RGBA") for s in sizes[:2]])


# ---------------------------------------------------------------- page text from the app

def sync_version(page):
    v = version()
    for pattern in (r'("softwareVersion": ")[\d.]+(")', r'(<p class="ver">Version )[\d.]+(:)'):
        page, n = re.subn(pattern, lambda m: m.group(1) + v + m.group(2), page)
        if n != 1:
            raise SystemExit(f"make_site: version spot not found in docs/index.html: {pattern}")
    return page


def discord_embed(page):
    """Discord's Component Embed, inline in index.html (the Open Graph tags stay the fallback)."""
    from html import unescape
    gif = re.search(r'<meta property="og:image" content="([^"]+)">', page).group(1)
    alt = re.search(r'<meta property="og:image:alt" content="([^"]+)">', page).group(1)
    facts = re.search(r'<dl class="facts">(.*?)</dl>', page, re.S).group(1)
    lines = [f"- **{unescape(t)}.** {unescape(d)}" for t, d in re.findall(r"<dt>(.*?)</dt><dd>(.*?)</dd>", facts)]
    button = lambda label, url: {"type": 2, "style": 5, "label": label, "url": url}
    payload = {"component": {"type": 17, "accent_color": 0x44AAFF, "components": [
        {"type": 10, "content": f"# [uDream Screensaver]({SITE})"},
        {"type": 10, "content": "Your screens, dreaming in HD. Free screensaver for Windows."},
        {"type": 12, "items": [{"media": {"url": gif}, "description": alt.split(": ", 1)[-1]}]},
        {"type": 10, "content": "# What it is"},
        {"type": 10, "content": "\n".join(lines)},
        {"type": 1, "components": [
            button("Download for Windows", SITE + "download/uDream-Setup.exe"),
            button("Website", SITE),
            button("GitHub", GITHUB),
            button("GitLab", GITLAB),
            button("Links", "https://links.akilluminati47.pages.dev")]},
        {"type": 10, "content": f"Version {version()}."},
    ]}}
    text = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    if len(text.encode("utf-8")) > 3000:
        raise SystemExit(f"make_site: the Discord embed is {len(text.encode())} bytes; Discord's limit is 3000")
    page, n = re.subn(r'(<script id="discord:component-embed" type="application/json">).*?(</script>)',
                      lambda m: m.group(1) + text + m.group(2), page, flags=re.S)
    if n != 1:
        raise SystemExit("make_site: the Discord embed's script tag is missing from docs/index.html")
    print(f"Discord embed: {len(text.encode('utf-8'))} bytes")
    return page


def main():
    with open(DOCS / "fonts.css", "w", encoding="utf-8", newline="\n") as f:
        f.write("/* made by make_site.py: the font inlined, so it loads from file:// too (OFL-1.1, fonts/) */\n")
        data = base64.b64encode((HERE / "fonts" / "pixel.ttf").read_bytes()).decode()
        f.write(f'@font-face {{ font-family: "Pixel"; src: url("data:font/ttf;base64,{data}") format("truetype"); '
                "font-display: swap; }\n")
    Image.open(HERE / "player" / "icon" / "udream-512.png").convert("RGBa").resize((256, 256), Image.LANCZOS) \
        .convert("RGBA").save(DOCS / "icon.png", optimize=True)
    card, fans = gpu_layers()
    share_images(card, fans)
    page = (DOCS / "index.html").read_text(encoding="utf-8")
    page = discord_embed(sync_version(page))
    (DOCS / "index.html").write_text(page, encoding="utf-8", newline="\n")
    setup = HERE / "dist" / "uDream-Setup.exe"
    if setup.exists():
        (DOCS / "download").mkdir(exist_ok=True)
        shutil.copy2(setup, DOCS / "download" / setup.name)
    else:
        print("no dist/uDream-Setup.exe yet: python build_release.py")
    for name in ("fonts.css", "icon.png", "gpu-card.png", "gpu-fan1.png", "gpu-fan2.png", "og.png", "og.gif",
                 "apple-touch-icon.png", "favicon.ico", "download/uDream-Setup.exe"):
        p = DOCS / name
        if p.exists():
            print(f"docs/{name}: {p.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()

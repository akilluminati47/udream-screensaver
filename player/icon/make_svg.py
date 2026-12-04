"""Write icon\\udream.svg: the PC Games folder's GPU (Pictures\\New Icons\\gpu.ico) redrawn clean in tie-dye.

Fan holes and the hub stay see-through, as in the original. Each fan's blades are a group (class "fan") so the
site can spin them about the fan's centre.

Usage: python make_svg.py   (needs OpenCV and Pillow, both in the user site-packages)
"""
import math, os, random
from pathlib import Path

HERE = Path(__file__).parent
SOURCE = Path(os.environ["USERPROFILE"]) / "Pictures" / "New Icons" / "gpu.ico"   # the PC Games folder's icon
INK = "#14061f"           # outline
PARENTS = ("#3DDC84", "#44AAFF")   # the two shades of the uAndroid Webcam icon: Android green, camera blue


def mix(t, white=0.0):
    """A dye from the parents: t = 0 green .. 1 blue, then lightened toward white."""
    a, b = (tuple(int(h[i:i + 2], 16) for i in (1, 3, 5)) for h in PARENTS)
    return "#" + "".join(f"{round((x + (y - x) * t) * (1 - white) + 255 * white):02x}" for x, y in zip(a, b))


# Bands: the parents, their blends and light tints of them, neighbours apart so every band reads crisp.
DYES = [mix(0), mix(1), mix(0.5), mix(0, 0.3), mix(1), mix(0.25), mix(1, 0.3), mix(0.75)]

# Geometry measured from gpu.ico (512 x 512 units, pixel edges).
FANS = [(195.5, 252.5), (375.5, 252.5)]
HOLE = 83.5
SPIRAL = (285.5, 252.5)   # tie-dye centre (middle of the card)


def f(v):
    return f"{v:.2f}".rstrip("0").rstrip(".")


def pt(p):
    return f"{f(p[0])} {f(p[1])}"


def polar(c, r, deg):
    a = math.radians(deg)
    return c[0] + r * math.cos(a), c[1] + r * math.sin(a)


def circle(c, r):
    x, y = c
    return f"M{f(x - r)} {f(y)}A{f(r)} {f(r)} 0 1 0 {f(x + r)} {f(y)}A{f(r)} {f(r)} 0 1 0 {f(x - r)} {f(y)}Z"


def rrect(x0, y0, x1, y1, r):
    return (f"M{x0 + r} {y0}H{x1 - r}A{r} {r} 0 0 1 {x1} {y0 + r}V{y1 - r}A{r} {r} 0 0 1 {x1 - r} {y1}"
            f"H{x0 + r}A{r} {r} 0 0 1 {x0} {y1 - r}V{y0 + r}A{r} {r} 0 0 1 {x0 + r} {y0}Z")


def body():
    """Card with square left side and rounded right corners; fan holes cut out (evenodd)."""
    x0, y0, x1, y1, r = 72, 145, 486, 359, 20
    d = f"M{x0} {y0}H{x1 - r}A{r} {r} 0 0 1 {x1} {y0 + r}V{y1 - r}A{r} {r} 0 0 1 {x1 - r} {y1}H{x0}Z"
    return d + "".join(circle(c, HOLE) for c in FANS)


def bracket():
    plate = "M31.5 121H65V384H56V130H31.5A4.5 4.5 0 0 1 31.5 121Z"
    return plate + rrect(36, 176, 49, 237, 3) + rrect(36, 267, 49, 329, 3)


def connectors():
    return rrect(105, 366, 282, 391, 3) + rrect(292, 366, 335, 391, 3)


def smooth_path(pts):
    """Closed Catmull-Rom curve through pts, as cubic Beziers."""
    n = len(pts)
    d = f"M{pt(pts[0])}"
    for i in range(n):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[(i + 1) % n], pts[(i + 2) % n]
        c1 = (p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6)
        c2 = (p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6)
        d += f"C{pt(c1)} {pt(c2)} {pt(p2)}"
    return d + "Z"


_FAN = None


def fan_outline():
    """Blades + hub ring from the left fan of gpu.ico, made six-fold symmetric and smooth.

    Returns (outer, hub_hole) point lists relative to the fan centre."""
    global _FAN
    if _FAN is None:
        import cv2, numpy as np
        from PIL import Image
        im = Image.open(SOURCE)
        im.size = max(im.info["sizes"])
        im.load()
        alpha = np.array(im.convert("RGBA"))[..., 3].astype(np.float32) / 255
        k = 8
        big = cv2.resize(alpha, None, fx=k, fy=k, interpolation=cv2.INTER_CUBIC)
        cx, cy = FANS[0][0] * k - 0.5, FANS[0][1] * k - 0.5          # pixel-index centre
        yy, xx = np.mgrid[0:big.shape[0], 0:big.shape[1]]
        inside = np.hypot(xx - cx, yy - cy) < (HOLE - 9) * k
        blade = np.where(inside, (big > 0.5).astype(np.float32), 0)
        avg = sum(cv2.warpAffine(blade, cv2.getRotationMatrix2D((cx, cy), 60 * i, 1), blade.shape[::-1],
                                 flags=cv2.INTER_LINEAR) for i in range(6)) / 6
        avg = cv2.GaussianBlur(avg, (0, 0), 0.9 * k)
        bw = (avg > 0.5).astype(np.uint8) * 255
        contours, _ = cv2.findContours(bw, cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
        out = []
        for cnt in sorted(contours, key=cv2.contourArea, reverse=True)[:2]:
            cnt = cv2.approxPolyDP(cnt, 0.12 * k, True)[:, 0, :]
            out.append([((x - cx) / k, (y - cy) / k) for x, y in cnt])
        _FAN = out
    return _FAN


def blades(c):
    return "".join(smooth_path([(x + c[0], y + c[1]) for x, y in ring]) for ring in fan_outline())


def spiral_arms(n=16, twist=330.0, reach=340.0, steps=90):
    """Spiral arms around SPIRAL like a folded, dyed shirt: bands of uneven width, and white crinkles
    where the folds kept the dye out (both bled by the "bleed" filter)."""
    rnd = random.Random(47)
    widths = [1 + rnd.uniform(-0.4, 0.4) for _ in range(n)]
    starts, a = [], rnd.uniform(0, 360)
    for w in widths:
        starts.append(a)
        a += 360 * w / sum(widths)
    starts.append(starts[0] + 360)

    def edge(a):
        return [polar(SPIRAL, reach * t / steps, a + twist * t / steps) for t in range(steps + 1)]

    arms, folds = [], []
    for i in range(n):
        e0, e1 = edge(starts[i]), edge(starts[i + 1])
        arms.append((DYES[i % len(DYES)], "M" + "L".join(pt(p) for p in e0 + e1[::-1]) + "Z"))
        if rnd.random() < 0.75:
            folds.append(("M" + "L".join(pt(p) for p in e0[5:]), 2.5 + rnd.uniform(0, 4.5)))
    return arms, folds


def svg():
    arms, folds = spiral_arms()
    dye = "\n".join(f'      <path fill="{c}" d="{d}"/>' for c, d in arms)
    fold = "\n".join(f'        <path d="{d}" stroke-width="{f(w)}"/>' for d, w in folds)
    card = body() + bracket() + connectors()
    fans = []
    for i, c in enumerate(FANS):
        d = blades(c)
        fans.append(f"""  <g class="fan" id="fan{i + 1}" style="transform-origin:{f(c[0])}px {f(c[1])}px">
    <clipPath id="blades{i + 1}"><path clip-rule="evenodd" d="{d}"/></clipPath>
    <use href="#tiedye" clip-path="url(#blades{i + 1})"/>
    <path fill="none" fill-rule="evenodd" stroke="{INK}" stroke-width="4" stroke-linejoin="round" d="{d}"/>
  </g>""")
    fans = "\n".join(fans)
    return f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" width="512" height="512">
  <title>uDream Screensaver</title>
  <!-- The GPU from the PC Games folder icon, redrawn in tie-dye. -->
  <defs>
    <filter id="bleed" x="-15%" y="-15%" width="130%" height="130%" color-interpolation-filters="sRGB">
      <feTurbulence type="fractalNoise" baseFrequency="0.016 0.024" numOctaves="2" seed="7" result="n"/>
      <feDisplacementMap in="SourceGraphic" in2="n" scale="30" xChannelSelector="R" yChannelSelector="G" result="d"/>
      <feGaussianBlur in="d" stdDeviation="1"/>
    </filter>
    <g id="tiedye" filter="url(#bleed)">
{dye}
      <g fill="none" stroke="#ffffff" stroke-opacity="0.85" stroke-linecap="round">
{fold}
      </g>
    </g>
    <clipPath id="card"><path clip-rule="evenodd" d="{card}"/></clipPath>
  </defs>
  <use href="#tiedye" clip-path="url(#card)"/>
  <path fill="none" fill-rule="evenodd" stroke="{INK}" stroke-width="5" stroke-linejoin="round" d="{card}"/>
{fans}
</svg>
"""


if __name__ == "__main__":
    out = HERE / "udream.svg"
    out.write_text(svg(), encoding="utf-8")
    print(out)

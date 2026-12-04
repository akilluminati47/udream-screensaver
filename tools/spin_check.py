"""Rebuild loop frames the way the sheep server did (flam3 sheep_loop), for checking against the original video.

Writes a <pick> file holding frames f-1, f, f+1 for each requested frame, so flam3-animate gets the same motion blur.
Usage: python -I spin_check.py <loop.flam3> <out.flam3> <nframes> <sign:+1|-1> <frame> [<frame> ...]
Only for loops without <motion> elements (those need flam3's apply_motion_parameters too).
"""
import math, re, sys

src, dst, n, sign = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4])
frames = [int(f) for f in sys.argv[5:]]
x = open(src, encoding="utf-8").read()
if "<motion" in x:
    sys.exit("has <motion> elements: pick another sheep")
flame = re.search(r"<flame .*?</flame>", x, re.S).group(0)
flame = re.sub(r"<edit.*</edit>\s*", "", flame, flags=re.S)  # edits nest, so strip first <edit to last </edit>


def spin(blend):
    phi = sign * blend * 2 * math.pi
    cs, sn = math.cos(phi), math.sin(phi)

    def rot(m):
        tag = m.group(0)
        am = re.search(r'animate="([^"]+)"', tag)
        if am and float(am.group(1)) == 0:
            return tag
        c = [float(v) for v in re.search(r'coefs="([^"]+)"', tag).group(1).split()]
        c00, c01, c10, c11 = c[0], c[1], c[2], c[3]
        # flam3_rotate: U = mult_matrix(r, T), r = [[cos, sin], [-sin, cos]] in flam3's [i][j] layout
        new = [cs * c00 - sn * c01, sn * c00 + cs * c01, cs * c10 - sn * c11, sn * c10 + cs * c11, c[4], c[5]]
        return re.sub(r'coefs="[^"]+"', 'coefs="' + " ".join(f"{v:.9g}" for v in new) + '"', tag)

    # rotate normal xforms only; flam3 never rotates the final xform
    return re.sub(r"<xform [^>]*>", rot, flame)


out = ["<pick>"]
for f in frames:
    for t in (f - 1, f, f + 1):
        g = spin(t / n)
        out.append(re.sub(r'time="[^"]*"', f'time="{t}"', g, count=1))
out.append("</pick>")
open(dst, "w", encoding="utf-8").write("\n".join(out))
print(f"wrote {len(frames) * 3} flames")

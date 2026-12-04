"""Check each downloaded genome against its clip name (gen=id=first=last).

Usage: python -I check_genomes.py <content.zip> <genome_dir>
"""
import re, sys, zipfile
from collections import Counter
from pathlib import Path

zip_path, gdir = sys.argv[1], Path(sys.argv[2])
pat = re.compile(r"(\d+)=(\d+)=(\d+)=(\d+)\.avi$")
with zipfile.ZipFile(zip_path) as z:
    clips = sorted({tuple(int(g) for g in m.groups()) for n in z.namelist() if (m := pat.search(n))})

problems, sizes, frames, variations = [], Counter(), Counter(), Counter()
total = 0
loops = {c[1] for c in clips if c[2] == c[3]}
orphan_edges = 0
for gen, sid, first, last in clips:
    f = gdir / f"{sid}.flam3"
    x = f.read_text(encoding="utf-8", errors="replace")
    total += f.stat().st_size
    tags = re.findall(r"<flame [^>]*>", x)
    names = [re.search(r'name="electricsheep\.\d+\.(\d+)"', t) for t in tags]
    names = [int(n.group(1)) if n else None for n in names]
    times = [float(re.search(r'time="([^"]+)"', t).group(1)) for t in tags]
    for t in tags:
        sizes[re.search(r'size="([^"]+)"', t).group(1)] += 1
    std = {"weight", "color", "color_speed", "animate", "coefs", "post", "opacity",
           "symmetry", "var_color", "chaos", "name", "plotmode", "motion_frequency", "motion_function"}
    for v in re.findall(r'<(?:xform|finalxform) ([^>]*)>', x):
        keys = set(re.findall(r'([a-z0-9_]+)="', v)) - std
        # a parameter is "<variation>_<param>" where the variation is also on this xform
        for k in keys:
            if not any(k != o and k.startswith(o + "_") for o in keys):
                variations[k] += 1
    if first == last:
        ok = len(tags) == 1 and names == [sid]
    else:
        ok = len(tags) == 2 and names == [first, last] and times[0] == 0
        if ok:
            frames[times[1] - times[0]] += 1
        if first not in loops or last not in loops:
            orphan_edges += 1
    if not ok:
        problems.append(f"{gen}={sid}={first}={last}: {len(tags)} flames, names {names}, times {times}")

print(f"{len(clips)} genomes, {total/1e6:.1f} MB, {len(loops)} loops, {len(clips)-len(loops)} edges")
print("sizes:", dict(sizes))
print("edge lengths (frames):", dict(frames))
print(f"edges whose start or end loop isn't in the collection: {orphan_edges}")
print(f"{len(variations)} variation types, most used:", ", ".join(f"{k} {n}" for k, n in variations.most_common(12)))
print(f"{len(problems)} problems")
for p in problems[:20]:
    print("  ", p)

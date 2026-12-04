"""Download the flam3 genome of every sheep clip in content.zip.

Anonymous plain GETs only: no nickname, id or password is ever sent.
Usage: python -I fetch_genomes.py <content.zip> <out_dir>
"""
import re, sys, time, zipfile, urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

URL = "http://v3d0.sheepserver.net/gen/{gen}/{id}/spex"
UA = {"User-Agent": "Mozilla/5.0"}

def clips(zip_path):
    pat = re.compile(r"(\d+)=(\d+)=(\d+)=(\d+)\.avi$")
    out = []
    with zipfile.ZipFile(zip_path) as z:
        for n in z.namelist():
            m = pat.search(n)
            if m:
                out.append(tuple(int(g) for g in m.groups()))
    return sorted(set(out), key=lambda c: c[1])

def fetch(gen, sid, dst):
    if dst.exists() and dst.stat().st_size > 0:
        return "skip"
    for attempt in range(4):
        try:
            req = urllib.request.Request(URL.format(gen=gen, id=sid), headers=UA)
            with urllib.request.urlopen(req, timeout=30) as r:
                data = r.read()
            if not data.lstrip().startswith(b"<flame") or b"</flame>" not in data:
                return f"bad body ({len(data)} bytes)"
            dst.write_bytes(data)
            return "ok"
        except Exception as e:
            err = str(e)
            time.sleep(2 * (attempt + 1))
    return f"error: {err}"

def main():
    zip_path, out = sys.argv[1], Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    cs = clips(zip_path)
    print(f"{len(cs)} clips")
    def job(c):
        gen, sid, first, last = c
        return c, fetch(gen, sid, out / f"{sid}.flam3")
    fails = []
    with ThreadPoolExecutor(4) as ex:
        for i, (c, res) in enumerate(ex.map(job, cs), 1):
            if res not in ("ok", "skip"):
                fails.append((c, res))
            if i % 100 == 0:
                print(f"{i}/{len(cs)}", flush=True)
    print(f"done, {len(fails)} failed")
    for c, res in fails:
        print("FAIL", "=".join(map(str, c)), res)

if __name__ == "__main__":
    main()

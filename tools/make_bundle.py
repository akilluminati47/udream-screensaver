r"""The render tools uDream installs, so Start works with nothing else installed: build\render\

  sheephd.py, render-batch.cmd, config.json   the render (tools\)
  python\        a private Python from this PC's install (C:\Python314), stdlib trimmed to what sheephd.py imports
  fractorium\    EmberAnimate + EmberGenome and the DLLs they load, from C:\Program Files\Fractorium
  ffmpeg.exe     the small FFmpeg from tools\ffmpeg\build.sh (or UDREAM_FFMPEG)
  licenses\      their license texts

py -3 tools\make_bundle.py [--no-ffmpeg]
"""
import json, os, py_compile, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
TOOLS = HERE / "tools"
OUT = HERE / "build" / "render"
PY = Path(os.environ.get("UDREAM_PYTHON") or r"C:\Python314")
FRACT = Path(os.environ.get("UDREAM_FRACTORIUM") or r"C:\Program Files\Fractorium")
FFMPEG = Path(os.environ.get("UDREAM_FFMPEG") or TOOLS / "ffmpeg" / "out" / "ffmpeg.exe")
MSYS = Path(r"C:\msys64\usr\share")
GPL2 = MSYS / "doc" / "xz" / "COPYING.GPLv2"
GPL3 = MSYS / "doc" / "pv" / "COPYING"

# What EmberAnimate and EmberGenome load (dumpbin /dependents, followed to the end), and the palettes they read.
FRACTORIUM = ["EmberAnimate.exe", "EmberGenome.exe", "Ember.dll", "EmberCL.dll", "Iex-3_4.dll", "IlmThread-3_4.dll",
              "Imath-3_2.dll", "OpenEXR-3_4.dll", "OpenEXRCore-3_4.dll", "openjph.0.24.dll", "libxml2.dll",
              "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll", "flam3-palettes.xml"]
PY_FILES = ["python.exe", "python3.dll", "vcruntime140.dll", "vcruntime140_1.dll"]
PY_DLLS = ["_ctypes.pyd", "libffi-8.dll"]   # ctypes: the full-screen check

NOTICES = """Libraries EmberAnimate loads (beside it in fractorium\\)

OpenEXR, Imath (BSD-3-Clause): Copyright Contributors to the OpenEXR Project. https://openexr.com
OpenJPH (BSD-2-Clause): Copyright (c) 2019, Aous Naman; Kakadu Software Pty Ltd; The University of New South Wales.
  https://github.com/aous72/OpenJPH
libxml2 (MIT): Copyright (C) The Libxml2 Contributors; Daniel Veillard. https://gitlab.gnome.org/GNOME/libxml2
Microsoft Visual C++ runtime (msvcp140, vcruntime140): redistributed under the Visual Studio license.

BSD-3-Clause (BSD-2-Clause is the same without clause 3)

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:
1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
   following disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
   products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

MIT

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright notice and
this permission notice shall be included in all copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED.
"""

SOURCES = """Where the source is

Fractorium 26.26.10.1 (GPL-3.0, licenses\\GPL-3.0.txt): https://github.com/mfeemster/fractorium
FFmpeg 8.1.1 with x264 (GPL-2.0 or later, licenses\\GPL-2.0.txt): https://ffmpeg.org/releases/ffmpeg-8.1.1.tar.xz
  and https://code.videolan.org/videolan/x264; how ffmpeg.exe was built: tools/ffmpeg/build.sh in
  https://github.com/akilluminati47/udream-screensaver
Python 3.14.3 (PSF License, licenses\\Python.txt): https://www.python.org/downloads/source/
"""


def die(msg):
    sys.exit(f"make_bundle: {msg}")


TRACE = r"""
import contextlib, io, json, subprocess, sys, tempfile, traceback
sys.argv = ["sheephd.py", "list"]
sys.path.insert(0, TOOLS)
import sheephd
with contextlib.redirect_stdout(io.StringIO()):
    sheephd.main()                                   # genomes, clips, the out folder
sheephd.fullscreen_app()                             # ctypes: the full-screen check
sheephd.whole_png(sheephd.__file__)
subprocess.run(["cmd", "/c", "ver"], capture_output=True, text=True)
with tempfile.TemporaryDirectory() as t:
    sheephd.run_watched(["cmd", "/c", "ver"], sheephd.Path(t) / "log", pausable=False)
    import csv
    with open(sheephd.Path(t) / "x.csv", "a", newline="", encoding="utf-8") as f:
        csv.writer(f).writerow(["a", 1])
try:
    raise RuntimeError("x")
except RuntimeError:
    traceback.format_exc()
print(json.dumps([getattr(m, "__file__", None) for m in list(sys.modules.values())]))
"""


def stdlib_modules():
    """Every stdlib module sheephd.py loads, found by running its paths with the real Python, as source paths.
    Whole packages: C code imports some modules (ctypes._layout), and start-up needs every codec Windows might
    name (encodings: the console's, the locale's)."""
    lib = (PY / "Lib").resolve()
    r = subprocess.run([str(PY / "python.exe"), "-I", "-c", TRACE.replace("TOOLS", repr(str(TOOLS)))],
                       capture_output=True, text=True)
    if r.returncode:
        die(f"trace failed:\n{r.stderr[-2000:]}")
    used = {Path(f).resolve() for f in json.loads(r.stdout.strip().splitlines()[-1]) if f}
    used = {p for p in used if p.suffix == ".py" and lib in p.parents and "site-packages" not in p.parts}
    pkgs = {p.parent for p in used if p.name == "__init__.py"} | {lib / "encodings"}
    for d in pkgs:
        used |= {p.resolve() for p in d.glob("*.py")}
    return sorted(used)


def python():
    d = OUT / "python"
    d.mkdir(parents=True)
    ver = f"python{sys.version_info.major}{sys.version_info.minor}"
    if not (PY / f"{ver}.dll").exists():
        die(f"{PY} isn't Python {sys.version_info.major}.{sys.version_info.minor}: run this with that Python")
    for n in PY_FILES + [f"{ver}.dll"]:
        shutil.copy2(PY / n, d / n)
    for n in PY_DLLS:
        shutil.copy2(PY / "DLLs" / n, d / n)
    mods = stdlib_modules()
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(d / f"{ver}.zip", "w", zipfile.ZIP_STORED) as z:
        lib = (PY / "Lib").resolve()
        for src in mods:
            rel = src.relative_to(lib).with_suffix(".pyc")
            pyc = Path(tmp) / "m.pyc"
            py_compile.compile(str(src), cfile=str(pyc), dfile=str(rel.with_suffix(".py")), doraise=True,
                               invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH)
            z.write(pyc, rel.as_posix())
    # The ._pth file makes it a private Python: only these paths, no registry, no environment, no site-packages.
    (d / f"{ver}._pth").write_text(f"{ver}.zip\n.\n", encoding="ascii")
    print(f"python: {len(mods)} stdlib modules")


def fractorium():
    d = OUT / "fractorium"
    d.mkdir(parents=True)
    for n in FRACTORIUM:
        if not (FRACT / n).exists():
            die(f"no {FRACT / n}")
        shutil.copy2(FRACT / n, d / n)
        os.chmod(d / n, 0o666)   # Program Files copies are read-only


def licenses():
    d = OUT / "licenses"
    d.mkdir(parents=True)
    for src, n in ((GPL3, "GPL-3.0.txt"), (GPL2, "GPL-2.0.txt"), (PY / "LICENSE.txt", "Python.txt")):
        if not src.exists():
            die(f"no {src}")
        shutil.copy2(src, d / n)
    (d / "NOTICES.txt").write_text(NOTICES, encoding="utf-8")
    (d / "SOURCES.txt").write_text(SOURCES, encoding="utf-8")


def main():
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    for n in ("sheephd.py", "render-batch.cmd", "config.json"):
        shutil.copy2(TOOLS / n, OUT / n)
    python()
    fractorium()
    licenses()
    if FFMPEG.exists():
        shutil.copy2(FFMPEG, OUT / "ffmpeg.exe")
        if (FFMPEG.parent / "VERSIONS.txt").exists():   # build.sh: the exact FFmpeg and x264 sources
            shutil.copy2(FFMPEG.parent / "VERSIONS.txt", OUT / "licenses" / "FFmpeg-build.txt")
    elif "--no-ffmpeg" not in sys.argv:
        die(f"no {FFMPEG}: build it with tools\\ffmpeg\\build.sh (or set UDREAM_FFMPEG)")
    size = sum(p.stat().st_size for p in OUT.rglob("*") if p.is_file())
    print(f"{OUT}: {size / 2**20:.1f} MB")


if __name__ == "__main__":
    main()

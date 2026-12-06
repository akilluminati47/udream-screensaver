"""Builds the Windows download: dist/uDream-Setup.exe

    python build_release.py [--keep-bundle]

--keep-bundle: reuse build/render as it is, with only sheephd.py, render-batch.cmd and config.json copied in again
from tools/ (for a PC without what make_bundle.py packs: C:\\Python314, Fractorium, MSYS's license texts).

The player is built 64-bit (player/build.ps1 -Release), packed with the render tools (tools/make_bundle.py:
the render with its own Python, Fractorium and ffmpeg, so Start needs nothing else), the credits and the
flock's genomes into one LZMS blob (Windows' own Compression API) and appended to the small installer in
installer/ (Visual Studio Build Tools, tools/msvc-env.ps1). Genomes come from %ProgramData%\\uDream\\Render\\genomes
(or UDREAM_GENOMES) and install as data: only where a user has none yet.
"""
import ctypes
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
VERSION = re.search(r'VALUE "FileVersion", "([\d.]+)"', (HERE / "player" / "src" / "app.rc").read_text()).group(1)
WORK = HERE / "build" / "release"
DIST = HERE / "dist"
SETUP = DIST / "uDream-Setup.exe"
GENOMES = Path(os.environ.get("UDREAM_GENOMES") or Path(os.environ.get("ProgramData", r"C:\ProgramData")) /
               "uDream" / "Render" / "genomes")

SETUP_RC = """#include <windows.h>
1 ICON "{icon}"
VS_VERSION_INFO VERSIONINFO
FILEVERSION {v}
PRODUCTVERSION {v}
FILEOS VOS_NT_WINDOWS32
FILETYPE VFT_APP
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904B0"
    BEGIN
      VALUE "CompanyName", "akilluminati47"
      VALUE "FileDescription", "uDream Screensaver Setup"
      VALUE "FileVersion", "{ver}"
      VALUE "ProductName", "uDream Screensaver"
      VALUE "ProductVersion", "{ver}"
      VALUE "OriginalFilename", "uDream-Setup.exe"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
"""


def die(msg):
    sys.exit(f"build_release: {msg}")


def powershell(script):
    r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", script],
                       capture_output=True, text=True, cwd=HERE)
    if r.returncode:
        print(r.stdout[-3000:], r.stderr[-3000:])
        die("build step failed")
    return r.stdout


def lzms(data):
    """Compress with Windows' Compression API (cabinet.dll, COMPRESS_ALGORITHM_LZMS), as setup.cpp unpacks it."""
    cab = ctypes.WinDLL("cabinet", use_last_error=True)
    cab.CreateCompressor.argtypes = [ctypes.c_uint32, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
    cab.Compress.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t,
                             ctypes.POINTER(ctypes.c_size_t)]
    cab.CloseCompressor.argtypes = [ctypes.c_void_p]
    handle = ctypes.c_void_p()
    if not cab.CreateCompressor(5, None, ctypes.byref(handle)):
        die(f"CreateCompressor failed ({ctypes.get_last_error()})")
    try:
        need = ctypes.c_size_t()
        cab.Compress(handle, data, len(data), None, 0, ctypes.byref(need))
        out = ctypes.create_string_buffer(need.value)
        if not cab.Compress(handle, data, len(data), out, need.value, ctypes.byref(need)):
            die(f"Compress failed ({ctypes.get_last_error()})")
        return out.raw[:need.value]
    finally:
        cab.CloseCompressor(handle)


def payload():
    """(name, bytes) for every installed file; names under data/ go to %ProgramData%\\uDream."""
    files = [("uDream.exe", HERE / "player" / "build" / "release" / "uDream.scr"),
             ("LICENSE.txt", HERE / "LICENSE"),
             ("CREDITS.txt", HERE / "CREDITS.txt")]
    bundle = HERE / "build" / "render"   # tools/make_bundle.py: the render, Python, Fractorium, ffmpeg, licenses
    files += [(f"render/{f.relative_to(bundle).as_posix()}", f) for f in sorted(bundle.rglob("*")) if f.is_file()]
    genomes = sorted(GENOMES.glob("*.flam3"), key=lambda p: int(p.stem))
    if len(genomes) < 1000:
        die(f"only {len(genomes)} genomes in {GENOMES}")
    files += [(f"data/Render/genomes/{g.name}", g) for g in genomes]
    return [(n, p.read_bytes()) for n, p in files]


def pack(files):
    """The installer's blob: "UDRPACK1", then name length, UTF-8 name, size, bytes per file."""
    parts = [b"UDRPACK1"]
    for name, body in files:
        n = name.encode("utf-8")
        parts += [struct.pack("<I", len(n)), n, struct.pack("<Q", len(body)), body]
    raw = b"".join(parts)
    print(f"packing {len(files)} files, {len(raw) / 2**20:.1f} MB ...")
    return raw, lzms(raw)


def build_stub():
    """installer/setup.cpp -> build/release/setup.exe, 64-bit (System32 must not be redirected)."""
    v = ",".join(VERSION.split(".") + ["0"] * (4 - len(VERSION.split("."))))
    rc, res, header, stub = WORK / "setup.rc", WORK / "setup.res", WORK / "version.h", WORK / "setup.exe"
    rc.write_text(SETUP_RC.format(icon=str(HERE / "player" / "src" / "app.ico").replace("\\", "\\\\"), v=v, ver=VERSION))
    header.write_text(f'#define APP_VERSION L"{VERSION}"\n')
    src = HERE / "installer"
    powershell(f""". '{HERE / "tools" / "msvc-env.ps1"}' -Arch x64
rc /nologo /fo '{res}' '{rc}'; if ($LASTEXITCODE) {{ exit 1 }}
cl /nologo /utf-8 /O2 /EHsc /std:c++20 /W3 /WX /MT /DUNICODE /D_UNICODE /FI'{header}' '{src / "setup.cpp"}' '{res}' `
   /Fo'{WORK}\\\\' /Fe'{stub}' /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTUAC:NO /MANIFESTINPUT:'{src / "setup.manifest"}'
if ($LASTEXITCODE) {{ exit 1 }}""")
    return stub


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    DIST.mkdir(exist_ok=True)
    print(f"uDream {VERSION}: building the player ...")
    powershell(f"& '{HERE / 'player' / 'build.ps1'}' -Release")
    bundle = HERE / "build" / "render"
    if "--keep-bundle" in sys.argv:
        if not (bundle / "python" / "python.exe").exists() or not (bundle / "fractorium").is_dir():
            die(f"--keep-bundle: no complete bundle in {bundle} (run tools/make_bundle.py once)")
        print("render tools: the bundle in build/render, with the render's own files from tools/ ...")
        for n in ("sheephd.py", "render-batch.cmd", "config.json"):
            shutil.copy2(HERE / "tools" / n, bundle / n)
    else:
        print("bundling the render tools ...")
        subprocess.run([sys.executable, "-I", str(HERE / "tools" / "make_bundle.py")], check=True)
    raw, packed = pack(payload())
    stub = build_stub()
    head = stub.read_bytes()
    with open(SETUP, "wb") as f:
        f.write(head)
        f.write(packed)
        f.write(struct.pack("<QQQ", len(head), len(packed), len(raw)) + b"UDRSETUP")
    print(f"built {SETUP}: {SETUP.stat().st_size / 2**20:.1f} MB (installs {len(raw) / 2**20:.0f} MB)")


if __name__ == "__main__":
    main()

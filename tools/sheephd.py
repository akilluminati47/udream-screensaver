r"""uDream dreams: re-render Electric Sheep clips in HD from their flam3 genomes with Fractorium (GPU).

  python -I sheephd.py list                    clip counts
  python -I sheephd.py gpus                    OpenCL devices (set "device" in config.json)
  python -I sheephd.py render <id> [<id> ...]  render clips by sheep id
  python -I sheephd.py batch [--limit N]       render dreams until the goal (Render\GOAL) is reached:
                                               loops and the edges between them first, then the rest
  python -I sheephd.py check <id> <original.avi> [frames...]
                                               native-size frames vs the original video (SSIM)
  add --dry-run to print the Ember/ffmpeg commands without running them

How a clip is built (matches the sheep server, see NOTES.md):
  loop  frame f = spin(A, f/N)                       N = 160 * fps / 30
  edge  frame f = interpolate(A, B, smooth(f/N)) + spin(f/N)
  frame -1 = spin(A, (N-1)/N), the frame the player shows just before, for seamless motion blur.
  Times are shifted by +1 (Ember can't do negative times): file time t = clip frame t-1.

Everything lives in %ProgramData%\uDream: Dreams\ (the finished clips, which uDream plays) and Render\ (genomes,
work, status, logs). The tools: beside this file when uDream installed them (fractorium\, ffmpeg.exe, python\),
else Fractorium in Program Files and ffmpeg on PATH. Settings: CONFIG below, overridden by config.json beside this file, then by Render\config.json.
"""
import csv, json, math, os, re, shutil, subprocess, sys, time
from pathlib import Path

for _stream in (sys.stdout, sys.stderr):   # the log is a file: a name it can't encode must not end the batch
    try:
        _stream.reconfigure(errors="replace")
    except (AttributeError, ValueError):
        pass

HERE = Path(__file__).resolve().parent
DATA = Path(os.environ.get("ProgramData") or r"C:\ProgramData") / "uDream"
RENDER = DATA / "Render"
CONFIG = {
    "gen": 248,
    "width": 2560,
    "height": 1440,
    "fps": 60,                 # originals: 30 fps, 160 frames per clip
    "quality": None,           # None = the genome's (2000)
    "supersample": None,       # None = the genome's (4)
    "temporal_samples": None,  # None = the genome's (1000)
    "device": "auto",          # OpenCL device index (see: sheephd.py gpus), or auto: the fastest
    # Turbo in uDream's settings (Render\QUALITY): about 2x faster. Measured 12-04 on 3 dreams (tools\bench_render.py):
    # 45-53% less time, SSIM 0.91-0.96 vs best (two best renders: 0.93-0.97), no difference seen at 2x zoom.
    "turbo": {"supersample": 1, "quality": 500},
    "min_free_gb": 5,          # pause while the frames' or the dreams' drive has less free space than this
    "pause_on_battery": True,  # a laptop unplugged: pause (a GPU at full load empties a battery in about an hour)
    "keep_awake": True,        # while rendering the PC doesn't sleep on its idle timer (the screen still turns off)
    "fractorium": None,        # folder with emberanimate.exe; None = look in Program Files and PATH
    "crf": 17,
    "preset": "slow",
    "keep_frames": False,
    "chunk": 400,              # frames per EmberAnimate call: a whole dream. Each call costs 1.3-1.5 s to start (6-10%
                               # of a dream at 10 a call); Pause and Stop end a running call within a second anyway
    "yield_to_fullscreen": True,  # pause while a full-screen game or video is in front (not under a screensaver)
    "genomes": str(RENDER / "genomes"),
    "work": str(RENDER / "work"),
    "out": str(DATA / "Dreams"),
}
for cfg_file in (Path(__file__).with_name("config.json"), RENDER / "config.json"):
    if cfg_file.exists():
        CONFIG.update(json.loads(cfg_file.read_text(encoding="utf-8")))

DRY = "--dry-run" in sys.argv
ORIG_W, ORIG_H, ORIG_FRAMES, ORIG_FPS = 800, 592, 160, 30


# ---------- clips ----------

def clips():
    """All clips, from the genome files: (id, first, last). first == last means a loop."""
    out = []
    for f in sorted(Path(CONFIG["genomes"]).glob("*.flam3"), key=lambda p: int(p.stem)):
        names = re.findall(r'<flame [^>]*name="electricsheep\.\d+\.(\d+)"', f.read_text(encoding="utf-8"))
        sid = int(f.stem)
        if len(names) == 1:
            out.append((sid, sid, sid))
        elif len(names) == 2:
            out.append((sid, int(names[0]), int(names[1])))
        else:
            print(f"skip {f.name}: {len(names)} flames")
    return out


def batches(cs):
    loops = {c[0] for c in cs if c[1] == c[2]}
    core = connected_order([c for c in cs if c[1] == c[2]],
                           [c for c in cs if c[1] != c[2] and c[1] in loops and c[2] in loops])
    core_ids = {c[0] for c in core}
    return core, [c for c in cs if c[0] not in core_ids]


def connected_order(loops, edges):
    """Grow one connected flock: each next loop is the one with the most edges to loops already placed,
    followed by those edges. So seamless transitions exist from the first hours of a long batch."""
    touching = {}
    for e in edges:
        touching.setdefault(e[1], []).append(e)
        touching.setdefault(e[2], []).append(e)
    left = {c[0]: c for c in loops}
    placed, order = set(), []
    while left:
        def score(sid):
            es = touching.get(sid, [])
            return (sum(1 for e in es if (e[2] if e[1] == sid else e[1]) in placed), len(es), -sid)
        sid = max(left, key=score)
        order.append(left.pop(sid))
        order += [e for e in touching.get(sid, []) if (e[2] if e[1] == sid else e[1]) in placed]
        placed.add(sid)
    return order


def clip_name(c):
    return f"{CONFIG['gen']:05d}={c[0]:05d}={c[1]:05d}={c[2]:05d}.avi"


# ---------- genome prep ----------

def strip_edits(flame):
    return re.sub(r"<edit.*</edit>\s*", "", flame, flags=re.S)  # edits nest: first <edit to last </edit>


def reframe(flame, w, h):
    """New size, keeping the full original height in view (16:9 shows more at the sides, no stretch)."""
    tag = re.search(r"<flame [^>]*>", flame).group(0)
    ow, oh = map(int, re.search(r'size="(\d+) (\d+)"', tag).groups())
    scale = float(re.search(r'scale="([^"]+)"', tag).group(1)) * h / oh
    new = re.sub(r'size="[^"]+"', f'size="{w} {h}"', tag)
    new = re.sub(r'scale="[^"]+"', f'scale="{scale:.9g}"', new)
    return flame.replace(tag, new, 1)


def set_attr(tag, key, val):
    return re.sub(rf'\b{key}="[^"]*"', f'{key}="{val}"', tag) if f' {key}="' in tag else tag.replace("<flame ", f'<flame {key}="{val}" ', 1)


def set_time(flame, t):
    """Time t, and name = t as 5 digits: EmberAnimate names each image after the flame (f_00001.png)."""
    tag = re.search(r"<flame [^>]*>", flame).group(0)
    return flame.replace(tag, set_attr(set_attr(tag, "time", t), "name", f"{t:05d}"), 1)


def flames_of(xml):
    return re.findall(r"<flame .*?</flame>", xml, re.S)


# ---------- tools ----------

def fractorium():
    cands = [CONFIG["fractorium"]] if CONFIG["fractorium"] else []
    cands += [HERE / "fractorium", r"C:\Program Files\Fractorium", r"C:\Program Files (x86)\Fractorium"]
    for d in cands:
        if d and (Path(d) / "emberanimate.exe").exists():
            return Path(d)
    p = shutil.which("emberanimate")
    if p:
        return Path(p).parent
    if DRY:
        return Path(r"C:\Program Files\Fractorium")
    status(state="stopped", clip="", reason="Fractorium isn't installed")
    sys.exit("Fractorium not found: install it, or set \"fractorium\" in config.json")


def ffmpeg():
    """The ffmpeg beside this file (uDream's), else one on PATH, else winget's Gyan build."""
    if (HERE / "ffmpeg.exe").exists():
        return HERE / "ffmpeg.exe"
    p = shutil.which("ffmpeg")
    if p:
        return Path(p)
    local = Path(os.environ.get("LOCALAPPDATA", "")) / "Microsoft" / "WinGet" / "Packages"
    for p in sorted(local.glob("Gyan.FFmpeg*/ffmpeg-*/bin/ffmpeg.exe")):
        return p
    if DRY:
        return Path("ffmpeg")
    status(state="stopped", clip="", reason="FFmpeg isn't installed")
    sys.exit("ffmpeg not found: install uDream again")


VENDOR = re.compile(r"^(NVIDIA Corporation|Advanced Micro Devices, Inc\.|Intel\(R\) Corporation|Intel Corporation)\s+")


def gpu_list():
    """OpenCL devices in EmberAnimate's --device order. --openclinfo numbers devices per platform, but --device
    counts one flat list over all platforms in the same order (Fractorium's OpenCLInfo::DeviceIndices)."""
    try:
        r = subprocess.run([str(fractorium() / "emberanimate.exe"), "--openclinfo"], capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=120, creationflags=NO_WINDOW)
    except (OSError, subprocess.TimeoutExpired):
        return []
    return [VENDOR.sub("", m.group(1).strip()) for m in re.finditer(r"^Device \d+: (.+)$", r.stdout, re.M)]


def time_gpu(index, work):
    """Seconds for 3 test frames (1280x720, quality 500) on one device, or None if it can't render them."""
    loop = next((c for c in clips() if c[1] == c[2]), None)
    if loop is None:
        return None
    key = reframe(strip_edits(flames_of((Path(CONFIG["genomes"]) / f"{loop[0]}.flam3").read_text(encoding="utf-8"))[0]),
                  1280, 720)
    work.mkdir(parents=True, exist_ok=True)
    for p in work.glob("g_*.png"):
        p.unlink()
    (work / "test.flam3").write_text("<sequence>\n" + "\n".join(set_time(key, t) for t in (1, 2, 3)) + "\n</sequence>\n",
                                     encoding="utf-8")
    cmd = [str(fractorium() / "emberanimate.exe"), f"--in={work / 'test.flam3'}", "--opencl", "--sp", f"--device={index}",
           "--begin=1", "--end=4", "--format=png", "--prefix=g_", "--quality=500", "--supersample=2"]
    t0 = time.time()
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=600, creationflags=NO_WINDOW)
    except (OSError, subprocess.TimeoutExpired):
        return None
    secs = time.time() - t0
    made = len(list(work.glob("g_*.png")))
    shutil.rmtree(work, ignore_errors=True)
    return round(secs, 2) if r.returncode == 0 and made == 3 else None


def choose_device():
    """--device for the next dream: the settings' choice (Render\\GPU), else config "device", else the fastest:
    with more than one device, each renders a test once and the pick is kept for that list of devices."""
    global GPUS
    if GPUS is None:
        GPUS = gpu_list()
        status(gpus="|".join(GPUS))
    want = GPU_FILE.read_text(encoding="ascii", errors="replace").strip().lower() if GPU_FILE.exists() else "auto"
    if want.isdigit() and int(want) < len(GPUS):
        return want
    if str(CONFIG["device"]).lower() != "auto":
        return str(CONFIG["device"])
    best = 0
    if len(GPUS) > 1:
        try:
            cache = json.loads(GPUS_FILE.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            cache = {}
        if cache.get("devices") == GPUS and isinstance(cache.get("best"), int):
            best = cache["best"]
        else:
            status(state="testing GPUs", clip="", reason="")
            secs = {i: time_gpu(i, Path(CONFIG["work"]) / "gpu-test") for i in range(len(GPUS))}
            print("   GPU test: " + ", ".join(f"{GPUS[i]} {s if s is not None else 'failed'} s" for i, s in secs.items()),
                  flush=True)
            ok = {i: s for i, s in secs.items() if s is not None}
            best = min(ok, key=ok.get) if ok else 0
            GPUS_FILE.write_text(json.dumps({"devices": GPUS, "secs": secs, "best": best}), encoding="utf-8")
    status(gpu_auto=best)
    return str(best)


PAUSE_FILE = RENDER / "PAUSE"   # uDream's settings window: Pause (within a second)
STOP_FILE = RENDER / "STOP"     # ... Stop (within a second; finished frames are kept)
GOAL_FILE = RENDER / "GOAL"     # ... Goal: how many dreams to have; read again after every clip
QUALITY_FILE = RENDER / "QUALITY"   # ... Quality: best or turbo; a dream keeps the one it started with
GPU_FILE = RENDER / "GPU"       # ... GPU: auto or a --device index; read before every clip
GPUS_FILE = RENDER / "gpus.json"    # the auto pick: which device rendered a test fastest, for this list of devices
STATUS_FILE = RENDER / "status.json"
LOG_CSV = RENDER / "render-log.csv"
STATUS = {}
PAUSED_REASON = "paused in uDream"
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
ESTIMATE = {}   # batch: "per" = seconds a whole loop / edge takes (dream_seconds), "todo" = [(id, kind)] still to go
ESTIMATE_WINDOW = 100   # dreams of each kind the time-left estimate averages (about a day of rendering)
GPUS = None     # batch: the OpenCL devices, once listed
DEVICE = "0"    # --device for the clip being rendered


class Stopped(Exception):
    """Stop was asked for: the running EmberAnimate or ffmpeg was ended."""


class Interrupted(Exception):
    """A pause began while EmberAnimate ran: it was ended, its finished frames stay."""


def status(**kw):
    """Progress for uDream's settings window: Render\\status.json, replaced whole each time."""
    if DRY:
        return
    STATUS.update(kw, pid=os.getpid(), updated=round(time.time(), 1))
    STATUS_FILE.parent.mkdir(parents=True, exist_ok=True)
    tmp = STATUS_FILE.with_name("status.tmp")
    tmp.write_text(json.dumps(STATUS), encoding="ascii")
    for _ in range(20):   # the window may be reading it this instant
        try:
            os.replace(tmp, STATUS_FILE)
            return
        except PermissionError:
            time.sleep(0.05)


def stop_if_asked():
    if STOP_FILE.exists():
        STOP_FILE.unlink(missing_ok=True)
        print(f"   stopped ({time.strftime('%Y-%m-%d %H:%M')})", flush=True)
        status(state="stopped", clip="", reason="", eta_hours=None)
        sys.exit(0)


def low_disk():
    """"disk almost full (... GB free on C:)" while the frames' or the dreams' drive is nearly full, else None.
    A dream's frames take up to ~2 GB until it is encoded; a full disk would fail every dream after it."""
    worst = None
    for d in (CONFIG["work"], CONFIG["out"]):
        p = Path(d)
        while not p.exists() and p.parent != p:
            p = p.parent
        try:
            free = shutil.disk_usage(p).free
        except OSError:
            continue
        if worst is None or free < worst[0]:
            worst = (free, p.drive or str(p))
    if worst and worst[0] < float(CONFIG["min_free_gb"]) * 1e9:
        return f"disk almost full ({worst[0] / 1e9:.1f} GB free on {worst[1]})"
    return None


def on_battery():
    """True when Windows says the PC runs on its battery (a desktop says plugged in, or doesn't know)."""
    if os.name != "nt" or not CONFIG["pause_on_battery"]:
        return False
    import ctypes

    class SPS(ctypes.Structure):
        _fields_ = [("ac", ctypes.c_ubyte), ("flag", ctypes.c_ubyte), ("percent", ctypes.c_ubyte),
                    ("saver", ctypes.c_ubyte), ("life", ctypes.c_ulong), ("full", ctypes.c_ulong)]
    s = SPS()
    return bool(ctypes.windll.kernel32.GetSystemPowerStatus(ctypes.byref(s))) and s.ac == 0


def keep_awake(on):
    """While on, Windows doesn't put the PC to sleep for being idle (the screen still turns off and the
    screensaver still runs). Off while paused or stopped, so an idle PC sleeps as usual."""
    if os.name != "nt" or DRY or not CONFIG["keep_awake"]:
        return
    import ctypes
    ctypes.windll.kernel32.SetThreadExecutionState(ctypes.c_uint(0x80000000 | (0x00000001 if on else 0)))


LOCK = None


def single_instance():
    """One render batch per PC, whoever pressed Start (two users' settings, Start with Windows): a named mutex,
    held until the process ends. False if another batch has it."""
    global LOCK
    if os.name != "nt" or DRY or LOCK:
        return True
    import ctypes
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.CreateMutexW.restype = ctypes.c_void_p
    k32.CreateMutexW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p]
    LOCK = k32.CreateMutexW(None, False, "Global\\uDreamRender")
    err = ctypes.get_last_error()
    return bool(LOCK) and err != 183   # ERROR_ALREADY_EXISTS; another user's: access denied, no handle


def busy_reason():
    """Why rendering should wait now, or None: the PAUSE file, a nearly full disk, the battery, a full-screen app."""
    if PAUSE_FILE.exists():
        return PAUSED_REASON
    disk = low_disk()
    if disk:
        return disk
    if on_battery():
        return "on battery"
    if not CONFIG["yield_to_fullscreen"] or os.name != "nt":
        return None
    name = fullscreen_app()
    return f"full-screen app in front ({name})" if name else None


SHELL_APPS = {"explorer.exe", "lockapp.exe", "textinputhost.exe"}   # desktop, Task view, lock screen, emoji panel


def fullscreen_app(hwnd=None):
    """The app in front (or hwnd's) if its window fills its whole monitor (a game, a full-screen video), else None.
    A maximized window doesn't count, even with the taskbar hidden. Not Windows' own busy test
    (SHQueryUserNotificationState): that also says busy for Do not disturb and for windows long gone."""
    import ctypes
    from ctypes import wintypes as W

    class MONITORINFO(ctypes.Structure):
        _fields_ = [("cb", W.DWORD), ("rc", W.RECT), ("work", W.RECT), ("flags", W.DWORD)]
    u32, k32, P = ctypes.windll.user32, ctypes.windll.kernel32, ctypes.POINTER
    for dll, fn, res, args in (
            (u32, "GetForegroundWindow", W.HWND, []),
            (u32, "IsIconic", W.BOOL, [W.HWND]),
            (u32, "IsZoomed", W.BOOL, [W.HWND]),
            (u32, "GetWindowLongW", W.LONG, [W.HWND, ctypes.c_int]),
            (u32, "GetWindowRect", W.BOOL, [W.HWND, P(W.RECT)]),
            (u32, "MonitorFromWindow", W.HMONITOR, [W.HWND, W.DWORD]),
            (u32, "GetMonitorInfoW", W.BOOL, [W.HMONITOR, P(MONITORINFO)]),
            (u32, "GetWindowThreadProcessId", W.DWORD, [W.HWND, P(W.DWORD)]),
            (u32, "SetThreadDpiAwarenessContext", ctypes.c_void_p, [ctypes.c_void_p]),
            (k32, "OpenProcess", W.HANDLE, [W.DWORD, W.BOOL, W.DWORD]),
            (k32, "QueryFullProcessImageNameW", W.BOOL, [W.HANDLE, W.DWORD, W.LPWSTR, P(W.DWORD)]),
            (k32, "CloseHandle", W.BOOL, [W.HANDLE])):
        f = getattr(dll, fn)
        f.restype, f.argtypes = res, args
    running = W.BOOL()
    if u32.SystemParametersInfoW(0x72, 0, ctypes.byref(running), 0) and running.value:
        return None   # SPI_GETSCREENSAVERRUNNING: nobody's watching (the foreground is still the last app)
    state = ctypes.c_int()
    if ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(state)) == 0 and state.value == 1:
        return None   # QUNS_NOT_PRESENT: locked, or another user's in
    hwnd = hwnd or u32.GetForegroundWindow()
    if not hwnd or u32.IsIconic(hwnd):
        return None
    r, mi = W.RECT(), MONITORINFO()
    mi.cb = ctypes.sizeof(mi)
    old = u32.SetThreadDpiAwarenessContext(-4)   # per-monitor v2: real pixels on every screen
    try:
        if not (u32.GetWindowRect(hwnd, ctypes.byref(r))
                and u32.GetMonitorInfoW(u32.MonitorFromWindow(hwnd, 2), ctypes.byref(mi))):
            return None
    finally:
        if old:
            u32.SetThreadDpiAwarenessContext(old)
    m = mi.rc
    if r.left > m.left or r.top > m.top or r.right < m.right or r.bottom < m.bottom:
        return None   # doesn't cover its monitor
    if u32.IsZoomed(hwnd) and u32.GetWindowLongW(hwnd, -16) & 0x00C00000 == 0x00C00000:
        return None   # a maximized window with a title bar (WS_CAPTION), however big
    pid = W.DWORD()
    u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    name = "?"
    h = k32.OpenProcess(0x1000, False, pid.value)   # PROCESS_QUERY_LIMITED_INFORMATION
    if h:
        buf, size = ctypes.create_unicode_buffer(1024), W.DWORD(1024)
        if k32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(size)):
            name = Path(buf.value).name
        k32.CloseHandle(h)
    if name.lower().endswith(".scr") or name.lower() in SHELL_APPS:
        return None   # a screensaver in front (the PC is idle), or Windows itself
    return name


def wait_while_busy():
    stop_if_asked()
    reason, since = busy_reason(), time.time()
    if not reason:
        return
    print(f"   paused: {reason}", flush=True)
    keep_awake(False)   # paused: the PC may sleep as usual
    state = STATUS.get("state")
    while reason:
        status(state="paused", reason=reason)
        for _ in range(15):   # check STOP / PAUSE every second
            time.sleep(1)
            stop_if_asked()
            if PAUSE_FILE.exists() != (reason == PAUSED_REASON):
                break
        reason = busy_reason()
    status(state=state if state not in (None, "paused") else "rendering", reason="")
    keep_awake(True)
    print(f"   resumed after {(time.time() - since) / 60:.0f} min", flush=True)


def run(cmd, capture=False):
    print("  $", " ".join(f'"{a}"' if " " in str(a) else str(a) for a in cmd), flush=True)
    if DRY:
        return ""
    r = subprocess.run([str(a) for a in cmd], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        raise RuntimeError(f"{Path(str(cmd[0])).name} failed ({r.returncode}):\n{(r.stderr or r.stdout)[-2000:]}")
    return r.stdout if capture else ""


def run_watched(cmd, log, pausable, on_tick=None):
    """Run a long job (EmberAnimate, ffmpeg) and watch Stop, and Pause too when pausable, every quarter second.
    Stop ends the job and raises Stopped; a pause ends a pausable job and raises Interrupted. Output goes to log.
    on_tick, if given, is called about every second while the job runs (progress)."""
    print("  $", " ".join(f'"{a}"' if " " in str(a) else str(a) for a in cmd), flush=True)
    with open(log, "w", encoding="utf-8", errors="replace") as out:
        p = subprocess.Popen([str(a) for a in cmd], stdout=out, stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        checked = 0.0
        try:
            while p.poll() is None:
                time.sleep(0.25)
                if STOP_FILE.exists():
                    status(state="stopping")
                    raise Stopped()
                if time.time() - checked >= 1:
                    checked = time.time()
                    reason = busy_reason() if pausable else None
                    if reason:
                        status(state="paused", reason=reason)
                        raise Interrupted(reason)
                    if on_tick:
                        on_tick()
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
    if p.returncode != 0:
        tail = Path(log).read_text(encoding="utf-8", errors="replace")[-2000:]
        raise RuntimeError(f"{Path(str(cmd[0])).name} failed ({p.returncode}):\n{tail}")


def whole_png(path):
    """A PNG that was written to the end (a job ended mid-write leaves a cut one)."""
    try:
        with open(path, "rb") as f:
            f.seek(-12, os.SEEK_END)
            return f.read(12)[4:8] == b"IEND"
    except OSError:
        return False


# ---------- one clip ----------

def build_sequence(c, work, w, h, n):
    """Write work/seq.flam3: N+2 frames at file times 0..N+1 (clip frames -1..N)."""
    sid, first, last = c
    ember = fractorium()
    keys = [strip_edits(f) for f in flames_of((Path(CONFIG["genomes"]) / f"{sid}.flam3").read_text(encoding="utf-8"))]
    keys = [reframe(f, w, h) for f in keys]
    (work / "keys.flam3").write_text("<flames>\n" + "\n".join(keys) + "\n</flames>\n", encoding="utf-8")
    (work / "first.flam3").write_text("<flames>\n" + keys[0] + "\n</flames>\n", encoding="utf-8")

    gen = ember / "embergenome.exe"
    if first == last:   # loop: one full spin
        seq = run([gen, f"--sequence={work / 'keys.flam3'}", "--loops=1", f"--loopframes={n}",
                   f"--interpframes={n}", "--noedits"], capture=True)
    else:               # edge: A -> B while spinning once; no loop first, so <motion> works as on the server
        seq = run([gen, f"--sequence={work / 'keys.flam3'}", "--loops=0", "--loopframes=0",
                   f"--interpframes={n}", "--interploops=1", "--noedits"], capture=True)
    pick = run([gen, f"--rotate={work / 'first.flam3'}", f"--frame={n - 1}", f"--interpframes={n}", "--noedits"], capture=True)
    if DRY:
        return
    frames = flames_of(seq)
    prev = flames_of(pick)
    if len(frames) != n + 1 or len(prev) != 3:
        raise RuntimeError(f"unexpected Ember output: {len(frames)} sequence frames (want {n + 1}), {len(prev)} pick frames (want 3)")
    out = [set_time(prev[1], 0)] + [set_time(f, i + 1) for i, f in enumerate(frames)]
    (work / "seq.flam3").write_text("<sequence>\n" + "\n".join(out) + "\n</sequence>\n", encoding="utf-8")


def animate(work, begin, end, on_tick=None, **overrides):
    """Render file times begin..end (inclusive) to f_<time:05d>.png. Skips frames already done.

    EmberAnimate 26.26 (measured): --begin=B --end=E renders times B..E-1 and names each image by its time,
    padded to its own width (e_020.png = time 20; checked against flam3 rendering the same file). Its verbose
    "Time =" line prints time+1. An unknown option makes it render nothing and exit 0.
    So it writes e_*.png here and they are renamed; e_ files left by a stopped run are reused (--ignore-existing).
    """
    def missing():
        return [t for t in range(begin, end + 1) if not (work / f"f_{t:05d}.png").exists()]

    def collect():
        for p in work.glob("e_*.png"):
            if not p.stem[2:].isdigit():
                continue
            if whole_png(p):
                os.replace(p, work / f"f_{int(p.stem[2:]):05d}.png")
            else:
                p.unlink(missing_ok=True)   # cut short by Stop or Pause: rendered again

    if DRY:   # touch nothing: a real batch may be working in this folder
        print(f"  (dry run) emberanimate times {begin}..{end}", flush=True)
        return
    collect()
    todo = missing()
    if not todo:
        return
    cmd = [fractorium() / "emberanimate.exe", f"--in={work / 'seq.flam3'}", "--opencl", "--sp",
           f"--device={DEVICE}", f"--begin={todo[0]}", f"--end={todo[-1] + 1}", "--format=png",
           "--prefix=e_", "--ignore-existing"]   # images go next to the input file
    for key, flag in (("quality", "quality"), ("supersample", "supersample"), ("temporal_samples", "ts")):
        val = overrides.get(key, CONFIG[key])
        if val is not None:
            cmd.append(f"--{flag}={val}")
    try:
        run_watched(cmd, work / "ember.log", pausable=True, on_tick=on_tick)
    finally:
        collect()   # frames finished before a Stop or Pause stay
    if missing():
        raise RuntimeError(f"EmberAnimate wrote no image for {len(missing())} frames (first: {missing()[0]})")


def encode(work, n, fps, dst):
    tmp = dst.with_name(dst.name + ".part")
    cmd = [ffmpeg(), "-v", "error", "-y", "-framerate", fps, "-start_number", 1, "-i", work / "f_%05d.png",
           "-frames:v", n, "-c:v", "libx264", "-preset", CONFIG["preset"], "-crf", CONFIG["crf"],
           # Plain high-quality x264: the new player decodes on the GPU, and es.scr keeps up at 1440p60 on two
           # screens through the decoder add-on's frame threads (85-90 fps per stream measured). See HANDOFF.md.
           "-pix_fmt", "yuv420p", "-profile:v", "high", "-g", 2 * fps, "-f", "avi", tmp]
    if DRY:
        run(cmd)
        return
    try:
        run_watched(cmd, work / "ffmpeg.log", pausable=False)   # Stop ends it; the frames stay for next time
    except Stopped:
        tmp.unlink(missing_ok=True)
        raise
    probe = probe_clip(tmp)
    want = f"{CONFIG['width']},{CONFIG['height']},{n}"
    if probe != want:
        raise RuntimeError(f"encoded clip is {probe}, want {want}")
    os.replace(tmp, dst)


def probe_clip(video):
    """"width,height,frames" of a clip, every frame decoded (as ffprobe -count_frames; ffmpeg alone is bundled)."""
    r = subprocess.run([str(ffmpeg()), "-hide_banner", "-nostdin", "-progress", "pipe:1", "-nostats", "-i", str(video),
                        "-map", "0:v:0", "-f", "null", "-"], capture_output=True, text=True, encoding="utf-8",
                       errors="replace", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    size = re.search(r"Stream #0:0.*?: Video: .*?, (\d+)x(\d+)", r.stderr)
    frames = re.findall(r"^frame=(\d+)", r.stdout, re.M)
    if r.returncode or not size or not frames:
        return f"unreadable ({r.returncode})"
    return f"{size.group(1)},{size.group(2)},{frames[-1]}"


def current_quality():
    """Quality for the next dream, as uDream's settings set it: best (default) or turbo."""
    q = QUALITY_FILE.read_text(encoding="ascii", errors="replace").strip().lower() if QUALITY_FILE.exists() else ""
    return q if q in ("best", "turbo") else "best"


def render_clip(c):
    """Render and encode one dream. Returns (whole clip rendered here?, working seconds, quality)."""
    global DEVICE
    w, h, fps = CONFIG["width"], CONFIG["height"], CONFIG["fps"]
    n = ORIG_FRAMES * fps // ORIG_FPS
    out = Path(CONFIG["out"])
    out.mkdir(parents=True, exist_ok=True)
    dst = out / clip_name(c)
    if dst.exists():
        print(f"done already: {dst.name}")
        return False, 0.0, "best"
    work = Path(CONFIG["work"]) / str(c[0])
    work.mkdir(parents=True, exist_ok=True)
    for p in work.glob("f_*.png"):   # cut by a job ended mid-write (before whole_png): rendered again
        if not whole_png(p):
            p.unlink()
    # One dream keeps one Quality: frames rendered before (by 1.2.3 and older too) set it.
    quality_file = work / "quality.txt"
    if quality_file.exists():
        quality = quality_file.read_text(encoding="ascii", errors="replace").strip()
    else:
        quality = "best" if any(work.glob("f_*.png")) else current_quality()
        if not DRY:
            quality_file.write_text(quality, encoding="ascii")
    settings = dict(CONFIG["turbo"]) if quality == "turbo" else {}
    DEVICE = choose_device()
    kind = "loop" if c[1] == c[2] else f"edge {c[1]}->{c[2]}"
    print(f"\n== {dst.name} ({kind}, {n} frames, {w}x{h}@{fps}, {quality}, device {DEVICE})", flush=True)
    t0 = time.time()
    if not (work / "seq.flam3").exists():
        build_sequence(c, work, w, h, n)
    t1 = time.time()
    paused = 0.0
    have = sum(1 for t in range(1, n + 1) if (work / f"f_{t:05d}.png").exists())
    status(state="rendering", reason="", clip=dst.name, kind="loop" if c[1] == c[2] else "edge", frame=have, frames=n,
           quality=quality, gpu=int(DEVICE) if DEVICE.isdigit() else 0)

    def tick():   # progress each second; seconds a frame and time left once 10 frames are in
        frame = min(n, sum(1 for _ in work.glob("f_*.png")) + sum(1 for _ in work.glob("e_*.png")))
        done = frame - have
        kw = {"frame": frame}
        if done >= 10:
            spf = max(0.01, (time.time() - t1 - paused) / done)
            kw["sec_per_frame"] = round(spf, 2)
            if "todo" in ESTIMATE:   # a batch: this dream at its own pace, then the others at their kind's
                per = ESTIMATE["per"]
                rest = [k for sid, k in ESTIMATE["todo"] if sid != c[0]]
                guess = spf * n + 60   # a kind with no whole dream yet: this one's pace (60 s: sequence, encode)
                secs = spf * (n - frame) + 60 + sum(per.get(k) or guess for k in rest)
                kw["eta_hours"] = round(secs / 3600, 2)
        status(**kw)

    for start in range(1, n + 1, CONFIG["chunk"]):
        end = min(n, start + CONFIG["chunk"] - 1)
        while True:
            p0 = time.time()
            wait_while_busy()
            paused += time.time() - p0
            try:
                animate(work, start, end, on_tick=tick, **settings)
                break
            except Interrupted as e:   # paused mid-chunk: wait, then render what's left of it
                print(f"   paused mid-chunk: {e}", flush=True)
        status(state="rendering", frame=end)
    t2 = time.time()
    t1 += paused   # render time without the pauses
    status(state="encoding")
    encode(work, n, fps, dst)
    t3 = time.time()
    if DRY:
        return False, 0.0, quality
    rendered = n - have   # a resumed clip only rendered the rest
    if rendered >= 10:
        status(sec_per_frame=round((t2 - t1) / rendered, 2))
    if not CONFIG["keep_frames"]:
        shutil.rmtree(work)
    mb = dst.stat().st_size / 1e6
    print(f"   ok: sequence {t1 - t0 - paused:.0f}s, render {t2 - t1:.0f}s for {rendered} frames "
          f"({(t2 - t1) / max(1, rendered):.2f}s/frame), "
          f"encode {t3 - t2:.0f}s, {mb:.0f} MB", flush=True)
    log = LOG_CSV
    log.parent.mkdir(parents=True, exist_ok=True)
    header = ["clip", "width", "height", "fps", "frames", "sequence_s", "render_s", "encode_s", "MB", "finished",
              "rendered", "quality"]
    new = not log.exists()
    if not new:   # logs from 1.2.3 and older have no quality column: their dreams were all best
        text = log.read_text(encoding="utf-8")
        first, _, rest = text.partition("\n")
        if "quality" not in first:
            log.write_text(",".join(header) + "\n" + rest, encoding="utf-8")
    with log.open("a", newline="") as fh:
        wr = csv.writer(fh)
        if new:
            wr.writerow(header)
        wr.writerow([dst.name, w, h, fps, n, round(t1 - t0 - paused, 1), round(t2 - t1, 1), round(t3 - t2, 1), round(mb, 1),
                     time.strftime("%Y-%m-%d %H:%M:%S"), rendered, quality])
    return rendered == n, (t1 - t0 - paused) + (t2 - t1) + (t3 - t2), quality


def kind_of(name):
    """loop or edge, from a dream's file name (gen=id=first=last.avi)."""
    parts = name.rsplit(".", 1)[0].split("=")
    return "loop" if len(parts) == 4 and parts[2] == parts[3] else "edge"


def dream_seconds(quality="best"):
    """Seconds a whole dream takes (sequence + render + encode, no pauses) at this quality, for the time left:
    {"loop": s, "edge": s}, each the average of up to the last ESTIMATE_WINDOW of that kind in render-log.csv.
    Loops and edges apart: an edge has two sheep to blend and takes ~20% longer, and the order mixes them unevenly
    (each loop, then its edges). A kind not rendered yet borrows the other's; neither = None."""
    secs = {"loop": [], "edge": []}
    if LOG_CSV.exists():
        with LOG_CSV.open(newline="") as fh:   # whole dreams only (rendered empty = older rows), at this quality
            for r in csv.DictReader(fh):
                try:
                    if r.get("rendered") in (None, "", r["frames"]) and (r.get("quality") or "best") == quality:
                        secs[kind_of(r["clip"])].append(
                            float(r["sequence_s"]) + float(r["render_s"]) + float(r["encode_s"]))
                except (KeyError, TypeError, ValueError):   # a row cut short (the batch ended mid-write)
                    continue
    avg = {k: sum(v[-ESTIMATE_WINDOW:]) / len(v[-ESTIMATE_WINDOW:]) if v else None for k, v in secs.items()}
    return {"loop": avg["loop"] or avg["edge"], "edge": avg["edge"] or avg["loop"]}


# ---------- check against an original video ----------

def check(sid, video, frames):
    """Render a few frames at the original size and frame count; SSIM each against the original video."""
    cs = {c[0]: c for c in clips()}
    c = cs[sid]
    work = Path(CONFIG["work"]) / f"check-{sid}"
    work.mkdir(parents=True, exist_ok=True)
    build_sequence(c, work, ORIG_W, ORIG_H, ORIG_FRAMES)
    for f in frames:
        animate(work, f + 1, f + 1, quality=300)
    if DRY:
        return
    for f in frames:
        ref = work / f"video_{f}.png"
        subprocess.run([str(ffmpeg()), "-v", "error", "-y", "-i", str(video), "-vf", f"select=eq(n\\,{f})", "-frames:v", "1", str(ref)])
        r = subprocess.run([str(ffmpeg()), "-hide_banner", "-i", str(work / f"f_{f + 1:05d}.png"), "-i", str(ref), "-lavfi",
                            "[0]format=gray[a];[1]format=gray[b];[a][b]ssim", "-f", "null", "-"],
                           capture_output=True, text=True).stderr
        m = re.search(r"All:([0-9.]+)", r)
        print(f"frame {f:3d}: SSIM {m.group(1) if m else '?'}")
    print(f"frames in {work}")


# ---------- main ----------

def main():
    args = [a for a in sys.argv[1:] if a != "--dry-run"]
    if not args:
        sys.exit(__doc__)
    cmd = args[0]
    if cmd == "list":
        cs = clips()
        core, rest = batches(cs)
        loops = sum(1 for c in cs if c[1] == c[2])
        done = {p.name for p in Path(CONFIG["out"]).glob("*.avi")} if Path(CONFIG["out"]).exists() else set()
        print(f"{len(cs)} clips: {loops} loops, {len(cs) - loops} edges")
        print(f"core: {len(core)} ({sum(clip_name(c) in done for c in core)} done)")
        print(f"rest: {len(rest)} ({sum(clip_name(c) in done for c in rest)} done)")
    elif cmd == "gpus":
        for i, name in enumerate(gpu_list()):   # the numbers "device" and Render\GPU take
            print(f"{i}: {name}")
    elif cmd == "render":
        cs = {c[0]: c for c in clips()}
        for a in args[1:]:
            render_clip(cs[int(a)])
    elif cmd == "batch":
        # The order: core first (loops + the edges between them), then the rest of the flock. How far to go is
        # the goal (Render\GOAL, written by uDream's settings window, read again after every clip): the number of
        # dreams to have. No GOAL file yet: all of core, written there so the window shows it.
        limit = int(args[args.index("--limit") + 1]) if "--limit" in args else None
        if not single_instance():   # before touching status.json: that one is the other batch's
            print(f"another render batch is running: this one ends ({time.strftime('%Y-%m-%d %H:%M')})", flush=True)
            sys.exit(0)
        keep_awake(True)
        core, rest = batches(clips())
        pool = core + rest
        if not pool:
            status(state="stopped", clip="", reason="no genomes (install uDream again)")
            sys.exit(f"no genomes in {CONFIG['genomes']}")
        out = Path(CONFIG["out"])
        STOP_FILE.unlink(missing_ok=True)
        if not GOAL_FILE.exists() and not DRY:
            GOAL_FILE.write_text(str(len(core)), encoding="ascii")

        def have():
            return sum((out / clip_name(c)).exists() for c in pool)

        def goal():
            try:
                g = int(GOAL_FILE.read_text(encoding="ascii").strip())
                return max(0, min(g, len(pool)))
            except (OSError, ValueError):
                return len(core)

        tried = set()

        def report(**kw):
            # Time left: the dreams still to go, in the order they'll render, each at its kind's average time.
            h, g = have(), goal()
            q = current_quality()
            per = dream_seconds(q)
            todo = [c for c in pool if c[0] not in tried and not (out / clip_name(c)).exists()][:max(0, g - h)]
            ESTIMATE.update(per=per, todo=[(c[0], "loop" if c[1] == c[2] else "edge") for c in todo])
            eta = sum(per["loop" if c[1] == c[2] else "edge"] for c in todo) if todo and per["loop"] else None
            status(have=h, goal=g, core=len(core), flock=len(pool), done=h, total=g,
                   eta_hours=round(eta / 3600, 2) if eta else None, **kw)
            return h, g

        h, g = report(state="rendering", failed=0, clip="", reason="", started=round(time.time()))
        print(f"have {h} dreams, goal {g} ({time.strftime('%Y-%m-%d %H:%M')})", flush=True)
        rendered, failed, in_a_row = 0, 0, 0
        while True:
            stop_if_asked()
            h, g = report()
            todo = [c for c in pool if c[0] not in tried and not (out / clip_name(c)).exists()]
            if h >= g or not todo or (limit and rendered + failed >= limit):
                break
            c = todo[0]
            tried.add(c[0])
            print(f"[{h + 1}/{g}]", end="")
            try:
                render_clip(c)   # its row in render-log.csv feeds the next estimate (whole dreams only)
                rendered += 1
                in_a_row = 0
            except Stopped:
                stop_if_asked()
            except Exception as e:
                print(f"   FAILED {clip_name(c)}: {e}", flush=True)
                work = Path(CONFIG["work"]) / str(c[0])
                if work.exists() and not any(work.glob("f_*.png")):   # nothing worth keeping for a retry
                    shutil.rmtree(work, ignore_errors=True)
                if low_disk():   # not the dream's fault: wait for space, then try it again
                    tried.discard(c[0])
                    wait_while_busy()
                    continue
                failed += 1
                in_a_row += 1
                if in_a_row >= 3:   # the GPU, its driver or the tools, not one bad genome: stop and say so
                    status(state="stopped", clip="", reason=f"{in_a_row} dreams in a row failed, see the log",
                           failed=failed, eta_hours=None)
                    print(f"   stopped: {in_a_row} dreams in a row failed", flush=True)
                    sys.exit(1)
            report(failed=failed)
        h, g = report(clip="", reason="")
        status(state="done" if h >= g else "stopped", eta_hours=None)
        print(f"   {'goal reached' if h >= g else 'ended'}: {h} dreams, goal {g}", flush=True)
        if h >= g and not DRY:   # frames of dreams left half done: keep the next one's (a higher goal goes on there)
            nxt = next((str(c[0]) for c in pool if not (out / clip_name(c)).exists()), None)
            for d in Path(CONFIG["work"]).glob("*"):
                if d.is_dir() and d.name != nxt:
                    shutil.rmtree(d, ignore_errors=True)
    elif cmd == "check":
        frames = [int(f) for f in args[3:]] or [20, 40, 80, 120]
        check(int(args[1]), Path(args[2]), frames)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    try:
        main()
    except (SystemExit, KeyboardInterrupt):
        raise
    except BaseException as e:   # say why in the settings window, not just "Stopped."
        import traceback
        traceback.print_exc()
        if STATUS.get("pid") == os.getpid():   # only the batch that owns status.json
            first = (str(e).strip().splitlines() or [type(e).__name__])[0][:80]
            status(state="stopped", clip="", reason=f"error: {first}", eta_hours=None)
        sys.exit(1)

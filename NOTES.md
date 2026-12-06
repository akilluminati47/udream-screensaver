# Electric Sheep HD

Re-render the sheep from their genomes at 1440p60 instead of the 800×592 / 30 fps videos, and play them smoothly.

- `tools\` – genomes and rendering. `player\` – Sheep HD screensaver. `decoder-addon\` – fix for Electric Sheep's
  own player. `ab\` – A/B kit. `HANDOFF.md` – decisions and what waits for the user.

## Render (Fractorium 26.26.10.1, installed 12-01)
- `tools\render-batch.cmd`: core flock on the GPU, each clip copied into Electric Sheep's folder. Log `out\batch.log`.
  Sheep HD's settings window (Render box) starts, pauses and stops it and shows `out\status.json`; "Start with
  Windows" = HKCU Run `SheepHD.scr /render`. Also `render-pause.cmd` / `render-resume.cmd` / `render-stop.cmd`
  (files `work\PAUSE`, `work\STOP`). Pauses by itself while a full-screen game or video is in front (the window in
  front covers its whole monitor and isn't a maximized window with a title bar; since 1.2.2 not Windows' own busy test,
  which also said busy for a plain maximized window), but never while a screensaver runs (`SPI_GETSCREENSAVERRUNNING`: its windows count as full screen and the
  foreground is still the last app). Resumes where it stopped. Below-normal priority: a busy CPU slows it a lot
  (12-01 a game compiling shaders took 74% of 16 cores; frames went from 2 s to minutes).
```
python -I tools\sheephd.py gpus                 # OpenCL devices: RTX 5060 Ti is the only one (device 0)
python -I tools\sheephd.py check 29909 test\00248=29909=29909=29909.orig.avi [frames]
python -I tools\sheephd.py render <id>          # one clip
python -I tools\sheephd.py batch core [--copy-to DIR] [--limit N]
python -I tools\time_settings.py <loop id>      # seconds per 1440p frame at several settings
```
Output: `out\mpeg\<same name>.avi`, log in `out\render-log.csv`.
Settings: `tools\config.json` overrides CONFIG in `sheephd.py`. Now: supersample 2, quality 1000.
- Core order: loop with most edges to placed loops, then those edges. Seamless pairs from the 4th clip on.
- Check 12-01: Ember frames vs the original video SSIM 0.85–0.86 (quality 300), same as flam3 rendering the same file.
- 1440p frame of 32951: genome settings (q2000 ss4) 12.9 s, ss2 6.4 s, ss2 q1000 5.0 s, ss2 q500 4.0 s (with ~1 s
  start-up each). SSIM vs genome 0.979 / 0.974 / 0.968; no visible difference at 1:1.
- **EmberAnimate quirks (measured):** an unknown option (`--padding`) makes it render nothing and exit 0.
  `--begin=B --end=E` renders times B..E-1 and names images by time (own padding); `--verbose` prints time+1.
  `sheephd.py` writes `e_*.png` and renames to `f_<time:05d>.png`, then checks every frame exists.
  PNGs have alpha but it is 255 everywhere.
Without Fractorium: `tools\cpu_render_loop.py <id>` renders one loop on the CPU (≈ 1 min per 1440p frame, ~5 h).
- 29909 done 12-01 (CPU, quality 500, ss 2): 109 MB, SSIM Y 0.967 vs its frames. ES bench 96 fps add-on / 19 stock.
- Measuring B-frame AVIs: restamp both sides (`setpts=N/(60*TB)`) before `ssim`, or frames pair wrong (0.59).
- **1.2.4 render (12-04):** `tools\bench_render.py` (SSIM vs the noise floor, base vs base again): ss1 is 24–42%
  faster, ss1 + q500 45–53% (about 2×) = **Turbo** (`CONFIG["turbo"]`); fewer temporal samples change the look for
  little; sbpctth gains nothing. Best stays ss2 q1000. One EmberAnimate call a dream (`chunk` 400; start-up is
  1.3–1.5 s a call); Pause and Stop still act within a second (the call is ended, finished frames stay).
- `--device` is one flat index over every OpenCL platform (not `--openclinfo`'s per-platform numbers); out of range
  it is silently dropped. Auto with 2+ devices: each renders a test once; the pick is kept in `gpus.json` for that list.
- `%ProgramData%\uDream\Render`: `GOAL`, `QUALITY` (best/turbo), `GPU` (auto/index), `PAUSE`, `STOP`, `gpus.json`,
  `status.json` (+ gpus, gpu, gpu_auto, quality, eta_hours, sec_per_frame), `work\<id>\quality.txt` (a dream keeps
  its quality). One batch a PC: mutex `Global\uDreamRender` (settings: OpenMutexW; ACCESS_DENIED also = running).
  Keeps the PC awake (ES_SYSTEM_REQUIRED), pauses on battery and below 5 GB free; 3 failed dreams in a row stop it.
- 1.2.7 (12-06) ETA (`dream_seconds`): each dream still to go, in render order, at its kind's average whole-dream time
  (sequence + render + encode) over up to the last 100 loops / 100 edges in `render-log.csv` at the next Quality; the
  one rendering at its own pace. Was the last 5 dreams of any kind × dreams left: a goal raised to 420 after 3 quick
  dreams showed 28 h for a real ~34 h. 5080, best: loop 4.4 min, edge 5.2. Backtest on 101 dreams (next 30 each
  time): mean error 6.5% → 3.1%, worst over +17% → +6%.
- Built on the new PC (12-06): `tools\msvc-env.ps1` takes the newest MSVC and SDK installed (VS 2026 Build Tools,
  `winget install Microsoft.VisualStudio.BuildTools`, VCTools workload). `build_release.py --keep-bundle` reuses
  `build\render` (make_bundle.py's sources, C:\Python314, Fractorium and MSYS, are on the old PC only).
- Settings minimize box: in the template (DialogBoxIndirectParam) when opened alone. Added after creation with
  SetWindowLongPtr, the system menu had no Minimize, so the title bar's button did nothing and the taskbar's
  minimize skipped the usual animation (12-04).
- 1.2.5 (12-05): the settings send SC_MINIMIZE / SC_RESTORE to DefWindowProcW themselves. DefDlgProc calls the inner
  default without it, so mods hooking DefWindowProcW (Windhawk's Windows Animations 1.3.7) missed every dialog's
  minimize. DefDlgProc also kept the focused control over a minimize; settings.cpp does that now.
- 1.2.6 (12-05): DefDlgProc gives the saved control back once per activation (WM_ACTIVATE), then forgets it. A
  later WM_SETFOCUS on the dialog itself (after Preview, when the saver exits) picked the first tab stop, Folders,
  with all its text selected. The settings handle WM_SETFOCUS: back to the control that lost it, else the one
  focused when the window was left or minimized (lastFocus), with SetFocus (no select-all).

## What the sheep are
- Install: `C:\Program Files (x86)\Electric Sheep` (v3.0.2), screensaver `C:\Windows\es.scr` (32-bit, 2018).
- Content: `C:\ProgramData\ElectricSheep\content\mpeg\` (empty since 12-01; `content.zip` was moved off).
- Flock 248: 1,067 clips = 194 loops + 873 edges. Name: `gen=id=first=last.avi` (first = last means a loop).
- Each clip: 800×592, 30 fps, 160 frames, H.264 High with B-frames in AVI (MEncoder).

## Genomes (public, flam3 XML)
- `http://v3d0.sheepserver.net/gen/248/<id>/spex` (HTTP only: the HTTPS cert is self-signed and expired since 2025-07).
- Send no nickname, id or password. Plain GET only.
- All 1,067 in `genomes\` (27 MB). `tools\fetch_genomes.py`, checked by `tools\check_genomes.py`.
- Loop = 1 flame. Edge = 2 flames (first at time 0, last at 160).
- 651 edges touch a loop not in this collection. Core batch = 194 loops + 222 edges between them.
- 197 genomes have `<motion>` elements (extra animation during loop/edge).

## How the server built frames (flam3-genome.c, flam3.c)
- Loop frame f = `sheep_loop(A, f/N)`: rotate every xform with animate≠0 by +360·f/N (never the final xform).
- Edge frame f = `sheep_edge(A, B, f/N)`: both spun by 360·f/N, interpolated with smoothstep 3t²−2t³.
- Render jobs were "picks": frames f−1, f, f+1, for motion blur. N = 160.
- **Checked:** rebuilt loop frames of 29909 match the video, SSIM 0.86–0.88 vs 0.26 for the other direction
  (`test\spin-check-29909-f40.png`: video | rebuild | wrong way).

## Pipeline (`tools\sheephd.py`)
1. Reframe keyframes to 2560×1440: full original height kept, more shown at the sides, no stretch.
2. EmberGenome `--sequence` → frames 0..N (N = 320 for 60 fps at the original speed).
   Edges use `--loops=0`: looping first would make Ember drop the start sheep's `<motion>`.
   Plus `--rotate --frame=N-1` on the start sheep = the frame shown just before, so blur is seamless.
   Times shifted +1 (Ember can't do negative times).
3. EmberAnimate `--opencl --sp` (single precision: much faster on GeForce).
4. ffmpeg libx264 crf 17, preset slow, B-frames, AVI, same filename. Checked: size and frame count.
- Ember default spin direction = flam3's (checked the matrix math and coefs order). Final xforms aren't spun.

## Sheep HD player (`player\`)
- `build.ps1` → `build\SheepHD.scr` (64-bit, no dependencies). `/s` run, `/p hwnd` preview, `/c` settings (INI).
- Media Foundation decodes on the GPU (~800–1,200 fps for 1440p). D3D11 draws NV12 with BT.601/709 limited range.
- One device, decoder and swap chain per screen. Each screen waits for its own monitor's vertical blank:
  the compositor runs at 180/s on every screen, so a 60 Hz screen paced by it played at 3× speed.
- Frame rate snaps to whole refreshes when within 0.5% (60 fps on 179.845 Hz = exactly 3 refreshes per frame).
- Walk: loop ×2 → edge → loop (seamless, next clip opened ahead). No edge: 1 s crossfade to a random loop.
  Crossfades keep each clip's own pace (30 fps under 60 fps).
- Portrait screens: video turned 90° (no crop). Landscape: fill. Chroma sampled at H.264's left siting.
- Frame numbers come from output order: AVI has no presentation times, so B-frame clips get shuffled timestamps.
- Quits on any key/button or a mouse move over 12 px, also when its window lacks focus (GetLastInputInfo).
- Layouts (1.1): **independent** = own random loop per screen (no two alike in a round), all fade together;
  **span** = one video over the bounding box of all screens (fill or fit), each screen draws its part.
  Screen 0 (primary) leads: it publishes its video time, the others follow it (never backwards).
  After a stall the leader carries on from the same frame (no jump); followers catch up with it.
- Frame rate (1.1): 30/60/90/120/180 → a new image every R refreshes, R picked so refresh/R is nearest
  (120 on 180 Hz = 90, shown as "(90 here)"; a 60 Hz screen caps at 60). Above 1.25× the video's rate the
  in-between images blend the next frame (180: ⅓, ⅔). 30 shows every second frame of 60 fps clips.
- Desktop + Start "Sheep HD" (`ab\add-shortcuts.ps1`, also run by `use-sheep-hd.ps1`): open the settings window
  from `%LOCALAPPDATA%\Programs\Sheep HD\SheepHD.exe /c`. A copy as .exe because Windows opens a .scr with /S
  (a shortcut to the .scr would start the screensaver). Opening it twice brings up the open window.
  Icon: `make_icon.py` (a disc from sheep 33219, 16–256 px). Beside it, "Screen Saver Settings" =
  `control.exe desk.cpl,,@screensaver` (Windows' dialog, desk.cpl icon).
- Signing out ends the render; "Start with Windows" starts it again at sign-in.
- Settings window `/c` (dialog in `app.rc`): every INI key plus the Render box. OK writes the full commented
  INI (`%LOCALAPPDATA%\SheepHD\SheepHD.ini`) to `.new` and swaps it in. Sources compile with `/utf-8`.
  Since 1.2.3 the "dreams found" line rescans every 5 s and when a dream finishes, not while the folders are typed in.
- Tests (`player\tests`): barcode flock (`make_test_flock.ps1`, with `-BFrames`), `run.ps1` (always use it:
  Windows' "open" for .scr adds /S; quote nothing with spaces, use relative paths), `check_trace.py`,
  `check_sync.py` (two traces: picture gap at the same moment, fade starts), `exit_test.ps1`, `preview_test.ps1`.
  Run from PowerShell: Git Bash turns `/w ...` into a path.
  Results 12-01: 0 wrong frames (11,349 + 11,656 checked), every frame exactly 3 refreshes at 180 Hz and 1 at 60 Hz
  in full screen on both monitors, speed 0.999, quits in ~200 ms.
  1.1, windowed 12-01 (batch paused, a game busy on the CPU): 60/90/120/180 fps 0 wrong, 0 late, even cadence;
  two monitors (180 + 60 Hz) independent and span: pictures 0.14 frames apart on average, fades start 7–14 ms
  apart; span shots match the reference frame cut at the window rects.

## Electric Sheep's own player (`decoder-addon\`)
- es.scr 3.0.2 uses FFmpeg 3.2 DLLs in `C:\Windows`, 32-bit: one decoder thread per clip, one-thread YUV→RGB.
  It imports avcodec_decode_video2 (2018 code, commit 85ca0f2e87), which drains the decoder at each clip's end.
- Add-on = two stand-in DLLs, all other exports forwarded to the renamed originals:
  `avcodec-57.dll` (avcodec_open2: 8 frame+slice threads) and `swscale-4.dll` (same-size YUV→RGB in 4 bands).
- Bench (`decoder-addon\test\*\es_decode_bench.exe`, es.scr's exact decode loop) on a 1440p60 clip, two at once,
  busy machine: stock 32–40 fps → add-on 85–93 fps per stream. Identical pixels (frame hashes).
- Settings that matter for 60 fps: `player_fps=60`, `vbl_sync=true`, `DisplayMode=0`, `preserve_AR=true`
  (`ab\es-settings.ps1`). At player_fps 90, 30 fps clips played 3× fast.

## Still to check (after Fractorium)
- Ember frames vs the original video (`check`), loop and one edge. The edge needs an original edge clip (archive.org).
- Edge 44239's start sheep has `rotate="360"`, end has `0`: the camera turns once in that edge. Ember should match flam3.
- Quality, supersample, temporal samples vs time per frame.

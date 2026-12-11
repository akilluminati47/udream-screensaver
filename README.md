<p align="center">
  <img src="docs/icon.png" width="128" alt="uDream Screensaver icon">
</p>

<h1 align="center">uDream Screensaver</h1>

<p align="center">
  <b>Your screens, dreaming in HD.</b><br>
  Free screensaver for Windows. Fractal dreams on every screen, rendered in HD on your GPU.
</p>

<p align="center">
  <img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-3ddc84?style=flat-square">
  <img alt="Windows 10/11, 64-bit" src="https://img.shields.io/badge/PC-Windows%2010%20%2F%2011-44aaff?style=flat-square">
  <img alt="1440p at 60 fps" src="https://img.shields.io/badge/dreams-1440p60-3ddc84?style=flat-square">
  <img alt="Up to 180 fps" src="https://img.shields.io/badge/plays-up%20to%20180%20fps-44aaff?style=flat-square">
</p>

<p align="center">
  <a href="https://udream-screensaver.pages.dev/download/uDream-Setup.exe"><b>Download for Windows</b></a> &nbsp;·&nbsp;
  <a href="https://udream-screensaver.pages.dev/">Website</a> &nbsp;·&nbsp;
  <a href="https://gitlab.com/akilluminati247/udream-screensaver">GitLab mirror</a>
</p>

---

- **Dreams in HD.** Fractal dreams, 1440p at 60 fps.
- **Seamless.** Loops flow into links. No jumps.
- **Every screen.** One dream each, or one across all.
- **Tall screens.** Turned 90 degrees. Nothing is cut.
- **Up to 180 fps.** Blended frames. Smooth as you set.
- **Any folder.** Add any folder. It plays them all.
- **Your GPU.** Fractorium renders dreams in HD.
- **Goals.** Pick how many. Change it anytime.
- **Pause, Stop.** Either one acts within a second.
- **Games first.** Full-screen games pause rendering.
- **One place.** Dreams and settings in one folder.
- **One install.** Screen saver, settings, render tools. One go.
- **Private.** No accounts. No telemetry. Free. For everyone. Forever.

## Get it

1. **[Download for Windows](https://udream-screensaver.pages.dev/download/uDream-Setup.exe)** and run it.
   Windows may warn ("protected your PC"): **More info > Run anyway**. The setup isn't code-signed.
2. Finish with **Use as my screen saver** ticked.
3. In the settings, press **Preview**. Later: Start > uDream Screensaver.
4. Render: set a **Goal**, press **Start**. Nothing else to install.

Windows 10/11, 64-bit. Rendering needs a GPU driver with OpenCL.
Dreams and settings live in `%ProgramData%\uDream`. Uninstall from Windows Settings > Apps.

## Settings

| Setting | Does |
| --- | --- |
| Preview | Plays now, on every screen. Any key ends it. |
| Layout | A dream on each screen, or one across them all. |
| Goal | How many HD dreams to have. Change it anytime. |
| Pause | Within a second. Full-screen games pause it too. |
| Stop | Within a second. Finished frames stay. |

## Build it yourself

```
python build_release.py   # dist/uDream-Setup.exe
python make_site.py       # the site's pictures, docs/
```

Needs Visual Studio Build Tools (C++), Python 3.14 at `C:\Python314` (copied in as the render's own Python),
Fractorium in Program Files (its two renderers are copied in), and the small FFmpeg from
[`tools/ffmpeg/build.sh`](tools/ffmpeg/build.sh) (MSYS2 MINGW64). Genomes: `tools/fetch_genomes.py`.
How the dreams are built: [NOTES.md](NOTES.md).

## Credits

Dreams: artwork by Scott Draves and the [Electric Sheep](https://electricsheep.org), shared under
[Creative Commons Attribution-NonCommercial](https://electricsheep.org/license).

Bundled for rendering, each with its license (see [CREDITS.txt](CREDITS.txt)):

- [Fractorium](https://github.com/mfeemster/fractorium) by Matt Feemster (EmberAnimate, EmberGenome), GPL-3.0.
- [FFmpeg](https://ffmpeg.org) 8.1.1 with [x264](https://code.videolan.org/videolan/x264), GPL-2.0 or later.
  Built by [`tools/ffmpeg/build.sh`](tools/ffmpeg/build.sh); the sources are attached to each release.
- [Python](https://www.python.org) 3.14, PSF License.
- [Fusion Pixel Font](https://gitlab.com/akilluminati247/fusion-pixel-font) (fork of TakWolf's), OFL-1.1.

Code: MIT, see [LICENSE](LICENSE). Not made by or affiliated with the Electric Sheep.

Made by [akilluminati47](https://links.akilluminati47.pages.dev).

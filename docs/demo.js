/* "Watch it install": a drawn Windows 11 desktop that walks through the set-up as a new user meets it: the
   download and Windows' warning, the setup, the settings with no dreams yet, a render goal and Start, an hour or
   two later Preview, then the screen saver. The dreams are clips of real renders (docs/dreams, made by
   tools/make_demo_clips.py). Seek-safe: any moment is the start state plus every event up to it, so the chapter
   buttons, the steps list and the loop all jump exactly. Drawn at 1280 x 800 and scaled; in a narrow box it
   zooms to the part that matters. Nothing runs or loads until it's opened. */
(function () {
  "use strict";
  var details = document.getElementById("demo");
  if (!details || !window.requestAnimationFrame || !window.ResizeObserver) return;
  details.classList.add("demo-on");

  var calm = matchMedia("(prefers-reduced-motion: reduce)").matches;
  var W = 1280, H = 800;
  var STEPS = [
    { at: 0, still: 7200, text: "Download. Run it. Install." },
    { at: 11000, still: 12400, text: "Finish: Use as my screen saver." },
    { at: 15000, still: 24200, text: "Render: a Goal, then Start." },
    { at: 30000, still: 36400, text: "Later: Preview your dreams." },
    { at: 41000, still: 52000, text: "Walk away. It dreams." }
  ];
  // where to look when the box is too small for the whole screen: x, y, w, h
  var F = {
    all: [0, 0, W, H], desk: [0, 0, 620, 400], smart: [370, 140, 540, 450], uac: [380, 240, 520, 330],
    setup: [346, 110, 588, 500], set: [340, 30, 600, 695], top: [350, 34, 580, 230], render: [350, 425, 580, 240],
    time: [400, 210, 480, 260]
  };
  // the dreams: when each clip plays (P: Preview, WK: the screen saver after walking away); the demo ends with it
  var P0 = 33400, P1 = 40350, WK = 45600, END = WK + 12200;
  var CLIPS = [{ id: "d-v-prev", file: "preview", t0: P0, t1: P1 }, { id: "d-v-walk", file: "walk", t0: WK, t1: END }];
  // the render's first frames (R0), the time-lapse (TL0-TL1), the settings again (LATER), the walk-away's ten minutes
  var R0 = 22400, TL0 = 27000, TL1 = 29800, LATER = 31700, WC0 = 43800;
  var verEl = document.querySelector(".ver"), VER = verEl && /\d+\.\d+\.\d+/.exec(verEl.textContent);
  VER = VER ? VER[0] : "1.2.1";

  var box = document.getElementById("screen-box"), steps = document.getElementById("steps");
  var playBtn = document.getElementById("demo-play"), chaptersEl = document.getElementById("demo-chapters");
  var cap = document.getElementById("demo-cap"), summaryLen = details.querySelector("summary .len");
  var stage, cursor, items = steps ? steps.children : [], bars = [];
  var built = false, playing = !calm, inView = false, raf = 0, lastNow = 0;
  var T = 0, next = 0, chapter = -1, focus = F.all, zoomed = false;
  var E = [], M = [], targets = [];

  // ------------------------------------------------------------------ drawing

  var ICON = '<img src="icon.png" alt="">';
  var MIN = '<i><svg viewBox="0 0 10 10"><path d="M0 5h10" stroke="#1a1a1a"/></svg></i>';
  var MAX = '<i class="dis"><svg viewBox="0 0 10 10"><path d="M.5 .5h9v9h-9z" stroke="#1a1a1a" fill="none"/></svg></i>';
  var CLOSE = '<i><svg viewBox="0 0 10 10"><path d="M0 0l10 10M10 0L0 10" stroke="#1a1a1a"/></svg></i>';
  function bar(title, ctl) { return '<div class="bar">' + ICON + "<span>" + title + '</span><span class="ctl">' + ctl + "</span></div>"; }
  var CHEV = '<svg viewBox="0 0 10 10"><path d="M1.5 3.5l3.5 3.5 3.5-3.5" stroke="#333" stroke-width="1.2" fill="none"/></svg>';
  var SHIELD = '<svg viewBox="0 0 16 16"><path d="M8 1L2 3.4V8c0 3.4 2.6 6.1 6 7 3.4-.9 6-3.6 6-7V3.4Z" fill="#0b6fd1"/>' +
    '<path d="M8 1V15.9C11.4 15 14 12.4 14 8H8Z" fill="#f2c14e"/><path d="M2 8H8V1L2 3.4Z" fill="#f2c14e"/></svg>';

  // a morning sky over hills in the icon's two greens-and-blues (no Windows wallpaper)
  var WALL = '<svg class="wall" viewBox="0 0 1280 800" preserveAspectRatio="none" aria-hidden="true">' +
    '<defs><linearGradient id="dw-sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#86d9bd"/>' +
    '<stop offset=".55" stop-color="#c4e7ff"/><stop offset="1" stop-color="#eef8ff"/></linearGradient>' +
    '<linearGradient id="dw-hill" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#3ddc84"/>' +
    '<stop offset="1" stop-color="#44aaff"/></linearGradient></defs>' +
    '<rect width="1280" height="800" fill="url(#dw-sky)"/>' +
    '<circle cx="1040" cy="150" r="96" fill="#fff" opacity=".35"/><circle cx="1040" cy="150" r="56" fill="#fff" opacity=".75"/>' +
    '<g fill="#fff" fill-opacity=".16" stroke="#fff" stroke-opacity=".55" stroke-width="2">' +
    '<circle cx="380" cy="120" r="34"/><circle cx="452" cy="210" r="18"/><circle cx="860" cy="300" r="26"/><circle cx="1180" cy="380" r="40"/></g>' +
    '<path d="M0 600C240 520 480 540 700 590C900 636 1080 600 1280 560V800H0Z" fill="#b6efd2"/>' +
    '<path d="M0 690C260 630 520 650 760 700C980 746 1120 720 1280 690V800H0Z" fill="url(#dw-hill)"/></svg>';

  var GUIDE = "uDream plays fractal dreams on every screen, and renders them in HD on your GPU.\n\n" +
    "1. Finish: Use as my screen saver.\n\n2. Settings: Start > uDream Screensaver, or Screen Saver Settings > Settings.\n\n" +
    "Listed in Windows Settings > Apps; uninstall there. To update, run a newer setup: dreams and settings stay.";

  // the settings dialog, control by control from app.rc (dialog units of Segoe UI 9: 1.75 x 1.875 px)
  function settings() {
    var X = 1.75, Y = 1.875;
    function id(s) { return s ? ' id="' + s + '"' : ""; }
    function at(x, y, w, h) {
      return ' style="left:' + Math.round(x * X) + "px;top:" + Math.round(y * Y) + "px;width:" + Math.round(w * X) +
        "px;height:" + Math.round(h * Y) + 'px"';
    }
    function gb(t, x, y, w, h) {             // the frame starts half a line down, under its label
      return '<div class="gb" style="left:' + Math.round(x * X) + "px;top:" + (Math.round(y * Y) + 7) + "px;width:" +
        Math.round(w * X) + "px;height:" + (Math.round(h * Y) - 7) + 'px"><span>' + t + "</span></div>";
    }
    function lt(t, x, y, w, i) { return '<div class="lt"' + id(i) + at(x, y, w, 10) + ">" + t + "</div>"; }
    function ed(t, x, y, w, i, spin) {
      return '<div class="ed"' + id(i) + at(x, y, w, 13) + "><span>" + t + '</span><i class="caret"></i>' +
        (spin ? '<i class="ud"></i>' : "") + "</div>";
    }
    function cb(t, x, y, w, i, c) {
      return '<div class="cb' + (c ? " " + c : "") + '"' + id(i) + at(x, y, w, 13) + "><span>" + t + "</span>" + CHEV + "</div>";
    }
    function pb(t, x, y, w, i, cls) { return '<div class="pb' + (cls ? " " + cls : "") + '"' + id(i) + at(x, y, w, 15) + ">" + t + "</div>"; }
    return '<div class="win set" id="d-set">' + bar("uDream Screensaver", CLOSE) + '<div class="body">' +
      gb("Dreams", 7, 4, 308, 44) +
      lt("Folders", 14, 18, 40) + ed("C:\\ProgramData\\uDream\\Dreams;C:\\ProgramData\\ElectricSheep\\content\\mpeg", 58, 16, 198) +
      pb("Add...", 260, 15, 48) + lt("", 58, 33, 250, "d-found") +
      gb("Screens", 7, 52, 308, 64) +
      lt("Use", 14, 66, 40) + cb("All screens", 58, 64, 90) + lt("Layout", 164, 66, 44) + cb("Independent", 210, 64, 98) +
      lt("Wide", 14, 82, 40) + cb("Fill", 58, 80, 90) + lt("Tall", 164, 82, 44) + cb("Turn 90&deg;", 210, 80, 98) +
      lt("Span", 14, 98, 40) + cb("Fill", 58, 96, 90) +
      gb("Playback", 7, 120, 308, 68) +
      lt("Frame rate", 14, 134, 42) + cb("60", 58, 132, 50) + lt("Speed", 164, 134, 44) + ed("1", 210, 132, 36) + lt("x", 250, 134, 20) +
      lt("Loop plays", 14, 151, 42) + ed("2", 58, 149, 36, "", true) + lt("Fade", 164, 151, 44) + ed("1", 210, 149, 36) +
      lt("s", 250, 151, 20) +
      lt("Log file", 14, 168, 42) + ed("", 58, 166, 250) +
      gb("Render", 7, 192, 308, 116) +
      lt("Goal", 14, 206, 40) + ed("", 58, 204, 40, "d-goal", true) + lt("dreams", 104, 206, 100, "d-gnote") +
      '<div class="ck"' + at(210, 205, 98, 12) + "><i></i>Start with Windows</div>" +
      lt("Quality", 14, 223, 40) + cb("Best", 58, 221, 90) +
      lt("GPU", 164, 223, 24) + cb("Auto (the fastest)", 190, 221, 118, "d-gpu", "off") +
      lt("", 14, 239, 294, "d-stor") +
      lt("", 14, 252, 294, "d-rstat") +
      '<div class="prog"' + at(14, 264, 294, 8) + '><i id="d-rbar"></i></div>' +
      lt("", 14, 275, 294, "d-rdet") +
      pb("Start", 14, 288, 56, "d-start") + pb("Pause", 74, 288, 56, "d-pause", "off") +
      pb("Stop", 134, 288, 56, "d-stop", "off") + pb("Log", 252, 288, 56) +
      '<div class="link"' + at(9, 313, 304, 10) + ">Dreams: artwork by Scott Draves and the <a>Electric Sheep</a> (CC BY-NC).</div>" +
      pb("Preview", 7, 328, 56, "d-prev") + pb("OK", 201, 328, 54, "d-ok") + pb("Cancel", 261, 328, 54) +
      "</div></div>";
  }

  function html() {
    return WALL +
      // desktop icons
      '<div class="dicon" style="top:14px"><svg viewBox="0 0 48 48"><path d="M12 14h24l-2.5 28h-19z" fill="#e8f4ff" ' +
      'fill-opacity=".85" stroke="#fff"/><path d="M9 11h30v4H9z" fill="#fff"/><path d="M19 20v17M24 20v17M29 20v17" ' +
      'stroke="#7fb3dd" stroke-width="2"/></svg>Recycle Bin</div>' +
      '<div class="dicon later" id="d-file" style="top:112px">' + ICON + '<span class="badge">' + SHIELD + "</span>uDream-Setup</div>" +
      '<div class="dicon later" id="d-short" style="top:210px">' + ICON +
      '<svg class="badge" viewBox="0 0 16 16"><rect width="16" height="16" rx="2" fill="#fff"/><path d="M5 11l6-6M6 5h5v5" ' +
      'stroke="#0067c0" stroke-width="2" fill="none"/></svg>uDream Screensaver</div>' +

      // Windows' warning: the setup isn't code-signed
      '<div class="win ss" id="d-ss" data-page="warn">' +
        '<span class="x"><svg viewBox="0 0 10 10"><path d="M0 0l10 10M10 0L0 10" stroke="#fff"/></svg></span>' +
        "<h3>Windows protected your PC</h3>" +
        '<p class="why">Microsoft Defender SmartScreen prevented an unrecognized app from starting. Running this app might put your PC at risk.</p>' +
        '<p class="more" id="d-more">More info</p>' +
        '<p class="facts"><b>App:</b>uDream-Setup.exe<br><b>Publisher:</b>Unknown publisher</p>' +
        '<footer><span class="run" id="d-run">Run anyway</span><span>Don\'t run</span></footer></div>' +

      // the setup
      '<div class="win inst" id="d-setup" data-page="welcome">' + bar("uDream Screensaver Setup", MIN + MAX + CLOSE) + '<div class="body">' +
        '<div class="pg pg-welcome"><img class="ic" src="icon.png" alt=""><h3>Install uDream Screensaver</h3>' +
          '<p class="txt state">Not installed yet. This installs version ' + VER + ".</p>" +
          '<p class="txt guide">' + GUIDE + "</p>" +
          '<span class="btn96 def" id="d-install" style="left:320px">Install</span>' +
          '<span class="btn96" style="left:424px">Cancel</span></div>' +
        '<div class="pg pg-working"><img class="ic" src="icon.png" alt=""><h3>Install uDream Screensaver</h3>' +
          '<p class="txt" style="top:72px">Installing uDream Screensaver.</p>' +
          '<div class="pbar"><i id="d-bar"></i></div><div class="pstat" id="d-status"></div></div>' +
        '<div class="pg pg-finished"><svg class="ic tick" viewBox="0 0 48 48"><circle class="anim" cx="24" cy="24" r="22.5" ' +
          'stroke="#2b8fe0" stroke-width="3.5" fill="none" transform="rotate(-90 24 24)"/><path class="anim" d="M14 25l7 7 13-14" ' +
          'stroke="#2b8fe0" stroke-width="3.5" fill="none" stroke-linecap="round" stroke-linejoin="round"/></svg>' +
          "<h3>uDream " + VER + " is installed</h3>" +
          '<p class="txt" style="top:72px">Dreams: artwork by Scott Draves and the Electric Sheep.\n\nPick what to add, then Finish.</p>' +
          '<span class="chk" id="d-ck0" style="top:142px"><b></b>Use as my screen saver</span>' +
          '<span class="chk" style="top:170px"><b></b>Desktop shortcut</span>' +
          '<span class="chk" style="top:198px"><b></b>Open uDream settings now</span>' +
          '<span class="btn96 def" id="d-finish" style="left:424px">Finish</span></div>' +
      "</div></div>" +

      settings() +

      // taskbar
      '<div class="taskbar"><div class="tb-mid">' +
        '<div><svg viewBox="0 0 24 24">' + [3, 10, 17].map(function (y) {
          return [3, 10, 17].map(function (x) { return '<rect x="' + x + '" y="' + y + '" width="4.5" height="4.5" rx="1.2" fill="#0a74d8"/>'; }).join("");
        }).join("") + "</svg></div>" +
        '<div class="search"><svg viewBox="0 0 16 16"><circle cx="7" cy="7" r="4.5" stroke="#444" stroke-width="1.6" fill="none"/>' +
          '<path d="M10.5 10.5L14 14" stroke="#444" stroke-width="1.6" stroke-linecap="round"/></svg>Search</div>' +
        '<div><svg viewBox="0 0 24 24"><path d="M2.5 6.5a2 2 0 0 1 2-2h5l2 2h8a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2z" fill="#ffc83d"/>' +
          '<path d="M2.5 9.5h19v8a2 2 0 0 1-2 2h-15a2 2 0 0 1-2-2z" fill="#ffd96a"/></svg></div>' +
        '<div><svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="9.5" fill="#1f9be0"/><path d="M4 9.5c4 3 12 3 16 0M12 2.5c-4 5-4 14 0 19M12 2.5c4 5 4 14 0 19" ' +
          'stroke="#bfe8ff" stroke-width="1.4" fill="none"/></svg></div>' +
        '<div class="app-ic" id="d-tb-setup">' + ICON + "</div>" +
        '<div class="app-ic" id="d-tb-set">' + ICON + "</div>" +
      '</div><div class="tb-right">' +
        '<svg viewBox="0 0 16 16"><path d="M4 10l4-4 4 4" stroke="#1a1a1a" stroke-width="1.3" fill="none"/></svg>' +
        '<svg viewBox="0 0 16 16"><path d="M1.5 6.2a9.5 9.5 0 0 1 13 0M3.8 8.6a6.2 6.2 0 0 1 8.4 0M6.1 11a3 3 0 0 1 3.8 0" stroke="#1a1a1a" stroke-width="1.3" fill="none" stroke-linecap="round"/><circle cx="8" cy="13.2" r="1" fill="#1a1a1a"/></svg>' +
        '<svg viewBox="0 0 16 16"><path d="M2 6h3l4-3v10l-4-3H2z" fill="#1a1a1a"/><path d="M11 5.5a3.5 3.5 0 0 1 0 5" stroke="#1a1a1a" stroke-width="1.3" fill="none" stroke-linecap="round"/></svg>' +
        '<div class="clock"><span id="d-clock">10:24 AM</span><br>12/4/2026</div></div></div>' +

      // the one Windows prompt: the screen dims, the prompt rises over it
      '<div class="dim" id="d-dim"><div class="uac">' +
        "<header>" + SHIELD + "User Account Control</header>" +
        "<h5>Do you want to allow this app from an unknown publisher to make changes to your device?</h5>" +
        '<div class="who"><img src="icon.png" alt=""><b>uDream-Setup.exe</b></div>' +
        '<p class="meta">Publisher: Unknown<br>File origin: Downloaded from the Internet</p>' +
        '<p class="more">Show more details</p>' +
        '<footer><span class="yes" id="d-yes">Yes</span><span>No</span></footer></div></div>' +

      // while the clock flies: the time, big
      '<div class="lapse" id="d-lapse"><b id="d-lapse-t"></b><span>Rendering in the background</span></div>' +

      // the screen saver, over everything; any key ends a preview
      '<div class="dream" id="d-dream">' + CLIPS.map(function (c) {
        return '<video id="' + c.id + '" src="dreams/' + c.file + '.mp4" poster="dreams/' + c.file + '.jpg" muted playsinline preload="none"></video>';
      }).join("") + "</div>" +
      '<div class="key" id="d-key">any key</div>' +

      '<svg class="cursor" id="d-cursor" viewBox="0 0 22 30" aria-hidden="true"><path d="M1.5 1.5V23L6.9 17.9L10.6 26.3L14.2 24.7L10.6 16.5H18.2Z" ' +
        'fill="#fff" stroke="#111" stroke-width="1.3" stroke-linejoin="round"/></svg>';
  }

  // ------------------------------------------------------------------ the script

  var els = {};                               // the stage's named parts, looked up once
  function $(id) { return els[id] || (els[id] = document.getElementById(id)); }
  function on(id, yes) { $(id).classList.toggle("on", !!yes); }
  function cls(id, c, yes) { $(id).classList.toggle(c, !!yes); }
  function text(id, s) { var e = $(id); if (e.textContent !== s) e.textContent = s; }
  function at(t, fn) { E.push([t, fn]); }
  function move(t0, t1, target) { M.push([t0, t1, target]); }
  function look(rect) { return function () { focus = rect; layout(); }; }
  function click(t) { at(t, function (instant) { if (!instant) ripple(cursorAt(t)); }); }
  function goal(s) { $("d-goal").firstChild.textContent = s; }

  var READY = "Start renders dreams in HD on your GPU.";
  function reset() {
    $("d-file").classList.remove("on", "sel");
    $("d-short").classList.remove("on", "sel");
    text("d-found", "No dreams found there. Start, below, renders them.");
    on("d-ss", false);
    $("d-ss").dataset.page = "warn";
    cls("d-run", "pressed", false);
    $("d-yes").classList.remove("hover", "pressed");
    on("d-setup", false);
    $("d-setup").dataset.page = "welcome";
    cls("d-install", "pressed", false);
    cls("d-finish", "pressed", false);
    cls("d-ck0", "hl", false);
    text("d-status", "");
    on("d-set", false);
    cls("d-start", "def", true);              // no dreams yet: Start has the focus
    cls("d-prev", "def", false);
    cls("d-ok", "def", false);
    ["d-prev", "d-ok", "d-start"].forEach(function (id) { cls(id, "pressed", false); });
    cls("d-goal", "focus", false);
    goal("");
    text("d-gnote", "dreams");
    text("d-rstat", READY);
    text("d-rdet", "You have 0 dreams");
    cls("d-start", "off", false);
    cls("d-pause", "off", true);
    cls("d-stop", "off", true);
    $("d-key").classList.remove("on", "down");
    on("d-lapse", false);
    cls("d-cursor", "gone", false);
    ["d-tb-setup", "d-tb-set", "d-dim"].forEach(function (id) { on(id, false); });
    focus = F.desk;
  }

  // 1. Download. Run it. Install. (Windows warns: More info > Run anyway; then its one prompt)
  at(0, look(F.desk));
  at(300, function () { on("d-file", true); });
  move(700, 1500, "d-file");
  click(1650); click(1830);
  at(1650, function () { cls("d-file", "sel", true); });
  at(2100, function () { on("d-ss", true); cls("d-file", "sel", false); focus = F.smart; layout(); });
  move(2500, 3200, "d-more");
  click(3400);
  at(3400, function () { $("d-ss").dataset.page = "more"; });
  move(3700, 4400, "d-run");
  click(4600);
  at(4600, function () { cls("d-run", "pressed", true); });
  at(4800, function () { on("d-ss", false); });
  at(5000, function () { on("d-dim", true); focus = F.uac; layout(); });
  move(5300, 6000, "d-yes");
  at(5900, function () { cls("d-yes", "hover", true); });
  click(6200);
  at(6200, function () { cls("d-yes", "pressed", true); });
  at(6450, function () { on("d-dim", false); });
  at(6700, function () { on("d-setup", true); on("d-tb-setup", true); focus = F.setup; layout(); });
  move(7000, 7700, "d-install");
  click(7900);
  at(7900, function () { cls("d-install", "pressed", true); });
  at(8100, function () { $("d-setup").dataset.page = "working"; text("d-status", "Closing uDream..."); });
  at(8300, function () { text("d-status", "Unpacking..."); });
  at(8550, function () { text("d-status", "Installing..."); });
  at(10250, function () { text("d-status", "Adding the screen saver..."); });
  at(10550, function () { text("d-status", "Done."); });
  at(10750, function () { $("d-setup").dataset.page = "finished"; });

  // 2. Finish with Use as my screen saver ticked (it is; the pointer shows it)
  move(11000, 11700, "d-ck0");
  at(11700, function () { cls("d-ck0", "hl", true); });
  move(13100, 13800, "d-finish");
  click(14000);
  at(14000, function () { cls("d-finish", "pressed", true); });
  at(14200, function () { on("d-setup", false); on("d-tb-setup", false); on("d-short", true); focus = F.desk; layout(); });
  at(15000, function () { on("d-set", true); on("d-tb-set", true); focus = F.set; layout(); });

  // 3. The settings, new: no dreams yet. A look round, then a Goal and Start; OK, and it renders on its own
  move(15500, 16500, ["d-found", -150]);
  at(16000, look(F.top));
  move(17300, 18200, ["d-stor", -150]);
  at(17300, look(F.render));
  move(18900, 19600, "d-goal");
  click(19800);
  at(19800, function () { cls("d-goal", "focus", true); cls("d-start", "def", false); cls("d-ok", "def", true); });
  at(20200, function () { goal("4"); });
  at(20450, function () { goal("40"); });
  move(20800, 21500, "d-start");
  click(21700);
  at(21700, function () { cls("d-start", "pressed", true); cls("d-goal", "focus", false); });
  at(21850, function () {
    cls("d-start", "pressed", false);
    cls("d-start", "off", true);
    cls("d-pause", "off", false);
    cls("d-stop", "off", false);
    text("d-gnote", "of 1067 dreams");
  });
  at(24600, look(F.set));
  move(24600, 25400, "d-ok");
  click(25600);
  at(25600, function () { cls("d-ok", "pressed", true); });
  at(25800, function () { on("d-set", false); on("d-tb-set", false); cls("d-ok", "pressed", false); focus = F.time; layout(); });
  move(25900, 26700, [1190, 650]);
  at(26900, function () { cls("d-cursor", "gone", true); });
  at(TL0 - 300, function () { on("d-lapse", true); });
  at(TL1 + 500, function () { on("d-lapse", false); });

  // 4. Later (the clock runs on): the shortcut opens the settings, dreams found; Preview plays them until a key
  at(30000, function () { cls("d-cursor", "gone", false); focus = F.desk; layout(); });
  move(30200, 31000, "d-short");
  click(31150); click(31330);
  at(31150, function () { cls("d-short", "sel", true); });
  at(31700, function () {
    cls("d-short", "sel", false);
    text("d-found", "6 dreams found (3 loops)");
    goal("40");
    cls("d-prev", "def", true);
    cls("d-ok", "def", false);
    on("d-set", true); on("d-tb-set", true); focus = F.set; layout();
  });
  move(32300, 33000, "d-prev");
  click(33200);
  at(33200, function () { cls("d-prev", "pressed", true); });
  at(33350, function () { cls("d-prev", "pressed", false); cls("d-cursor", "gone", true); });
  at(P1 - 850, function () { on("d-key", true); });
  at(P1 - 450, function () { cls("d-key", "down", true); });
  at(P1, function () { $("d-key").classList.remove("on", "down"); });
  at(P1 + 100, function () { cls("d-cursor", "gone", false); });

  // 5. Walk away: OK, the pointer rests, ten minutes pass, it dreams
  at(41000, look(F.set));
  move(41100, 41800, "d-ok");
  click(42000);
  at(42000, function () { cls("d-ok", "pressed", true); });
  at(42200, function () { on("d-set", false); on("d-tb-set", false); focus = F.all; layout(); });
  move(42400, 43400, [1190, 650]);
  at(43600, function () { cls("d-cursor", "gone", true); });

  E.sort(function (a, b) { return a[0] - b[0]; });

  // the render, from T: the batch starts and renders the first loop (sped up); the time left shows once 10 frames
  // are in. Hours later: 6 of 40, on an edge
  function render(t) {
    if (t < 21150) return null;
    if (t < 21850) return [READY, "You have 0 of 40 dreams", 0];   // the Goal is written once typing stops
    var fps = " (3.1 s a frame)";
    if (t < R0) return ["Starting...", "You have 0 of 40 dreams", 0];
    if (t < LATER) {
      var f = Math.min(320, 1 + Math.floor((t - R0) / 150));
      return ["Rendering dream 32625: frame " + f + " of 320", "You have 0 of 40 dreams" + (f >= 10 ? ", about 12 h left" + fps : ""), 0];
    }
    return ["Rendering dream 32623 \u2192 32609: frame " + (141 + Math.floor((t - LATER) / 3100)) + " of 320",
            "You have 6 of 40 dreams, about 10 h left" + fps, 6 / 40];
  }
  // the storage line: 65 MB a dream until there are some; the Goal is written once typing stops
  function storage(t) {
    if (t < 21150) return "About 65 MB a dream, 240 GB free.";
    if (t < LATER) return "About 65 MB a dream, 2.6 GB for the goal, 240 GB free.";
    return "Dreams use 390 MB, about 2.2 GB more for the goal, 239 GB free.";
  }
  // one GPU: named once the render has found it, not a choice
  function gpu(t) { return t < R0 ? "Auto (the fastest)" : "NVIDIA GeForce RTX 4060"; }
  function clock(t) {                         // 10:24; an hour and three quarters flies by; then ten minutes
    var m = 10 * 60 + 24 + (t >= 21000 ? 1 : 0);
    if (t >= TL0) m += Math.min(105, Math.floor((t - TL0) / ((TL1 - TL0) / 105)));
    if (t >= WC0) m += Math.min(10, Math.floor((t - WC0) / 160));
    var h = Math.floor(m / 60), mm = m % 60;
    return (h % 12 || 12) + ":" + (mm < 10 ? "0" : "") + mm + (h < 12 ? " AM" : " PM");
  }

  // ------------------------------------------------------------------ the dreams: clips of real renders

  // which clip covers the screen at t, how much (it fades in from black; Preview ends with the key), and where in it
  function dreamAt(t) {
    for (var i = 0; i < CLIPS.length; i++) {
      var c = CLIPS[i];
      if (t >= c.t0 && t < c.t1) return { clip: c, at: (t - c.t0) / 1000, cover: span(t, c.t0, c.t0 + (i ? 600 : 250)) };
    }
    return null;
  }
  // the clips follow the demo's clock: they play while it plays, and a jump or a drift of a third of a second moves them
  function dream(t, force) {
    var s = dreamAt(t), box = $("d-dream"), go = running();
    style(box, "opacity", s ? s.cover.toFixed(3) : "0");
    style(box, "visibility", s && s.cover > 0 ? "visible" : "hidden");
    CLIPS.forEach(function (c) {
      var v = $(c.id), mine = !!s && s.clip === c;
      cls(c.id, "on", mine);
      if (!mine) { if (!v.paused) v.pause(); return; }
      var want = Math.min(s.at, (v.duration || 99) - 0.05);
      if (force || Math.abs(v.currentTime - want) > 0.33) { try { v.currentTime = want; } catch (e) { /* not loaded yet */ } }
      if (go && v.paused) { var p = v.play(); if (p && p.catch) p.catch(function () {}); }
      else if (!go && !v.paused) v.pause();
    });
  }
  // a clip still loading holds the demo (at most 4 s) instead of letting it run on without its picture
  var held = 0;
  function waiting(dt) {
    var s = dreamAt(T);
    if (!s) { held = 0; return false; }
    var v = $(s.clip.id);
    if (v.error || v.readyState >= 3 || held > 4000) return false;
    held += dt;
    return true;
  }
  function loadDreams() { CLIPS.forEach(function (c) { var v = $(c.id); v.preload = "auto"; v.load(); }); }

  // ------------------------------------------------------------------ positions and tweens

  function center(el) {                       // in stage units; transforms are ignored on purpose
    var x = el.offsetWidth / 2, y = el.offsetHeight / 2;
    while (el && el !== stage) { x += el.offsetLeft; y += el.offsetTop; el = el.offsetParent; }
    return [x, y];
  }
  function resolve() {                        // a target: an element's id, [id, dx] (left of a wide label's centre), or [x, y]
    targets = M.map(function (m) {
      var g = m[2];
      if (typeof g === "string") return center($(g));
      if (typeof g[0] === "string") { var c = center($(g[0])); return [c[0] + g[1], c[1]]; }
      return g;
    });
  }
  function ease(k) { return k < 0.5 ? 4 * k * k * k : 1 - Math.pow(-2 * k + 2, 3) / 2; }
  function clamp(v, a, b) { return Math.max(a, Math.min(b, v)); }
  function span(t, a, b) { return clamp((t - a) / (b - a), 0, 1); }
  function cursorAt(t) {
    var p = [700, 470];
    for (var i = 0; i < M.length; i++) {
      var m = M[i], q = targets[i];
      if (t <= m[0]) break;
      if (t < m[1]) {
        var k = ease((t - m[0]) / (m[1] - m[0]));
        return [p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k];
      }
      p = q;
    }
    return p;
  }
  function ripple(p) {
    var r = document.createElement("i");
    r.className = "ripple";
    r.style.left = p[0] + "px";
    r.style.top = p[1] + "px";
    stage.appendChild(r);
    setTimeout(function () { r.remove(); }, 600);
  }
  function style(el, prop, v) { if (el["_" + prop] !== v) { el["_" + prop] = v; el.style[prop] = v; } }
  function width(el, k) {                     // only touches the page when the value changes
    style(el, "width", (clamp(k, 0, 1) * 100).toFixed(1) + "%");
  }
  function setupBar(t) {                      // the setup's bar: unpacking, installing, adding the screen saver
    if (t < 8300) return 0.02;
    if (t < 10200) return 0.06 + 0.82 * (t - 8300) / 1900;
    return t < 10550 ? 0.9 : 1;
  }

  function frame(force) {
    var p = cursorAt(T);
    cursor.style.transform = "translate(" + p[0].toFixed(1) + "px," + p[1].toFixed(1) + "px)";
    width($("d-bar"), setupBar(T));
    var r = render(T);
    if (r) {
      text("d-rstat", r[0]);
      text("d-rdet", r[1]);
      width($("d-rbar"), r[2]);
    } else width($("d-rbar"), 0);
    text("d-stor", storage(T));
    var g = $("d-gpu").firstChild, gn = gpu(T);
    if (g.textContent !== gn) g.textContent = gn;
    text("d-clock", clock(T));
    text("d-lapse-t", clock(T));
    dream(T, force);
    var c = 0;
    while (c + 1 < STEPS.length && T >= STEPS[c + 1].at) c++;
    for (var i = 0; i < bars.length; i++) {
      var a = STEPS[i].at, b = i + 1 < STEPS.length ? STEPS[i + 1].at : END;
      width(bars[i], (T - a) / (b - a));
    }
    if (c !== chapter) {
      chapter = c;
      for (var j = 0; j < items.length; j++) items[j].classList.toggle("now", j === c);
      cap.textContent = (c + 1) + ". " + STEPS[c].text;
    }
  }

  function seek(t) {
    stage.classList.add("instant");
    reset();
    next = 0;
    while (next < E.length && E[next][0] <= t) E[next++][1](true);
    T = t;
    layout();
    frame(true);
    void stage.offsetWidth;
    stage.classList.remove("instant");
  }

  // the screen fits the box; a small box follows the action instead
  function layout() {
    var bw = box.clientWidth, bh = box.clientHeight;
    if (!bw || !bh) return;
    var fit = Math.max(bw / W, bh / H), s = fit, tx = 0, ty = 0;
    zoomed = bw < 760;
    if (zoomed) {
      var f = focus;
      s = Math.max(fit, Math.min(bw / f[2], bh / f[3], 0.85));     // never bigger than life
      tx = Math.min(0, Math.max(bw - W * s, bw / 2 - (f[0] + f[2] / 2) * s));
      ty = Math.min(0, Math.max(bh - H * s, bh / 2 - (f[1] + f[3] / 2) * s));
    }
    stage.style.transform = "translate(" + tx.toFixed(1) + "px," + ty.toFixed(1) + "px) scale(" + s.toFixed(4) + ")";
  }

  // ------------------------------------------------------------------ playing

  function running() { return built && details.open && inView && !document.hidden && playing; }
  function tick(now) {
    raf = 0;
    if (!running()) return;
    var dt = lastNow ? Math.min(100, now - lastNow) : 0;
    lastNow = now;
    if (!waiting(dt)) T += dt;
    while (next < E.length && E[next][0] <= T) E[next++][1](false);
    frame(false);
    if (T >= END) {                           // the whole flow has played: fold away, ready to play again
      finished = true;
      details.open = false;
      return;
    }
    raf = requestAnimationFrame(tick);
  }
  function kick() {
    // nothing moves while nobody can see it: paused, scrolled away, closed or a hidden tab
    stage.classList.toggle("paused", !running());
    playBtn.classList.toggle("paused", !playing);
    playBtn.setAttribute("aria-label", playing ? "Pause" : "Play");
    steps.classList.toggle("playing", details.open);
    if (built) dream(T, false);
    if (running() && !raf) { lastNow = 0; raf = requestAnimationFrame(tick); }
  }
  function jump(i) {
    seek(calm && !playing ? STEPS[i].still : STEPS[i].at);
    kick();
  }

  function build() {
    built = true;
    stage = document.createElement("div");
    stage.className = "stage";
    stage.setAttribute("aria-hidden", "true");
    stage.innerHTML = html();
    box.appendChild(stage);
    cursor = $("d-cursor");
    loadDreams();
    CLIPS.forEach(function (c) { $(c.id).addEventListener("loadeddata", function () { dream(T, true); }); });
    STEPS.forEach(function (s, i) {
      var b = document.createElement("button");
      b.type = "button";
      b.setAttribute("aria-label", "Step " + (i + 1) + ": " + s.text);
      var fill = document.createElement("span");
      b.appendChild(fill);
      bars.push(fill);
      b.addEventListener("click", function () { jump(i); });
      chaptersEl.appendChild(b);
    });
    for (var i = 0; i < items.length; i++) {
      (function (n) {
        items[n].addEventListener("click", function () { if (details.open) jump(n); });
      })(i);
    }
    playBtn.addEventListener("click", function () { playing = !playing; kick(); });
    new ResizeObserver(function () {
      stage.classList.add("instant");
      layout();
      void stage.offsetWidth;
      stage.classList.remove("instant");
    }).observe(box);
    new IntersectionObserver(function (es) { inView = es[0].isIntersecting; kick(); }).observe(box);
    document.addEventListener("visibilitychange", kick);
    resolve();
    if (document.fonts && document.fonts.ready) document.fonts.ready.then(function () { resolve(); frame(true); });
    seek(calm ? STEPS[0].still : 0);
  }

  // every opening plays the whole flow from the start
  var finished = false;
  details.addEventListener("toggle", function () {
    if (details.open && !built) build();
    else if (details.open) {
      playing = !calm;
      seek(calm ? STEPS[0].still : 0);
    }
    if (finished && !details.open && summaryLen) summaryLen.textContent = "again";
    if (built) kick();
    if (!details.open && steps) {
      steps.classList.remove("playing");
      for (var i = 0; i < items.length; i++) items[i].classList.remove("now");
      chapter = -1;
    }
  });
})();

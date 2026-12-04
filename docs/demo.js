/* "Watch it install": a drawn Windows 11 desktop that walks through the set-up steps: the download and Windows'
   warning, the setup, the settings' Preview, a render goal, then the screen saver. The dreams are fractal flames
   drawn live (Scott Draves's algorithm, the one the Electric Sheep render with). Seek-safe: any moment is the
   start state plus every event up to it, so the chapter buttons, the steps list and the loop all jump exactly.
   Drawn at 1280 x 800 and scaled; in a narrow box it zooms to the part that matters. Nothing runs until it's
   opened. */
(function () {
  "use strict";
  var details = document.getElementById("demo");
  if (!details || !window.requestAnimationFrame || !window.ResizeObserver) return;
  details.classList.add("demo-on");

  var calm = matchMedia("(prefers-reduced-motion: reduce)").matches;
  var W = 1280, H = 800, END = 50000;        // at the end the demo folds itself away; opening it plays it again
  var STEPS = [
    { at: 0, still: 7200, text: "Download. Run it. Install." },
    { at: 11000, still: 12400, text: "Finish: Use as my screen saver." },
    { at: 16000, still: 19800, text: "Settings: Preview." },
    { at: 23500, still: 29600, text: "Render: a Goal, then Start." },
    { at: 34500, still: 46200, text: "Walk away. It dreams." }
  ];
  // where to look when the box is too small for the whole screen: x, y, w, h
  var F = {
    all: [0, 0, W, H], desk: [0, 0, 620, 400], smart: [370, 140, 540, 450], uac: [380, 240, 520, 330],
    setup: [346, 110, 588, 500], set: [340, 44, 600, 660], render: [350, 420, 580, 280]
  };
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
    function cb(t, x, y, w) { return '<div class="cb"' + at(x, y, w, 13) + ">" + t + CHEV + "</div>"; }
    function pb(t, x, y, w, i, cls) { return '<div class="pb' + (cls ? " " + cls : "") + '"' + id(i) + at(x, y, w, 15) + ">" + t + "</div>"; }
    return '<div class="win set" id="d-set">' + bar("uDream Screensaver", CLOSE) + '<div class="body">' +
      gb("Dreams", 7, 4, 308, 44) +
      lt("Folders", 14, 18, 40) + ed("C:\\ProgramData\\uDream\\Dreams;C:\\ProgramData\\ElectricSheep\\content\\mpeg", 58, 16, 198) +
      pb("Add...", 260, 15, 48) + lt("172 dreams found (60 loops)", 58, 33, 250) +
      gb("Screens", 7, 52, 308, 64) +
      lt("Use", 14, 66, 40) + cb("All screens", 58, 64, 90) + lt("Layout", 164, 66, 44) + cb("Independent", 210, 64, 98) +
      lt("Wide", 14, 82, 40) + cb("Fill", 58, 80, 90) + lt("Tall", 164, 82, 44) + cb("Turn 90&deg;", 210, 80, 98) +
      lt("Span", 14, 98, 40) + cb("Fill", 58, 96, 90) +
      gb("Playback", 7, 120, 308, 68) +
      lt("Frame rate", 14, 134, 42) + cb("60", 58, 132, 50) + lt("Speed", 164, 134, 44) + ed("1", 210, 132, 36) + lt("x", 250, 134, 20) +
      lt("Loop plays", 14, 151, 42) + ed("2", 58, 149, 36, "", true) + lt("Fade", 164, 151, 44) + ed("1", 210, 149, 36) +
      lt("s", 250, 151, 20) +
      lt("Log file", 14, 168, 42) + ed("", 58, 166, 250) +
      gb("Render", 7, 192, 308, 88) +
      lt("Goal", 14, 206, 40) + ed("", 58, 204, 40, "d-goal", true) + lt("dreams", 104, 206, 100, "d-gnote") +
      '<div class="ck"' + at(210, 205, 98, 12) + "><i></i>Start with Windows</div>" +
      lt("", 14, 222, 294, "d-rstat") +
      '<div class="prog"' + at(14, 234, 294, 8) + '><i id="d-rbar"></i></div>' +
      lt("", 14, 245, 294, "d-rdet") +
      pb("Start", 14, 259, 56, "d-start") + pb("Pause", 74, 259, 56, "d-pause", "off") +
      pb("Stop", 134, 259, 56, "d-stop", "off") + pb("Log", 252, 259, 56) +
      '<div class="link"' + at(9, 285, 304, 10) + ">Dreams: artwork by Scott Draves and the <a>Electric Sheep</a> (CC BY-NC).</div>" +
      pb("Preview", 7, 300, 56, "d-prev", "def") + pb("OK", 201, 300, 54, "d-ok") + pb("Cancel", 261, 300, 54) +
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

      // the screen saver, over everything; any key ends a preview
      '<div class="dream" id="d-dream"><canvas id="d-flame" width="' + FW + '" height="' + FH + '"></canvas></div>' +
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
    on("d-short", false);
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
    cls("d-prev", "def", true);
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

  // 3. In the settings, press Preview: a dream on the whole screen, until a key
  move(16000, 16800, "d-prev");
  click(17000);
  at(17000, function () { cls("d-prev", "pressed", true); });
  at(17150, function () { cls("d-prev", "pressed", false); cls("d-cursor", "gone", true); });
  at(21600, function () { on("d-key", true); });
  at(22000, function () { cls("d-key", "down", true); });
  at(22350, function () { $("d-key").classList.remove("on", "down"); });
  at(22450, function () { cls("d-cursor", "gone", false); });

  // 4. Render: a Goal, then Start
  at(23500, look(F.render));
  move(23600, 24300, "d-goal");
  click(24500);
  at(24500, function () { cls("d-goal", "focus", true); cls("d-prev", "def", false); cls("d-ok", "def", true); });
  at(24900, function () { goal("4"); });
  at(25150, function () { goal("40"); });
  move(25500, 26200, "d-start");
  click(26400);
  at(26400, function () { cls("d-start", "pressed", true); cls("d-goal", "focus", false); });
  at(26550, function () {
    cls("d-start", "pressed", false);
    cls("d-start", "off", true);
    cls("d-pause", "off", false);
    cls("d-stop", "off", false);
    text("d-gnote", "of 1067 dreams");
  });

  // 5. Walk away: OK, the pointer rests, the minutes pass, it dreams
  at(34500, look(F.set));
  move(34600, 35300, "d-ok");
  click(35500);
  at(35500, function () { cls("d-ok", "pressed", true); });
  at(35700, function () { on("d-set", false); on("d-tb-set", false); focus = F.all; layout(); });
  move(35900, 36900, [1190, 650]);
  at(37100, function () { cls("d-cursor", "gone", true); });

  E.sort(function (a, b) { return a[0] - b[0]; });

  // the render, from T: the batch starts, renders a loop's frames (sped up), encodes it, starts the next
  var R0 = 27200, ENC = 31500, R1 = 32300, FPS = 320 / (ENC - R0);
  function render(t) {
    if (t < 26550) return null;
    var eta = ", about 12 h left (3.1 s a frame)";
    if (t < R0) return ["Starting...", "You have 0 of 40 dreams", 0];
    if (t < ENC) return ["Rendering dream 31877: frame " + (1 + Math.floor((t - R0) * FPS * 0.997)) + " of 320", "You have 0 of 40 dreams" + eta, 0];
    if (t < R1) return ["Encoding dream 31877...", "You have 0 of 40 dreams" + eta, 0];
    return ["Rendering dream 31877 \u2192 32286: frame " + Math.min(320, 1 + Math.floor((t - R1) * FPS)) + " of 320",
            "You have 1 of 40 dreams" + eta, 1 / 40];
  }
  function clock(t) {
    var m = t < 37300 ? 24 : Math.min(34, 24 + Math.floor((t - 37300) / 160));
    return "10:" + m + " AM";
  }

  // ------------------------------------------------------------------ the dreams: fractal flames, drawn live

  var FW = 352, FH = 220, LOOP = 5333;        // a loop turns once in 160 frames at 30 fps, as the sheep do
  var P0 = 17300, P1 = 22350, WK = 39000, E0 = 44000, E1 = 48500;
  function dreamAt(t) {                       // what's on the screen saver at t, or null
    if (t >= P0 && t < P1)
      return { cover: span(t, P0, P0 + 250) * (1 - span(t, 22000, P1)), glow: span(t, P0 + 150, P0 + 1150),
               a: "prev", ta: 0.4 + 2 * Math.PI * (t - P0) / LOOP };
    if (t < WK) return null;
    var u = t - WK, s = { cover: span(t, WK, WK + 600), glow: span(t, WK + 400, WK + 1400), a: "one", ta: 2 * Math.PI * u / LOOP };
    if (t >= E0) { s.b = "two"; s.tb = 2 * Math.PI * (t - E0) / LOOP; s.k = ease(span(t, E0, E1)); }
    return s;
  }

  var VARS = 17, MAXV = 3, THETA = { 5: 1, 6: 1, 7: 1, 8: 1, 9: 1, 10: 1, 11: 1 };
  function hexes(list) {                      // a palette of 256 colours through the given stops
    var p = new Float32Array(256 * 3);
    var c = list.map(function (h) { return [parseInt(h.substr(1, 2), 16), parseInt(h.substr(3, 2), 16), parseInt(h.substr(5, 2), 16)]; });
    for (var i = 0; i < 256; i++) {
      var u = i / 255 * (c.length - 1), k = Math.min(c.length - 2, Math.floor(u)), f = u - k;
      for (var j = 0; j < 3; j++) p[i * 3 + j] = c[k][j] + (c[k + 1][j] - c[k][j]) * f;
    }
    return p;
  }
  function genome(seed) {                     // a random flame, as the sheep's first generation were: 2-3 xforms
    var s = seed * 2654435761 | 0 || 1;
    function u() { s ^= s << 13; s ^= s >>> 17; s ^= s << 5; return (s >>> 0) / 4294967296; }
    for (var z = 0; z < 5; z++) u();
    var n = 2 + Math.floor(u() * 2), xf = [];
    for (var i = 0; i < n; i++) {
      var v = {}, k = 1 + Math.floor(u() * 2), sum = 0, key;
      for (var j = 0; j < k; j++) v[Math.floor(u() * VARS)] = 0.3 + u() * 0.7;
      for (key in v) sum += v[key];
      for (key in v) v[key] = +(v[key] / sum).toFixed(3);
      xf.push({ w: +(0.25 + u()).toFixed(3), color: n > 1 ? i / (n - 1) : 0,
                c: [0, 0, 0, 0, 0, 0].map(function () { return +(u() * 2 - 1).toFixed(3); }), v: v });
    }
    return { xf: xf };
  }
  function turn(x, th) {                      // a loop: every xform's linear part turned by th
    if (!x) return null;
    var cs = Math.cos(th), sn = Math.sin(th), c = x.c;
    return { w: x.w, color: x.color, v: x.v,
             c: [cs * c[0] - sn * c[1], sn * c[0] + cs * c[1], cs * c[2] - sn * c[3], sn * c[2] + cs * c[3], c[4], c[5]] };
  }
  function pose(a, ta, b, tb, k) {            // an edge: genome a turning into b, k of the way
    var n = Math.max(a.xf.length, b ? b.xf.length : 0), out = [];
    for (var i = 0; i < n; i++) {
      var x = turn(a.xf[i], ta), y = b ? turn(b.xf[i], tb) : null;
      if (!b || k <= 0) { if (x) out.push(x); }
      else if (k >= 1) { if (y) out.push(y); }
      else if (x && y) {
        var v = {}, key;
        for (key in x.v) v[key] = (v[key] || 0) + x.v[key] * (1 - k);
        for (key in y.v) v[key] = (v[key] || 0) + y.v[key] * k;
        out.push({ w: x.w + (y.w - x.w) * k, color: x.color + (y.color - x.color) * k, v: v,
                   c: x.c.map(function (q, j) { return q + (y.c[j] - q) * k; }) });
      } else if (x) out.push({ w: x.w * (1 - k), color: x.color, v: x.v, c: x.c });
      else out.push({ w: y.w * k, color: y.color, v: y.v, c: y.c });
    }
    return out;
  }
  function vary(id, w, tx, ty, r2, rr, th, o, u) {   // one variation of the point, added into o
    var a, b, PI = Math.PI;
    switch (id) {
      case 0: o[0] += w * tx; o[1] += w * ty; break;                                   // linear
      case 1: o[0] += w * Math.sin(tx); o[1] += w * Math.sin(ty); break;               // sinusoidal
      case 2: o[0] += w * tx / r2; o[1] += w * ty / r2; break;                         // spherical
      case 3: a = Math.sin(r2); b = Math.cos(r2); o[0] += w * (tx * a - ty * b); o[1] += w * (tx * b + ty * a); break;   // swirl
      case 4: o[0] += w * (tx - ty) * (tx + ty) / rr; o[1] += w * 2 * tx * ty / rr; break;   // horseshoe
      case 5: o[0] += w * th / PI; o[1] += w * (rr - 1); break;                       // polar
      case 6: o[0] += w * rr * Math.sin(th + rr); o[1] += w * rr * Math.cos(th - rr); break;   // handkerchief
      case 7: o[0] += w * rr * Math.sin(th * rr); o[1] -= w * rr * Math.cos(th * rr); break;   // heart
      case 8: a = th / PI; o[0] += w * a * Math.sin(PI * rr); o[1] += w * a * Math.cos(PI * rr); break;   // disc
      case 9: o[0] += w / rr * (Math.cos(th) + Math.sin(rr)); o[1] += w / rr * (Math.sin(th) - Math.cos(rr)); break;   // spiral
      case 10: o[0] += w * Math.sin(th) / rr; o[1] += w * rr * Math.cos(th); break;   // hyperbolic
      case 11: o[0] += w * Math.sin(th) * Math.cos(rr); o[1] += w * Math.cos(th) * Math.sin(rr); break;   // diamond
      case 12: a = Math.sqrt(rr); b = Math.atan2(ty, tx) / 2 + (u() < 0.5 ? PI : 0);   // julia
               o[0] += w * a * Math.cos(b); o[1] += w * a * Math.sin(b); break;
      case 13: a = 4 / (r2 + 4); o[0] += w * a * tx; o[1] += w * a * ty; break;       // bubble
      case 14: a = 2 / (rr + 1); o[0] += w * a * ty; o[1] += w * a * tx; break;       // fisheye
      case 15: a = Math.exp(tx - 1); b = PI * ty; o[0] += w * a * Math.cos(b); o[1] += w * a * Math.sin(b); break;   // exponential
      case 16: o[0] += w * Math.sin(tx); o[1] += w * ty; break;                       // cylinder
    }
  }
  function Flames(W, H) {                     // the chaos game into a histogram, then log density and gamma
    var hist = new Float32Array(W * H * 4), img = null, pick = new Uint8Array(256), o = [0, 0];
    var C = new Float64Array(48), COL = new Float64Array(8), VID = new Int8Array(MAXV * 8), VW = new Float64Array(MAXV * 8);
    var NV = new Int8Array(8), NT = new Int8Array(8), seed = 0x2545f491;
    function load(xfs) {
      var tot = 0, n = Math.min(8, xfs.length), i, k;
      for (i = 0; i < n; i++) {
        var x = xfs[i], m = 0, key;
        tot += x.w;
        for (k = 0; k < 6; k++) C[i * 6 + k] = x.c[k];
        COL[i] = x.color;
        NT[i] = 0;
        for (key in x.v) if (m < MAXV && x.v[key]) { VID[i * MAXV + m] = +key; VW[i * MAXV + m] = x.v[key]; m++; if (THETA[key]) NT[i] = 1; }
        NV[i] = m;
      }
      for (i = 0; i < 256; i++) {
        var acc = 0;
        for (k = 0; k < n - 1; k++) { acc += xfs[k].w / tot; if ((i + 0.5) / 256 < acc) break; }
        pick[i] = k;
      }
    }
    // n points of the chaos game, on top of what's there faded by keep (a little motion blur, as the sheep have)
    function splat(xfs, pal, cam, n, keep, plot) {
      var i, s = seed;
      if (!plot) {
        if (keep <= 0) hist.fill(0);
        else for (i = 0; i < hist.length; i++) hist[i] *= keep;
      }
      load(xfs);
      function u() { s ^= s << 13; s ^= s >>> 17; s ^= s << 5; return (s >>> 0) / 4294967296; }
      var sc = plot ? 0 : cam.s, ox = plot ? 0 : W / 2 - cam.cx * sc, oy = plot ? 0 : H / 2 - cam.cy * sc;
      var x = u() * 2 - 1, y = u() * 2 - 1, col = u();
      for (i = -20; i < n; i++) {
        var f = pick[(u() * 256) | 0], p6 = f * 6, vo = f * MAXV;
        var tx = C[p6] * x + C[p6 + 2] * y + C[p6 + 4], ty = C[p6 + 1] * x + C[p6 + 3] * y + C[p6 + 5];
        var r2 = tx * tx + ty * ty + 1e-12, rr = Math.sqrt(r2), th = NT[f] ? Math.atan2(tx, ty) : 0;
        o[0] = 0; o[1] = 0;
        for (var m = 0; m < NV[f]; m++) vary(VID[vo + m], VW[vo + m], tx, ty, r2, rr, th, o, u);
        x = o[0]; y = o[1];
        if (!(x > -1e9 && x < 1e9 && y > -1e9 && y < 1e9)) { x = u() * 2 - 1; y = u() * 2 - 1; }
        col = (col + COL[f]) * 0.5;
        if (i < 0) continue;
        if (plot) { plot(x, y); continue; }
        var px = (x * sc + ox) | 0, py = (y * sc + oy) | 0;
        if (px < 0 || py < 0 || px >= W || py >= H) continue;
        var h = (py * W + px) * 4, q = (col * 255.99 | 0) * 3;
        hist[h] += pal[q]; hist[h + 1] += pal[q + 1]; hist[h + 2] += pal[q + 2]; hist[h + 3] += 1;
      }
      seed = s;
    }
    function show(ctx, density) {
      if (!img) img = ctx.createImageData(W, H);
      var d = img.data, k2 = 1 / density, ig = 1 / 2.5;
      for (var i = 0; i < hist.length; i += 4) {
        var a = hist[i + 3];
        if (a > 0.01) {
          var g = Math.pow(Math.log(1 + a * k2) / Math.LN10, ig) / a;
          d[i] = hist[i] * g; d[i + 1] = hist[i + 1] * g; d[i + 2] = hist[i + 2] * g;
        } else d[i] = d[i + 1] = d[i + 2] = 0;
        d[i + 3] = 255;
      }
      ctx.putImageData(img, 0, 0);
    }
    function fit(poses) {                     // a camera that holds every pose given (a loop's turns, or one moment)
      var xs = [], ys = [];
      poses.forEach(function (xfs) { splat(xfs, null, null, 24000 / poses.length, 1, function (x, y) { xs.push(x); ys.push(y); }); });
      xs.sort(function (p, q) { return p - q; });
      ys.sort(function (p, q) { return p - q; });
      var lo = Math.floor(xs.length * 0.03), hi = Math.floor(xs.length * 0.97);
      var x0 = xs[lo], x1 = xs[hi], y0 = ys[lo], y1 = ys[hi];
      return { cx: (x0 + x1) / 2, cy: (y0 + y1) / 2, s: Math.min(W / (x1 - x0), H / (y1 - y0)) * 0.9 };
    }
    return { splat: splat, show: show, fit: fit };
  }

  var flames = null, D = null, ctx = null, pts = 40000, lastDream = -1e9, palMix = new Float32Array(768);
  function dreams() {                         // made when first needed
    if (D) return D;
    flames = Flames(FW, FH);
    ctx = $("d-flame").getContext("2d");
    function make(seed, stops) {
      var g = genome(seed), turns = [];
      for (var i = 0; i < 6; i++) turns.push(pose(g, i * Math.PI / 3));
      g.pal = hexes(stops);
      g.cam = flames.fit(turns);
      return g;
    }
    D = { prev: make(17, ["#0b0f3a", "#2b6cff", "#44aaff", "#3ddc84", "#fff3a0"]),
          one: make(1, ["#1a0630", "#7b2ff7", "#ff4fa3", "#ffb347", "#fff4d6"]),
          two: make(60, ["#04202e", "#0f8fa8", "#3ddc84", "#c8ff6a", "#ffffff"]) };
    // the edge's camera: fitted at nine moments, so the dream fills the screen all the way across
    D.edgeCams = [];
    for (var j = 0; j <= 8; j++) {
      var t = E0 + (E1 - E0) * j / 8, s = dreamAt(t);
      D.edgeCams.push(j === 0 ? D.one.cam : j === 8 ? D.two.cam : flames.fit([pose(D.one, s.ta, D.two, s.tb, s.k)]));
    }
    return D;
  }
  function dream(t, force) {
    var s = dreamAt(t), box = $("d-dream");
    style(box, "opacity", s ? s.cover.toFixed(3) : "0");
    style(box, "visibility", s && s.cover > 0 ? "visible" : "hidden");
    if (!s || s.cover <= 0) { lastDream = -1e9; return; }
    style($("d-flame"), "opacity", s.glow.toFixed(3));
    if (!force && Math.abs(t - lastDream) < 33) return;    // about 30 drawings a second
    var fresh = force || Math.abs(t - lastDream) > 250;
    lastDream = t;
    var d = dreams(), a = d[s.a], b = s.b ? d[s.b] : null, k = s.k || 0, pal = a.pal, cam = a.cam;
    if (b && k > 0) {
      for (var i = 0; i < 768; i++) palMix[i] = a.pal[i] + (b.pal[i] - a.pal[i]) * k;
      pal = palMix;
      var e = clamp((t - E0) / (E1 - E0), 0, 1) * 8, j0 = Math.min(7, Math.floor(e)), f = e - j0;
      var c0 = d.edgeCams[j0], c1 = d.edgeCams[j0 + 1];
      cam = { cx: c0.cx + (c1.cx - c0.cx) * f, cy: c0.cy + (c1.cy - c0.cy) * f, s: c0.s * Math.pow(c1.s / c0.s, f) };
    }
    var n = fresh ? pts * 2 : pts, keep = fresh ? 0 : 0.5, t0 = performance.now();
    flames.splat(pose(a, s.ta, b, s.tb, k), pal, cam, n, keep);
    var ms = performance.now() - t0;
    if (!fresh) pts = Math.round(clamp(pts * (ms > 9 ? 0.85 : ms < 5 ? 1.1 : 1), 15000, 90000));
    flames.show(ctx, (fresh ? n : pts / (1 - keep)) / (FW * FH) * 0.5);
  }

  // ------------------------------------------------------------------ positions and tweens

  function center(el) {                       // in stage units; transforms are ignored on purpose
    var x = el.offsetWidth / 2, y = el.offsetHeight / 2;
    while (el && el !== stage) { x += el.offsetLeft; y += el.offsetTop; el = el.offsetParent; }
    return [x, y];
  }
  function resolve() { targets = M.map(function (m) { return typeof m[2] === "string" ? center($(m[2])) : m[2]; }); }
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
    text("d-clock", clock(T));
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
    T += lastNow ? Math.min(100, now - lastNow) : 0;
    lastNow = now;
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

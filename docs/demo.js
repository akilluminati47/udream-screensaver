// The demo film beside the steps: chapters (one per step) and captions from #demo-script. Opening it plays it;
// the step on screen stands out in the list; a chapter or a step jumps there. Until it's filmed ("filmed": true
// in #demo-script, with demo.mp4 and demo.jpg beside the page) it stays hidden and loads nothing.
(function () {
  var demo = document.getElementById("demo"), video = document.getElementById("demo-video");
  var steps = document.getElementById("steps"), bar = document.getElementById("demo-chapters");
  var play = document.getElementById("demo-play"), cap = document.getElementById("demo-cap");
  if (!demo || !video || !steps) return;
  var data = JSON.parse(document.getElementById("demo-script").textContent);
  if (!data.filmed) return;
  var items = steps.querySelectorAll("li"), marks = [];

  video.poster = video.getAttribute("data-poster");
  video.src = video.getAttribute("data-src");
  demo.hidden = false;

  function end(i) { return i + 1 < data.chapters.length ? data.chapters[i + 1] : (video.duration || 50); }

  data.chapters.forEach(function (at, i) {
    var b = document.createElement("button");
    b.type = "button";
    b.setAttribute("aria-label", "Step " + (i + 1));
    b.appendChild(document.createElement("i"));
    b.addEventListener("click", function () { seek(i); });
    bar.appendChild(b);
    marks.push(b);
  });
  items.forEach(function (li, i) { li.addEventListener("click", function () { if (steps.classList.contains("playing")) seek(i); }); });

  function seek(i) {
    video.currentTime = data.chapters[i] + 0.01;
    video.play();
  }

  function show() {
    var t = video.currentTime, now = 0, text = "";
    data.chapters.forEach(function (at, i) { if (t >= at) now = i; });
    data.captions.forEach(function (c) { if (t >= c[0]) text = c[1]; });
    marks.forEach(function (b, i) {
      b.style.flex = String(end(i) - data.chapters[i]);
      var p = Math.max(0, Math.min(1, (t - data.chapters[i]) / (end(i) - data.chapters[i])));
      b.firstChild.style.width = (p * 100).toFixed(1) + "%";
    });
    items.forEach(function (li, i) { li.classList.toggle("now", i === now); });
    if (cap.textContent !== text) cap.textContent = text;
  }

  demo.addEventListener("toggle", function () {
    if (demo.open) {
      steps.classList.add("playing");
      video.preload = "auto";
      video.play();
    } else {
      video.pause();
      steps.classList.remove("playing");
    }
  });
  play.addEventListener("click", function () { if (video.paused) video.play(); else video.pause(); });
  video.addEventListener("play", function () { play.classList.remove("paused"); play.setAttribute("aria-label", "Pause"); });
  video.addEventListener("pause", function () { play.classList.add("paused"); play.setAttribute("aria-label", "Play"); });
  video.addEventListener("timeupdate", show);
  video.addEventListener("seeked", show);
  video.addEventListener("loadedmetadata", show);
  (function tick() { if (!video.paused) show(); requestAnimationFrame(tick); })();
})();

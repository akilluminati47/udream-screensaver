// Pictures can't be dragged off the page, the demo's too (Chrome, Edge and Safari also stop it in the CSS).
document.addEventListener("dragstart", function (e) {
  if (e.target && e.target.nodeName === "IMG") e.preventDefault();
});

// The GPU's fans, as separate pictures (make_site.py), turned here. They spin up and coast to a stop.
// The big GPU: when the page opens, and again at every click, faster the more you click.
// The small icon by the name: once, when the page opens.
(function () {
  var calm = matchMedia("(prefers-reduced-motion: reduce)").matches;
  var MAX = 2160;                 // degrees a second, flat out

  function pair(a, b, offset) {   // two fans turning together; returns spin(push)
    var angle = 0, speed = 0, last = 0, raf = 0;
    function frame(t) {
      var dt = last ? Math.min(0.05, (t - last) / 1000) : 0;
      last = t;
      angle = (angle + speed * dt) % 360;
      speed *= Math.pow(0.42, dt);  // coasting: down to under half every second
      if (speed < 6) speed = 0;
      a.style.transform = "rotate(" + angle.toFixed(2) + "deg)";
      b.style.transform = "rotate(" + (angle + offset).toFixed(2) + "deg)";
      if (speed) raf = requestAnimationFrame(frame);
      else { raf = 0; last = 0; }
    }
    if (offset) b.style.transform = "rotate(" + offset + "deg)";
    return function (push) {
      speed = Math.min(MAX, speed + push);
      if (!raf) raf = requestAnimationFrame(frame);
    };
  }

  var gpu = document.getElementById("gpu");
  var f1 = document.getElementById("fan1"), f2 = document.getElementById("fan2");
  if (gpu && f1 && f2) {
    var big = pair(f1, f2, 23);   // two fans never in step
    gpu.addEventListener("click", function () { big(calm ? 240 : 900); });
    if (!calm) setTimeout(function () { big(1200); }, 250);
  }

  var mini = document.querySelectorAll(".mini .fan");
  if (mini.length === 2 && !calm) {
    var small = pair(mini[0], mini[1], 0);   // at rest it matches the icon
    setTimeout(function () { small(1200); }, 250);
  }
})();

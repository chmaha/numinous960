(function () {
  var COLOURS = {
    blue:    { name: "Blue", bg0: "#2c2e32", bg1: "#111316", pn: "#1a1c1f", bx: "#141619", ac: "#70b8ff", a2: "#b0d8ff", dk: "#12181f", hv: "#36404b" },
    iris:    { name: "Iris", bg0: "#2e2e32", bg1: "#131316", pn: "#1c1b1f", bx: "#161619", ac: "#b1a9ff", a2: "#d4d0ff", dk: "#17171f", hv: "#3f3e4b" },
    purple:  { name: "Purple", bg0: "#2f2d32", bg1: "#141316", pn: "#1d1b1f", bx: "#171519", ac: "#d19dff", a2: "#e6c9ff", dk: "#1a161f", hv: "#433c4b" },
    crimson: { name: "Crimson", bg0: "#302d30", bg1: "#151214", pn: "#1e1b1c", bx: "#181517", ac: "#ff92ad", a2: "#ffc3d2", dk: "#1e1518", hv: "#4a3a40" },
    green:   { name: "Green", bg0: "#2b2f2f", bg1: "#101413", pn: "#181d1b", bx: "#121716", ac: "#3dd68c", a2: "#94e8c0", dk: "#0e1a15", hv: "#2e443b" },
    slate:   { name: "Slate", bg0: "#2e2e30", bg1: "#131314", pn: "#1c1c1d", bx: "#161617", ac: "#b0b4ba", a2: "#d4d6d9", dk: "#171819", hv: "#3e3f42" },
    teal:    { name: "Teal", bg0: "#292f30", bg1: "#0f1414", pn: "#171d1d", bx: "#111717", ac: "#0bd8b6", a2: "#79ead7", dk: "#0a1a19", hv: "#274441" },
    red:     { name: "Red", bg0: "#302d2f", bg1: "#151213", pn: "#1e1b1c", bx: "#181516", ac: "#ff9592", a2: "#ffc5c3", dk: "#1e1516", hv: "#4a3b3c" },
    brown:   { name: "Brown", bg0: "#2f2e2f", bg1: "#141313", pn: "#1d1c1c", bx: "#171616", ac: "#dbb594", a2: "#ebd6c4", dk: "#1b1816", hv: "#443f3c" }
  };
  var KEY = "numinous960-colour", FIRST = "blue";

  function load() {
    var m = /[?&]colour=([a-z]+)/.exec(window.location.search);
    if (m && COLOURS.hasOwnProperty(m[1])) return m[1];
    try { var c = window.localStorage.getItem(KEY); if (c && COLOURS.hasOwnProperty(c)) return c; } catch (e) {}
    return FIRST;
  }

  function save(c) {
    try { window.localStorage.setItem(KEY, c); } catch (e) {}
  }

  function apply(c) {
    var root = document.documentElement;
    Object.keys(COLOURS[c]).forEach(function (k) { if (k !== "name") root.style.setProperty("--" + k, COLOURS[c][k]); });
    document.querySelectorAll("img[data-shot]").forEach(function (img) {
      var src = "img/" + c + "/" + img.getAttribute("data-shot") + ".webp";
      if (img.getAttribute("src") !== src) img.src = src;
    });
    document.querySelectorAll(".swatch").forEach(function (b) {
      b.setAttribute("aria-pressed", b.getAttribute("data-colour") === c ? "true" : "false");
    });
    document.querySelectorAll("[data-colour-name]").forEach(function (el) { el.textContent = COLOURS[c].name; });
  }

  function buildSwatches() {
    document.querySelectorAll(".swatches").forEach(function (box) {
      Object.keys(COLOURS).forEach(function (c) {
        var b = document.createElement("button");
        b.type = "button";
        b.className = "swatch";
        b.setAttribute("data-colour", c);
        b.setAttribute("aria-label", COLOURS[c].name);
        b.title = COLOURS[c].name;
        b.style.setProperty("--sw", COLOURS[c].ac);
        b.addEventListener("click", function () { save(c); apply(c); });
        box.appendChild(b);
      });
    });
  }

  function buildTabs() {
    document.querySelectorAll("[data-tabs]").forEach(function (group) {
      var buttons = group.querySelectorAll("[role=tab]");
      buttons.forEach(function (btn) {
        btn.addEventListener("click", function () {
          buttons.forEach(function (o) {
            var on = o === btn;
            o.setAttribute("aria-selected", on ? "true" : "false");
            o.tabIndex = on ? 0 : -1;
            document.getElementById(o.getAttribute("aria-controls")).hidden = !on;
          });
        });
        btn.addEventListener("keydown", function (e) {
          if (e.key !== "ArrowRight" && e.key !== "ArrowLeft") return;
          var list = Array.prototype.slice.call(buttons), i = list.indexOf(btn);
          var next = list[(i + (e.key === "ArrowRight" ? 1 : list.length - 1)) % list.length];
          next.focus();
          next.click();
        });
      });
    });
  }

  function buildCallouts() {
    document.querySelectorAll(".annotated").forEach(function (fig) {
      var marks = fig.querySelectorAll(".mark"), items = document.querySelectorAll("[data-for='" + fig.id + "'] li");
      function hi(n, on) {
        marks.forEach(function (m) { if (m.getAttribute("data-n") === n) m.classList.toggle("on", on); });
        items.forEach(function (li) { if (li.getAttribute("data-n") === n) li.classList.toggle("on", on); });
      }
      marks.forEach(function (m) {
        m.addEventListener("mouseenter", function () { hi(m.getAttribute("data-n"), true); });
        m.addEventListener("mouseleave", function () { hi(m.getAttribute("data-n"), false); });
      });
      items.forEach(function (li) {
        li.addEventListener("mouseenter", function () { hi(li.getAttribute("data-n"), true); });
        li.addEventListener("mouseleave", function () { hi(li.getAttribute("data-n"), false); });
      });
    });
  }

  apply(load());
  document.addEventListener("DOMContentLoaded", function () {
    buildSwatches();
    apply(load());
    buildTabs();
    buildCallouts();
    latestRelease();
  });

  function latestRelease() {
    if (!window.fetch) return;
    fetch("https://api.github.com/repos/chmaha/numinous960/releases/latest", { headers: { Accept: "application/vnd.github+json" } })
      .then(function (r) { return r.ok ? r.json() : null; })
      .then(function (rel) {
        if (!rel || !rel.tag_name || !rel.assets) return;
        var version = rel.tag_name.replace(/^v/, "");
        document.querySelectorAll("[data-release=version]").forEach(function (el) { el.textContent = version; });
        rel.assets.forEach(function (a) {
          document.querySelectorAll("[data-asset]").forEach(function (el) {
            if (a.name.slice(-el.dataset.asset.length) === el.dataset.asset) el.href = a.browser_download_url;
          });
          document.querySelectorAll("[data-size]").forEach(function (el) {
            if (a.name.slice(-el.dataset.size.length) === el.dataset.size) el.textContent = Math.round(a.size / 1e6) + " MB";
          });
        });
      })
      .catch(function () {});
  }
})();

// Offline stand-in for the site's own JS, which update.py strips.
// Restores the series page controls: status filters, chapter label mode,
// volume jumps, Quick Jump / Details drawers, chapter search, back-to-top.
(function () {
  "use strict";
  var $ = function (s, r) { return (r || document).querySelector(s); };
  var $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
  var store = {
    get: function (k, d) { try { var v = localStorage.getItem("rz-offline:" + k); return v === null ? d : JSON.parse(v); } catch (e) { return d; } },
    set: function (k, v) { try { localStorage.setItem("rz-offline:" + k, JSON.stringify(v)); } catch (e) {} }
  };

  function closeDialogs() {
    $$("dialog[open]").forEach(function (d) { d.close(); });
  }

  function jump(id) {
    var el = id && document.getElementById(id);
    if (!el) return;
    closeDialogs();
    el.scrollIntoView({ block: "start" });
    try { el.focus({ preventScroll: true }); } catch (e) {}
    history.replaceState(null, "", "#" + id);
  }

  // --- status filters (Translated here / AI / Another site / Coming soon) ---
  var pills = $$(".status-filters .leg-pill");
  var hidden = store.get("hidden", []);
  function applyStatus() {
    pills.forEach(function (p) {
      p.setAttribute("aria-pressed", hidden.indexOf(p.dataset.status) < 0 ? "true" : "false");
    });
    $$(".cb").forEach(function (a) {
      var m = /\bk-(\w+)/.exec(a.className);
      a.style.display = m && hidden.indexOf(m[1]) >= 0 ? "none" : "";
    });
    $$("#volwrap article.vol").forEach(function (v) {
      var all = $$(".cb", v);
      var shown = all.filter(function (a) { return a.style.display !== "none"; });
      v.style.display = all.length && !shown.length ? "none" : "";
    });
  }
  pills.forEach(function (p) {
    p.addEventListener("click", function () {
      var s = p.dataset.status, i = hidden.indexOf(s);
      if (i >= 0) hidden.splice(i, 1); else hidden.push(s);
      store.set("hidden", hidden);
      applyStatus();
    });
  });
  if (pills.length) applyStatus();

  // --- Compact / Full titles ---
  var modes = $$(".chapter-mode [data-mode]");
  function applyMode(m) {
    document.documentElement.setAttribute("data-chips", m);
    modes.forEach(function (b) { b.setAttribute("aria-pressed", b.dataset.mode === m ? "true" : "false"); });
  }
  modes.forEach(function (b) {
    b.addEventListener("click", function () { store.set("mode", b.dataset.mode); applyMode(b.dataset.mode); });
  });
  if (modes.length) applyMode(store.get("mode", "matrix"));

  // --- volume jumps ---
  $$("select.sel").forEach(function (s) {
    s.addEventListener("change", function () { jump(s.value); s.value = ""; });
  });
  $$(".arc-btn[data-arc]").forEach(function (b) {
    b.addEventListener("click", function () { jump(b.dataset.arc); });
  });

  // --- drawers ---
  var quick = $('dialog[aria-label="Quick jump"]');
  $$("button.quick-jump").forEach(function (b) {
    b.addEventListener("click", function () { if (quick) quick.showModal(); });
  });
  $$("button[aria-controls]").forEach(function (b) {
    var d = document.getElementById(b.getAttribute("aria-controls"));
    if (d && d.tagName === "DIALOG") b.addEventListener("click", function () { d.showModal(); });
  });
  $$("dialog").forEach(function (d) {
    $$(".x-button", d).forEach(function (x) { x.addEventListener("click", function () { d.close(); }); });
    d.addEventListener("click", function (e) { if (e.target === d) d.close(); }); // backdrop
  });

  // --- chapter search ---
  var q = $("#rz-query"), list = $("#rz-results"), panel = q && q.closest(".rz-search") && $(".rz-search-panel", q.closest(".rz-search"));
  if (q && list && panel) {
    var items = [];
    $$("#volwrap article.vol").forEach(function (v) {
      var h = $("h2", v), vol = h ? h.textContent.trim() : v.id;
      items.push({ text: vol, label: vol, href: "#" + v.id, vol: "" });
      $$(".cb", v).forEach(function (a) {
        var t = (a.getAttribute("aria-label") || a.textContent).replace(/\s*\(opens.*\)$/, "");
        items.push({ text: vol + " " + t, label: t, href: a.getAttribute("href"), target: a.getAttribute("target"), vol: vol });
      });
    });
    var empty = $(".rz-search-empty", panel);
    var run = function () {
      var words = q.value.toLowerCase().split(/\s+/).filter(Boolean);
      list.textContent = "";
      if (!words.length) { panel.hidden = true; q.setAttribute("aria-expanded", "false"); return; }
      var hits = items.filter(function (it) {
        var t = it.text.toLowerCase();
        return words.every(function (w) { return t.indexOf(w) >= 0; });
      }).slice(0, 60);
      hits.forEach(function (it) {
        var li = document.createElement("li"), a = document.createElement("a");
        li.setAttribute("role", "option");
        a.href = it.href;
        if (it.target) { a.target = it.target; a.rel = "noopener noreferrer"; }
        a.textContent = it.label;
        a.style.cssText = "display:block;padding:8px 10px";
        if (it.vol) { var s = document.createElement("span"); s.textContent = " · " + it.vol; a.appendChild(s); }
        if (it.href.charAt(0) === "#") a.addEventListener("click", function (e) { e.preventDefault(); panel.hidden = true; jump(it.href.slice(1)); });
        li.appendChild(a);
        list.appendChild(li);
      });
      if (empty) empty.hidden = hits.length > 0;
      panel.hidden = false;
      q.setAttribute("aria-expanded", "true");
    };
    q.addEventListener("input", run);
    q.addEventListener("focus", run);
    q.addEventListener("keydown", function (e) {
      if (e.key === "Escape") { q.value = ""; run(); }
      if (e.key === "Enter") { var a = $("a", list); if (a) a.click(); }
    });
    document.addEventListener("click", function (e) { if (!e.target.closest(".rz-search")) panel.hidden = true; });
  }

  // --- back to top ---
  var top = $("#totop");
  if (top) top.addEventListener("click", function () { window.scrollTo({ top: 0 }); });
})();

// Hair Sway.jsx: sways Puppet pins, for hair, cloth and tails in EffectCraft.
//
// Select the pins that should move and leave the root pin unselected, then click Apply.
// With no pins selected, the first pin of the layer is the root and all the others sway.
// Pins further from the root move more and later, so the motion runs down the strand.
// Apply again with other settings to update; Remove takes the sway off again.
(function hairSway(thisObj) {
  var MARK = "// Hair Sway";
  var ui = thisObj instanceof Panel ? thisObj : new Window("palette", "Hair Sway", undefined, { resizeable: true });
  ui.orientation = "column";
  ui.alignChildren = ["fill", "top"];
  ui.spacing = 6;

  function row(id, label, value, min, max, digits) {
    var g = ui.add("group");
    var name = g.add("statictext", undefined, label);
    name.preferredSize.width = 80;
    var s = g.add("slider", undefined, value, min, max, { name: id });
    s.preferredSize.width = 130;
    var t = g.add("edittext", undefined, value.toFixed(digits), { name: id + "Text" });
    t.characters = 5;
    s.onChanging = s.onChange = function () { t.text = s.value.toFixed(digits); };
    t.onChange = function () {
      var v = parseFloat(t.text);
      if (isNaN(v)) v = value;
      s.value = Math.max(min, Math.min(max, v));
      t.text = v.toFixed(digits);
    };
    return function () { var v = parseFloat(t.text); return isNaN(v) ? value : v; };
  }

  var amount = row("amount", "Amount (px)", 15, 0, 100, 0);
  var speed = row("speed", "Speed", 0.5, 0.05, 3, 2);
  var delay = row("delay", "Tip delay (s)", 0.3, 0, 1, 2);
  var random = row("random", "Random %", 30, 0, 100, 0);
  var angle = row("angle", "Direction", 0, -180, 180, 0);

  var buttons = ui.add("group");
  var apply = buttons.add("button", undefined, "Apply", { name: "apply" });
  var remove = buttons.add("button", undefined, "Remove", { name: "remove" });
  var status = ui.add("statictext", undefined, "Select the pins that should move.", { name: "status" });

  function pinsIn(group, out) {
    for (var i = 1; i <= group.numProperties; i++) {
      var p = group.property(i);
      if (p.propertyType === PropertyType.PROPERTY) continue;
      if (p.matchName === "pin") {
        // Starch, Overlap and Bend pins have no Position to sway.
        var pos = p.property("Position");
        if (pos && pos.canSetExpression) out.push({ pos: pos, selected: p.selected || pos.selected });
      } else pinsIn(p, out);
    }
    return out;
  }

  // Each Puppet effect of each selected layer, as a list of its pins.
  function rigs() {
    var c = app.project.activeItem;
    if (!(c instanceof CompItem)) { status.text = "Open a composition first."; return []; }
    var all = [], layers = c.selectedLayers;
    for (var i = 0; i < layers.length; i++) {
      var fx = layers[i].property("ADBE Effect Parade");
      if (!fx) continue;
      for (var j = 1; j <= fx.numProperties; j++) {
        if (fx.property(j).matchName !== "ADBE FreePin3") continue;
        var pins = pinsIn(fx.property(j), []);
        if (pins.length) all.push(pins);
      }
    }
    if (!all.length) status.text = "Select a layer with Puppet pins.";
    return all;
  }

  function split(pins) {
    var move = [], hold = [];
    for (var i = 0; i < pins.length; i++) (pins[i].selected ? move : hold).push(pins[i]);
    if (!move.length || !hold.length) return { hold: [pins[0]], move: pins.slice(1) };
    return { hold: hold, move: move };
  }

  function rest(pin) { return pin.pos.numKeys ? pin.pos.keyValue(1) : pin.pos.valueAtTime(0, true); }

  function distance(pin, holds) {
    var a = rest(pin), best = Infinity;
    for (var i = 0; i < holds.length; i++) {
      var b = rest(holds[i]);
      best = Math.min(best, Math.sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1])));
    }
    return best;
  }

  function isOurs(pin) { return pin.pos.expression.indexOf(MARK) === 0; }

  function expression(k, seed) {
    var a = angle() * Math.PI / 180, r = Math.max(0, Math.min(100, random())) / 100;
    return [
      MARK,
      "var swayAmount = " + (amount() * k).toFixed(3) + ", swaySpeed = " + speed().toFixed(3) + ", swayDelay = " + (delay() * k).toFixed(3) + ", swayRandom = " + r.toFixed(2) + ";",
      "var swayT = (time - swayDelay) * swaySpeed * 2 * Math.PI;",
      "var sway = swayAmount * ((1 - swayRandom) * Math.sin(swayT) + swayRandom * 0.5 * (Math.sin(swayT * 0.61 + " + seed.toFixed(2) + ") + Math.sin(swayT * 1.37 + " + (seed * 1.7).toFixed(2) + ")));",
      "value + [" + Math.cos(a).toFixed(4) + " * sway, " + Math.sin(a).toFixed(4) + " * sway];"
    ].join("\n");
  }

  apply.onClick = function () {
    var all = rigs(), done = 0, kept = 0;
    if (!all.length) return;
    app.beginUndoGroup("Hair Sway");
    try {
      for (var i = 0; i < all.length; i++) {
        var s = split(all[i]), far = 0, d = [], j;
        for (j = 0; j < s.move.length; j++) { d[j] = distance(s.move[j], s.hold); far = Math.max(far, d[j]); }
        // One seed for the whole strand, so neighbouring pins never pull apart.
        var seed = Math.random() * 6.28;
        for (j = 0; j < s.move.length; j++) {
          var pin = s.move[j];
          if (pin.pos.expression && !isOurs(pin)) { kept++; continue; }
          pin.pos.expression = expression(far > 0 ? d[j] / far : 1, seed);
          done++;
        }
      }
    } finally { app.endUndoGroup(); }
    status.text = done ? "Swaying " + done + " pin(s)." : "Add at least two pins: a root and a tip.";
    if (kept) status.text += " Left " + kept + " with other expressions.";
  };

  remove.onClick = function () {
    var all = rigs(), done = 0;
    if (!all.length) return;
    app.beginUndoGroup("Remove Hair Sway");
    try {
      for (var i = 0; i < all.length; i++) {
        var any = false, j;
        for (j = 0; j < all[i].length; j++) any = any || all[i][j].selected;
        for (j = 0; j < all[i].length; j++) {
          var pin = all[i][j];
          if ((any && !pin.selected) || !isOurs(pin)) continue;
          pin.pos.expression = "";
          done++;
        }
      }
    } finally { app.endUndoGroup(); }
    status.text = "Removed sway from " + done + " pin(s).";
  };

  if (ui instanceof Window) ui.show(); else ui.layout.layout(true);
})(this);

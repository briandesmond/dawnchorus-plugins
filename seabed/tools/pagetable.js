/* Runs inside a product's ui.html (seabed/tools/inpage), for pagetable.h:
   compares the page's PARAMS with the plugin's table, then checks every
   name the page gives a control. One line per check: ok|FAIL, what, detail. */
function harness(input){
  const out = [];
  const say = (ok, what, detail) => out.push((ok ? "ok" : "FAIL") + "\t" + what + "\t" + (detail || ""));
  const host = input.params;

  /* ---- the table ---- */
  say(PARAMS.length === host.length, "the page has every parameter the plugin has",
      "page " + PARAMS.length + ", plugin " + host.length);
  const near = (a, b) => Math.abs(a - b) < 1e-9 * Math.max(1, Math.abs(a), Math.abs(b));
  const bad = { range: [], def: [], step: [], name: [] };
  host.forEach((h, i) => {
    const p = PARAMS[i];
    if (!p) return;
    if (!near(p.min, h.min) || !near(p.max, h.max)) bad.range.push(h.name + " " + p.min + ".." + p.max + " vs " + h.min + ".." + h.max);
    if (!near(p.def, h.def)) bad.def.push(h.name + " " + p.def + " vs " + h.def);
    // A page entry that says nothing about stepping takes the plugin's word.
    if (p.step !== undefined && !!p.step !== !!h.stepped) bad.step.push(h.name);
    if (p.name !== undefined && p.name !== h.name) bad.name.push('"' + p.name + '" vs "' + h.name + '"');
  });
  const list = a => a.length ? a.slice(0, 4).join("; ") + (a.length > 4 ? " (+" + (a.length - 4) + ")" : "") : "";
  say(!bad.range.length, "every range is the plugin's", list(bad.range));
  say(!bad.def.length, "every default is the plugin's", list(bad.def));
  say(!bad.step.length, "every stepped parameter is stepped in both", list(bad.step));
  say(!bad.name.length, "every name the page keeps is the plugin's", list(bad.name));

  /* ---- the names a screen reader hears ---- */
  const junk = s => s === null ? false : (s.trim() === "" || /\b(undefined|null|NaN)\b/.test(s));
  const empty = [];
  document.querySelectorAll("[aria-label], [title]").forEach(el => {
    ["aria-label", "title"].forEach(a => {
      if (el.hasAttribute(a) && junk(el.getAttribute(a)))
        empty.push((el.id || el.className || el.tagName) + " " + a + '="' + el.getAttribute(a) + '"');
    });
  });
  say(!empty.length, "no control is named empty, undefined, null or NaN", list(empty));

  const wrong = [];
  let bound = 0;
  document.querySelectorAll("[data-param]").forEach(el => {
    const id = Number(el.dataset.param), h = host[id];
    const named = el.querySelector("[aria-label]");
    if (!h || !named) return;
    bound++;
    const n = named.getAttribute("aria-label");
    if (!(h.name === n || h.name.endsWith(" " + n))) wrong.push('"' + n + '" on ' + h.name);
  });
  say(bound > 0 && !wrong.length, "every control is named for its parameter",
      bound + " controls" + (wrong.length ? ": " + list(wrong) : ""));

  /* ---- every gesture the page begins, it ends, around its own edits ----
     A knob nudged from the keyboard and reset by double-click, then the same
     with every Link lock on (Shoal's Link all lanes once bracketed only the
     selected lane, so a host recorded the rest with no gesture). */
  const bridge = typeof Swell !== "undefined" ? Swell : (typeof Shoal !== "undefined" ? Shoal : null);
  if (bridge){
    const sent = [], keep = bridge.send;
    bridge.send = m => sent.push(m);
    const poke = () => document.querySelectorAll("[data-param]").forEach(el => {
      const t = el.querySelector("[aria-label]") || el;
      t.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowUp", bubbles: true, cancelable: true }));
      t.dispatchEvent(new MouseEvent("dblclick", { bubbles: true, cancelable: true }));
    });
    const audit = () => {
      const open = new Map(); let outside = 0, unbalanced = 0, edits = 0; const where = [];
      sent.forEach(m => {
        if (m.type === "gestureBegin") open.set(m.id, (open.get(m.id) || 0) + 1);
        else if (m.type === "gestureEnd"){
          const n = open.get(m.id) || 0;
          if (n <= 0){ unbalanced++; where.push("end with no begin: " + m.id); } else open.set(m.id, n - 1);
        } else if (m.type === "param"){
          edits++;
          if (!(open.get(m.id) > 0)){ outside++; where.push("edit outside a gesture: " + m.id); }
        }
      });
      open.forEach((n, id) => { if (n){ unbalanced++; where.push("begin never ended: " + id); } });
      return { outside, unbalanced, edits, where };
    };
    poke();
    let r = audit();
    say(r.edits > 0 && !r.outside && !r.unbalanced, "every edit from a control is inside a gesture, and every gesture ends",
        r.edits + " edits" + (r.where.length ? ": " + list(r.where) : ""));
    const locks = document.querySelectorAll(".lock[data-lock]");
    if (locks.length){
      locks.forEach(b => b.click());
      sent.length = 0;
      poke();
      r = audit();
      say(r.edits > 0 && !r.outside && !r.unbalanced, "and with every Link lock on, on every lane it moves",
          r.edits + " edits" + (r.where.length ? ": " + list(r.where) : ""));
      locks.forEach(b => b.click());
    }
    bridge.send = keep;
  }
  return out.join("\n");
}

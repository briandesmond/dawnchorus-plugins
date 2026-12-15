/* Hover and cursor states, checked in the real ui.html (seabed/tools/inpage).

   The contract (Brian, 2026-12-15): every control does the same thing under
   the pointer, in both plugins.

   1. Hover LIGHTS a control: something on it, or in it, moves away from the
      dark ground (brighter), and nothing on it moves toward the ground. The
      one exception is a mark that turns the ground colour itself on top of a
      fill that lit up (the loop handle's grip lines): the mark is cut out of
      a brighter shape, so the control still reads lighter.
   2. The cursor says what the control does: pointer for a click, ns-resize
      for a vertical drag (knobs, number scrubbers), ew-resize for a
      horizontal drag (the loop handle). Nothing else gets a cursor.

   Headless Chrome has no pointer, so :hover is simulated: every rule with
   :hover in its selector is copied with :hover replaced by a class, and the
   class is put on the control and every element above it, as a real hover
   would match them. Computed styles before and after are compared.

   input: {scene?, flip?, report?}. Output: "OK n" or "FAIL n" then one line per problem; with
   input {report: true}, one line per control as well. */
function harness(input){
  const HV = "sb-hv";
  const report = input && input.report;
  // A screenshot scene (the product's tools/snap.js) sets the page up first.
  if (input && input.scene && typeof SCENES !== "undefined" && SCENES[input.scene])
    SCENES[input.scene]();
  // And every on/off button flipped once, so the pressed and the released
  // look are both checked: power off, a lane muted and soloed, links on.
  if (input && input.flip)
    document.querySelectorAll(".power:not(#dice):not(#gear), .lbtn, .lock")
      .forEach(b => b.click());

  /* ---- which controls, and what kind -------------------------------- */
  const KINDS = [
    // A click: buttons, pickers, lanes, toggles.
    { kind: "click",  cursor: "pointer",
      sel: "button:not([disabled]), .cell, .sb-click, .mitem, .bbtn" },
    // A vertical drag: knobs and the draggable numbers.
    { kind: "vdrag",  cursor: "ns-resize",
      sel: ".knob, .sb-scrub, .hfield .cval" },
    // A horizontal drag: the loop-length handle, the mini sliders.
    { kind: "hdrag",  cursor: "ew-resize",
      sel: "#handle, .mtrack" },
  ];
  // Already chosen: a click changes nothing, so no finger and no hover.
  const CURRENT = '.seg button[aria-pressed="true"], .bbtn.on, .cell.sel, .sb-click.sel';
  const visible = el => {
    if (!el.getClientRects().length) return false;
    for (let e = el; e; e = e.parentElement){
      const cs = getComputedStyle(e);
      if (cs.display === "none" || cs.visibility === "hidden") return false;
    }
    return true;
  };
  const controls = [];
  const seen = new Set();
  for (const k of KINDS)
    document.querySelectorAll(k.sel).forEach(el => {
      if (seen.has(el) || !visible(el)) return;
      // A control inside another (a lane's M/S buttons, its draggable note)
      // is its own control; the outer one is still checked on its own.
      seen.add(el);
      if (el.matches(CURRENT)) controls.push({ el, kind: "current", cursor: "default" });
      else controls.push({ el, kind: k.kind, cursor: k.cursor });
    });
  // Anything else that SHOWS an interactive cursor is a control this list
  // does not know about: report it, so a new widget cannot slip past.
  const stray = [];
  document.querySelectorAll("#plugin *").forEach(el => {
    if (seen.has(el) || !visible(el)) return;
    const c = getComputedStyle(el).cursor;
    if (c === "auto" || c === "default" || c === "text") return;
    // Inherited from a control above it: that control is the one checked.
    for (let p = el.parentElement; p; p = p.parentElement)
      if (seen.has(p)) return;
    stray.push(el);
  });

  /* ---- simulate :hover ---------------------------------------------- */
  const twins = [];
  const walk = rules => {
    for (const r of rules){
      if (r.cssRules && !r.selectorText) { walk(r.cssRules); continue; }
      if (r.selectorText && r.selectorText.includes(":hover"))
        twins.push(r.selectorText.replace(/:hover/g, "." + HV) + "{" + r.style.cssText + "}");
    }
  };
  for (const sh of document.styleSheets){ try { walk(sh.cssRules); } catch (e) {} }
  const st = document.createElement("style");
  st.textContent = twins.join("\n");
  document.head.appendChild(st);

  /* ---- colour maths --------------------------------------------------- */
  const rootCs = getComputedStyle(document.documentElement);
  const parse = s => {
    const m = String(s).match(/rgba?\(([^)]+)\)/);
    if (!m) return null;
    const p = m[1].split(/[ ,/]+/).filter(Boolean).map(Number);
    return { r: p[0], g: p[1], b: p[2], a: p.length > 3 ? p[3] : 1 };
  };
  const lin = c => { c /= 255; return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4); };
  const lum = c => 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b);
  const ground = parse(getComputedStyle(document.body).backgroundColor) || { r: 0, g: 0, b: 0, a: 1 };
  const gL = lum(ground);
  // How far a colour stands off the ground, once its alpha and the opacity
  // of everything between it and the control are applied.
  const standOff = (c, op) => c ? Math.abs((c.a * op) * lum(c) + (1 - c.a * op) * gL - gL) : 0;
  const PROPS = ["color", "background-color", "border-top-color", "border-bottom-color",
                 "border-left-color", "border-right-color", "fill", "stroke", "outline-color"];
  const paints = (cs, p) => {
    if (p.startsWith("border-")) {
      const side = p.split("-")[1];
      if (cs.getPropertyValue("border-" + side + "-style") === "none" ||
          parseFloat(cs.getPropertyValue("border-" + side + "-width")) === 0) return false;
    }
    if (p === "outline-color" && cs.outlineStyle === "none") return false;
    if (p === "fill" || p === "stroke") { const v = cs.getPropertyValue(p); if (!v || v === "none") return false; }
    return true;
  };
  function sample(root){
    const out = [];
    const nodes = [root, ...root.querySelectorAll("*")];
    for (const n of nodes){
      let op = 1;
      for (let e = n; e && e !== root.parentElement; e = e.parentElement)
        op *= parseFloat(getComputedStyle(e).opacity) || 0;
      for (const pseudo of [null, "::before", "::after"]){
        const cs = getComputedStyle(n, pseudo);
        if (pseudo && (cs.content === "none" || cs.content === "normal")) continue;
        const pop = op * (pseudo ? (parseFloat(cs.opacity) || 0) : 1);
        for (const p of PROPS){
          if (!paints(cs, p)) continue;
          // Text colour only counts where there is text, or an svg using it.
          if (p === "color" && !pseudo && !n.childNodes.length) continue;
          const c = parse(cs.getPropertyValue(p));
          out.push({ n, pseudo, p, c, v: standOff(c, pop), bg: p === "background-color" });
        }
        // A brightness filter lights everything under it.
        const f = (cs.filter || "").match(/brightness\(([\d.]+)\)/);
        out.push({ n, pseudo, p: "filter", c: null, v: f ? parseFloat(f[1]) * 0.01 : 0.01, bg: false });
      }
    }
    return out;
  }
  const setHover = (el, on) => {
    for (let e = el; e; e = e.parentElement) e.classList.toggle(HV, on);
  };

  /* ---- check each control -------------------------------------------- */
  const problems = [], lines = [];
  const name = el => {
    const id = el.id ? "#" + el.id : "";
    const cls = typeof el.className === "string" && el.className.trim()
      ? "." + el.className.trim().split(/\s+/).filter(c => c !== HV).join(".") : "";
    const lab = el.getAttribute("aria-label") || el.getAttribute("title") || (el.textContent || "").trim().slice(0, 14);
    return el.tagName.toLowerCase() + id + cls + (lab ? " \"" + lab + "\"" : "");
  };
  // Any step brighter counts: a lane row's hover is one shade up from the
  // ground, which is all it should be.
  const EPS = 0.0001;
  for (const c of controls){
    const cur = getComputedStyle(c.el).cursor;
    if (cur !== c.cursor) problems.push(`cursor  ${name(c.el)}: ${cur}, a ${c.kind} wants ${c.cursor}`);
    if (c.kind === "current") {
      if (report) lines.push(`${c.kind.padEnd(7)} ${cur.padEnd(9)} -     ${name(c.el)}`);
      continue;
    }
    const before = sample(c.el);
    setHover(c.el, true);
    const after = sample(c.el);
    setHover(c.el, false);
    let lit = 0, dark = [];
    // A fill that lit up lets a mark on it become the ground colour.
    const litFills = new Set();
    before.forEach((b, i) => { const a = after[i]; if (a && a.bg && a.v > b.v + EPS) litFills.add(b.n); });
    before.forEach((b, i) => {
      const a = after[i];
      if (!a || a.n !== b.n || a.p !== b.p) return;
      if (a.v > b.v + EPS) lit++;
      else if (a.v < b.v - EPS) {
        let cut = false;
        if (a.c && Math.abs(lum(a.c) - gL) < 0.002)
          for (let e = b.n; e && e !== c.el.parentElement; e = e.parentElement)
            if (litFills.has(e)) { cut = true; break; }
        if (!cut) dark.push(`${b.p}${b.pseudo || ""} on ${name(b.n)}`);
      }
    });
    if (dark.length) problems.push(`darkens ${name(c.el)}: ${dark.slice(0, 3).join("; ")}`);
    else if (!lit) problems.push(`no hover ${name(c.el)}`);
    if (report) lines.push(`${c.kind.padEnd(7)} ${cur.padEnd(9)} ${dark.length ? "DARK" : lit ? "lit " : "none"}  ${name(c.el)}`);
  }
  for (const el of stray)
    problems.push(`unlisted ${name(el)} shows cursor ${getComputedStyle(el).cursor}`);

  // One line per distinct problem kind and selector is enough to act on.
  const uniq = [...new Set(problems)];
  return (uniq.length ? "FAIL " : "OK ") + controls.length + "\n" +
    (report ? lines.join("\n") + "\n--\n" : "") + uniq.join("\n");
}

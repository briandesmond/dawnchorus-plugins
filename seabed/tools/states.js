/* Text and box size hold still across states, checked in the real ui.html
   (seabed/tools/inpage).

   The contract (Brian, 2026-12-16): a control's text never changes size, and
   the control never changes size or moves, when it is hovered, pressed or
   selected. Selection is shown by colour, fill and border, never by weight:
   a bolder glyph reads as a bigger number, and in a row of buttons a wider one
   pushes its neighbours.

   For every control, four states are compared with how it is drawn now:
     hover     :hover simulated (rules copied onto a class, as hover.js does)
     pressed   :active simulated the same way
     selected  its selection flipped: aria-pressed true <-> false, or the
               .on / .sel class put on or taken off
     both      selected and hovered
   In each, for the control and everything in it (::before/::after included):
   every font property that changes the size or shape of a glyph, padding and
   border widths, the control's own width and height, and where the control and
   its neighbours sit in their row. Font properties are compared as computed
   values, not as measured pixels, so a Linux Chrome run catches what WebKit on
   the Mac would draw differently.

   input: {scene?, flip?}. Output: "OK n" or "FAIL n" then one line per problem. */
function harness(input){
  const HV = "sb-hv", AC = "sb-ac";
  if (input && input.scene && typeof SCENES !== "undefined" && SCENES[input.scene])
    SCENES[input.scene]();
  if (input && input.flip)
    document.querySelectorAll(".power:not(#dice):not(#gear), .lbtn, .lock")
      .forEach(b => b.click());

  const SEL = "button, .cell, .sb-click, .mitem, .bbtn, .lbtn, .knob, .sb-scrub, " +
              ".hfield .cval, #handle, .mtrack";
  const visible = el => {
    if (!el.getClientRects().length) return false;
    for (let e = el; e; e = e.parentElement){
      const cs = getComputedStyle(e);
      if (cs.display === "none" || cs.visibility === "hidden") return false;
    }
    return true;
  };
  const controls = [...new Set(document.querySelectorAll(SEL))].filter(visible);

  /* ---- simulate :hover and :active ---------------------------------- */
  const twins = [];
  const walk = rules => {
    for (const r of rules){
      if (r.cssRules && !r.selectorText) { walk(r.cssRules); continue; }
      if (!r.selectorText) continue;
      if (r.selectorText.includes(":hover"))
        twins.push(r.selectorText.replace(/:hover/g, "." + HV) + "{" + r.style.cssText + "}");
      if (r.selectorText.includes(":active"))
        twins.push(r.selectorText.replace(/:active/g, "." + AC) + "{" + r.style.cssText + "}");
    }
  };
  for (const sh of document.styleSheets){ try { walk(sh.cssRules); } catch (e) {} }
  const st = document.createElement("style");
  st.textContent = twins.join("\n");
  document.head.appendChild(st);
  const mark = (el, cls, on) => { for (let e = el; e; e = e.parentElement) e.classList.toggle(cls, on); };

  /* ---- selection: flip it, and put it back ------------------------- */
  const flipSel = el => {
    if (el.hasAttribute("aria-pressed")) {
      const was = el.getAttribute("aria-pressed");
      el.setAttribute("aria-pressed", was === "true" ? "false" : "true");
      return () => el.setAttribute("aria-pressed", was);
    }
    for (const c of ["on", "sel"])
      if (el.classList.contains(c)) { el.classList.remove(c); return () => el.classList.add(c); }
    const c = el.matches(".bbtn") ? "on" : el.matches(".cell, .sb-click") ? "sel" : null;
    if (!c) return null;
    el.classList.add(c);
    return () => el.classList.remove(c);
  };

  /* ---- what is measured ---------------------------------------------- */
  const FONT = ["font-size", "font-weight", "font-family", "font-style", "font-stretch",
                "font-variant-numeric", "font-variant-caps", "font-feature-settings",
                "letter-spacing", "word-spacing", "line-height", "text-transform",
                "-webkit-text-stroke-width"];
  const BOX = ["padding-top", "padding-right", "padding-bottom", "padding-left",
               "border-top-width", "border-right-width", "border-bottom-width", "border-left-width"];
  const r1 = v => Math.round(v * 100) / 100;
  function measure(el){
    const m = {};
    const nodes = [el, ...el.querySelectorAll("*")];
    nodes.forEach((n, i) => {
      for (const pseudo of [null, "::before", "::after"]){
        const cs = getComputedStyle(n, pseudo);
        if (pseudo && (cs.content === "none" || cs.content === "normal")) continue;
        const key = i + (pseudo || "");
        for (const p of FONT) m[key + " " + p] = cs.getPropertyValue(p);
        if (n === el && !pseudo) for (const p of BOX) m[key + " " + p] = cs.getPropertyValue(p);
      }
    });
    // The control's own size, and where it and its row sit.
    const box = el.getBoundingClientRect();
    m["0 width"] = r1(box.width);
    m["0 height"] = r1(box.height);
    const row = el.parentElement ? [...el.parentElement.children] : [el];
    row.forEach((s, j) => {
      const b = s.getBoundingClientRect();
      m["row" + j + " left"] = r1(b.left);
      m["row" + j + " top"] = r1(b.top);
      m["row" + j + " right"] = r1(b.right);
    });
    return { m, nodes };
  }

  const name = el => {
    if (!el) return "?";
    const id = el.id ? "#" + el.id : "";
    const cls = typeof el.className === "string" && el.className.trim()
      ? "." + el.className.trim().split(/\s+/).filter(c => c !== HV && c !== AC).join(".") : "";
    const lab = el.getAttribute("aria-label") || el.getAttribute("title") || (el.textContent || "").trim().slice(0, 14);
    return el.tagName.toLowerCase() + id + cls + (lab ? " \"" + lab + "\"" : "");
  };
  const say = (key, nodes, el) => {
    const [who, prop] = key.split(" ");
    if (who.startsWith("row")) {
      const s = el.parentElement && el.parentElement.children[parseInt(who.slice(3))];
      return (s === el ? "" : "neighbour " + name(s) + " ") + prop;
    }
    const i = parseInt(who), pseudo = who.replace(/^\d+/, "");
    return (i === 0 ? "" : name(nodes[i]) + pseudo + " ") + (i === 0 ? pseudo : "") +
      (i === 0 && pseudo ? " " : "") + prop;
  };

  const problems = [];
  for (const el of controls){
    const base = measure(el);
    const states = [
      ["hover",    () => { mark(el, HV, true); return () => mark(el, HV, false); }],
      ["pressed",  () => { mark(el, HV, true); mark(el, AC, true);
                           return () => { mark(el, AC, false); mark(el, HV, false); }; }],
      ["selected", () => flipSel(el)],
      ["selected+hover", () => { const u = flipSel(el); if (!u) return null;
                                 mark(el, HV, true); return () => { mark(el, HV, false); u(); }; }],
    ];
    for (const [state, apply] of states){
      const undo = apply();
      if (!undo) continue;
      const now = measure(el);
      undo();
      for (const k of Object.keys(base.m)){
        if (now.m[k] === base.m[k]) continue;
        problems.push(`${name(el)}: ${say(k, base.nodes, el)} ${base.m[k]} -> ${now.m[k]} when ${state}`);
      }
    }
  }
  const uniq = [...new Set(problems)];
  return (uniq.length ? "FAIL " : "OK ") + controls.length + "\n" + uniq.join("\n");
}

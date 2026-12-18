/* ============================================================================
   Seabed — the shared interface core for Swell and Shoal.

   Everything here is product-agnostic: no product's DOM ids, no product's
   parameters, no product's layout. A product's own page supplies its markup
   and its meaning and calls into this for the parts that are the same in both.

   It exists because the same code was living in two files and had already
   drifted: the Weyl mirror below was widened to 26 bits in one product and
   left at 20 in the other, and the device-pixel snapping was written for one
   and never reached the other. One copy, two callers.
   ========================================================================= */
const Seabed = (() => {

  /* ---- Weyl. Mirrors seabed/include/seabed/weyl.h EXACTLY. --------------
     The mask and the shift are written together here for the same reason they
     are in the header: getting them out of step silently aliases one stream
     onto another, and the only symptom is a control that never varies. */
  const WEYL_A = 0.6180339887498948;   // golden ratio conjugate
  const WEYL_B = 0.4142135623730950;   // sqrt(2) - 1
  const POS_BITS = 20, POS_MASK = 0xFFFFF, STREAM_MASK = 0x3F, INDEX_MASK = 0x3FFFFFF;
  const weyl01 = (alpha, i) => { const x = alpha * (i & INDEX_MASK); return x - Math.floor(x); };
  const weylIndex = (stream, pos) =>
    ((stream & STREAM_MASK) * (1 << POS_BITS)) + (pos & POS_MASK);

  /* ---- Euclid. Mirrors seabed/include/seabed/euclid.h. ------------------
     Threshold form, seeded at n-k so the figure starts on a hit. */
  function euclid(k, n){
    const out = new Array(Math.max(0, n)).fill(false);
    if (n <= 0 || k <= 0) return out;
    if (k >= n) return out.fill(true);
    let bucket = n - k;
    for (let i = 0; i < n; i++){
      bucket += k;
      if (bucket >= n){ bucket -= n; out[i] = true; }
    }
    return out;
  }
  const hitsBefore = (fig, pos) => {
    let n = 0;
    for (let i = 0; i < pos && i < fig.length; i++) if (fig[i]) n++;
    return n;
  };
  const popcount = fig => fig.reduce((a, b) => a + (b ? 1 : 0), 0);

  /* Nested choice of n of k: item 0, then each next item in the middle of
     the largest gap left; ties spread each round (farthest from this round's
     items, then from the last of them, then lowest). Mirrors
     seabed::nestedPlace (euclid.h). */
  const placeCache = {};
  const ringDist = (a, b, k) => { const d = Math.abs(a - b); return Math.min(d, k - d); };
  function nestedPlace(pos, k){
    if (k <= 0 || k > 32) return -1;
    let q = placeCache[k];
    if (!q){
      q = new Array(k).fill(-1); q[0] = 0;
      const round = []; let lastBest = -1;
      for (let n = 1; n < k; n++){
        const pts = [];
        for (let p = 0; p < k; p++) if (q[p] >= 0) pts.push(p);
        const gapAt = i => (i + 1 < pts.length ? pts[i + 1] : pts[0] + k) - pts[i];
        let best = 0;
        for (let i = 0; i < pts.length; i++) best = Math.max(best, gapAt(i));
        if (best !== lastBest){ round.length = 0; lastBest = best; }
        let at = -1, bestMin = -1, bestLast = -1;
        for (let i = 0; i < pts.length; i++){
          if (gapAt(i) !== best) continue;
          const c = (pts[i] + Math.floor(best / 2)) % k;
          if (!round.length){ at = c; break; }
          let m = k;
          for (const r of round) m = Math.min(m, ringDist(c, r, k));
          const l = ringDist(c, round[round.length - 1], k);
          if (m > bestMin || (m === bestMin && (l > bestLast || (l === bestLast && c < at)))){
            at = c; bestMin = m; bestLast = l;
          }
        }
        q[at] = n; round.push(at);
      }
      placeCache[k] = q;
    }
    return q[((pos % k) + k) % k];
  }
  function nestedChosen(n, k, pos){
    if (k <= 0 || n <= 0) return false;
    if (n >= k) return true;
    const pl = nestedPlace(pos, k);
    return pl >= 0 && pl < n;
  }

  /* Mutes: m of k, nested, never the first hit; the queue is read backwards
     from the last hit. Mirrors seabed::nestedMuted. */
  const nestedMuted = (m, k, ord) => ord > 0 && ord < k && nestedTakeBack(m, k, ord, o => o !== 0);
  /* pct (0..SHARE_MAX) of n hits, nearest, at least one above 0. Mirrors
     seabed::shareOf. */
  const SHARE_MAX = 50;
  function shareOf(pct, n){
    if (n <= 0 || pct <= 0) return 0;
    pct = Math.min(pct, SHARE_MAX);
    const c = Math.floor((pct * n + 50) / 100);
    return Math.max(1, Math.min(n, c));
  }
  /* nestedTake read backwards, hit k-1 first. Mirrors seabed::nestedTakeBack. */
  function nestedTakeBack(n, k, ord, allowed){
    if (n <= 0 || k <= 0 || ord < 0 || ord >= k || !allowed(ord)) return false;
    const mine = nestedPlace(k - 1 - ord, k);
    let ahead = 0;
    for (let o = 0; o < k; o++)
      if (o !== ord && allowed(o) && nestedPlace(k - 1 - o, k) < mine && ++ahead >= n) return false;
    return true;
  }
  /* The first n of k in the queue (rotated by rot) among the hits allowed()
     lets in. Mirrors seabed::nestedTake. */
  function nestedTake(n, k, ord, rot, allowed){
    if (n <= 0 || k <= 0 || ord < 0 || ord >= k || !allowed(ord)) return false;
    const mine = nestedPlace(ord + rot, k);
    let ahead = 0;
    for (let o = 0; o < k; o++)
      if (o !== ord && allowed(o) && nestedPlace(o + rot, k) < mine && ++ahead >= n) return false;
    return true;
  }

  /* ---- The knob's geometry, which is the same object in both products ----
     viewBox 40, radius 15, 0.75pi to 2.25pi, indicator from r7 to r14. */
  const A0 = Math.PI * 0.75, A1 = Math.PI * 2.25;
  const arcPath = (cx, cy, r, a0, a1) => {
    const pt = a => [cx + r * Math.cos(a), cy + r * Math.sin(a)];
    const [x0, y0] = pt(a0), [x1, y1] = pt(a1);
    return "M" + x0 + " " + y0 + "A" + r + " " + r + " 0 " +
           ((a1 - a0) > Math.PI ? 1 : 0) + " 1 " + x1 + " " + y1;
  };

  /* ---- A number with a unit after it (Brian, 2026-12-10) ---------------
     "25 %", "12 of 32": a space between the number and what follows, and
     what follows holding still while the number changes width. The digits
     sit right-aligned in a box as wide as the widest number the control can
     show, so 5 % and 50 %, or 9 of 32 and 10 of 32, put the unit in the same
     place. `widest` is the control's widest text (fmt at min or max). Text
     that is not a number and a unit is shown as it is. */
  const UNIT_RE = /^([+-]?\d+(?:\.\d+)?)(\s*%|\s+of\s+\d+)$/;
  function unitDigits(text){ const m = UNIT_RE.exec(text); return m ? m[1].length : 0; }
  function showValue(el, text, widest){
    const m = UNIT_RE.exec(text);
    if (!m){ el.textContent = text; return; }
    const digits = Math.max(m[1].length, unitDigits(widest || ""));
    el.textContent = "";
    // The box is as wide as `digits` zeros in this very font (a hidden copy
    // under the number), not `digits` ch: ch measures a proportional zero and
    // came out a fraction of a pixel off the tabular digits.
    const n = document.createElement("span"); n.className = "vnum";
    const ghost = document.createElement("span"); ghost.className = "vghost";
    ghost.textContent = "0".repeat(digits); ghost.setAttribute("aria-hidden", "true");
    const real = document.createElement("span"); real.textContent = m[1];
    n.append(ghost, real);
    const u = document.createElement("span"); u.className = "vunit";
    u.textContent = "\u00A0" + m[2].trim();
    el.append(n, u);
  }

  /* ---- Centring a capital in a small box -------------------------------
     Flex centres the line box, and the baseline sits (ascent - descent) / 2
     below its middle, so a capital's middle lands half of (ascent - descent
     - cap height) below centre. Those numbers belong to the font that is
     really drawing (SF Pro on the Mac, a fallback elsewhere), so they are
     measured, not assumed: a canvas in the element's own font gives the
     font's ascent and descent and the cap's ink height. Sets --cap-nudge on
     the root, in CSS px; a box moves its letter up by it with
     padding-bottom: calc(2 * var(--cap-nudge)). */
  function capNudge(sample, letters){
    if (!sample) return 0;
    const cs = getComputedStyle(sample);
    const size = parseFloat(cs.fontSize) || 9, big = 100;
    const c = document.createElement("canvas").getContext("2d");
    c.font = cs.fontWeight + " " + big + "px " + cs.fontFamily;
    const m = c.measureText(letters || "MS");
    if (!("fontBoundingBoxAscent" in m)) return 0;
    const k = size / big;
    const v = (m.fontBoundingBoxAscent - m.fontBoundingBoxDescent
               - m.actualBoundingBoxAscent + m.actualBoundingBoxDescent) / 2 * k;
    const nudge = Math.round(v * 100) / 100;
    document.documentElement.style.setProperty("--cap-nudge", nudge + "px");
    return nudge;
  }

  /* ---- Device pixels ----------------------------------------------------
     A plugin window is scaled by an arbitrary factor, so an integer CSS pixel
     is a fraction of a device pixel at almost every size. Whole CSS numbers
     buy nothing; whole DEVICE numbers are what make a grid read as a grid.
     Everything below works in absolute device coordinates for that reason --
     a box of exact width whose left edge sits at x.5 still puts every 1px
     line across two pixels at half intensity. */
  const dpr = () => window.devicePixelRatio || 1;

  /* Scale the chassis to its container and centre it on whole device pixels.
     Returns the scale, which the snap helpers need.
     ZOOM, not transform: scale(k). Measured in WKWebView on Brian's Mac
     (2026-12-14): under a transform WebKit lays the chassis out and rounds its
     geometry at 2x in UNSCALED units, then stretches the result by k, so a
     hairline sized to 3 device px drew as 2.68 (.04/1/1/.67) whatever method
     drew it. Under zoom the page is laid out at the real scale and the same
     line is exactly 3 solid device px. Border and outline widths still round
     down before zoom, so hairlines that must be whole device px are drawn as
     backgrounds, boxes or inset shadows, never borders.
     Engines have disagreed on what getBoundingClientRect reports inside a
     zoomed element (WebKit bug 185034). Every snap helper reads it in screen
     px, so the first fit checks a probe and falls back to the transform if
     the numbers do not come back in screen px. */
  /* A hairline in device px: what a 1px border draws as at this scale.
     Under zoom WebKit floors border widths to whole device px (1px at
     k=1.34 on a 2x screen is 2 device px, not 2.68 or 3), so every line we
     size ourselves -- grid dividers, the flam cut, the grip -- takes the
     same floor and matches the panel and note borders exactly. */
  const hairPx = unit => Math.max(1, Math.floor(unit + 1e-6));
  /* A border's drawn width in device px. Under zoom it is floored to whole
     device px (and engines differ on whether getComputedStyle reports it
     before or after zoom, so floor the product either way); under the
     transform fallback it is the plain product. */
  const borderDev = (css, unit) => {
    const w = (parseFloat(css) || 0) * unit;
    return w <= 0 ? 0 : (api.scaleMode === "zoom" ? Math.max(1, Math.floor(w + 1e-3)) : w);
  };
  const api = { k: 1, scaleMode: "zoom" };
  let mode = null;                      // "zoom" | "transform", fixed at first fit
  function placePlugin(plugin, how, k, x, y){
    if (how === "zoom"){
      plugin.style.transform = "none";
      plugin.style.zoom = String(k);
      // left/top of a zoomed element are themselves zoomed.
      plugin.style.left = (x / k) + "px";
      plugin.style.top  = (y / k) + "px";
    } else {
      plugin.style.zoom = "";
      plugin.style.transform = "scale(" + k + ")";
      plugin.style.transformOrigin = "top left";
      plugin.style.left = x + "px";
      plugin.style.top  = y + "px";
    }
  }
  function zoomReadsInScreenPx(stage, plugin, k, x, y){
    const probe = document.createElement("div");
    probe.style.cssText = "position:absolute;left:100px;top:40px;width:200px;height:20px;visibility:hidden;pointer-events:none";
    plugin.appendChild(probe);
    const S = stage.getBoundingClientRect(), P = plugin.getBoundingClientRect(), r = probe.getBoundingClientRect();
    probe.remove();
    const bl = parseFloat(getComputedStyle(plugin).borderLeftWidth) || 0;
    const bt = parseFloat(getComputedStyle(plugin).borderTopWidth) || 0;
    const near = (a, b) => Math.abs(a - b) < 0.75;
    return near(P.left, S.left + x) && near(P.top, S.top + y)
        && near(r.width, 200 * k) && near(r.left, P.left + (bl + 100) * k)
        && near(r.top, P.top + (bt + 40) * k);
  }
  function fitPlugin(stage, plugin, designW, designH){
    const w = stage.clientWidth  || window.innerWidth  || designW;
    const h = stage.clientHeight || window.innerHeight || designH;
    const d = dpr();
    const k = Math.min(w / designW, h / designH);
    plugin.style.position = "absolute";
    const snap = v => Math.round(Math.max(0, v) * d) / d;
    const x = snap((w - designW * k) / 2), y = snap((h - designH * k) / 2);
    if (mode === null){
      mode = "zoom";
      if (!("zoom" in plugin.style)) mode = "transform";
      else {
        placePlugin(plugin, "zoom", k, x, y);
        if (Math.abs(k - 1) > 0.01 && !zoomReadsInScreenPx(stage, plugin, k, x, y)) mode = "transform";
        else if (Math.abs(k - 1) <= 0.01) mode = null;   // cannot tell at 1:1; decide next fit
      }
    }
    placePlugin(plugin, mode || "zoom", k, x, y);
    // The chassis itself a whole number of device px, so its four edges (and
    // with them the inset around the panels) all land on pixels. Floored: at
    // most a device pixel less, which the flexible row absorbs.
    const unit = k * d;
    plugin.style.width  = (Math.floor(designW * unit + 1e-6) / unit) + "px";
    plugin.style.height = (Math.floor(designH * unit + 1e-6) / unit) + "px";
    api.k = k;
    api.scaleMode = mode || "zoom";
    return k;
  }

  /* Spacing rounded to whole device pixels FOR THIS SCALE. A gap of 8 CSS px
     at scale k on a 2x display is 8*k*2 device pixels -- a fraction at almost
     every size, so one gap lands on 13 and the next on 14 and identical
     spacing reads uneven. Costs a quarter of a CSS pixel; the panels absorb it. */
  function snapSpacing(k, vars){
    const unit = k * dpr();
    if (!(unit > 0)) return;
    const root = document.documentElement.style;
    for (const [name, px] of Object.entries(vars))
      root.setProperty(name, (Math.max(1, Math.round(px * unit)) / unit).toFixed(4) + "px");
    // A 1px line is `unit` device pixels, fractional at almost every size, so
    // it covers a whole pixel at one end and part of one at the other.
    // Rounded UP at the 6th place: a border a hair under a whole device pixel
    // is floored by the renderer, so 2.99997 drew as 2 and a 1px padding
    // beside it (the gutters) stopped matching the track's divider.
    root.setProperty("--hair", (Math.ceil(hairPx(unit) / unit * 1e6) / 1e6) + "px");
  }

  /* A column grid whose every boundary lands on a device pixel, with equal
     columns. The leftover is SPLIT between the two gutters rather than handed
     to one, so the grid stays centred in its panel. */
  /* A step's side in device px. Its parity follows the hairline's, so a
     hairline (Shoal's flam line) centred inside the step's border is exactly
     centred too: (side - 3 hairlines) even. One rule for every caller, or
     rows, columns and steps would disagree about the side. */
  function stepPx(design, unit){
    const hD = hairPx(unit);
    let h = Math.max(2, Math.round(design * unit));
    if ((h - hD) % 2) h -= 1;
    return h;
  }

  function snapColumns(k, cfg){
    const d = dpr(), unit = k * d;
    const { ruler, tracks, names, lanes, cols, gutter } = cfg;
    if (!(unit > 0) || !ruler || !tracks.length) return;
    ruler.style.width = ""; ruler.style.marginLeft = ""; ruler.style.marginRight = "";
    lanes.forEach(l => { l.style.paddingRight = ""; });
    tracks.forEach(t => { t.style.width = ""; t.style.flex = ""; });
    names.forEach(n => { n.style.width = ""; });

    const r = ruler.getBoundingClientRect();
    const left  = r.left  * d - gutter * unit;
    const right = r.right * d + gutter * unit;
    let cell = Math.floor((right - left - 2 * gutter * unit) / cols);
    // A step centred in its column needs the room beside it (cell less the
    // column line less the step) to be even, or it sits half a pixel off.
    // cfg.centre is the step's side in design px; one pixel of cell goes to
    // the gutters when the parity is wrong.
    if (cfg.centre > 0){
      const room = cell - hairPx(unit) - stepPx(cfg.centre, unit);
      if (room % 2) cell -= 1;
    }
    const width = cell * cols;
    if (width <= 0) return;
    const slack = (right - left) - width;
    const startDev = Math.round(left + slack / 2);
    const lead = startDev - left, trail = slack - lead;

    const w = width / unit, lg = (lead / unit) + "px", rg = (trail / unit) + "px";
    ruler.style.width = w + "px";
    ruler.style.marginLeft = lg; ruler.style.marginRight = rg;
    tracks.forEach(t => { t.style.width = w + "px"; t.style.flex = "none"; });
    names.forEach(n => { n.style.width = lg; });
    lanes.forEach(l => { l.style.paddingRight = rg; });
  }

  /* The vertical half. Rather than fighting flex into whole heights, leave the
     rows where they are and snap the MARK inside each one: work out where its
     top and bottom would fall, round both, and hand the row the exact inset
     and height that lands there. One height for every row -- rounding each on
     its own gives one row a pixel more than its neighbours, which is far more
     visible than any of them being half a pixel off centre. */
  function snapRows(k, rows, inset){
    const d = dpr(), unit = k * d;
    if (!(unit > 0) || !rows.length) return;
    const info = [];
    rows.forEach(({ row, track }) => {
      if (!track) return;
      const r = track.getBoundingClientRect();
      const cs = getComputedStyle(track);
      const bt = borderDev(cs.borderTopWidth, unit);
      const bb = borderDev(cs.borderBottomWidth, unit);
      const origin = r.top * d + bt;
      const inner = r.height * d - bt - bb;
      if (inner > 0) info.push({ row, origin, inner });
    });
    if (!info.length) return;
    const want = inset * unit;
    const minInner = Math.min(...info.map(x => x.inner));
    const h = Math.max(1, Math.round(minInner - 2 * want));
    info.forEach(x => {
      const t = Math.round(x.origin + (x.inner - h) / 2);
      x.row.style.setProperty("--nt", ((t - x.origin) / unit).toFixed(4) + "px");
      x.row.style.setProperty("--nh", (h / unit).toFixed(4) + "px");
    });
  }

  /* The rows, on whole device pixels: the stack's top edge moved onto a pixel
     (margin-top on `shift`, the box that carries the grid's outline), and
     every row the same whole number of pixels tall. Columns already work this
     way (snapColumns); without it rows started at fractions at in-between
     window sizes, so dividers, steps and buttons went soft. What a row loses
     to rounding is left below the last row (Brian, 2026-12-14).
     fixed: each row's height in design px, or 0 to share `stack`'s height.
     centre: the step's side in design px; the row height is nudged by a pixel
     so the room under each row's divider less the step is even, and the step
     is exactly centred rather than half a pixel off. */
  function snapLaneRows(k, stack, shift, rows, fixed, centre){
    const d = dpr(), unit = k * d;
    if (!(unit > 0) || !stack || !rows.length) return;
    shift.style.marginTop = "";
    rows.forEach(r => { r.style.height = ""; r.style.flex = ""; });
    stack.style.height = ""; stack.style.flex = "";
    const top = stack.getBoundingClientRect().top * d;
    const lead = Math.ceil(top - 0.001) - top;
    const base = parseFloat(getComputedStyle(shift).marginTop) || 0;
    if (lead > 0.001) shift.style.marginTop = (base + lead / unit).toFixed(5) + "px";
    const total = fixed > 0 ? fixed * unit * rows.length : stack.getBoundingClientRect().height * d;
    // The first row has no divider of its own (the line above the stack is
    // its top), so it is one divider shorter: every row then has the same room.
    const hairD = centre > 0 ? hairPx(unit) : 0;
    let h = fixed > 0 ? Math.max(1, Math.round(fixed * unit))
                      : Math.max(1, Math.floor((total + hairD) / rows.length + 0.001));
    if (centre > 0 && (h - hairD - stepPx(centre, unit)) % 2)
      h += (fixed > 0 && fixed * unit > h) ? 1 : -1;
    rows.forEach((r, i) => { r.style.height = ((i ? h : h - hairD) / unit).toFixed(5) + "px"; r.style.flex = "none"; });
    if (!(fixed > 0)){
      stack.style.height = ((h * rows.length - hairD) / unit).toFixed(5) + "px";
      stack.style.flex = "none";
    }
  }

  /* The Length handle's line, from below the grip to the inside of the grid's
     bottom edge, exactly. Swell rounded the length to whole device pixels,
     but the line starts on a half pixel, so it ran half a pixel onto the ring
     around the grid while Shoal's stopped on it (2026-12-18). One rule for both. */
  function sizeHandleLine(handle, bottom, k){
    if (!handle || !bottom || !(k > 0)) return;
    const start = parseFloat(getComputedStyle(handle, "::before").top) || 21;
    const bb = parseFloat(getComputedStyle(bottom).borderBottomWidth) || 0;
    const span = (bottom.getBoundingClientRect().bottom
                - handle.getBoundingClientRect().top) / k - start - bb;
    if (span <= 0) return;
    handle.style.setProperty("--handle-line", span.toFixed(4) + "px");
  }

  /* The Steps handle's grip, drawn in whole device pixels (Brian,
     2026-12-14: the two plugins' grips looked different -- at in-between
     sizes the grip and its three lines fell between pixels, differently in
     each, so one line smeared thin). Outside, lines, gaps and insets are
     whole device pixels, the lines exactly centred both ways, the grip
     centred on the handle's line and ending where that line begins.
     Sizes follow the CSS design: 7 x 15, 3-wide lines, 2px gaps. */
  function snapGrip(k){
    const grip = document.getElementById("grip"), handle = document.getElementById("handle");
    if (!grip || !handle) return;
    const d = dpr(), unit = k * d;
    if (!(unit > 0)) return;
    const lines = [...grip.querySelectorAll("i")];
    const hD = hairPx(unit);                // a hairline
    let W = Math.max(5, Math.round(7 * unit));
    let lw = Math.max(1, Math.round(3 * unit));
    if ((W - hD) % 2) W += 1;                                 // centred on the line
    if ((W - 2 * hD - lw) % 2) lw += 1;                       // line centred in grip
    let H = Math.max(7, Math.round(15 * unit));
    const g = Math.max(1, Math.round(2 * unit));
    if ((H - 5 * hD) % 2) H += 1;                             // even space top and bottom
    const lineTop = parseFloat(getComputedStyle(handle, "::before").top) || 21;
    const hr = handle.getBoundingClientRect();
    const hTop = hr.top * d, hLeft = hr.left * d;
    const lineX = Math.round(hLeft + 4 * unit);               // the handle's line, left edge
    const bottom = Math.round(hTop + lineTop * unit);
    const px = v => (v / unit).toFixed(5) + "px";
    Object.assign(grip.style, {
      boxSizing: "border-box", width: px(W), height: px(H), borderWidth: api.scaleMode === "zoom" ? "1px" : px(hD),
      left: px(lineX + hD / 2 - W / 2 - hLeft), top: px(bottom - H - hTop), gap: px(g)
    });
    lines.forEach(i => { i.style.width = px(lw); i.style.height = px(hD); });
  }

  /* Rows that FILL the sequence panel, leaving the same space under the grid
     as beside it (Brian, 2026-12-14: one even border around the grid, in
     both plugins). Rows are equal whole device pixels (the first a divider
     shorter, as snapLaneRows); the few pixels that equal rows cannot use go
     ABOVE the ruler (`above` gets them as margin-top), where the big gap
     under the Rate bar hides them, so the bottom margin is exact.
     cfg: { stack, rows, panel, above, centre } */
  function fillLaneRows(k, cfg){
    const { stack, rows, panel, above, centre } = cfg;
    const d = dpr(), unit = k * d;
    if (!(unit > 0) || !stack || !rows.length || !panel || !above) return;
    above.style.marginTop = "";
    rows.forEach(r => { r.style.height = ""; r.style.flex = ""; });
    stack.style.height = ""; stack.style.flex = "";
    const base = parseFloat(getComputedStyle(above).marginTop) || 0;
    const pcs = getComputedStyle(panel), P = panel.getBoundingClientRect();
    const S = stack.getBoundingClientRect();
    const side = Math.round((S.left - P.left) * d - borderDev(pcs.borderLeftWidth, unit));
    const B = Math.round(P.bottom * d - borderDev(pcs.borderBottomWidth, unit)) - side;
    const top0 = S.top * d, n = rows.length;
    const hairD = hairPx(unit);
    let h = Math.floor((B - Math.ceil(top0 - 0.001) + hairD) / n);
    if (centre > 0 && (h - hairD - stepPx(centre, unit)) % 2) h -= 1;
    if (h < 2) return;
    const used = h * n - hairD;
    const shift = (B - used) - top0;               // >= 0: the rest goes above
    if (shift > 0.001) above.style.marginTop = (base + shift / unit).toFixed(5) + "px";
    rows.forEach((r, i) => { r.style.height = ((i ? h : h - hairD) / unit).toFixed(5) + "px"; r.style.flex = "none"; });
    stack.style.height = (used / unit).toFixed(5) + "px";
    stack.style.flex = "none";
  }

  /* The step square, centred in the space a row's grid lines leave it. Each
     track draws the divider ABOVE it as a border-top (the first row has none and
     is that much shorter),
     so the room a step has is the track's height LESS that border, and its
     middle is half a border below the row's middle. The gutters beside the
     track take the same 1px as padding-top (CSS: .lane + .lane), so the M/S
     buttons, the note number and the gutter values are centred in that same
     space and a step lines up with them on every row at every size. Measuring
     the border-box height instead is what put every step but the first row's
     a whole border lower than its row's controls.
     Every edge lands on a whole DEVICE pixel: the side is rounded once for all
     rows, and the inset rounded per row. A square at a half pixel smears its
     1px border over two device pixels, and how wide that smear looks depends
     on the colour -- a hollow grey step read wider than a filled cyan one of
     the same size. When the room and the side differ by an odd number of
     device pixels the step sits half a device pixel high; every row the same.
     rows: [{ row, track }]; nh: the step's side in design px. Returns the
     inset from the column line Shoal uses to centre a hit across its column
     (snapColumns makes the column a whole number of device pixels). */
  function centerSteps(k, rows, nh, cols){
    const d = dpr(), unit = k * d;
    if (!(unit > 0) || !rows.length) return 0;
    const hair = parseFloat(getComputedStyle(document.documentElement)
      .getPropertyValue("--hair")) || 1;
    const h = stepPx(nh, unit);                            // device px
    // One device pixel in design px, for CSS that rounds to it (round()).
    document.documentElement.style.setProperty("--dev", (1 / unit).toFixed(8) + "px");
    const hairD = hairPx(hair * unit);
    let nx = 0;
    rows.forEach(({ row, track }) => {
      if (!track) return;
      const cs = getComputedStyle(track);
      const bt = borderDev(cs.borderTopWidth, unit);
      const bb = borderDev(cs.borderBottomWidth, unit);
      const r = track.getBoundingClientRect();
      const origin = r.top * d + bt, inner = r.height * d - bt - bb;
      const t = Math.floor(origin + (inner - h) / 2 + 0.5);
      row.style.setProperty("--nh", (h / unit).toFixed(4) + "px");
      row.style.setProperty("--nt", ((t - origin) / unit).toFixed(4) + "px");
      if (cols){
        // Across: the column line is a hairline at the column's left edge, so
        // the room is the column less that line, and the hit sits in its middle.
        const cell = Math.round(r.width * d) / cols;
        nx = (hairD + Math.floor((cell - hairD - h) / 2 + 0.5)) / unit;
        row.style.setProperty("--nx", nx.toFixed(4) + "px");
      }
    });
    return nx;
  }

  /* A grid of equal tiles -- a bank of pattern thumbnails, a pad matrix. The
     tiles must stay EQUAL: one column a pixel wider than its neighbours is
     exactly the unevenness being removed, so the cell is floored to whole
     device pixels and the remainder goes to the margins, split two-a-side. */
  function snapTiles(k, grid, cols, rows){
    const d = dpr(), unit = k * d;
    if (!(unit > 0) || !grid) return;
    grid.style.margin = "";
    grid.style.columnGap = ""; grid.style.rowGap = "";
    grid.style.gridTemplateColumns = ""; grid.style.gridTemplateRows = "";
    grid.style.alignContent = "";
    const cs = getComputedStyle(grid);
    const colGap = Math.max(1, Math.round((parseFloat(cs.columnGap) || 0) * unit));
    const rowGap = Math.max(1, Math.round((parseFloat(cs.rowGap)    || 0) * unit));
    const r = grid.getBoundingClientRect();
    const left = r.left * d, top = r.top * d;
    const boxW = r.width * d, boxH = r.height * d;
    const cellW = Math.floor((boxW - (cols - 1) * colGap) / cols);
    const cellH = Math.floor((boxH - (rows - 1) * rowGap) / rows);
    if (cellW <= 0 || cellH <= 0) return;
    const slack = boxW - (cols * cellW + (cols - 1) * colGap);
    // Centred, then rounded: the block's LEFT EDGE is what has to land on a
    // pixel, because every later edge is that plus whole cells and whole gaps.
    const lead = Math.round(left + slack / 2) - left;
    const css = dev => (dev / unit).toFixed(4) + "px";
    grid.style.columnGap = css(colGap);
    grid.style.rowGap    = css(rowGap);
    grid.style.gridTemplateColumns = "repeat(" + cols + "," + css(cellW) + ")";
    grid.style.gridTemplateRows    = "repeat(" + rows + "," + css(cellH) + ")";
    grid.style.marginLeft  = css(lead);
    grid.style.marginRight = css(slack - lead);
    grid.style.marginTop   = css(Math.round(top) - top);
    grid.style.alignContent = "start";
  }

  /* A row of boxes that must span their container exactly with the slack
     shared evenly -- panels in a control row. They may differ by a device
     pixel; the BOUNDARIES are what get rounded. Rounding each width instead
     lets the error accumulate and the row comes up short of its own edge. */
  function snapFlexRow(k, row){
    const d = dpr(), unit = k * d;
    if (!(unit > 0) || !row) return;
    const kids = [...row.children];
    if (!kids.length) return;
    row.style.marginLeft = ""; row.style.marginRight = "";
    kids.forEach(p => { p.style.flex = ""; });
    const gap = Math.max(1, Math.round((parseFloat(getComputedStyle(row).columnGap) || 0) * unit));
    const rr = row.getBoundingClientRect();
    const start = Math.round(rr.left * d), end = Math.floor(rr.right * d);
    const span = end - start - (kids.length - 1) * gap;
    if (span <= 0) return;
    const basis = kids.map(p => (parseFloat(getComputedStyle(p).flexBasis) || 0) * unit);
    const sum = basis.reduce((a, b) => a + b, 0);
    const share = (span - sum) / kids.length;
    let edge = 0, prev = 0;
    kids.forEach((p, i) => {
      edge += basis[i] + share;
      const cut = (i === kids.length - 1) ? span : Math.round(edge);
      p.style.flex = "0 0 " + ((cut - prev) / unit).toFixed(4) + "px";
      prev = cut;
    });
    row.style.marginLeft  = ((start - rr.left * d) / unit).toFixed(4) + "px";
    row.style.marginRight = ((rr.right * d - end) / unit).toFixed(4) + "px";
  }

  /* ---- The settings menu: a native macOS menu. ------------------------
     The gear opens a real NSMenu with submenus and checkmarks (Brian,
     2026-12-10), drawn by the system outside the page, the way a Mac app's
     pop-up works. The page still decides what is in it: a product passes
     its sections to settingsMenu() as plain data, and the plugin's ObjC side
     (seabed/include/seabed/menu_mac.h) only draws what it is given and says
     which entry was picked. So both plugins build the same shape from the
     same helper, and what each entry does stays next to the controls it
     shares code with.

     An entry is { title, checked, mixed, disabled, tip, pick } or
     { title, sub: [...] }, and "-" is a separator. `pick` runs when the entry
     is chosen. `tip` is the tooltip macOS shows when the pointer rests on it.

     The menu is modal: the plugin answers once it closes, with the picked
     entry's number or -1, through menuDone(). Picks are numbered afresh on
     every opening, so an answer can only ever reach the menu it belongs to. */
  let version = "", picks = [], gearBtn = null;

  /* The plugin calls this once the page has loaded, with the version it was
     built as, so the line at the foot of the menu is what is running. A page
     opened on its own (a preview) never gets the call and shows no line. */
  function showVersion(text){ version = String(text || ""); }

  /* Entries as the plugin's menu takes them; each pick gets a number. */
  function wireMenu(list){
    return list.map(it => {
      if (it === "-") return { sep: 1 };
      const o = { title: String(it.title) };
      if (it.checked)  o.checked = 1;
      if (it.mixed)    o.mixed = 1;
      if (it.disabled) o.disabled = 1;
      if (it.tip)      o.tip = String(it.tip);
      if (it.sub) o.sub = wireMenu(it.sub);
      else if (it.pick && !it.disabled){ o.tag = picks.length; picks.push(it.pick); }
      return o;
    });
  }

  function settingsMenu(gear, send, sections, opts){
    // `opts.version: false` leaves the version line off: the Randomize menu
    // uses this same helper and has no business showing it.
    const withVersion = !(opts && opts.version === false);
    const open = () => {
      gearBtn = gear;   // whichever button opened the menu gets its answer
      picks = [];
      const items = wireMenu(typeof sections === "function" ? sections() : sections);
      if (version && withVersion){ items.push({ sep: 1 }); items.push({ title: version, disabled: 1 }); }
      // Just under the gear, its left edge on the gear's, in the page's own
      // pixels -- which are the web view's points, scaled or not, because the
      // plugin is scaled with a transform and this rect includes it.
      const r = gear.getBoundingClientRect();
      gear.setAttribute("aria-expanded", "true");
      send({ type: "menu", x: Math.round(r.left), y: Math.round(r.bottom + 3), items });
    };
    // Opened on click, after the button is released. Opening it on press
    // (like a native pop-up button) failed in the plugin: the press reaches
    // the plugin only after WebKit has passed it to the page, so the release
    // was already waiting when the menu appeared, and the menu took it as a
    // release over nothing and closed at once. Return and Space click too.
    //
    // `opts.secondary: true` opens it on a right-click (or Control-click)
    // instead, and leaves the plain click to the caller. Same reason it waits
    // for the release: the menu opens on the button coming UP, not on the
    // contextmenu event, which WebKit fires on the press.
    if (opts && opts.secondary){
      gear.addEventListener("contextmenu", e => e.preventDefault());
      gear.addEventListener("mouseup", e => {
        if (e.button === 2 || (e.button === 0 && e.ctrlKey)){ e.preventDefault(); open(); }
      });
      return;
    }
    gear.addEventListener("click", e => { e.preventDefault(); open(); });
  }

  /* The plugin's answer once the menu has closed: the entry picked, or -1. */
  function menuDone(tag){
    if (gearBtn) gearBtn.setAttribute("aria-expanded", "false");
    const f = picks[tag];
    picks = [];
    if (f) f();
  }

  /* One list of entries with a check on the current one: the shape of every
     settings submenu. `options` is [[title, value, tip?], ...]. */
  function choiceItems(options, current, set){
    return options.map(([title, value, tip]) => ({
      title, tip, checked: value === current, pick: () => set(value) }));
  }


  /* ---- Randomize: one multi-dimensional Weyl walk. ---------------------
     Each press of Randomize is one point of a Kronecker sequence, the
     many-dimensional form of the Weyl walk in weyl.h: one coordinate per
     randomized parameter, each with its own irrational slope.

       u[n][j] = frac(s[j] + n * alpha[j]),  alpha[j] = frac(sqrt(m[j]))

     The m[j] are square-free and all different, so no slope is a rational
     mix of the others: no two parameters rise and fall together (weyl.h's own
     rule, for every pair at once). Why not random numbers: dice can land on
     the same face twice; a Weyl walk turns a dial by an irrational amount
     each press, so it never lands on the same spot twice and fills the dial
     evenly. Two presses in a row never give two near-identical patterns, and
     a few presses visit each knob's whole range.

     Why not the textbook R_d slopes (powers of 1/phi_d): with eleven or more
     dimensions most of them sit just under 1, so each press moved most knobs
     by a few percent -- even over a hundred presses, and dull on every one.
     Here each slope is kept only if it is far from 0 and from every fraction
     with a denominator up to 6 (quality q*|q*alpha - p| >= 0.25; the golden
     ratio scores 0.38), so every knob moves a long way on every press and
     no knob settles into a short cycle.

     The walk is fixed by the product's list of dimensions, the instance's
     seed (s) and the press count (n), all saved with the project, so a
     project reopened and pressed again continues where it left off. Include
     only decides which coordinates are APPLIED; it never changes the walk.

     A dimension is { id, group, lo, hi, int?, weights?, map?, varyMap?, vary? }:
       lo..hi   the musical range a full Randomize lands in
       int      round to whole numbers (pattern numbers, velocities, percents)
       weights  [[value, weight], ...] instead of lo..hi (Swell's Octaves)
       map      (u, state) => value, for a range that depends on another
                parameter (Shoal's Hits are a share of Length); varyMap is
                its Vary
       vary     false: Vary leaves it alone (pattern tables have no "near")
       also     more ids set to the same value
       set, n   (us, state) => { id: value, ... } from n walk coordinates
     A dimension with weights is left alone by Vary: those are the sparse,
     structural ones (Octaves, Shift, Speed, Swing). */
  /* The shortest a playhead flare may fade, in ms, in both products: a note
     fades over its length but never faster than this (Brian, 2026-12-15:
     Shoal's old fixed 260ms flash looked best). */
  const FADE_MIN = 260;
  /* How brightly a note flares, from its velocity 0..1: a quiet note glows
     faintly, a loud one flashes. One curve for every product (--lit). */
  const flareLevel = v01 => 0.35 + 0.65 * Math.max(0, Math.min(1, v01));
  /* A thrown note's classes and digit (core.css .note.jumped): j octaves,
     signed. Which way is the bar; the digit is only how far. */
  const jumpClass = j => j === 0 ? "" : " jumped j" + (j > 0 ? "up" : "dn") + (Math.abs(j) > 1 ? "2" : "");
  const jumpLabel = j => j === 0 ? "" : String(Math.abs(j));
  /* Randomize tables both products share (Brian, 2026-12-15).
     Shift: 0 most presses, a step either way now and then, two rarely.
     Swing (percent, 100 = half a step late): 0 straight two presses in 3;
     33 light (7:5, MPC ~58%); 67 triplet shuffle (2:1, MPC ~66%); 100 dotted
     (3:1, MPC 75%). */
  const RAND_SHIFT = [[0, 12], [1, 0.5], [-1, 0.5], [2, 0.25], [-2, 0.25]];
  const RAND_SWING = [[0, 10], [33, 2], [67, 2], [100, 1]];
  /* Motion (Brian, 2026-12-17: "if random touches it, it touches it": the
     dice, Randomize Waves and Randomize Lane), off in Include by default. Rotate is Off half the time
     so a voice often stays put. Cycle (index: 1/4, 1/2, 1, 2, 4 loops)
     leans to 1 and 2 loops, sometimes 4, never under a loop. */
  const RAND_ROTATE = [[0, 2], [1, 1], [-1, 1]];
  const RAND_CYCLE = [[2, 2], [3, 2], [4, 1]];
  const RAND_SEEDS = 1 << 24;        // seed 1..2^24-1; 0 = not picked yet
  const RAND_COUNT_MAX = (1 << 20) - 1;
  const VARY = 0.15;                 // Vary moves up to 15% of the range each way
  const SLOPE_QUALITY = 0.25;
  let slopeList = [];
  const squareFree = m => { for (let p = 2; p * p <= m; p++) if (m % (p * p) === 0) return false; return true; };
  function slopeQuality(a){
    let s = 1;
    for (let q = 1; q <= 6; q++){ const x = q * a; s = Math.min(s, q * Math.abs(x - Math.round(x))); }
    return s;
  }
  /* The first d slopes, in a fixed order (2, 3, 21, 29, 31, 53, ...): the
     order is part of the walk, so it never changes. */
  function randSlopes(d){
    for (let m = slopeList.length ? slopeList[slopeList.length - 1].m + 1 : 2; slopeList.length < d; m++){
      if (!squareFree(m)) continue;
      const r = Math.sqrt(m), a = r - Math.floor(r);
      if (slopeQuality(a) >= SLOPE_QUALITY) slopeList.push({ m, a });
    }
    return slopeList.slice(0, d).map(x => x.a);
  }
  const randSlopeRoots = d => { randSlopes(d); return slopeList.slice(0, d).map(x => x.m); };
  const frac = v => v - Math.floor(v);
  /* The point for press n: one 0..1 value per dimension. The seed sets each
     coordinate's starting offset along its own slope, so two instances never
     walk the same path. */
  function randPoint(d, seed, n){
    const a = randSlopes(d), s01 = seed / RAND_SEEDS, out = [];
    for (let j = 0; j < d; j++) out.push(frac(s01 * (j + 1) * WEYL_B + s01 + n * a[j]));
    return out;
  }
  const clampTo = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  /* A value from [[value, weight], ...] for u in [0, 1). */
  const randPick = (weights, u) => randFull({ weights }, u);
  function randFull(dim, u, state){
    if (dim.map) return dim.map(u, state);
    if (dim.weights){
      const total = dim.weights.reduce((t, w) => t + w[1], 0);
      let acc = 0;
      for (const [value, w] of dim.weights){ acc += w / total; if (u < acc) return value; }
      return dim.weights[dim.weights.length - 1][0];
    }
    if (dim.int) return clampTo(Math.floor(dim.lo + u * (dim.hi - dim.lo + 1)), dim.lo, dim.hi);
    return dim.lo + u * (dim.hi - dim.lo);
  }
  /* Vary: a step around the value you have, 15% of the musical range each
     way at most, kept inside the musical range or where you already were. */
  function randVary(dim, u, cur){
    const lo = Math.min(dim.lo, cur), hi = Math.max(dim.hi, cur);
    let v = cur + (u - 0.5) * 2 * VARY * (dim.hi - dim.lo);
    if (dim.int) v = Math.round(v);
    return clampTo(v, lo, hi);
  }
  /* The values press n sets: { id: value } for every dimension whose group
     is in `include` (a set of group names). `mode` is "full" or "vary";
     `state` is the page's current values, by id. */
  function randomizeValues(dims, seed, n, include, mode, state){
    const width = dim => dim.n || 1;
    const u = randPoint(dims.reduce((t, d) => t + width(d), 0), seed, n), out = {};
    let at = 0;
    dims.forEach(dim => {
      const j = at; at += width(dim);
      if (!include.has(dim.group)) return;
      // set: a dimension that moves several ids at once from n coordinates
      // (Shoal's Swing: one value, on half the lanes). Full presses only.
      if (dim.set){
        if (mode !== "vary") Object.assign(out, dim.set(u.slice(j, j + width(dim)), state));
        return;
      }
      if (mode === "vary"){
        if (dim.vary === false || dim.weights) return;
        out[dim.id] = dim.varyMap ? dim.varyMap(u[j], state) : randVary(dim, u[j], state[dim.id]);
      } else {
        out[dim.id] = randFull(dim, u[j], state);
      }
      // also: more ids that take the same value (Shoal's Swing, one feel for
      // every lane rather than eight swings fighting each other).
      if (dim.also && out[dim.id] !== undefined) dim.also.forEach(id => { out[id] = out[dim.id]; });
    });
    return out;
  }
  /* A seed for an instance that has none yet: from the system's generator,
     once. Everything after it is the walk. */
  function randNewSeed(){
    let r = 0;
    if (typeof crypto !== "undefined" && crypto.getRandomValues){
      const b = new Uint32Array(1); crypto.getRandomValues(b); r = b[0];
    } else r = Math.floor(Math.random() * 0xFFFFFFFF);
    return 1 + (r % (RAND_SEEDS - 1));
  }

  /* The Randomize button: the dice in the header. A click is one press of
     Randomize. With menu: true it opens its own native menu instead (Brian
     chose that on 2026-12-14, then on 2026-12-15 chose the plain click; the
     menu is kept for later). The product passes:
       dims       its dimensions, in a FIXED order (the order is the walk)
       groups     [[name, bit], ...] for the Include submenu, in panel order
       ids        { seed, count, include }: the hidden parameters that save
                  the walk with the project
       get(id)    the page's current value
       apply(vals) set { id: value } as one gesture per parameter
       send       the bridge's send
     Undo keeps the values before each press, for this session (the editor
     is parked, not destroyed, so it survives closing the window). */
  function randomizeMenu(button, send, p){
    const undo = [];
    const UNDO_MAX = 32;
    const includeSet = () => {
      const mask = Math.round(p.get(p.ids.include));
      return new Set(p.groups.filter(([, bit]) => mask & (1 << bit)).map(([name]) => name));
    };
    // Every value the page holds, by id: a dimension may read another
    // parameter (Shoal's Hits read Length).
    const current = () => new Proxy({}, { get: (_, k) => p.get(Number(k)) });
    function press(mode){
      let seed = Math.round(p.get(p.ids.seed));
      const sets = {};
      if (seed <= 0){ seed = randNewSeed(); sets[p.ids.seed] = seed; }
      const n = (Math.round(p.get(p.ids.count)) + 1) % (RAND_COUNT_MAX + 1);
      const state = current();
      const vals = randomizeValues(p.dims, seed, n, includeSet(), mode, state);
      const before = {};
      Object.keys(vals).forEach(id => { before[id] = state[id]; });
      before[p.ids.count] = p.get(p.ids.count);
      undo.push(before);
      if (undo.length > UNDO_MAX) undo.shift();
      sets[p.ids.count] = n;
      p.apply(Object.assign(sets, vals));
    }
    function back(){
      const before = undo.pop();
      if (before) p.apply(before);
    }
    /* Some parameters alone (Shoal's lane menu: Randomize Lane, Vary Lane,
       Brian 2026-12-17). The next point of the same walk, every group
       included, applied to those ids only; counted and undoable like any
       other press. */
    /* Some panels alone, within Include (Swell's graph menu:
       Randomize Waves, Vary Waves, Randomize Anchor; Brian 2026-12-17). */
    function pressGroups(mode, names){
      const want = new Set(names);
      return pressIds(mode, p.dims.filter(d => want.has(d.group) && d.id !== undefined).map(d => d.id));
    }
    function pressIds(mode, ids){
      const want = new Set(ids.map(Number));
      let seed = Math.round(p.get(p.ids.seed));
      const sets = {};
      if (seed <= 0){ seed = randNewSeed(); sets[p.ids.seed] = seed; }
      const n = (Math.round(p.get(p.ids.count)) + 1) % (RAND_COUNT_MAX + 1);
      // Include rules here too (Brian, 2026-12-17): a voice or lane menu is
      // the dice narrowed to one voice or lane, never more than the dice.
      const vals = randomizeValues(p.dims, seed, n, includeSet(), mode, current());
      const before = { [p.ids.count]: p.get(p.ids.count) };
      let any = false;
      Object.keys(vals).forEach(k => {
        if (!want.has(Number(k))) return;
        before[k] = p.get(Number(k)); sets[k] = vals[k]; any = true;
      });
      if (!any) return;
      undo.push(before);
      if (undo.length > UNDO_MAX) undo.shift();
      sets[p.ids.count] = n;
      p.apply(sets);
    }
    function toggle(bit){
      const mask = Math.round(p.get(p.ids.include)) ^ (1 << bit);
      p.apply({ [p.ids.include]: mask });
    }
    // One click, one new pattern (Brian, 2026-12-15). The menu (Vary, Undo,
    // Include) opens on a right-click (Brian, 2026-12-15, later), so the
    // plain click never waits on it. menu: false leaves it out altogether.
    button.addEventListener("click", e => {
      e.preventDefault();
      if (!e.ctrlKey) press("full");
    });
    if (!p.menu) return { press, back, pressIds, pressGroups, undoDepth: () => undo.length };
    settingsMenu(button, send, () => {
      const mask = Math.round(p.get(p.ids.include));
      const none = !p.groups.some(([, bit]) => mask & (1 << bit));
      return [
        { title: "Randomize", disabled: none, pick: () => press("full"),
          tip: "A new sequence from the included panels" },
        { title: "Vary", disabled: none, pick: () => press("vary"),
          tip: "Nudge the included knobs a little from where they are" },
        { title: "Undo", disabled: undo.length === 0, pick: back },
        "-",
        { title: "Include", sub: p.groups.map(([name, bit]) => ({
            title: name, checked: !!(mask & (1 << bit)), pick: () => toggle(bit) })) },
        "-",
        ...sequenceItems(send).filter(x => x !== "-"),
      ];
    }, { version: false, secondary: true });
    return { press, back, pressIds, pressGroups, undoDepth: () => undo.length };
  }

  /* A control's right-click: the HOST's menu for its parameter (automation,
     modulation, controller mapping), shown by the host through CLAP's
     context-menu extension. Every knob and control in both products, always
     (Brian, 2026-12-17); our own choices go in our own menus (pointMenu).
       id      the parameter, or a function returning it (Shoal's knobs follow
               the selected lane)
       send    the bridge's send */
  function hostMenu(el, id, send){
    el.dataset.hostMenu = "1";       // pointMenu leaves it to the host
    el.addEventListener("contextmenu", e => {
      e.preventDefault();
      e.stopPropagation();
      const pid = typeof id === "function" ? id() : id;
      send({ type: "contextmenu", id: pid,
             x: Math.round(e.clientX), y: Math.round(e.clientY) });
    });
  }

  /* Our own native menu on a right-click (or Control-click) of a plain area,
     opened where the pointer is: Shoal's lanes (Brian, 2026-12-17). Same
     entries as settingsMenu; `sections(e)` builds them for that click. Opens
     on the button coming up, like the dice's menu, for the same reason (see
     settingsMenu). Controls inside the area keep the host's menu: hostMenu
     stops the event before it gets here. */
  function pointMenu(el, send, sections){
    el.addEventListener("contextmenu", e => e.preventDefault());
    el.addEventListener("mouseup", e => {
      if (!(e.button === 2 || (e.button === 0 && e.ctrlKey))) return;
      if (e.target.closest && e.target.closest("[data-host-menu]")) return;
      e.preventDefault(); e.stopPropagation();
      gearBtn = null;
      picks = [];
      send({ type: "menu", x: Math.round(e.clientX), y: Math.round(e.clientY),
             items: wireMenu(sections(e)) });
    });
  }

  /* Copy Sequence / Paste Sequence (first called Copy Patch), at the foot of the dice's right-click menu in
     both products (Brian, 2026-12-17; first tried in the settings menu): the sequence as text on the clipboard, a preset file in all
     but name, to share in a message and paste into another instance. The
     plugin does the clipboard and the reading (seabed/sequencetext.h). */
  const sequenceItems = send => [
    { title: "Copy Sequence", pick: () => send({ type: "copySequence" }),
      tip: "Put this sequence on the clipboard as text, to share or paste into another instance" },
    { title: "Paste Sequence", pick: () => send({ type: "pasteSequence" }),
      tip: "Load a sequence copied from this plugin. Anything else on the clipboard is ignored" },
    "-",
  ];
  /* WebKit's own right-click menu (Reload, Inspect Element...) has no place
     in a plugin window. Controls that offer the host's menu stop the event
     themselves before it gets here. (Guarded: the parity test loads this
     file in Node, which has no document.) */
  if (typeof document !== "undefined")
    document.addEventListener("contextmenu", e => e.preventDefault());

  /* ---- The parameter store and the controls on it ----------------------
     Both products kept their own copies of these and the copies drifted:
     Shoal's knobs took Up and Down only, a Swell segmented control read an
     attribute it never set (the "undefined" tooltip), and Shoal's ground
     report took only #rrggbb (audit, 2026-12-18). One copy, two callers.

     store(params, send, render): the page's copy of every value.
       params   [{min, max, def, step?, q?}] by index (q quantises, e.g. 0.25)
       send     the bridge's send
       render   called after any change (the product debounces it)
     set(id, v, {silent}) clamps, rounds, and sends unless silent; a value that
     is already there is neither sent nor redrawn.
     many({id: v}) sets several and sends them as ONE hand-over ("setMany"),
     the way a preset loads: Randomize, Undo and the lane and voice menus.
     Hundreds of single edits, each with its own gesture, filled the plugin's
     queue and gave the host hundreds of undo steps (audit, 2026-12-18). */
  function store(params, send, render){
    const state = params.map(p => p.def);
    const subs = [];
    const onChange = (id, fn) => subs.push({ id, fn });
    function set(id, v, opt){
      const p = params[id];
      if (!p) return;
      v = Math.min(p.max, Math.max(p.min, v));
      if (p.step) v = Math.round(v);
      else if (p.q) v = Math.round(v / p.q) * p.q;
      if (state[id] === v) return;
      state[id] = v;
      if (!(opt && opt.silent)) send({ type: "param", id, value: v });
      subs.forEach(s => { if (s.id === id) s.fn(v); });
      if (render) render();
    }
    function many(vals){
      const out = [];
      Object.keys(vals).forEach(k => {
        const id = Number(k), was = state[id];
        set(id, vals[k], { silent: true });
        if (state[id] !== was) out.push([id, state[id]]);
      });
      if (out.length) send({ type: "setMany", values: out });
    }
    return { state, subs, onChange, set, many };
  }
  /* One undo step for the host: begin, the change, end, for every id moved. */
  function gesture(send, ids, fn){
    const list = Array.isArray(ids) ? ids : [ids];
    list.forEach(id => send({ type: "gestureBegin", id }));
    fn();
    list.forEach(id => send({ type: "gestureEnd", id }));
  }

  /* A knob. o:
       label, tint     the caption and the arc's colour
       id              the parameter, or a function returning it (Shoal's
                       knobs follow the selected lane; draw() is then the
                       product's to call)
       params, state   the store's tables
       fmt(id, v)      the readout
       mod(id)         the host's modulation offset (0 if none)
       set(id, v)      a write; default the store's (Shoal repeats it on
                       linked lanes)
       ids(id)         the parameters a gesture brackets; default [id]
       round           round every drag and key value (Shoal: integers)
       inert()         dim the control (it does nothing at this setting)
       send            the bridge's send
     Up or Right raises, Down or Left lowers; Shift drags fine; double-click
     resets; right-click asks the host for its menu. */
  function knob(host, o){
    const NSV = "http://www.w3.org/2000/svg";
    const pid = typeof o.id === "function" ? o.id : () => o.id;
    const ids = id => (o.ids ? o.ids(id) : [id]);
    const write = (id, v) => (o.set ? o.set(id, v) : null);
    const wrap = document.createElement("div"); wrap.className = "ctl";
    const lab = document.createElement("div"); lab.className = "clabel"; lab.textContent = o.label;
    const val = document.createElement("div"); val.className = "cval";
    const svg = document.createElementNS(NSV, "svg");
    svg.setAttribute("viewBox", "0 0 40 40"); svg.setAttribute("class", "knob");
    svg.setAttribute("tabindex", "0"); svg.setAttribute("role", "slider");
    svg.setAttribute("aria-label", o.label);
    const trk = document.createElementNS(NSV, "path");
    trk.setAttribute("class", "trk"); trk.setAttribute("d", arcPath(20, 20, 15, A0, A1));
    const arc = document.createElementNS(NSV, "path");
    arc.setAttribute("class", "arc"); arc.setAttribute("stroke", o.tint);
    const ind = document.createElementNS(NSV, "line");
    ind.setAttribute("class", "ind"); ind.setAttribute("stroke", o.tint);
    /* Where the host has pushed this control. Its own path, on the value ring
       at the same radius, so the knob never moves under modulation: grabbing
       one that had drifted would start the drag from the modulated place. */
    const marc = document.createElementNS(NSV, "path");
    marc.setAttribute("class", "marc");
    svg.append(trk, arc, marc, ind);
    wrap.append(lab, svg, val); host.appendChild(wrap);

    const angle = (p, v) => A0 + Math.max(0, Math.min(1,
      p.max === p.min ? 0 : (v - p.min) / (p.max - p.min))) * (A1 - A0);
    function draw(){
      const id = pid(), p = o.params[id], v = o.state[id];
      wrap.dataset.param = id;     // a host indication finds the control by it
      const a = angle(p, v);
      if (p.min < 0 && p.max > 0){
        const mid = A0 + 0.5 * (A1 - A0);
        arc.setAttribute("d", a >= mid ? arcPath(20, 20, 15, mid, Math.max(a, mid + .001))
                                       : arcPath(20, 20, 15, Math.min(a, mid - .001), mid));
      } else arc.setAttribute("d", arcPath(20, 20, 15, A0, Math.max(a, A0 + .001)));
      const m = (o.mod && o.mod(id)) || 0;
      if (!m) marc.setAttribute("d", "");
      else {
        const b = angle(p, Math.max(p.min, Math.min(p.max, v + m)));
        marc.setAttribute("d", arcPath(20, 20, 15, Math.min(a, b), Math.max(a, b) + 0.001));
      }
      ind.setAttribute("x1", 20 + 7 * Math.cos(a));  ind.setAttribute("y1", 20 + 7 * Math.sin(a));
      ind.setAttribute("x2", 20 + 14 * Math.cos(a)); ind.setAttribute("y2", 20 + 14 * Math.sin(a));
      const lo = o.fmt(id, p.min), hi = o.fmt(id, p.max);
      showValue(val, o.fmt(id, v), lo.length > hi.length ? lo : hi);
      wrap.classList.toggle("inert", o.inert ? !!o.inert() : false);
      svg.setAttribute("aria-valuemin", p.min);
      svg.setAttribute("aria-valuemax", p.max);
      svg.setAttribute("aria-valuenow", v);
      svg.setAttribute("aria-valuetext", o.fmt(id, v));
    }
    const fix = v => (o.round ? Math.round(v) : v);

    hostMenu(svg, pid, o.send);
    svg.addEventListener("dblclick", e => {
      const id = pid(); gesture(o.send, ids(id), () => write(id, o.params[id].def)); e.preventDefault();
    });
    /* The ids the drag began on, so it ends the same gestures however the
       lane selection or a link changes before the button comes up. */
    let dragging = false, y0 = 0, v0 = 0, dragIds = [];
    svg.addEventListener("pointerdown", e => {
      dragging = true; y0 = e.clientY; v0 = o.state[pid()];
      svg.setPointerCapture(e.pointerId);
      dragIds = ids(pid());
      dragIds.forEach(id => o.send({ type: "gestureBegin", id })); e.preventDefault();
    });
    svg.addEventListener("pointermove", e => {
      if (!dragging) return;
      const id = pid(), p = o.params[id];
      write(id, fix(v0 + (y0 - e.clientY) / (e.shiftKey ? 600 : 150) * (p.max - p.min)));
    });
    const end = e => {
      if (!dragging) return;
      dragging = false;
      try { svg.releasePointerCapture(e.pointerId); } catch (_){}
      dragIds.forEach(id => o.send({ type: "gestureEnd", id })); dragIds = [];
    };
    svg.addEventListener("pointerup", end);
    svg.addEventListener("pointercancel", end);
    svg.addEventListener("keydown", e => {
      const id = pid(), p = o.params[id];
      const inc = p.step || o.round ? 1 : (p.max - p.min) / 100;
      const d = (e.key === "ArrowUp" || e.key === "ArrowRight") ? inc
              : (e.key === "ArrowDown" || e.key === "ArrowLeft") ? -inc : 0;
      if (d){ gesture(o.send, ids(id), () => write(id, fix(o.state[id] + d))); e.preventDefault(); }
    });
    return { draw, wrap, svg };
  }

  /* A segmented control: one button per value; the nearest is pressed.
       id, labels, values, state, set(id, v), onChange, send */
  function seg(host, o){
    const box = document.createElement("div"); box.className = "seg";
    box.setAttribute("role", "group");
    hostMenu(box, o.id, o.send);            // the gaps between the buttons count too
    const btns = o.labels.map((L, i) => {
      const b = document.createElement("button");
      b.type = "button"; b.textContent = L;
      b.addEventListener("click", () => gesture(o.send, o.id, () => o.set(o.id, o.values[i])));
      hostMenu(b, o.id, o.send);
      box.appendChild(b); return b;
    });
    function draw(v){
      let best = 0, bd = Infinity;
      o.values.forEach((x, i) => { const d = Math.abs(x - v); if (d < bd){ bd = d; best = i; } });
      btns.forEach((b, i) => b.setAttribute("aria-pressed", i === best ? "true" : "false"));
    }
    draw(o.state[o.id]); if (o.onChange) o.onChange(o.id, draw);
    host.appendChild(box);
    return { box, btns, draw };
  }

  /* A power button for an on/off parameter, named for it (aria-label). */
  const POWER_SVG = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" '
    + 'stroke-width="1.6" stroke-linecap="round" aria-hidden="true"><path d="M8 2.6v5"/>'
    + '<path d="M4.6 4.4a4.6 4.6 0 1 0 6.8 0"/></svg>';
  function power(host, o){
    const b = document.createElement("button");
    b.type = "button"; b.className = "power";
    b.setAttribute("aria-label", o.name);
    b.innerHTML = POWER_SVG;
    b.addEventListener("click", () =>
      gesture(o.send, o.id, () => o.set(o.id, o.state[o.id] > .5 ? 0 : 1)));
    host.appendChild(b);
    const draw = v => {
      b.setAttribute("aria-pressed", v > .5 ? "true" : "false");
      if (o.onDraw) o.onDraw(v > .5);
    };
    draw(o.state[o.id]); if (o.onChange) o.onChange(o.id, draw);
    return b;
  }

  /* Tell the plugin what colour the interface sits on, so the view is
     painted the same underneath the page: it shows during a resize, in the
     strip the window has grown into but the page has not painted yet. Takes
     the --ground token as #rrggbb or rgb(); anything else keeps the default. */
  function reportGround(send){
    const v = getComputedStyle(document.documentElement).getPropertyValue("--ground").trim();
    let r, g, b;
    const hex = v.match(/^#([0-9a-f]{6})$/i);
    const rgb = v.match(/^rgba?\(\s*([\d.]+)[,\s]+([\d.]+)[,\s]+([\d.]+)/i);
    if (hex){ const n = parseInt(hex[1], 16); r = (n >> 16) & 255; g = (n >> 8) & 255; b = n & 255; }
    else if (rgb){ r = Math.round(+rgb[1]); g = Math.round(+rgb[2]); b = Math.round(+rgb[3]); }
    else return;                   // an unparsed colour is worse than the default
    send({ type: "ground", r, g, b });
  }

  /* ---- Ruler labels. Both rulers count the same way: a plain 1 2 3 4 ...,
     one number every RULER_EVERY steps, whatever the rate. Swell used to
     write bar.beat (1.1, 1.3, 2.1) from Rate and Division while Shoal counted;
     one scheme here keeps the two from drifting apart again. */
  const RULER_EVERY = 4;
  const rulerLabel = step => step % RULER_EVERY ? "" : String(step / RULER_EVERY + 1);
  /* The ruler's ticks, the same in every product: one per step, a number
     every RULER_EVERY, the rest dim. They stay as they are past the
     Sequence Length handle (Brian, 2026-12-18): Swell greyed the numbers
     there and Shoal did not, so shortening the sequence hid Swell's ruler.
     The grid behind the handle is greyed; the ruler is the scale. */
  function rulerTicks(host, cols, before){
    for (let i = 0; i < cols; i++){
      const t = document.createElement("div");
      t.className = "tick" + (i % RULER_EVERY ? " dim" : "");
      t.style.left = (i / cols * 100) + "%";
      t.style.width = (100 / cols) + "%";
      t.textContent = rulerLabel(i);
      host.insertBefore(t, before || null);
    }
  }

  Object.assign(api, { WEYL_A, WEYL_B, weyl01, weylIndex, euclid, hitsBefore, popcount,
           nestedPlace, nestedChosen, nestedMuted, nestedTake, nestedTakeBack, shareOf, SHARE_MAX, A0, A1, arcPath, dpr,
           hostMenu, pointMenu, sequenceItems, showValue, capNudge, fitPlugin, snapSpacing, snapColumns, snapRows, centerSteps, snapLaneRows, fillLaneRows, snapGrip, sizeHandleLine, STEP: 11, snapTiles,
           snapFlexRow, borderDev, hairPx, showVersion, settingsMenu, menuDone, choiceItems,
           randSlopes, randSlopeRoots, slopeQuality, randPoint, randomizeValues, randomizeMenu, randPick, FADE_MIN, flareLevel, jumpClass, jumpLabel, RAND_SHIFT, RAND_SWING, RAND_ROTATE, RAND_CYCLE, RAND_SEEDS, RAND_COUNT_MAX,
           RULER_EVERY, rulerLabel, rulerTicks, store, gesture, knob, seg, power, reportGround });
  return api;
})();

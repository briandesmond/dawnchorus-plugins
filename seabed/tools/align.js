/* Runs inside either product's ui.html (seabed/tools/inpage), for align.py:
   does every note sit on the grid? Measured on screen, after the window's
   scaling, in device pixels -- a note a pixel off the line is what Brian saw.

   Swell: a note starts one hairline after its column line, on the quarter-step
   grid Length moves on, and ends ON a line of that grid.
   Shoal: a single hit starts its inset (--nx) after its column line; a flam's
   first half starts one hairline after the line, its second half ends on the
   next line, the two are one hairline apart, and at Timing 100% (50%) they are
   the same width.
   Returns JSON: { checked, bad: [ "what (by how many device px)" ] }. */
function harness(input){
  const TOL = 0.15;                                   /* device px */
  const dpr = window.devicePixelRatio || 1;
  const root = getComputedStyle(document.documentElement);
  const hairD = parseFloat(root.getPropertyValue('--hair')) || 1;
  const bad = []; let checked = 0;
  const near = (x, what) => {
    checked++;
    if (Math.abs(x) * dpr > TOL) bad.push(what + ' (' + (x * dpr).toFixed(3) + ' device px)');
  };
  const onGrid = (x, cell, q, what) => {             /* x in css px from the track's left */
    const u = cell * q;
    near(x - Math.round(x / u) * u, what);
  };
  const isSwell = typeof Swell !== 'undefined';

  const settings = isSwell ? input.swell : input.shoal;
  for (const s of settings){
    if (isSwell){
      for (const [id, v] of s.set) Swell.onParam(id, v);
    } else {
      for (const [li, p, v] of s.set) state[lp(li, p)] = v;
      paint();
    }
    for (const t of document.querySelectorAll('.ltrack')){
      const tr = t.getBoundingClientRect();
      if (!tr.width || !t.offsetWidth) continue;
      const k = tr.width / t.offsetWidth;            /* the window's scale */
      const cell = tr.width / 32, h = hairD * k;
      const notes = [...t.querySelectorAll('.note')].map(n => ({ n, r: n.getBoundingClientRect() }));
      if (isSwell){
        /* Swell rounds each edge to the device pixel nearest its quarter-grid
           line (2026-12-14), so the line to compare with is rounded too. */
        const onPx = (x, what) => {
          const u = cell * 0.25, line = Math.round(x / u) * u;
          /* A line that falls on a half pixel may round either way, depending
             on layout's own 1/64px rounding: either neighbour is right. */
          const lp = line * dpr, f = lp - Math.floor(lp);
          const want = Math.abs(f - 0.5) < 0.05
            ? [Math.floor(lp), Math.ceil(lp)].reduce((a, b) => Math.abs(x * dpr - a) <= Math.abs(x * dpr - b) ? a : b)
            : Math.round(lp);
          near(x - want / dpr, what);
        };
        for (const { r } of notes){
          onPx(r.left - tr.left - h, 'Swell note start');
          onPx(r.right - tr.left, 'Swell note end');
        }
      } else {
        const nt = (parseFloat(getComputedStyle(t.closest('.lane') || t).getPropertyValue('--nx')) || 4) * k;
        const byStep = new Map();
        for (const x of notes){
          if (x.n.classList.contains('rep')){
            const p = x.n.dataset.p;
            if (!byStep.has(p)) byStep.set(p, []);
            byStep.get(p).push(x);
          } else onGrid(x.r.left - tr.left - nt, cell, 1, 'Shoal hit start');
        }
        for (const [, pair] of byStep){
          if (pair.length !== 2) { bad.push('Shoal flam with ' + pair.length + ' halves'); continue; }
          pair.sort((a, b) => a.r.left - b.r.left);
          const [a, b] = pair;
          onGrid(a.r.left - tr.left - h, cell, 1, 'Shoal flam start');
          if (b.r.right < tr.right - 0.5) onGrid(b.r.right - tr.left, cell, 1, 'Shoal flam end');
          near(b.r.left - a.r.right - h, 'Shoal flam halves one hairline apart');
          if (s.half) near(a.r.width - b.r.width, 'Shoal flam at 50% splits in the centre');
        }
      }
    }
  }
  return JSON.stringify({ checked, bad: bad.slice(0, 12), total: bad.length });
}

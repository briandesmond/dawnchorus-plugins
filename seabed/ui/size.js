/* Seabed: the Size menu, shared by Swell and Shoal.

   The ladder every synth ships, and the one place it is written down. Swell
   offered four steps from the design size up, which is too coarse and has no
   answer for a laptop screen; Shoal grew a fourteen-step ladder down to 50%
   and Swell never saw it. Same control, one definition. */
Seabed.Size = (() => {
  /* 50 and 75 were unreadable, and past 200 the window is larger than the
     screens these run on. The ladder is what a person would actually pick. */
  const LADDER = [90, 100, 110, 125, 133, 150, 175, 200];

  /* host: the element to fill. send: given a scale (1 = 100%), asks the plugin
     to ask the HOST for a window -- the host owns the window and may say no,
     so nothing here resizes anything directly. */
  /* A dropdown, not a list. Fourteen rows expanded the settings menu to the
     height of the window for a control that is used once and then left alone;
     a collapsed control that says its current value is what this is.

     A real <select>, so the popup is drawn by the OS OUTSIDE the page: it
     cannot push the menu around however many entries it has, and it arrives
     with keyboard support and scrolling already working. */
  /* A dropdown, not a list. Fourteen rows expanded the settings menu to the
     height of the window for a control used once and then left alone.

     A real <select>, so the popup is drawn by the OS OUTSIDE the page: it
     cannot push the menu around however many entries it has, and it arrives
     with keyboard support and scrolling already working.

     It REPORTS the size, it does not merely request one. The window can end up
     at a size nobody picked -- the user dragged the corner, the host restored a
     project, the host refused what was asked for and gave something else -- and
     a control that always said "100%" while the window sat at 150 was lying,
     and then appeared to shrink the window when 100 was chosen again. So the
     product calls set() from fit() with the scale it actually has, and a value
     that is not one of the steps gets shown as its own entry rather than
     rounded away. */
  function build(host, send, startPct){
    const sel = document.createElement("select");
    sel.className = "sb-select";
    sel.setAttribute("aria-label", "Window size");

    // The odd-size entry: hidden until the window is at a size that is not one
    // of the steps, so the menu is the ladder in the normal case.
    const custom = document.createElement("option");
    custom.value = "custom"; custom.hidden = true;
    sel.appendChild(custom);

    LADDER.forEach(pct => {
      const o = document.createElement("option");
      o.value = pct; o.textContent = pct + "\u00A0%";
      sel.appendChild(o);
    });
    sel.addEventListener("change", () => {
      if (sel.value === "custom") return;
      send(+sel.value / 100);
    });

    function set(pct){
      const n = Math.round(pct);
      if (LADDER.indexOf(n) >= 0){
        custom.hidden = true;
        sel.value = String(n);
      } else {
        custom.hidden = false;
        custom.textContent = n + "\u00A0%";
        sel.value = "custom";
      }
    }
    set(startPct || 100);

    const wrap = document.createElement("span");
    wrap.className = "sb-selectwrap";
    wrap.appendChild(sel);
    host.appendChild(wrap);
    return { set };
  }

  return { LADDER, build };
})();

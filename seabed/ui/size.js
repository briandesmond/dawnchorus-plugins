/* Seabed: the Size menu, shared by Swell and Shoal.

   The ladder every synth ships, and the one place it is written down. Swell
   offered four steps from the design size up, which is too coarse and has no
   answer for a laptop screen; Shoal grew a fourteen-step ladder down to 50%
   and Swell never saw it. Same control, one definition. */
Seabed.Size = (() => {
  /* The menu counts from the size a new window opens at, not from the
     960-wide design: 100% here is a scale of UNIT (seabed::DEFAULT_SCALE in
     window.h; keep the two the same). The scale sent to the plugin and the
     one fit() reports stay relative to the design, so only the names move. */
  const UNIT = 1.25;
  /* 50 and 75 were unreadable, and past 175 (of the new 100%) the window is
     larger than the screens these run on. */
  const LADDER = [90, 100, 110, 125, 133, 150, 175];

  /* send: given a scale (1 = the design size, UNIT = 100%), asks the plugin to ask the HOST for a
     window -- the host owns the window and may say no, so nothing here
     resizes anything directly.

     The Interface Size submenu of the native settings menu, one entry per
     step with a check on the current one.

     It REPORTS the size, it does not merely request one. The window can end
     up at a size nobody picked -- the user dragged the corner, the host
     restored a project, the host refused what was asked for and gave
     something else -- and a menu that always said "100%" while the window
     sat at 150 was lying. So the product calls set() from fit() with the
     scale it actually has, and a value that is not one of the steps shows as
     its own checked entry, greyed, above the ladder, rather than rounded
     away. */
  /* startPct and set() take the scale x 100, as fit() has it; the menu shows
     that over UNIT. */
  function build(send, startPct){
    const label = pct => Math.round(pct / UNIT);
    let now = label(startPct || UNIT * 100);
    const set = pct => { now = label(pct); };
    const items = () => {
      const list = [];
      if (LADDER.indexOf(now) < 0)
        list.push({ title: now + "%", checked: true, disabled: true }, "-");
      LADDER.forEach(pct => list.push({
        title: pct + "%", checked: pct === now, pick: () => send(pct / 100 * UNIT) }));
      return list;
    };
    return { set, items };
  }

  return { LADDER, UNIT, build };
})();

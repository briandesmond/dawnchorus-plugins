
"use strict";

/* ===== Parameters — mirrors src/parameters.cpp exactly ===== */
const P = {
  ANCHOR_PATTERN:0, ANCHOR_ON:1,
  MOVEMENT_SHAPE:2, MOVEMENT_ON:3, MOVEMENT_STEPS:4,
  NOTE_LENGTH:5, RAND_LENGTH:6, VELOCITY:7, RAND_VELOCITY:8,
  SPREAD:9, RAND_OCTAVE:10,
  HUMANIZE:11, MUTES:12,
  RATE:13, DIVISION:14, STEPS:15, SHUFFLE:16,
  RETRIG:17, SYNC_TO_SONG:18, MTS_ENABLE:19,
  WAVE_DRIFT:20, WAVE_CYCLE:21, SEED:22, REROLL_PER_LOOP:23,
  APPEARANCE:24, WAVE_OCTAVE:25, WAVE_ROOT:26,
  SHIFT_HIGH:27, SHIFT_MID:28, SHIFT_LOW:29, SHIFT_ANCHOR:30,
  RAND_SEED:31, RAND_COUNT:32, RAND_INCLUDE:33,
  SPREAD_DIR:34, BYPASS:35, AMOUNT:36
};
const PARAMS = [
  {id:0, name:"Anchor",       def:0,   min:0,        max:47,  step:true},
  {id:1, name:"Anchor On",    def:1,   min:0,        max:1,   step:true},
  {id:2, name:"Wave",         def:0,   min:0,        max:47,  step:true},
  {id:3, name:"Movement On",  def:1,   min:0,        max:1,   step:true},
  {id:4, name:"Hits",         def:1,   min:0.03125,  max:1,   step:false},   /* 1 of 32 up */
  {id:5, name:"Length",       def:1,   min:0.25,     max:4,   step:false, q:0.25},
  {id:6, name:"Random",       def:0,   min:0,        max:1,   step:false},
  {id:7, name:"Velocity",     def:100, min:1,        max:127, step:true},
  {id:8, name:"Random",       def:0,   min:0,        max:1,   step:false},
  {id:9, name:"Range",        def:0,   min:0,        max:2,   step:true},
  {id:10,name:"Jumps",        def:0,   min:0,        max:1,   step:false},
  {id:11,name:"Humanize",     def:0,   min:0,        max:1,   step:false},
  {id:12,name:"Mutes",        def:0,   min:0,        max:0.5, step:false},
  {id:13,name:"Rate",         def:0.125,min:0.015625,max:1,   step:false},
  {id:14,name:"Division",     def:0,   min:0,        max:2,   step:true},
  {id:15,name:"Sequence Length",def:16, min:4,       max:32,  step:true},
  {id:16,name:"Swing",        def:0,   min:0,        max:1,   step:false},
  {id:17,name:"Retrigger",    def:1,   min:0,        max:1,   step:true},
  {id:18,name:"Sync to Song", def:1,   min:0,        max:1,   step:true},
  {id:19,name:"MTS-ESP",      def:1,   min:0,        max:1,   step:true},
  {id:20,name:"Rotate",       def:0,   min:-1,       max:1,   step:true},
  {id:21,name:"Cycle",        def:3,   min:0,        max:4,   step:true},
  {id:22,name:"Random Seed",  def:0,   min:0,        max:7,   step:true},
  {id:23,name:"Change Each Loop",def:0,min:0,        max:1,   step:true},
  {id:24,name:"Appearance",   def:2,   min:0,        max:2,   step:true},
  {id:25,name:"Wave Octave",  def:0,   min:0,        max:1,   step:true},
  {id:26,name:"Wave Root",    def:0,   min:0,        max:1,   step:true},
  {id:27,name:"High Shift",   def:0,   min:-16,      max:16,  step:true},
  {id:28,name:"Mid Shift",    def:0,   min:-16,      max:16,  step:true},
  {id:29,name:"Low Shift",    def:0,   min:-16,      max:16,  step:true},
  {id:30,name:"Anchor Shift", def:0,   min:-16,      max:16,  step:true},
  {id:31,name:"Randomize Seed",   def:0,  min:0, max:16777215, step:true},
  {id:32,name:"Randomize Count",  def:0,  min:0, max:1048575,  step:true},
  {id:33,name:"Randomize Include",def:63, min:0, max:127,       step:true},
  {id:34,name:"Jump Direction", def:0,    min:0, max:1,        step:true},
  {id:35,name:"Bypass",         def:0,    min:0, max:1,        step:true},
  {id:36,name:"Amount",         def:100,  min:0, max:100,      step:false}
];
const DRIFT_CYCLES = [0.25, 0.5, 1, 2, 4];   // no 3 loops (Brian, 2026-12-17)
const CYCLE_LABELS = ["\u00BC", "\u00BD", "1", "2", "3", "4"];
const DIV_NAMES   = ["Straight","Triplet","Dotted"];
const RATE_STEPS  = [1,.5,.25,.125,.0625,.03125,.015625];
const RATE_LABELS = ["1/1","1/2","1/4","1/8","1/16","1/32","1/64"];
const PCT = new Set([P.RAND_LENGTH, P.RAND_VELOCITY,
  P.HUMANIZE, P.SHUFFLE]);
// Velocity is an absolute MIDI value now, so nothing here reads as signed.
const SIGNED = new Set();
const COLS = 32;                       // the grid never rescales
const GUTTER = 90;   // lane label column; must match .lname/#ruler in CSS.
                     // 90, the same as Shoal's --gutter: both panels are the
                     // same width inside, so the same gutter gives both the
                     // same track and the same 23px cell. The two products are
                     // a set, and a set shares its ruler before anything else.

/* ===== Bridge ===== */
const native = window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.swell;
const Swell = {
  send(m){ native ? native.postMessage(m) : console.log("[bridge]", JSON.stringify(m)); },
  onParam(id, value){ setValue(id, value, {silent:true}); },
  // Plugin -> UI, ~30/sec while the sequencer runs. -1 when idle.
  onPlayhead(step, loop, drift){ setPlayhead(step, loop, drift); },
  // 1 while an MTS-ESP master is answering.
  onTuning(connected){ setTuning(connected); },
  // The host telling us what it has done to a control: bit 0 mapped to
  // hardware, bit 1 carrying live automation. Display only -- never saved.
  onIndication(id, bits){ setIndication(id, bits); },
  // How far the host is currently pushing a control away from its value. The
  // value itself never moves -- that is what makes CLAP modulation
  // non-destructive -- so this is the only way to see it happening.
  onMod(id, amount){
    if (amount) modAmount.set(id, amount); else modAmount.delete(id);
    const f = modRedraw.get(id); if (f) f();
    renderSequence();          // the graph should show what will actually play
  }
};
const modAmount = new Map();
const modRedraw = new Map();
// Base plus whatever the host is modulating it by -- what the ENGINE plays, and
// so what the graph must draw. Every musical value the graph reads goes
// through this (2026-12-16; it used to be only Steps, Hits, Mutes and Shift).

function effective(id){
  return Math.max(PARAMS[id].min,
         Math.min(PARAMS[id].max, state[id] + (modAmount.get(id) || 0)));
}

/* The host's mapping and automation indications are accepted and ignored. They
   were drawn as a dot in the middle of each claimed knob and it earned nothing:
   the modulation arc already shows when something else is moving a control, and
   that is the case worth seeing. A dot for "a controller is assigned" told you
   something you knew, on the knob you had just assigned it to. */
function setIndication(){ /* nothing to draw */ }

/* Whether an MTS-ESP master is answering, for the status line in the
   MTS-ESP submenu. Read when the menu opens, so it is never stale.
   Three states (Brian, 2026-12-10): off reads "Not connected" and on with no
   master "No master found", on and answering "Connected". All three are
   information, not choices, so all three are disabled entries, which macOS
   draws grey. Brian asked for "Connected" in the normal colour; macOS greys
   a disabled entry whatever colour it is given, and he chose to keep the
   system's way over an enabled entry that does nothing (2026-12-10). */
let tuningConnected = 0;
function setTuning(connected){ tuningConnected = connected; }
function tuningStatus(){
  if (Math.round(state[P.MTS_ENABLE]) === 0) return { title: "Not connected", disabled: true };
  if (!tuningConnected) return { title: "No master found", disabled: true };
  return { title: "Connected", disabled: true };
}
window.Swell = Swell;

/* ===== State ===== */
const state = {}; PARAMS.forEach(p => state[p.id] = p.def);
const subs = [];
const onChange = (id, fn) => subs.push({id, fn});
function setValue(id, v, opt){
  const p = PARAMS[id];
  v = Math.min(p.max, Math.max(p.min, v));
  if (p.step) v = Math.round(v);
  else if (p.q) v = Math.round(v / p.q) * p.q;   // quantised, e.g. Length's 1/4 steps
  if (state[id] === v) return;
  state[id] = v;
  if (!(opt && opt.silent)) Swell.send({type:"param", id, value:v});
  subs.forEach(s => { if (s.id === id) s.fn(v); });
  renderSequence();
}
function gesture(id, fn){
  Swell.send({type:"gestureBegin", id}); fn(); Swell.send({type:"gestureEnd", id});
}

/* ===== Formatting — mirrors ParameterManager::valueToString ===== */
function fmt(id, v){
  if (PCT.has(id))    return Math.round(v * 100) + "%";
  // Spread: the share of the notes thrown; full is half of them.
  if (id === P.RAND_OCTAVE) return Math.round(v * 50) + "%";
  if (id === P.SPREAD_DIR) return v > 0.5 ? "Up + Down" : "Up";
  if (SIGNED.has(id)) { const i = Math.round(v); return (i > 0 ? "+" : "") + i; }
  switch (id){
    case P.DIVISION:   return DIV_NAMES[Math.round(v)];
    case P.SPREAD:     return String(Math.round(v));   // octaves, bare
    // "k of n", like Hits and Mutes: one of a known number of variants.
    case P.SEED:       return (Math.round(v) + 1) + " of 8";
    // "12 of 32" rather than a percentage: Euclidean is k hits placed in n
    // steps, and showing k and n says that without naming the algorithm.
    case P.MOVEMENT_STEPS: return Math.round(v * COLS) + " of " + COLS;
    // Mutes reads the percent you set, 0..50% of the hits, as in Shoal.
    case P.MUTES: return Math.round(v * 100) + "%";
    case P.WAVE_DRIFT: { const i = Math.round(v);
      return i > 0 ? "Forward" : (i < 0 ? "Back" : "Off"); }
    // A fraction of the 32-step grid, not of the loop -- the loop's length is
    // the Length handle's business and must not change what Cycle means.
    case P.WAVE_CYCLE: return ["1/4 loop", "1/2 loop", "1 loop",
      "2 loops", "4 loops"][Math.round(v)];
    case P.RATE:       return "1/" + Math.round(1 / v);
    case P.APPEARANCE: return ["System","Light","Dark"][Math.round(v)] || "System";
    case P.WAVE_OCTAVE: return v > .5 ? "+1 oct" : "0 oct";
    case P.RETRIG: case P.SYNC_TO_SONG: case P.MTS_ENABLE:
    case P.REROLL_PER_LOOP:
    case P.ANCHOR_ON: case P.MOVEMENT_ON: case P.WAVE_ROOT:
      return v > .5 ? "On" : "Off";
    default: return PARAMS[id].step ? String(Math.round(v)) : v.toFixed(2);
  }
}

/* ===== Pattern + shape data — mirrors anchor.cpp / movement.cpp ===== */
/* ===== The two banks =====
   Dumped straight from AnchorEngine and MovementEngine rather than rebuilt by
   a second copy of their generators. Two implementations of the same rule are
   two things to keep in step, and they did not stay in step: the engine's
   banks were rewritten and these were not, so the graph drew anchor 14 as
   xx..xx.. while the engine played xxx.xxx. -- a third note you could hear but
   not see. Regenerate with tools/dump-banks. */
const ANCHOR = [
 "x...x...x...x...","x.......x.......","x...............","x.x.x.x.x.x.x.x.",
 "xxxxxxxxxxxxxxxx","x..x..x..x..x...","x..x..x...x.x...","x...x...x...x.x.",
 "x.xx....x.xx....","x..x.x..x..x.x..","xx..xx..xx..xx..","x.......x...x...",
 "x.x..x.x.x..x.x.","xxx.xxx.xxx.xxx.","x.....x.....x...","x...xx..x...xx..",
 "x..xx..xx..xx...","x.xx.x..x.xx.x..","x......xx......x","x..x..x..x..x..x",
 "x.x...x.x.x...x.","xx.xx.x.xx.xx.x.","x...xxx.x...xxx.","x.xxx...x.xxx...",
 "x..x...x..x.x...","x..x.x.x........","x......x........","x.....x.........",
 "x....x..........","x...x...........","x..x............","x.x.............",
 "x....x....x.....","x...x...x..x....","x.x.x.x.x.x.x...","x.x.x.x.x.x..x..",
 "x.x.x.x.x..x.x..","x.x..x..x...x...","x..x..x.x...x...","x.x.x.x..x..x...",
 "x..x.x..x...x...","x.x.x..x..x..x..","x.x.x..x.x..x...","x...x..x...x....",
 "x...x....x......","x.x..x...x..x...","x.x..x.x..x..x..","x..x....x..x...."
 ].map(t => { const r = [];
  for (let s = 0; s < 16; s++) r.push(t[s] === "x" ? 0 : -1);
  return r; });

const SHAPES = [
 [0,1,2],[2,1,0],[0,2,1,2],[0,1,2,1],[0,1,2,1,0],[2,1,0,1,2],[0,1,1],[2,2,1,1,0,0],
 [0,1,2,0],[0,1,0,2],[0,2,1,0],[0,1,2,2],[0,1,2,2,1,0],[0,1,1,2],[2,2,1,0],[2,0,1,2,0],
 [2,1,1,0],[2,1,0,0,0],[1,2,0,0,0],[2,0,1,0,0],[1,0,2,0,0],[2,1,2,0,0],[2,1,0,1,0],[1,2,0,1,0],
 [2,2,0,1,0],[2,0,1,1,0],[2,0,1,0,0,0],[1,0,2,0,0,0],[2,1,2,0,0,0],[2,0,0,1,0,0],[2,1,0,1,0,0],[1,2,0,1,0,0],
 [2,2,0,1,0,0],[2,1,1,0,0],[2,2,1,0,0],[1,1,2,0,0],[1,2,2,0,0],[2,1,1,1,0],[2,1,0,0,0,0],[1,2,0,0,0,0],
 [2,1,1,0,0,0],[1,2,1,0,0,0],[2,2,1,0,0,0],[1,1,2,0,0,0],[1,2,2,0,0,0],[2,0],[2,0,0],[2,2,0]
 ];


/* The engine's weyl01(): a sawtooth of irrational slope, which is a Euclidean
   rhythm with the threshold taken off. Same two slopes and the same index
   masking, so the picture is the values that will sound and not an
   approximation of them. */
/* Weyl comes from ../seabed/ui/core.js, which mirrors seabed/weyl.h. This file
   used to define its own, and the two drifted: the header's mask was widened to
   26 bits and this copy stayed at 20. Harmless here only because Swell's
   indices never reach 2^20 -- which is exactly the kind of luck a shared
   definition removes. */
const { WEYL_A, WEYL_B, weyl01, nestedPlace, nestedChosen, nestedMuted, shareOf, amountKept } = Seabed;

/* ===== Sequence model — mirrors Arpeggiator::stepSequencer ===== */
function buildSequence(){
  const pat = ANCHOR[effective(P.ANCHOR_PATTERN)];
  const shp = SHAPES[effective(P.MOVEMENT_SHAPE)];
  const steps = effective(P.STEPS), dens = effective(P.MOVEMENT_STEPS);
  // Rotate's walk moves the Waves; each row's Shift moves that row on from
  // there. renderSequence() re-runs whenever the loop counter changes, so the
  // picture walks along with what you are hearing.
  const rot = driftOffset();
  // Shift, per row: Waves high, mid, low (by slot 2, 1, 0) and the Anchor.
  const shiftRow = [Math.round(effective(P.SHIFT_LOW)), Math.round(effective(P.SHIFT_MID)),
                    Math.round(effective(P.SHIFT_HIGH))];
  const shiftA = Math.round(effective(P.SHIFT_ANCHOR));
  // Wrapped into [0, steps) so rotation is a true carousel, matching
  // MovementEngine::generateMovement. A trigger leaving the last step
  // reappears on the first instead of walking into new ground.
  const wrapStep = (v, span) => ((v % span) + span) % span;
  const anchorOn = effective(P.ANCHOR_ON) > .5, moveOn = effective(P.MOVEMENT_ON) > .5;
  // And the same dial as a rotation, for the three controls that are now
  // arrangements rather than scatterings. A variant is five steps -- coprime
  // with the 32-step span, so the eight land on eight different rotations.
  // The preview never advances per loop, so this is the variant alone,
  // matching the engine with loopCount at 0.
  // The variant the engine plays (Arpeggiator::stepSequencer): the Seed, plus
  // the loop count when Randoms is Evolve.
  const variant = Math.round(state[P.SEED])
                + (state[P.REROLL_PER_LOOP] > 0.5 ? Math.max(0, playLoop) % 4096 : 0);
  const phase = variant * 5;
  const mutes = effective(P.MUTES);
  const rRat = 0;   // Divide retired: every step fires exactly once
  const rOct = effective(P.RAND_OCTAVE), oRange = Math.round(effective(P.SPREAD));
  const bothWays = effective(P.SPREAD_DIR) > 0.5;   // Spread Direction: Up + Down
  const ev = [];

  // Mirrors the per-note chance in Arpeggiator::stepSequencer, using the same
  // Weyl streams, so the picture is a true sample of what sounds.
  const baseVel = Math.max(1, Math.min(127, effective(P.VELOCITY)));
  const rVel = effective(P.RAND_VELOCITY), rLen = effective(P.RAND_LENGTH);
  const rTim = effective(P.HUMANIZE), swing = effective(P.SHUFFLE) * 0.5;   // 100% = half a step, as Shoal


  // Run the full 32 columns: the steps past the length are the loop
  // continuing, drawn behind the half-transparent tail so you can see
  // what extending the pattern would give you.
  // One Waves note, as the figure has it at rotated step g: whether a hit sits
  // there, its rank, whether Mutes took it, its slot (row) and its octave
  // throw. Mirrors MovementEngine::collectMovement and ModifierEngine::octaveJump.
  const hits = Math.round(dens * COLS);
  // Mix Amount (experiment, 2026-12-18): a hit it thins is not drawn, and it
  // ends the note before it, like a mute: the gap is the held chord's (the
  // dry half). Mirrors Arpeggiator::stepSequencer.
  const amount = Math.round(state[P.AMOUNT]);
  const aCells = pat.filter(x => x >= 0).length;
  const anchorKept = st => {
    if (amount >= 100) return true;
    let ord = 0;
    for (let i = 0; i < st; i++) if (pat[i] >= 0) ord++;
    return amountKept(amount, aCells, ord);
  };
  function waveAt(g){
    // Hits: Euclidean, mirroring movement.cpp -- k hits spread as evenly as the
    // grid allows. Nothing to do with the Seed; this is arithmetic.
    const onGrid = hits > 0 && (hits >= COLS || (g * hits) % COLS < hits);
    if (!onGrid) return null;
    // Everything a wave note IS keys on this rank: its pitch, its octave throw,
    // its Random velocity and length. So the Nth note stays the Nth note, with
    // all of it, as Hits and Shift move. At full Hits the rank is the step.
    const rank = Math.floor(g * hits / COLS);
    if (amount < 100 && !amountKept(amount, hits, rank)) return { thin: true };
    // Mutes: m of the k hits, NESTED over the hits themselves (more Mutes only adds rests). The
    // queue counts from the LAST hit and skips the first, so the downbeat
    // never goes. A muted note is drawn in place, hollow: it keeps
    // its slot, so a mute is a rest in the phrase, not a reorder.
    let muted = false;
    if (mutes > 0 && hits > 1){
      // fround: the engine holds Mutes as a float and rounds float*100.
      const m = shareOf(Math.round(Math.fround(mutes) * 100), hits);
      if (m > 0 && nestedMuted(m, hits, rank)) muted = true;
    }
    // The Nth hit plays the shape's Nth slot.
    let e = rank % shp.length; if (e < 0) e += shp.length;
    const slot = shp[e] % 3;
    // Octave throw, mirroring ModifierEngine::octaveJump: cumulative. Every
    // note has a fixed place in the nested queue (Seabed.nestedPlace) over the hits
    // (rotated by the Seed phase); Spread throws the first m, and up/down and
    // +/-1/+/-2 follow the place. Turning Spread up only adds throws.
    let jump = 0;
    if (oRange > 0 && rOct > 0){
      const SPAN = Math.min(hits, COLS);
      const maxThrown = Math.floor(SPAN / 2);  // full Spread throws half, reads 50%
      const m = Math.max(0, Math.min(maxThrown, Math.round(Math.fround(rOct) * maxThrown)));
      if (m > 0){
        const place = nestedPlace(rank + phase, SPAN);
        if (place < m){
          const band = (oRange >= 2 && Math.floor(place / 2) % 2 === 1) ? 2 : 1;
          jump = (!bothWays || place % 2 === 0) ? band : -band;
        }
      }
    }
    return { rank, muted, slot, jump };
  }

  // Swing and Humanise for a note starting at column c: how far it lands
  // after the column line, in columns. The same as each note's own nudge.
  const nudgeAt = c => (rTim > 0 ? weyl01(WEYL_A, c + phase + (1 << 20)) * rTim * 0.33 : 0)
                      + (c % 2 === 1 ? swing : 0);
  const push = (s, tone, voice, key, jump, muted) => {
    // key: the index the note's own Notes values ride -- the Anchor's shifted
    // step, or the wave note's rank -- so Shift, Rotate and Hits all keep a
    // note's length and velocity with it. Humanise is Feel and stays on the
    // grid, like swing. Mirrors Arpeggiator::stepSequencer.
    const wi = key + phase;
    const ti = s + phase;
    ev.push({
      step:s, tone, jump, voice, slot:0, slots:1,
      vel:    Math.max(1, Math.min(127, baseVel +
                (rVel > 0 ? (weyl01(WEYL_A, wi) * 2 - 1) * rVel * 45 : 0))),
      lenMul: 1 + (rLen > 0 ? (weyl01(WEYL_B, wi) * 2 - 1) * rLen * 0.75 : 0),
      // The engine's draw for Random Length, -1..1, and the amount; the
      // renderer quantises them exactly as Arpeggiator::stepSequencer does.
      lenH:   rLen > 0 ? weyl01(WEYL_B, wi) * 2 - 1 : undefined, rLen,
      nudge:  (rTim > 0 ? weyl01(WEYL_A, ti + (1 << 20)) * rTim * 0.33 : 0)   /* engine's weylTiming */
              + (s % 2 === 1 ? swing : 0),
      muted:  !!muted,
      live:   s < steps,
      plays:  true
    });
  };

  // Run the full 32 columns: the steps past the length are the loop
  // continuing, drawn behind the half-transparent tail so you can see
  // what extending the pattern would give you. Everything is keyed to the full
  // 32-column grid, never to Steps, so dragging the handle cannot move a note.
  for (let s = 0; s < COLS; s++){
    // The Anchor's own Shift slides its pattern along the grid.
    const aStep = wrapStep(s - shiftA, COLS);
    if (anchorOn && pat[aStep % 16] >= 0 && anchorKept(aStep % 16)) push(s, 0, "a", aStep, 0, false);

    if (!moveOn) continue;
    // Each row asks the figure what it would have played rowShift steps ago,
    // on top of Rotate's walk, and keeps the answer only if it was that row's
    // note. Rows are lanes: every row plays its own notes, so shifting one
    // never touches another. Mirrors MovementEngine::collectRows.
    // (The engine also drops a lower row's note that lands on the very key a
    // higher row strikes on the same step -- possible only when a Spread throw
    // meets a shifted row. Which keys the rows are depends on the chord held,
    // which the graph does not know, so it draws both.)
    for (let t = 2; t >= 0; t--){
      const w = waveAt(wrapStep(s - rot - shiftRow[t], COLS));
      if (!w || w.thin || w.slot !== t) continue;
      push(s, t, "m", w.rank, w.jump, w.muted);
      // Where this note's own figure -- the whole Waves figure at this row's
      // Shift -- plays its next note, in any row. The note ends there, as it
      // always has, and then moves with its row, so no other row's Shift can
      // change its length. Mirrors waveNextStart in Arpeggiator::stepSequencer.
      let cut = 100, grid = 100;
      for (let c = s + 1; c < COLS; c++){
        const nx = waveAt(wrapStep(c - rot - shiftRow[t], COLS));
        // A muted hit ends the note too: a mute is a rest you can hear, not a
        // note held through (Brian, 2026-12-15).
        if (!nx) continue;
        cut = (c + nudgeAt(c)) * (100 / COLS);
        grid = c * (100 / COLS);     // the same, on the grid (waveNextGrid)
        break;
      }
      ev[ev.length - 1].cutAt = cut;
      ev[ev.length - 1].gridAt = grid;
    }
  }
  return ev;
}

/* ===== Playhead ===== */
let playStep = -1, playLoop = 0;
/* How long one step lasts, in milliseconds.

   Measured from the playhead rather than computed from Rate and tempo, because
   the page is never told the tempo -- and measuring means the decay follows a
   tempo change, or a ramp, without having to be told about that either.
   Averaged over a few steps so one late frame cannot visibly shorten a note,
   and clamped either side of anything a decay could sensibly last. */
let lastStepAt = 0, stepAvg = 0;
function stepMillis(){ return Math.max(40, Math.min(3000, stepAvg || 125)); }

function setPlayhead(step, loop, drift){
  let redraw = false;
  if (step !== playStep && step >= 0){
    const now = performance.now();
    if (lastStepAt){
      const dt = now - lastStepAt;
      if (dt > 8 && dt < 4000) stepAvg = stepAvg ? stepAvg * 0.7 + dt * 0.3 : dt;
    }
    lastStepAt = now;
  }
  if (drift !== undefined && drift !== playDrift){ playDrift = drift; redraw = true; }
  // With Randoms on Evolve each loop plays the next variant (Spread, Random
  // velocity and length all rotate), so a new loop is a new picture. The graph
  // used to ignore it and drew loop 0 for ever while the throws moved.
  if (loop !== undefined && loop !== playLoop){
    playLoop = loop;
    if (state[P.REROLL_PER_LOOP] > 0.5) redraw = true;
  }
  // Rotate's short cycles advance INSIDE a loop, and the graph only ever
  // redrew when the loop turned -- so at 1/4 and 1/2 the picture sat still
  // while the sound moved, and the two looked out of sync. Watch the offset
  // itself rather than the loop counter.
  const moved = step !== playStep;
  playStep = step;

  if (redraw) renderSequence();
  if (moved) drawPlayhead();
}
function drawPlayhead(){
  const w = 100 / COLS;
  document.querySelectorAll(".ltrack").forEach(t => {
    let ph = t.querySelector(".playhead");
    if (playStep < 0){ if (ph) ph.remove(); return; }
    if (!ph){ ph = document.createElement("div"); ph.className = "playhead";
              t.insertBefore(ph, t.firstChild); }
    ph.style.left = (playStep * w) + "%";
    ph.style.width = w + "%";
  });
  // Lit for as long as the note is drawn, not just on the step it triggers: a
  // note two steps long is sounding for both of them, and the bar already says
  // so. A note the roll dropped this pass never lights up at all.
  document.querySelectorAll(".note").forEach(n => {
    const from = +n.dataset.step;
    const until = +n.dataset.until;
    const end = isFinite(until) ? until : from + 1;
    const on = n.dataset.plays === "1" && playStep >= from && playStep < end;
    // Set the decay only on the transition into lit, so a note re-lighting on
    // the next pass restarts its animation rather than resuming a finished one.
    if (on && !n.classList.contains("lit"))
      // Never under FADE_MIN (Brian, 2026-12-15): a short note at a fast rate
      // blinked. Shoal uses the same floor, so a step looks the same in both.
      n.style.setProperty("--fade", Math.round(Math.max(Seabed.FADE_MIN, stepMillis() * (end - from))) + "ms");
    n.classList.toggle("lit", on);
  });
}

// Rotate's position is REPORTED by the engine, not recomputed here. Working it
// out a second time in the page meant two implementations of one sum, and they
// disagreed in three different ways before this: split either side of the
// Length handle, an extra step at the loop boundary, and the whole wave jumping
// when the handle moved. One source of truth ends all three.
let playDrift = 0;
function driftOffset(){ return playDrift; }

/* ===== Sequence view ===== */
const GLYPH_A = '<svg class="lglyph" viewBox="0 0 12 12" fill="none" stroke="var(--anchor)" '
  + 'stroke-width="1.2" stroke-linecap="round"><circle cx="6" cy="2.2" r="1.3"/>'
  + '<path d="M6 3.6V10.4M3.2 5.2h5.6M2.4 7.9c.3 1.9 1.7 2.6 3.6 2.6s3.3-.7 3.6-2.6"/></svg>';
const GLYPH_M = '<svg class="lglyph" viewBox="0 0 12 12" fill="none" stroke="var(--move)" '
  + 'stroke-width="1.4" stroke-linecap="round" stroke-linejoin="round">'
  // The two peaks are arcs of about one unit rather than points. round joins
  // only ever give half the stroke width, which at 1.4 is 0.7 and still reads
  // sharp; backing off a unit along each segment and turning the corner with a
  // quadratic gives the mark an edge you can see is deliberate.
  + '<path d="M1 8.5 L3.486 4.357 Q4 3.5 4.573 4.319 '
  +          'L6.927 7.681 Q7.5 8.5 8.037 7.656 L11 3"/></svg>';

/* A fixed ladder, so the graph never resizes as notes move around.
   The rows are not arbitrary pitches -- they are exactly what each voice can
   reach, which is what made the old chord-degree rungs unreadable: Movement
   steps between only THREE notes (the three rows of the shape thumbnail), so
   four of five degree rungs could never hold anything.

     high   -- the shape's top slot     |  the three rows drawn
     mid    -- the shape's middle slot  |  in every shape
     low    -- the shape's bottom slot  |  thumbnail
     root   -- the Anchor, which nothing else can reach

   Every row is ONE pitch. An earlier version gave Octave Jump its own +8ve and
   -8ve rows, which broke exactly that: a jumped step landed there whichever
   slot it came from, so one row played a different note on every step. A jumped
   note now stays on its own row -- the contour is the truth the graph tells --
   and rides to the top or the bottom of that row to show it was thrown an
   octave. See jumpClass().

   Which pitch "low/mid/high" actually are is set by the chord you hold and by
   Spread; what stays fixed is the contour, which is what the graph is for. */
const LADDER = [
  {label: "high", tone: 2},
  {label: "mid",  tone: 1},
  {label: "low",  tone: 0}
];
function ladderRow(e){
  return 2 - e.tone;                 // slot 0 sits lowest, as in the thumbnail
}
// Octave Jump reads as a mark ON the note, never as a row of its own.
// The bar and digit are seabed's (Seabed.jumpClass / jumpLabel, core.css).
const { jumpClass, jumpLabel } = Seabed;

// One line per step, at exactly the position a note on that step will take.
function gridLines(){
  let out = "";
  for (let i = 0; i < COLS; i++){
    out += '<div class="gl' + (i % 4 === 0 ? ' beat' : '') + '" style="left:'
         + (i * 100 / COLS) + '%"></div>';
  }
  // The closing edge is NOT drawn here any more. It lived inside the track, in
  // the last hairline of column 32 -- exactly where a note on the last step
  // ends. Notes are appended after the lines, so that one note painted its own
  // blue edge over the grid's boundary. It is a shadow on the track now, just
  // outside it, which is where Shoal keeps the same line: on its gutter's
  // border, in a sibling element no note can reach.
  return out;
}

/* A row's Shift readout, in the right gutter. Mirrors Shoal's makeDrag: drag
   up or down (shift for fine), arrow keys step it, double-click puts it back
   to 0. Signed, so the direction reads at a glance. */
function shiftReadout(id, label){
  const p = PARAMS[id];
  const sg = document.createElement("div"); sg.className = "lsig";
  const el = document.createElement("span");
  el.className = "q q-rot drag sb-scrub";
  el.setAttribute("aria-label", label + " shift");
  el.setAttribute("spellcheck", "false");
  el.tabIndex = 0;
  el.setAttribute("role", "slider");
  el.setAttribute("aria-valuemin", p.min);
  el.setAttribute("aria-valuemax", p.max);
  const paint = v => {
    v = Math.round(v);
    el.textContent = (v > 0 ? "+" : "") + v;
    el.classList.toggle("zero", v === 0);
    el.setAttribute("aria-valuenow", v);
  };
  el.addEventListener("pointerdown", e => {
    e.stopPropagation(); e.preventDefault();
    const y0 = e.clientY, v0 = state[id];
    Swell.send({type:"gestureBegin", id});
    const move = ev => setValue(id, Math.round(v0 + (y0 - ev.clientY) / (ev.shiftKey ? 40 : 10)));
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      window.removeEventListener("pointercancel", up);
      Swell.send({type:"gestureEnd", id});
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
    window.addEventListener("pointercancel", up);
  });
  el.addEventListener("dblclick", e => {
    e.stopPropagation(); e.preventDefault();
    gesture(id, () => setValue(id, p.def));
  });
  el.addEventListener("keydown", e => {
    const d = e.key === "ArrowUp" ? 1 : e.key === "ArrowDown" ? -1 : 0;
    if (d){ gesture(id, () => setValue(id, state[id] + d)); e.preventDefault(); }
  });
  hostMenu(el, id);
  paint(state[id]); onChange(id, paint);
  sg.appendChild(el);
  return sg;
}
const ROW_SHIFT = [P.SHIFT_LOW, P.SHIFT_MID, P.SHIFT_HIGH];   // by slot

function buildLanes(){
  const host = document.getElementById("lanes");
  host.innerHTML = "";
  LADDER.forEach((L) => {
    const row = document.createElement("div");
    row.className = "lane";
    row.innerHTML = '<div class="lname">' + GLYPH_M + '<span>' + L.label
      + '</span></div><div class="ltrack">' + gridLines() + '</div>';
    // Every row has its own Shift in the right gutter, as every Shoal lane does.
    row.appendChild(shiftReadout(ROW_SHIFT[L.tone], L.label));
    host.appendChild(row);
  });
  // The Anchor owns the bottom rung and nothing else can reach it. Named
  // like the Waves rows, icon and word, as on the Anchor panel (Brian,
  // 2026-12-14: the bare icon read as a row missing its label).
  const row = document.createElement("div");
  row.className = "lane band-start anchor-lane";
  row.innerHTML = '<div class="lname">' + GLYPH_A + '<span>Anchor</span></div>'
    + '<div class="ltrack">' + gridLines() + '</div>';
  row.appendChild(shiftReadout(P.SHIFT_ANCHOR, "Anchor"));
  host.appendChild(row);
}

function renderSequence(){
  const ev = buildSequence(), steps = state[P.STEPS];
  const w = 100 / COLS;
  const host = document.getElementById("lanes");
  if (!host.children.length) buildLanes();
  host.querySelectorAll(".note,.inactive").forEach(n => n.remove());

  const tracks = host.querySelectorAll(".ltrack");
  const jumpText = [];
  const len = state[P.NOTE_LENGTH];
  const ANCHOR_ROW = LADDER.length;         // the Anchor is always the last rung

  // Where each note starts, and where the next note on the SAME voice starts.
  // Swell is duophonic, so a voice ends what it is holding the moment it
  // starts something new -- a Length of 4 does not stack four notes, it plays
  // one that is cut off by the next. The graph has to draw that cut, or turning
  // Length up would show a growing note that the engine never plays.
  const leftOf = e => (e.step + e.slot / e.slots) * w + e.nudge * (w / e.slots);
  const nextOn = new Map();
  // On the Anchor line only a SOUNDING note cuts. A Waves note ends at its
  // figure's next hit, muted or not (cutAt; Brian, 2026-12-15): a mute is a
  // rest you can hear.
  //
  //
  // The Anchor is one line: a note ends where its next sounding note starts.
  // A Waves note ends where its own row's figure plays next (cutAt, worked out
  // in buildSequence), so another row's Shift never changes its length.
  const anchors = ev.filter(x => x.voice === "a" && !x.muted)
                    .sort((x, y) => leftOf(x) - leftOf(y));
  ev.forEach(x => {
    if (x.voice === "m"){ nextOn.set(x, x.cutAt === undefined ? 100 : x.cutAt); return; }
    const lx = leftOf(x);
    const nx = anchors.find(y => y !== x && leftOf(y) > lx + 1e-9);
    nextOn.set(x, nx ? leftOf(nx) : 100);
  });

  ev.forEach(e => {
    const i = e.voice === "a" ? ANCHOR_ROW : ladderRow(e);
    const slotW = w / e.slots;
    // A rolled note is one fixed length whatever the count, mirroring the
    // engine: the reference is the tightest roll's slot (a quarter of a step),
    // so every burst is the same mark repeated rather than three different
    // sizes of mark. Unrolled notes keep their own Note Length.
    const lenCap = e.slots > 1 ? Math.min(len, 0.85) : len;
    const unitW = e.slots > 1 ? w / 4 : slotW;
    // Mirrors Arpeggiator::stepSequencer: a randomised length lands on the same
    // quarter-step grid the Length control moves on. Without this the graph
    // drew the unquantised length while the engine played the quantised one --
    // the change looked as though it had not worked, because the only place you
    // can see a note's length is here.
    // Not for ratchets: their notes are a fraction of a slot, all shorter than
    // the quantum, so rounding would stretch every one to the same length.
    // The engine's own arithmetic: the random range is counted in quarter-steps
    // with a floor of one, so even a small Random moves a note by a quarter.
    // Scaling the length and then rounding (what this did) rounded small
    // Randoms back to nothing, so the graph and the engine drew different notes.
    let lenSteps;
    if (e.slots > 1) lenSteps = lenCap * e.lenMul;
    else if (e.lenH === undefined) lenSteps = lenCap;
    else {
      const range = Math.max(1, lenCap * e.rLen * 0.75 / 0.25);
      const q = Math.round(lenCap / 0.25) + Math.round(e.lenH * range);
      lenSteps = Math.max(1, q) * 0.25;
    }
    const left = (e.step + e.slot / e.slots) * w + e.nudge * slotW;
    if (left >= 100) return;
    const n = document.createElement("div");
    n.className = "note " + e.voice + jumpClass(e.jump || 0);
    // Only when there is room to read it -- a ratcheted or clipped note is a
    // few pixels wide, and half a character is worse than none. The edge bar
    // still carries the direction on those.
    if (e.jump) jumpText.push([n, jumpLabel(e.jump)]);
    n.dataset.step = e.step;
    n.dataset.plays = e.plays ? "1" : "0";
    // Start where the grid LINE ends, not where the column starts. A line is
    // drawn at the boundary and extends right, so a note placed at the same
    // boundary sits underneath its own line -- overlapping it on the left and
    // leaving a line-width gap before the next one on the right. Measured at
    // 182.99 for both the note and its line, against a cell interior beginning
    // at 184.98. Every note was one hairline too far left, which is what reads
    // as the notes not sitting in the grid.
    // In CELLS, not in percent. The cell is a whole number of device pixels
    // (snapColumns floors the track to a multiple of the column count), so a
    // note placed and sized in cells lands on device pixels at both edges and
    // every gap between neighbours is the same. As a percentage the right edge
    // fell on a fraction and rounded up or down by turns -- which is the gap
    // between two full-length notes looking a pixel wider here than there.
    // Both edges are rounded to whole DEVICE pixels (--dev is one of them in
    // design px), against the track's own left edge, which snapColumns puts on
    // a pixel. A quarter of a cell is rarely a whole pixel, so an edge on the
    // quarter grid fell between two and smeared; it now lands on the pixel
    // nearest its grid line, and the next note starts from the same rounding,
    // so the gap between them is still the line and nothing more (Brian,
    // 2026-12-14).
    const fL = (left / w).toFixed(5);
    n.style.left = "calc(round(var(--cellw, 1px) * " + fL + ", var(--dev, 1px)) + var(--hair, 1px))";
    const untilStolen = Math.max(0.35, nextOn.get(e) - left);
    // Width loses the same hairline, so the right edge lands exactly ON the
    // next boundary: the note fills its cell from the inside of one line to the
    // outside of the next. Consecutive notes are then separated by the grid
    // line itself rather than by a gap on one side only.
    // A note is never drawn narrower than it is tall. At Length 0.50 that
    // makes it exactly the square a Shoal step is -- the two products draw the
    // A note spans its LENGTH IN CELLS, less the grid line it stops against --
    // so the space between one note and the next is that line and nothing
    // more. Making the width a multiple of the height instead was exact in
    // ratio and wrong on screen: the height rounds down to a whole device
    // pixel, and the note fell short of the next one by twice the rounding at
    // Length 2. The height is half a cell, so a full step is still exactly
    // twice as wide as tall; longer notes are out by that one hairline, which
    // is the line itself.
    // A Waves note's length is capped on the GRID, at the gap to its line's
    // next note, so Swing and Humanise never stretch or shrink it by moving a
    // neighbour; it still stops where that neighbour really starts.
    const gridCap = e.gridAt === undefined ? 100 : e.gridAt - e.step * w;
    const drawnW = Math.min(unitW * lenSteps, gridCap, untilStolen, 100 - left);
    // The hairline comes off ONCE, at the end, so every note ends exactly on a
    // column line and the space to the next one is that line, whatever the
    // length. Scaling the hairline with the length instead made the gap after
    // a two-cell note twice the gap after a one-cell note -- visible along the
    // anchor row, where lengths differ from note to note. The height below is
    // what a half-length note is drawn at, so that one is still exactly square.
    n.style.width = "calc(round(var(--cellw, 1px) * " + ((left + drawnW) / w).toFixed(5)
      + ", var(--dev, 1px)) - round(var(--cellw, 1px) * " + fL + ", var(--dev, 1px)) - var(--hair, 1px))";
    // A half-step note is a SQUARE, exactly the height it is drawn at (Brian,
    // 2026-12-15). Half a cell less the hairline came out a device pixel or
    // two narrower than tall once rows snapped to whole pixels. It ends inside
    // its cell, not on a line, so nothing it meets moves.
    if (e.slots === 1 && Math.abs(drawnW - unitW * 0.5) < 1e-6) n.style.width = "var(--nh)";
    // How long the note stays lit, in steps, taken from the width just drawn
    // rather than worked out again from lenSteps.
    //
    // The bar and the highlight are one statement about one note, and they used
    // to disagree: a two-step note was DRAWN two steps wide and lit only on the
    // step it triggered, so the animation reported it ending while the playhead
    // was still inside it. Deriving both from drawnW is what stops them drifting
    // -- it already accounts for a note cut short by the next one stealing the
    // lane, and for one clipped at the end of the loop, neither of which a
    // second calculation from lenSteps would have known about.
    n.dataset.until = (left + drawnW) / w;
    // Velocity reads as weight, on opacity alone. Height was tried as a second
    // channel and dropped: shrinking a note vertically made it look like a
    // different kind of event rather than a quieter one, and the lane is only
    // ~17px tall, so the change had to be large enough to read and that is
    // exactly what looked wrong.
    //
    // Linear, after squaring and then cubing both overshot. A power curve is
    // the obvious reach for "make quiet notes darker", but opacity over a dark
    // ground is already close to linear in perceived brightness, so raising it
    // to a power darkens twice. Cubed, velocity 80 came out at 0.33 -- about
    // what 30 ought to look like -- and the whole upper half of the range was
    // crushed into the bottom third of the visible one.
    //
    // The floor is 0.35, not 0.15. Twice now the low end has read a step too
    // dark -- a note at 30 looked like the quietest thing the graph can draw,
    // leaving everything below it indistinguishable from everything else below
    // it. A quiet note still has to look like a note.
    //
    // Linear from there: 1 -> 0.35, 30 -> 0.50, 64 -> 0.68, 127 -> 1.00. Less
    // total contrast than before, but spent across the range people actually
    // use rather than on separating 1 from 5.
    const vel01 = Math.max(0, Math.min(1, e.vel / 127));
    // Floored at 3:1 against the lane (WCAG 1.4.11): velocity 1 was about 2:1.
    // The lowest opacity that clears it on --sunk, per colour; louder notes
    // are untouched. seabed/tools/contrast.py derives both numbers.
    const floor = e.voice === "a" ? 0.537 : 0.480;
    const op = Math.max(floor, 0.35 + 0.65 * vel01);
    n.style.opacity = op.toFixed(3);
    // The fill carries most of the range (Brian, 2026-12-14, "B3 at 28%"):
    // 28% of the colour times velocity squared, so a quiet note is nearly an
    // outline and a loud one is full. The border keeps the fade above, which
    // is what the 3:1 floor is about. Divided by the opacity, which the fill
    // also sits under. Shoal: the same sum in CSS (.note).
    n.style.setProperty("--fill", (28 * vel01 * vel01 / op).toFixed(2) + "%");
    // The flare scales with velocity too, so a quiet note flares quietly. It
    // used to strike at full whatever it played, which made the graph's
    // dynamics disappear the moment the transport rolled.
    n.style.setProperty("--lit", Seabed.flareLevel(vel01).toFixed(3));
    // A muted step is drawn where it would have been, as an outline. The note
    // has not gone anywhere -- Mutes took it out of the sound, not out of the
    // pattern -- and showing the hole in place is what keeps the figure legible
    // as you turn the knob.
    if (e.muted) n.classList.add("muted");
    tracks[i].appendChild(n);
  });

  // Now the notes are laid out, so their real width is known: label the jumps
  // that have room and leave the rest to their edge bar.
  jumpText.forEach(([n, txt]) => {
    if (n.getBoundingClientRect().width >= 13){ n.textContent = txt; n.dataset.label = txt; }
  });

  drawPlayhead();
  tracks.forEach(t => {                      // grey the unused tail
    const d = document.createElement("div");
    d.className = "inactive"; d.style.left = (steps * w) + "%";
    t.appendChild(d);
  });
  updateRuler();
}

/* The ruler is built once and only updated in place. Rebuilding it on every
   value change tore the handle out of the DOM mid-drag, which dropped pointer
   capture -- that is what made dragging Steps feel like it was catching. */
let ticks = [];
function buildRuler(){
  const ruler = document.getElementById("ruler"), w = 100 / COLS;
  ruler.appendChild(handle);
  // Counted 1 2 3 4 ..., the same as Shoal (Seabed.rulerLabel). It used to
  // read bar.beat from Rate and Division, which moved the ticks and renamed
  // them whenever the rate changed; a plain count stays put.
  for (let s = 0; s < COLS; s += Seabed.RULER_EVERY){
    const t = document.createElement("div");
    t.className = "tick"; t.style.left = (s * w) + "%";
    t.dataset.step = s;
    t.textContent = Seabed.rulerLabel(s);
    ruler.insertBefore(t, handle);
    ticks.push(t);
  }
  updateRuler();
}
function updateRuler(){
  const steps = state[P.STEPS], w = 100 / COLS;
  ticks.forEach(t => t.classList.toggle("dim", +t.dataset.step >= steps));
  handle.style.left = (steps * w) + "%";
  // Kept in step with the position, so the value a screen reader reports is the
  // one on screen rather than whatever it was when the handle was built.
  handle.setAttribute("aria-valuenow", steps);
  handle.setAttribute("aria-valuetext", steps + " steps");
}

/* Steps is a handle on the ruler: drag it and the greyed tail follows. */
const handle = document.createElement("div");
handle.id = "handle"; handle.tabIndex = 0;
handle.setAttribute("role", "slider");
handle.setAttribute("aria-label", "Length");
// The same range the knobs declare. This one is built by hand rather than by
// makeKnob, which is why it was the only slider left without it.
handle.setAttribute("aria-valuemin", PARAMS[P.STEPS].min);
handle.setAttribute("aria-valuemax", PARAMS[P.STEPS].max);
handle.title = "Drag to set the Sequence Length";
hostMenu(handle, P.STEPS);       // the length handle is Sequence Length
handle.innerHTML = '<div id="grip"><i></i><i></i><i></i></div>';

(function(){
  let dragging = false;
  const fromX = x => {
    const r = document.getElementById("ruler").getBoundingClientRect();
    return Math.round(((x - r.left) / r.width) * COLS);
  };
  handle.addEventListener("pointerdown", e => {
    dragging = true; handle.classList.add("drag");
    handle.setPointerCapture(e.pointerId);
    Swell.send({type:"gestureBegin", id:P.STEPS});
    e.preventDefault();
  });
  handle.addEventListener("pointermove", e => {
    if (dragging) setValue(P.STEPS, fromX(e.clientX));
  });
  handle.addEventListener("dblclick", e => {
    e.stopPropagation(); e.preventDefault();
    gesture(P.STEPS, () => setValue(P.STEPS, PARAMS[P.STEPS].def));
  });
  const end = e => {
    if (!dragging) return;
    dragging = false; handle.classList.remove("drag");
    try { handle.releasePointerCapture(e.pointerId); } catch(_){}
    Swell.send({type:"gestureEnd", id:P.STEPS});
  };
  handle.addEventListener("pointerup", end);
  handle.addEventListener("pointercancel", end);
  handle.addEventListener("keydown", e => {
    const d = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
    if (d){ gesture(P.STEPS, () => setValue(P.STEPS, state[P.STEPS] + d)); e.preventDefault(); }
  });
})();

/* ===== Knob ===== */
const NS = "http://www.w3.org/2000/svg";
const { arcPath } = Seabed;
function makeKnob(host, id, label, tint){
  const p = PARAMS[id], A0 = Math.PI*0.75, A1 = Math.PI*2.25;
  const wrap = document.createElement("div"); wrap.className = "ctl";
  wrap.dataset.param = id;          // so a host indication can find this control
  const lab = document.createElement("div"); lab.className = "clabel"; lab.textContent = label;
  const val = document.createElement("div"); val.className = "cval";
  const svg = document.createElementNS(NS, "svg");
  svg.setAttribute("viewBox", "0 0 40 40"); svg.setAttribute("class", "knob");
  svg.setAttribute("tabindex", "0"); svg.setAttribute("role", "slider");
  svg.setAttribute("aria-label", label);
  // The range, so assistive software can say WHERE in it you are rather than
  // only what the number is. Metadata only -- nothing here is rendered.
  svg.setAttribute("aria-valuemin", p.min);
  svg.setAttribute("aria-valuemax", p.max);
  const trk = document.createElementNS(NS, "path");
  trk.setAttribute("class", "trk"); trk.setAttribute("d", arcPath(20,20,15,A0,A1));
  const arc = document.createElementNS(NS, "path");
  arc.setAttribute("class", "arc"); arc.setAttribute("stroke", tint);
  const ind = document.createElementNS(NS, "line");
  ind.setAttribute("class", "ind"); ind.setAttribute("stroke", tint);
  // A modulation arc, drawn from the base value to where the host has pushed
  // it. Separate from `arc` so the knob itself never moves under modulation --
  // grabbing a knob that had drifted would otherwise start the drag from the
  // modulated position rather than from the value you set.
  const marc = document.createElementNS(NS, "path");
  marc.setAttribute("class", "marc");
  svg.append(trk, arc, marc, ind);
  wrap.append(lab, svg, val); host.appendChild(wrap);

  const bipolar = p.min < 0 && p.max > 0;
  const widest = [fmt(id, p.min), fmt(id, p.max)].sort((a, b) => b.length - a.length)[0];
  function draw(v){
    const n = (v - p.min) / (p.max - p.min), a = A0 + n * (A1 - A0);
    if (bipolar){
      const mid = A0 + 0.5 * (A1 - A0);
      arc.setAttribute("d", a >= mid ? arcPath(20,20,15,mid,Math.max(a,mid+.001))
                                     : arcPath(20,20,15,Math.min(a,mid-.001),mid));
    } else arc.setAttribute("d", arcPath(20,20,15,A0,Math.max(a,A0+.001)));
    ind.setAttribute("x1", 20+7*Math.cos(a));  ind.setAttribute("y1", 20+7*Math.sin(a));
    ind.setAttribute("x2", 20+14*Math.cos(a)); ind.setAttribute("y2", 20+14*Math.sin(a));
    Seabed.showValue(val, fmt(id, v), widest);
    svg.setAttribute("aria-valuenow", v); svg.setAttribute("aria-valuetext", fmt(id, v));
    drawMod(v);
  }
  function drawMod(v){
    const m = modAmount.get(id) || 0;
    if (!m){ marc.setAttribute("d", ""); return; }
    const to = Math.max(p.min, Math.min(p.max, v + m));
    const na = (v  - p.min) / (p.max - p.min), a  = A0 + na * (A1 - A0);
    const nb = (to - p.min) / (p.max - p.min), b  = A0 + nb * (A1 - A0);
    // Radius 15 -- the value ring's own radius, not outside it.
    marc.setAttribute("d", arcPath(20, 20, 15,
                                   Math.min(a, b), Math.max(a, b) + 0.001));
  }
  modRedraw.set(id, () => drawMod(state[id]));
  draw(state[id]); onChange(id, draw);

  let dragging = false, y0 = 0, v0 = 0;
  svg.addEventListener("pointerdown", e => {
    dragging = true; y0 = e.clientY; v0 = state[id];
    svg.setPointerCapture(e.pointerId);
    Swell.send({type:"gestureBegin", id}); e.preventDefault();
  });
  svg.addEventListener("pointermove", e => {
    if (!dragging) return;
    setValue(id, v0 + (y0 - e.clientY) / (e.shiftKey ? 600 : 150) * (p.max - p.min));
  });
  const end = e => {
    if (!dragging) return;
    dragging = false;
    try { svg.releasePointerCapture(e.pointerId); } catch(_){}
    Swell.send({type:"gestureEnd", id});
  };
  svg.addEventListener("pointerup", end);
  svg.addEventListener("pointercancel", end);
  svg.addEventListener("dblclick", () => gesture(id, () => setValue(id, p.def)));
  // Right-click asks the HOST to show its own menu for this parameter -- where
  // assigning a modulator or mapping a controller lives. The page only reports
  // where it happened; the plugin decides whether the host can oblige.
  hostMenu(svg, id);
  svg.addEventListener("keydown", e => {
    const inc = p.step ? 1 : (p.max - p.min) / 100;
    const d = (e.key === "ArrowUp" || e.key === "ArrowRight") ? inc
            : (e.key === "ArrowDown" || e.key === "ArrowLeft") ? -inc : 0;
    if (d){ gesture(id, () => setValue(id, state[id] + d)); e.preventDefault(); }
  });
}

/* ===== Mini horizontal slider (Movement header) ===== */
function makeMini(host, id, label){
  const p = PARAMS[id];
  const wrap = document.createElement("div"); wrap.className = "mini";
  const lab = document.createElement("div"); lab.className = "clabel"; lab.textContent = label;
  const track = document.createElement("div"); track.className = "mtrack";
  track.tabIndex = 0; track.setAttribute("role","slider"); track.setAttribute("aria-label",label);
  const fill = document.createElement("div"); fill.className = "mfill";
  const thumb = document.createElement("div"); thumb.className = "mthumb";
  const val = document.createElement("div"); val.className = "cval";
  track.append(fill, thumb); wrap.append(lab, track, val); host.appendChild(wrap);

  const bipolar = p.min < 0 && p.max > 0;
  function draw(v){
    const n = (v - p.min) / (p.max - p.min);
    thumb.style.left = (n * 100) + "%";
    if (bipolar){
      const lo = Math.min(n, .5), hi = Math.max(n, .5);
      fill.style.left = (lo * 100) + "%"; fill.style.width = ((hi - lo) * 100) + "%";
    } else { fill.style.left = "0%"; fill.style.width = (n * 100) + "%"; }
    Seabed.showValue(val, fmt(id, v), fmt(id, p.max));
    track.setAttribute("aria-valuetext", fmt(id, v));
  }
  draw(state[id]); onChange(id, draw);

  let dragging = false;
  const fromX = x => {
    const r = track.getBoundingClientRect();
    return p.min + Math.min(1, Math.max(0, (x - r.left) / r.width)) * (p.max - p.min);
  };
  track.addEventListener("pointerdown", e => {
    dragging = true; track.setPointerCapture(e.pointerId);
    Swell.send({type:"gestureBegin", id}); setValue(id, fromX(e.clientX)); e.preventDefault();
  });
  track.addEventListener("pointermove", e => { if (dragging) setValue(id, fromX(e.clientX)); });
  const end = e => {
    if (!dragging) return;
    dragging = false;
    try { track.releasePointerCapture(e.pointerId); } catch(_){}
    Swell.send({type:"gestureEnd", id});
  };
  track.addEventListener("pointerup", end);
  track.addEventListener("pointercancel", end);
  track.addEventListener("dblclick", () => gesture(id, () => setValue(id, p.def)));
  track.addEventListener("keydown", e => {
    const inc = p.step ? 1 : (p.max - p.min) / 50;
    const d = e.key === "ArrowRight" ? inc : e.key === "ArrowLeft" ? -inc : 0;
    if (d){ gesture(id, () => setValue(id, state[id] + d)); e.preventDefault(); }
  });
}

/* ===== Segmented ===== */
/* Right-click any control that maps to a parameter and ask the HOST for its own
   menu -- assign a modulator, map a controller, reset. Applied through one
   helper rather than per widget: it was wired onto knobs and picker cells by
   hand, which left the segmented buttons out, and the segmented buttons are how
   Rate, Division and every setting in the gear menu are operated. A control
   being small or living in a menu does not make it less of a parameter. */
// The shared helper (seabed core.js): every control opens the host's menu.
function hostMenu(el, id){ Seabed.hostMenu(el, id, m => Swell.send(m)); }

function makeSeg(host, id, labels, values){
  const box = document.createElement("div"); box.className = "seg";
  box.setAttribute("role","group");
  hostMenu(box, id);            // the gaps between the buttons count too
  const btns = labels.map((L, i) => {
    const b = document.createElement("button");
    b.type = "button"; b.textContent = L;
    b.addEventListener("click", () => gesture(id, () => setValue(id, values[i])));
    hostMenu(b, id);
    box.appendChild(b); return b;
  });
  function draw(v){
    let best = 0, bd = Infinity;
    values.forEach((x, i) => { const d = Math.abs(x - v); if (d < bd){ bd = d; best = i; } });
    btns.forEach((b, i) => b.setAttribute("aria-pressed", i === best ? "true" : "false"));
  }
  draw(state[id]); onChange(id, draw); host.appendChild(box);
}

/* ===== Power ===== */
function makePower(host, id, panelId){
  const b = document.createElement("button");
  b.type = "button"; b.className = "power";
  b.setAttribute("aria-label", PARAMS[id].name);
  b.innerHTML = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" '
    + 'stroke-width="1.6" stroke-linecap="round"><path d="M8 2.6v5"/>'
    + '<path d="M4.6 4.4a4.6 4.6 0 1 0 6.8 0"/></svg>';
  b.addEventListener("click", () => gesture(id, () => setValue(id, state[id] > .5 ? 0 : 1)));
  host.appendChild(b);
  const draw = v => {
    b.setAttribute("aria-pressed", v > .5 ? "true" : "false");
    document.getElementById(panelId).classList.toggle("off", !(v > .5));
  };
  draw(state[id]); onChange(id, draw);
}

/* ===== Pattern + shape thumbnails =====
   Both thumbnails stretch to their cell (preserveAspectRatio="none"), so the
   x and y scales differ. The Anchor's bars are vertical and the Shape's cells
   horizontal, which meant a matched thickness in viewBox units rendered at
   different widths -- 2.7px against 6.2px. Drawing both as strokes with
   vector-effect="non-scaling-stroke" pins the width in device space, so the
   two read as one weight whatever size the cell ends up. */
// Screen pixels, not viewBox units -- the thumbnails use non-scaling-stroke, so
// this is the drawn weight whatever size the cell is. 2.6 filled the sparse
// patterns in and made a sixteenth-note anchor read as a solid block; at 1.6 the
// marks separate and the rhythm is scannable. The floor is set by the anchor's
// offbeat bars, which are 6 of 20 viewBox units -- about 10px in a 33px cell --
// so going much below this starts to lose them.
const THUMB_STROKE = 1.6;
function anchorThumb(pat){
  // Every hit is the root at the same velocity, so height cannot encode pitch
  // or loudness. It encodes metric position instead: downbeats tall, the
  // and-of-the-beat medium, the rest short. Purely a reading aid -- it makes
  // the rhythm scannable at thumbnail size.
  //
  // Two things about the vertical placement, both about sitting beside the wave
  // thumbnails rather than about the bars themselves.
  //
  // The band is 4..16, the same one shapeThumb draws its three rungs in. The
  // bars used to run to 15 units against the waves' 12, so the anchor glyphs
  // came noticeably closer to the top and bottom of their cells than the wave
  // glyphs did -- two pickers side by side carrying different visual weight.
  // The heights keep their 15/10/6 proportions, scaled to fit.
  //
  // And the baseline is the bottom of that band, so the block centres in the
  // 20-unit box. Hung from 17 with a 15-unit bar it sat 2 from the top and 3
  // from the bottom -- half a unit high, about a pixel at this size.
  const TOP = 4, BASE = 16, TALL = BASE - TOP;      // 12, matching the wave rungs
  let bars = "";
  pat.forEach((d, i) => {
    if (d < 0) return;
    const h = i % 4 === 0 ? TALL : (i % 2 === 0 ? TALL * (10/15) : TALL * (6/15));
    const x = (i*3.4 + 2.3).toFixed(1);
    bars += '<line x1="' + x + '" y1="' + (BASE - h).toFixed(2) + '" x2="' + x
          + '" y2="' + BASE + '"/>';
  });
  return '<svg viewBox="0 0 56 20" preserveAspectRatio="none" style="color:var(--anchor)">'
       + '<g stroke="currentColor" stroke-width="' + THUMB_STROKE + '" stroke-linecap="butt"'
       + ' vector-effect="non-scaling-stroke">' + bars + '</g></svg>';
}
function shapeThumb(seq){
  // Drawn as a miniature of the sequence graph -- rungs and steps, same as the
  // lanes above -- so a thumbnail reads as "what this will look like playing"
  // rather than as an abstract contour.
  const n = seq.length;
  const rows = 3, cw = 56 / n, rh = 18 / rows;
  let cells = "", grid = "";
  for (let r = 1; r < rows; r++){
    grid += '<line x1="0" y1="' + (1 + r*rh) + '" x2="56" y2="' + (1 + r*rh)
          + '" stroke="currentColor" stroke-width="0.4" opacity="0.18"/>';
  }
  seq.forEach((v, i) => {
    const row = rows - 1 - (v % rows);            // slot 0 at the bottom
    const y = (1 + row*rh + rh/2).toFixed(2);
    cells += '<line x1="' + (i*cw + 0.6).toFixed(1) + '" y1="' + y
           + '" x2="' + (i*cw + cw - 0.6).toFixed(1) + '" y2="' + y + '"/>';
  });
  return '<svg viewBox="0 0 56 20" preserveAspectRatio="none" style="color:var(--move)">'
       + grid + '<g stroke="currentColor" stroke-width="' + THUMB_STROKE + '"'
       + ' stroke-linecap="butt" vector-effect="non-scaling-stroke">' + cells + '</g></svg>';
}

function makePicker(gridEl, banksEl, id, total, perBank, thumb, data, tag){
  let bank = 0;
  const nb = Math.ceil(total / perBank);
  banksEl.innerHTML = '<span class="clabel" style="margin-right:2px">Bank</span>';
  const bbtns = [];
  for (let b = 0; b < nb; b++){
    const lo = b*perBank, hi = Math.min(total, lo + perBank) - 1;
    const btn = document.createElement("button");
    btn.className = "bbtn"; btn.type = "button";
    btn.textContent = (lo + 1) + "–" + (hi + 1);   // patterns read 1..64
    btn.addEventListener("click", () => { bank = b; paint(); });
    banksEl.appendChild(btn); bbtns.push(btn);
  }
  const sel = document.createElement("div"); sel.className = "selnum"; banksEl.appendChild(sel);

  function paint(){
    gridEl.innerHTML = "";
    for (let i = 0; i < perBank; i++){
      const n = bank*perBank + i;
      if (n >= total){ gridEl.appendChild(document.createElement("div")); continue; }
      const c = document.createElement("div");
      c.className = "cell" + (n === state[id] ? " sel" : "");
      c.tabIndex = 0; c.setAttribute("role","option");
      c.setAttribute("aria-selected", n === state[id] ? "true" : "false");
      // Shown only on the selected cell and the one under the pointer. Drawn on
      // all eighteen it competes with the thumbnails, which are what you
      // actually choose by; hidden entirely, a pattern you liked is findable
      // only by its shape.
      c.innerHTML = '<span class="cnum">' + (n + 1) + '</span>' + thumb(data[n]);
      const pick = () => gesture(id, () => setValue(id, n));
      c.addEventListener("click", pick);
      // Pattern and Wave are automatable parameters, so a right-click here
      // should reach the host's parameter menu exactly as it does on a knob.
      hostMenu(c, id);
      c.addEventListener("keydown", e => {
        if (e.key === "Enter" || e.key === " "){ pick(); e.preventDefault(); } });
      gridEl.appendChild(c);
    }
    bbtns.forEach((b, i) => b.classList.toggle("on", i === bank));
    sel.textContent = tag + " " + String(state[id] + 1).padStart(2, "0");
  }
  onChange(id, v => { bank = Math.floor(v / perBank); paint(); });
  paint();
}


/* ===== Resize: scale to fill, 960x620 is the floor ===== */
// Anything that needs to know the scale the interface ended up at. Declared
// here rather than beside its one user, so that a fit() moved earlier in the
// file cannot reach it before it exists.
let DESIGN_H = 479;
let sizeCtl = null;

/* The picker's shape: six banks of eight, in two rows of four. There used to
   be a second layout (four banks of twelve, a taller window) chosen in the
   settings menu; it went, because nobody chose it over this one. Kept as a
   table so the shape is stated in one place. */
const PICKER_LAYOUTS = {
  "4x2": { rows: 2, perBank:  8, height: 479 },
};
const pickerLayout = "4x2";

function buildPickers(){
  const L = PICKER_LAYOUTS[pickerLayout];
  document.documentElement.style.setProperty("--picker-rows", L.rows);
  document.getElementById("aGrid").innerHTML = "";
  document.getElementById("mGrid").innerHTML = "";
  document.getElementById("aBanks").innerHTML = "";
  document.getElementById("mBanks").innerHTML = "";
  makePicker(document.getElementById("aGrid"), document.getElementById("aBanks"),
             P.ANCHOR_PATTERN, 48, L.perBank, anchorThumb, ANCHOR, "ANCHOR");
  makePicker(document.getElementById("mGrid"), document.getElementById("mBanks"),
             P.MOVEMENT_SHAPE, 48, L.perBank, shapeThumb, SHAPES, "WAVE");
  document.getElementById("plugin").style.height = L.height + "px";
  DESIGN_H = L.height;
  fit();
}

/* Declared HERE, not beside the call that builds the pickers. The size
   control used to be built while the settings menu was constructed -- earlier in this file -- and reads
   pickerLayout; with the declarations further down, that was a temporal dead
   zone ReferenceError which stopped the whole script. The symptom was both
   pattern banks empty AND the settings menu dead, because everything after the
   throw simply never ran. State that a function reads must be declared before
   the function can be called, not merely before it is defined. */
const sizeDrawers = [];
function fit(){
  /* Scaling and device-pixel snapping now live in ../seabed/ui/core.js and are
     shared with Shoal. They were written here, for this window, and never
     reached the other product -- so Shoal ran for weeks with none of it. What
     stays behind is what only Swell has: the Steps handle's measured line and
     the drawers. */
  const k = Seabed.fitPlugin(document.getElementById("stage") || document.body,
                             document.getElementById("plugin"), 960, DESIGN_H);
  if (sizeCtl) sizeCtl.set(k * 100);
  Seabed.snapSpacing(k, { "--gap": 8, "--pad": 10 });
  // Rows on whole device pixels, before anything measures them.
  Seabed.fillLaneRows(k, { stack: document.getElementById("lanes"),
    rows: [...document.querySelectorAll(".lane")], panel: document.getElementById("seq"),
    above: document.getElementById("ruler"), centre: Seabed.STEP });
  Seabed.snapColumns(k, {
    ruler:  document.getElementById("ruler"),
    tracks: [...document.querySelectorAll(".ltrack")],
    names:  [...document.querySelectorAll(".lname")],
    lanes:  [...document.querySelectorAll(".lane")],
    // centre: the same column rule as Shoal's, so the two grids are the same
    // width at every size (Swell's was a pixel wider per column whenever
    // Shoal gave one up to centre its steps).
    cols: COLS, gutter: GUTTER, centre: Seabed.STEP
  });
  // The Shift gutter starts where the grid ends, as Shoal's does (it is a
  // flex child there). Pinned to the lane's right edge it sat up to 16px
  // further right than Shoal's whenever the columns left slack, so the two
  // plugins' Shift columns disagreed. The caption follows the values.
  document.querySelectorAll(".lane").forEach(ln => {
    const sg = ln.querySelector(".lsig"), tr = ln.querySelector(".ltrack");
    if (!sg || !tr || !(k > 0)) return;
    sg.style.right = "";
    const gap = (sg.getBoundingClientRect().left - tr.getBoundingClientRect().right) / k;
    sg.style.right = gap.toFixed(5) + "px";
  });
  {
    const gr = document.querySelector(".gh-r"), sg = document.querySelector(".lsig");
    if (gr && sg && k > 0){
      gr.style.transform = "";
      const dx = (sg.getBoundingClientRect().right - gr.getBoundingClientRect().right) / k;
      // Down with the ruler, which fillLaneRows may have moved: the caption
      // sits a pixel above the ruler's numbers, as Shoal's does.
      const lab = document.querySelector("#ruler *");
      const dy = lab ? (lab.getBoundingClientRect().bottom - gr.querySelector("i").getBoundingClientRect().bottom) / k - 1 : 0;
      gr.style.transform = "translate(" + dx.toFixed(5) + "px," + dy.toFixed(5) + "px)";
    }
  }
  // One cell, in design pixels, for anything that must land on the grid.
  {
    const t = document.querySelector(".ltrack");
    if (t && k > 0)
      document.documentElement.style.setProperty(
        // From the track's width in whole device pixels (it is snapped to
        // them), so layout's 1/64px rounding does not creep into every note.
        "--cellw", (Math.round(t.getBoundingClientRect().width * (window.devicePixelRatio || 1))
                    / (k * (window.devicePixelRatio || 1)) / COLS).toFixed(8) + "px");
    // One device pixel in design px, the step notes' edges are rounded to.
    if (k > 0)
      document.documentElement.style.setProperty(
        "--dev", (1 / (k * (window.devicePixelRatio || 1))).toFixed(8) + "px");
  }
  // A fallback height, from the row. The real one comes from the COLUMN,
  // just below: a note is exactly twice as wide as it is tall at Length 1.00,
  // so 0.50 is a square and 0.25 is half as wide as tall -- the drawing says
  // what the number says. Half of what a full step is drawn at, which is the
  // cell less the grid line it stops against.
  Seabed.snapRows(k, [...document.querySelectorAll(".lane")].map(row => ({
    row, track: row.querySelector(".ltrack")
  })), 4);
  {
    const first = document.querySelector(".ltrack");
    if (first && k > 0){
      // The note is EXACTLY half of what a full-length note is drawn at, with
      // no rounding. Rounding it to a whole device pixel is what kept the two
      // products a pixel apart: the width comes from the cell (a percentage of
      // a snapped track) and the height came from a rounded halving, so a
      // 0.50-length note was never quite the square a Shoal step is. A filled
      // rectangle can sit on a half pixel; a hairline cannot, and this is not
      // a hairline.
      const cs = getComputedStyle(document.documentElement);
      const hair = parseFloat(cs.getPropertyValue("--hair")) || 1;
      const cellw = first.getBoundingClientRect().width / k / COLS;
      // Exactly what a half-length note is drawn at: half a cell, less the
      // line it stops against. Anything else and a 0.50 note is not the square
      // Shoal draws, which is the whole reason the two share a grid.
      // 11 design px, both products (Brian, 2026-12-14): at 100% on a Retina
      // screen that is 22 pixels in a 44-pixel room, so it is sharp AND exactly
      // centred; half a cell less the line (10.5) was 21 in 44, half a pixel off.
      // A Swell 0.50 note keeps its width from the grid, so it is 10.5 x 11.
      const nh = Seabed.STEP;
      // Centred in the room between the grid lines, the same room the row's
      // controls are centred in (Seabed.centerSteps).
      Seabed.centerSteps(k, [...document.querySelectorAll(".lane")].map(row => ({
        row, track: row.querySelector(".ltrack")
      })), nh);
    }
  }
  document.querySelectorAll(".grid").forEach(g =>
    Seabed.snapTiles(k, g, 4, PICKER_LAYOUTS[pickerLayout].rows));
  Seabed.snapFlexRow(k, document.getElementById("bottom"));
  sizeHandleLine(k);
  Seabed.snapGrip(k);
  sizeDrawers.forEach(f => f(k));
}

/* The 32 columns are placed by percentage, which is exact in layout but only
   looks exact if a column is a whole number of device pixels. At 836 CSS px the
   track gives 58.78 device pixels per column, so no boundary lands on a pixel:
   every grid line and every note edge is antialiased at its own phase and the
   grid stops reading as a grid. Trim the track to the largest whole multiple of
   32 device pixels that fits, and give the few leftover pixels to the label
   gutter rather than the right margin -- widening the gutter moves the track's
   left edge in by exactly what the track lost, so its right edge stays where it
   was and the sequence still lines up with the panels below it. */
/* The two families snapGrid does not reach.
   snapGrid owns the sequence, and snapLanes owns the notes inside it. Nothing
   owned the picker tiles or the control row, and both are full of 1px borders
   -- twenty-four bordered cells in the two banks, five bordered panels along
   the bottom. A border on a fractional boundary is drawn across two device
   pixels at half intensity each, so the tiles read as unevenly ruled and the
   panel seams read as softer than the panel edges beside them. The columns
   were sharp and everything set BESIDE them was not.

   Two different invariants, so two different treatments:

   The picker cells must stay EQUAL. It is a tile grid, and one column a pixel
   wider than its neighbours is exactly the unevenness being removed -- so the
   cell is floored to a whole number of device pixels and the remainder goes to
   the margins, split two-a-side the way snapGrid splits its gutters, which
   keeps the block centred in its panel.

   The control row is the opposite: the panels are deliberately different
   widths, and what has to hold is that they span the row exactly with the
   slack shared evenly -- which is what the flex-grow was for. So the panels
   are allowed to differ by a device pixel and the BOUNDARIES are what get
   rounded. Rounding each width instead lets the error accumulate and the row
   comes up short of its own right edge. */
/* The vertical half of the same problem. Each lane's height is a fraction of a
   device pixel off, so the lanes' tops drift -- measured at .394, .492, .591,
   .689 across four rows -- and every note in a lane gets its top and bottom
   edges blurred by a different amount. The columns were sharp and the notes
   were not, which is what reads as the notes not sitting on the grid.

   Rather than fight the flex layout into whole heights, leave the lanes where
   they are and snap the NOTE inside each one: work out where its top and bottom
   would fall, round both to whole device pixels, and hand the lane the exact
   CSS-pixel inset and height that lands there. Per lane, because each lane's
   fractional offset is different. */

/* The Steps handle's line should stop exactly on the bottom of the grid. Its
   height was a constant, which cannot stay true: the grid's height and the
   handle's own start are both laid out, so the one number that joins them has
   to be measured. Snapped to whole device pixels like every other rule here. */
function sizeHandleLine(k){
  const handle = document.getElementById("handle");
  const lanes  = document.querySelectorAll(".lane");
  if (!handle || !lanes.length || !(k > 0)) return;
  const track = lanes[lanes.length - 1].querySelector(".ltrack");
  if (!track) return;
  const dpr  = window.devicePixelRatio || 1;
  const unit = dpr * k;
  // Where the line begins, below the grip: read from the CSS, so moving the
  // grip can't leave the line running past the grid again (it was a constant
  // 15 after the line moved to 21, and overshot by 6px).
  const START = parseFloat(getComputedStyle(handle, "::before").top) || 21;
  // Stop at the INSIDE of the grid's closing border, not its outer edge. Ending
  // on the outer edge ran the vertical line through the horizontal one and out
  // the other side, which is what reads as going too low -- the two rules should
  // meet in a corner, not cross.
  const bb = parseFloat(getComputedStyle(track).borderBottomWidth) || 0;
  // Rects are post-transform; divide by k to get back to CSS pixels.
  const spanCss = (track.getBoundingClientRect().bottom
                 - handle.getBoundingClientRect().top) / k - START - bb;
  if (spanCss <= 0) return;
  const snapped = Math.round(spanCss * unit) / unit;
  handle.style.setProperty("--handle-line", snapped.toFixed(4) + "px");
}

// The web view's own right-click menu is suppressed for the whole page in
// ../seabed/ui/core.js, shared with Shoal.

window.addEventListener("resize", fit);
// --cap-nudge, as Shoal measures it for M/S: the gutter's values use it to put
// the digits' middle on the row's middle. Measured on caption-size type.
const capNudge = () => { const el = document.querySelector(".lname"); if (el) Seabed.capNudge(el, "MS"); };
capNudge();
if (document.fonts && document.fonts.ready) document.fonts.ready.then(capNudge);

/* ===== Build ===== */
makePower(document.getElementById("pw-anchor"), P.ANCHOR_ON,   "pAnchor");
makePower(document.getElementById("pw-move"),   P.MOVEMENT_ON, "pMove");

makeKnob(document.getElementById("k-dens"), P.MOVEMENT_STEPS, "Hits",   "var(--move)");
makeKnob(document.getElementById("k-drift"), P.WAVE_DRIFT,      "Rotate",  "var(--move)");
makeKnob(document.getElementById("k-cycle"), P.WAVE_CYCLE,     "Cycle",   "var(--move)");
// Cycle sets how often Rotate advances, so it means nothing while Rotate is
// Off -- greyed the same way Spread is when Octaves reads Normal.
(function(){
  const cell = document.getElementById("k-cycle").querySelector(".ctl");
  const mark = v => cell.classList.toggle("inert", Math.round(v) === 0);
  mark(state[P.WAVE_DRIFT]); onChange(P.WAVE_DRIFT, mark);
})();

// Each base value sits beside the chance that varies it.
makeKnob(document.getElementById("k-len"),    P.NOTE_LENGTH,   "Length",   "var(--both)");
makeKnob(document.getElementById("k-rlen"),   P.RAND_LENGTH,   "Random",   "var(--both)");
makeKnob(document.getElementById("k-vel"),    P.VELOCITY,      "Velocity", "var(--both)");
makeKnob(document.getElementById("k-rvel"),   P.RAND_VELOCITY, "Random",   "var(--both)");

makeKnob(document.getElementById("k-spread"), P.SPREAD,        "Octaves",  "var(--move)");
// Jumps (was Spread; Brian, 2026-12-17): the share of notes thrown, like
// Mutes is the share rested. How far is Octaves.
makeKnob(document.getElementById("k-roct"),   P.RAND_OCTAVE,   "Jumps",    "var(--move)");
// Spread has no range to throw into while Octaves reads Normal.
(function(){
  const cell = document.getElementById("k-roct").querySelector(".ctl");
  const mark = v => cell.classList.toggle("inert", Math.round(v) === 0);
  mark(state[P.SPREAD]); onChange(P.SPREAD, mark);
})();

// Spread Direction, in the Range header (Brian, 2026-12-16): a two-way pill,
// Up + Down on the left, Up on the right. The chosen side is drawn like a
// selected Waves bank button: Waves blue outline and icon.
makeSeg (document.getElementById("s-sdir"),   P.SPREAD_DIR, ["Up + Down", "Up"], [1, 0]);
(function(){
  // Filled triangles (Brian, 2026-12-16, after trying arrows, chevrons and
  // signs): solid shapes stay crisp at 8px where thin strokes blur.
  // Both marks are centred on the 12-unit box.
  const ICONS = ['<path d="M6 1.6 8.8 5.2H3.2zM6 10.4 8.8 6.8H3.2z"/>',
                 '<path d="M6 3.6 8.8 7.8H3.2z"/>'];
  document.querySelectorAll("#s-sdir .seg button").forEach((btn, i) => {
    const label = btn.dataset.label;
    btn.title = label; btn.setAttribute("aria-label", label);
    btn.innerHTML = '<svg viewBox="0 0 12 12" fill="currentColor" '
      + 'aria-hidden="true">' + ICONS[i] + '</svg>';
  });
  // Like Spread: nothing to throw while Octaves reads 0.
  const box = document.querySelector("#s-sdir .seg");
  const mark = v => box.classList.toggle("inert", Math.round(v) === 0);
  mark(state[P.SPREAD]); onChange(P.SPREAD, mark);
  // Up sits right over the Spread knob: centre the right half on the knob
  // below it (Brian, 2026-12-16). Measured, since the panel's width follows
  // the window; the ratio undoes any zoom on the page.
  const host = document.getElementById("s-sdir");
  const align = () => {
    // The mark, not its half: the mark sits .5px off the half's centre
    // (optical centring, see the CSS), and the mark is what reads as aligned.
    const btn = host.querySelector(".seg button:last-child");
    const up = btn && btn.querySelector("svg");
    const knob = document.querySelector("#k-roct .knob");
    if (!up || !knob || !btn.offsetWidth) return;
    const a = up.getBoundingClientRect(), b = knob.getBoundingClientRect();
    const z = btn.getBoundingClientRect().width / btn.offsetWidth || 1;
    const cur = parseFloat(host.style.marginRight) || 0;
    const d = ((a.left + a.width / 2) - (b.left + b.width / 2)) / z;
    if (Math.abs(d) > 0.01) host.style.marginRight = (cur + d) + "px";
  };
  // Re-measured whenever the panel or the knob row changes size (window
  // fit, fonts arriving), not just once: the first layout is not the last.
  const ro = new ResizeObserver(() => requestAnimationFrame(align));
  ro.observe(document.getElementById("variation"));
  ro.observe(document.querySelector("#k-roct").parentElement);
  requestAnimationFrame(align);
})();

makeKnob(document.getElementById("k-prob"),   P.MUTES,        "Mutes",    "var(--move)");

makeSeg (document.getElementById("s-rate"),   P.RATE,     RATE_LABELS, RATE_STEPS);
makeSeg (document.getElementById("s-div"),    P.DIVISION, DIV_NAMES,   [0,1,2]);
makeKnob(document.getElementById("k-hum"), P.HUMANIZE, "Humanize", "var(--both)");

/* Size: the plugin asking the host for a window, which is the other half of
   CLAP's resize protocol. Deliberately NOT a parameter -- the window belongs to
   the host, which already remembers how big you left it, and putting it in the
   parameter list would offer to automate the size of a window. The ladder and
   its submenu are seabed's (../seabed/ui/size.js), shared with Shoal; fit()
   tells it the scale the window is actually at. */
sizeCtl = Seabed.Size.build(scale => Swell.send({type:"resize", scale}),
  (document.getElementById("plugin").getBoundingClientRect().width / 960) * 100);

/* Start: Retrigger and Sync to Song as the one question they answer together,
   which is where the pattern starts. While the song plays with Sync on,
   Retrigger did nothing, so two switches described three behaviours:

     Song      Sync on,  Retrigger on   the pattern follows the host's bar
     Chord     Sync off, Retrigger on   every new chord starts at step 1
     Continue  Sync off, Retrigger off  it picks up where it stopped

   Both stay parameters, so automation and old projects keep working. The one
   combination this leaves out (Sync on, Retrigger off) only differs while the
   transport is stopped; it shows as Song with the menu's mixed mark (a dash).

   The sentence that explained the three used to sit under the buttons. A menu
   has no room for a paragraph, so each entry carries its own part of it as a
   tooltip, which is where macOS puts an entry's explanation. */
const START_MODES = [
  ["Song",     1, 1, "Follows the host's bar."],
  ["Chord",    0, 1, "Starts each new chord at step 1."],
  ["Continue", 0, 0, "Picks up where it stopped."],
];
function setStart(sync, retrig){
  // Both in one gesture pair, so a host records one change, not two.
  Swell.send({type:"gestureBegin", id:P.SYNC_TO_SONG});
  Swell.send({type:"gestureBegin", id:P.RETRIG});
  setValue(P.SYNC_TO_SONG, sync);
  setValue(P.RETRIG, retrig);
  Swell.send({type:"gestureEnd", id:P.RETRIG});
  Swell.send({type:"gestureEnd", id:P.SYNC_TO_SONG});
}
function startItems(){
  const sync = state[P.SYNC_TO_SONG] > 0.5, retrig = state[P.RETRIG] > 0.5;
  const at = sync ? 0 : (retrig ? 1 : 2);
  return START_MODES.map(([title, sync1, retrig1, tip], i) => ({
    title, tip, checked: i === at, mixed: i === 0 && sync && !retrig,
    pick: () => setStart(sync1, retrig1) }));
}

/* One parameter set from a menu, as one undo step. */
const pickParam = id => v => gesture(id, () => setValue(id, v));

/* Settings menu: what you set once and leave. The same sections in the same
   order as Shoal's -- Playback, MTS-ESP, Interface Size, then the version --
   built by seabed's settingsMenu so the two menus cannot drift apart.
   Anything that changes the music belongs on the main panel instead; Seed
   left for that reason.

   Randoms (Repeat/Evolve) is off the interface (Brian, 2026-12-10): each new
   Swell picks its own seed instead, and a new variation every loop is not the
   spirit of the plugin. The parameter stays, hidden, so old projects set to
   Evolve still play as saved. */
Seabed.settingsMenu(document.getElementById("gear"), m => Swell.send(m), () => [
  { title: "Playback", sub: startItems() },
  { title: "MTS-ESP", sub: [
      ...Seabed.choiceItems([["Off", 0], ["On", 1]], Math.round(state[P.MTS_ENABLE]),
                            pickParam(P.MTS_ENABLE)),
      "-",
      tuningStatus() ] },
  { title: "Interface Size", sub: sizeCtl.items() },
]);
makeKnob(document.getElementById("k-swing"), P.SHUFFLE, "Swing", "var(--both)");

/* Randomize (Brian, 2026-12-15): the header's dice and its menu. The walk and
   the menu are seabed's (core.js), shared with Shoal; what is here is which
   knobs it moves and how far. The ORDER of RAND_DIMS is the walk: append, never
   reorder, or every saved project's next press changes.

   Left out on purpose: Rate, Division and Sequence Length (grid timing),
   Anchor On and Waves On, and every setting. Shift
   and Swing were left out at first and added sparingly (2026-12-15). Velocity sits at 70..105: Random Velocity swings up to 45 x its
   amount (0..40% here, so +/-18), which leaves it room both ways without
   clipping at 127 or going near silent. */
/* Shift and Swing tables are seabed's, shared with Shoal. */
const { RAND_SHIFT, RAND_SWING } = Seabed;
const RAND_GROUPS = [["Anchor", 0], ["Waves", 1], ["Steps", 2], ["Notes", 3],
                     ["Range", 4], ["Motion", 6], ["Feel", 5]];   // Motion: bit 6, added last
const RAND_DIMS = [
  { id: P.ANCHOR_PATTERN, group: "Anchor", lo: 0,    hi: 47,  int: true, vary: false },
  { id: P.MOVEMENT_SHAPE, group: "Waves",  lo: 0,    hi: 47,  int: true, vary: false },
  { id: P.MOVEMENT_STEPS, group: "Steps",  lo: 0.4,  hi: 1 },     // Hits, 40..100% of Length
  { id: P.MUTES,          group: "Steps",  lo: 0,    hi: 0.25 },
  { id: P.VELOCITY,       group: "Notes",  lo: 70,   hi: 105, int: true },
  { id: P.RAND_VELOCITY,  group: "Notes",  lo: 0,    hi: 0.4 },
  { id: P.NOTE_LENGTH,    group: "Notes",  lo: 0.5,  hi: 2 },
  { id: P.RAND_LENGTH,    group: "Notes",  lo: 0,    hi: 0.4 },
  { id: P.SPREAD,         group: "Range",  weights: [[0, 2], [1, 2], [2, 1]] },  // Octaves
  { id: P.RAND_OCTAVE,    group: "Range",  lo: 0,    hi: 1 },       // Spread, reads 0..50%
  { id: P.HUMANIZE,       group: "Feel",   lo: 0,    hi: 0.12 },   // capped at 12% (Brian, 2026-12-15: subtler)
  // Added 2026-12-15 (Brian): Shift and Swing, sparingly. Shift stays put
  // about 9 presses in 10 and only ever moves a step or two; Swing picks
  // from four feels that are known to work (see RAND_SWING).
  { id: P.SHIFT_ANCHOR,   group: "Anchor", weights: RAND_SHIFT },
  { id: P.SHIFT_HIGH,     group: "Waves",  weights: RAND_SHIFT },
  { id: P.SHIFT_MID,      group: "Waves",  weights: RAND_SHIFT },
  { id: P.SHIFT_LOW,      group: "Waves",  weights: RAND_SHIFT },
  { id: P.SHUFFLE,        group: "Feel",   weights: RAND_SWING.map(([v, w]) => [v / 100, w]) },
  // Motion (Brian, 2026-12-17), with the dice and Randomize Waves.
  // Appended, so the walk above is unchanged.
  { id: P.WAVE_DRIFT,     group: "Motion", weights: Seabed.RAND_ROTATE },
  { id: P.WAVE_CYCLE,     group: "Motion", weights: Seabed.RAND_CYCLE },
];
/* Right-click the graph, anywhere but its controls, for our own menu, as a
   Shoal lane has (Brian, 2026-12-17). A voice here is what a lane is
   there. Waves takes the blue panels with it (Steps, Range: Waves-only, see
   the knob colour rule); Anchor is its pattern and Shift. No Vary Anchor:
   neither of those has a "near" (a pattern table, a step), so Vary would
   leave it unchanged. */
const WAVES_GROUPS = ["Waves", "Steps", "Range", "Motion"], ANCHOR_GROUPS = ["Anchor"];
const groupIds = gs => RAND_DIMS.filter(d => gs.includes(d.group)).map(d => d.id);
/* Mix (experiment, 2026-12-18): Amount and Bypass, before the dice. Shared
   with Shoal (seabed core.js). */
Seabed.mixControls(document.getElementById("dice"),
  { state, PARAMS, setValue, gesture, onChange, send: m => Swell.send(m) },
  { bypass: P.BYPASS, amount: P.AMOUNT });

const rnd = Seabed.randomizeMenu(document.getElementById("dice"), m => Swell.send(m), {
  dims: RAND_DIMS, groups: RAND_GROUPS, menu: true,    // click randomizes; right-click opens Vary/Undo/Include (Brian, 2026-12-15)
  ids: { seed: P.RAND_SEED, count: P.RAND_COUNT, include: P.RAND_INCLUDE },
  get: id => state[id],
  apply: vals => Object.keys(vals).forEach(k => {
    const id = Number(k); gesture(id, () => setValue(id, vals[k]));
  }),
});

Seabed.pointMenu(document.getElementById("lanes"), m => Swell.send(m), () => [
  { title: "Randomize Waves", pick: () => rnd.pressGroups("full", WAVES_GROUPS),
    tip: "The dice for Waves only: its wave, Shifts, Steps, Range and Motion, as Include allows. Undo is in the dice menu" },
  { title: "Vary Waves", pick: () => rnd.pressGroups("vary", WAVES_GROUPS),
    tip: "Nudge Hits, Mutes and Jumps a little" },
  "-",
  { title: "Randomize Anchor", pick: () => rnd.pressGroups("full", ANCHOR_GROUPS),
    tip: "The dice for Anchor only: which Anchor, and its Shift, as Include allows. Undo is in the dice menu" },
  "-",
  { title: "Reset", pick: () => groupIds([...WAVES_GROUPS, ...ANCHOR_GROUPS]).forEach(id =>
      gesture(id, () => setValue(id, PARAMS[id].def))),
    tip: "Every voice back to its defaults: Anchor, Wave, Shifts, Steps, Range and Motion" },
]);

buildPickers();

onChange(P.STEPS, updateRuler);
buildRuler();
/* A tiny left-pointing arrow sitting in the gap between each Random knob and
   the value it varies. Positioned from the measured cells so it stays put
   whatever the layout does. */
function drawLinks(){
  const body = document.querySelector("#note .pbody");
  const rowEl = document.querySelector("#note .ctlrow");
  if (!body || !rowEl) return;
  body.querySelectorAll(".link").forEach(n => n.remove());

  const cells = [...rowEl.querySelectorAll(".ctl")];
  if (cells.length < 4) return;
  const base = body.getBoundingClientRect();
  const scale = Seabed.k || 1;

  [[1, 0], [3, 2]].forEach(([from, to]) => {
    const a = cells[to].getBoundingClientRect();
    const b = cells[from].getBoundingClientRect();
    const knob = cells[from].querySelector(".knob").getBoundingClientRect();

    const el = document.createElement("div");
    el.className = "link";
    el.innerHTML = '<svg viewBox="0 0 8 8" fill="none" stroke="currentColor" '
      + 'stroke-width="1.1" stroke-linecap="round" stroke-linejoin="round">'
      + '<path d="M5.4 1.6 L2.2 4 L5.4 6.4"/></svg>';
    el.style.left = (((a.right + b.left) / 2 - base.left) / scale - 4) + "px";
    // Sit the arrow on the KNOB, not on the cell. Two things push it up: the
    // knob's arc is open at the bottom, so its visible mass is about 2px above
    // the middle of its box; and a small mark beside a large ring reads low
    // when it is level with the ring's centre, because the readout below pulls
    // the eye down. 7px lands it where the knob actually looks centred.
    const OPTICAL = 7;
    el.style.top  = (((knob.top + knob.height / 2) - base.top) / scale - 4 - OPTICAL) + "px";
    body.appendChild(el);
  });
}
window.addEventListener("resize", drawLinks);

// The two voice marks now live with their section names.
document.getElementById("hg-a").innerHTML = GLYPH_A;
document.getElementById("hg-m").innerHTML = GLYPH_M;
// Steps and Motion both act on the wave, so they carry its mark too.
document.getElementById("hg-pos").innerHTML = GLYPH_M;
document.getElementById("hg-mot").innerHTML = GLYPH_M;
document.getElementById("hg-rng").innerHTML = GLYPH_M;

/* One theme, dark. The light theme was removed on 2026-12-09 (see the note at
   the end of seabed/ui/core.css). The Appearance parameter still exists, hidden,
   so old projects load; whatever it holds, the window is dark. The stamp stays
   so a theme can come back without touching every caller. */
function applyAppearance(){
  document.documentElement.setAttribute("data-theme", "dark");
  fit();
  reportGround();
}

/* Tell the plugin what colour the interface sits on, so the view can be painted
   the same underneath the page. It shows during a resize, in the strip the
   window has grown into but the page has not painted yet -- transparent there
   means a flash of whatever the host has behind us. Resolved from the token
   rather than hardcoded, so it follows the theme and any later change to it. */
function reportGround(){
  const v = getComputedStyle(document.documentElement).getPropertyValue("--ground").trim();
  let r = 11, g = 11, b = 14;
  const hex = v.match(/^#([0-9a-f]{6})$/i);
  const rgb = v.match(/^rgba?\(\s*([\d.]+)[,\s]+([\d.]+)[,\s]+([\d.]+)/i);
  if (hex){
    const n = parseInt(hex[1], 16);
    r = (n >> 16) & 255; g = (n >> 8) & 255; b = n & 255;
  } else if (rgb){
    r = Math.round(+rgb[1]); g = Math.round(+rgb[2]); b = Math.round(+rgb[3]);
  } else {
    return;                       // an unparsed colour is worse than the default
  }
  Swell.send({type:"ground", r, g, b});
}

applyAppearance();

renderSequence(); fit(); drawLinks();

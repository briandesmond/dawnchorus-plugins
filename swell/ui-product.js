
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
  APPEARANCE:24, WAVE_OCTAVE:25, WAVE_ROOT:26
};
const PARAMS = [
  {id:0, name:"Pattern",      def:0,   min:0,        max:47,  step:true},
  {id:1, name:"Anchor On",    def:1,   min:0,        max:1,   step:true},
  {id:2, name:"Wave",         def:0,   min:0,        max:47,  step:true},
  {id:3, name:"Movement On",  def:1,   min:0,        max:1,   step:true},
  {id:4, name:"Hits",         def:1,   min:0.1,      max:1,   step:false},
  {id:5, name:"Length",       def:1,   min:0.25,     max:4,   step:false, q:0.25},
  {id:6, name:"Random",       def:0,   min:0,        max:1,   step:false},
  {id:7, name:"Velocity",     def:100, min:1,        max:127, step:true},
  {id:8, name:"Random",       def:0,   min:0,        max:1,   step:false},
  {id:9, name:"Range",        def:0,   min:0,        max:2,   step:true},
  {id:10,name:"Spread",       def:0,   min:0,        max:1,   step:false},
  {id:11,name:"Humanize",     def:0,   min:0,        max:1,   step:false},
  {id:12,name:"Mutes",        def:0,   min:0,        max:1,   step:false},
  {id:13,name:"Rate",         def:0.125,min:0.015625,max:1,   step:false},
  {id:14,name:"Division",     def:0,   min:0,        max:2,   step:true},
  {id:15,name:"Sequence Length",def:16, min:4,       max:32,  step:true},
  {id:16,name:"Shuffle",      def:0.5, min:0.5,      max:0.75,step:false},
  {id:17,name:"Retrigger",    def:1,   min:0,        max:1,   step:true},
  {id:18,name:"Sync to Song", def:1,   min:0,        max:1,   step:true},
  {id:19,name:"MTS-ESP",      def:1,   min:0,        max:1,   step:true},
  {id:20,name:"Rotate",       def:0,   min:-1,       max:1,   step:true},
  {id:21,name:"Cycle",        def:3,   min:0,        max:5,   step:true},
  {id:22,name:"Random Seed",  def:0,   min:0,        max:7,   step:true},
  {id:23,name:"Change Each Loop",def:0,min:0,        max:1,   step:true},
  {id:24,name:"Appearance",   def:2,   min:0,        max:2,   step:true},
  {id:25,name:"Wave Octave",  def:1,   min:0,        max:1,   step:true},
  {id:26,name:"Wave Root",    def:0,   min:0,        max:1,   step:true}
];
const DRIFT_CYCLES = [0.25, 0.5, 1, 2, 3, 4];
const CYCLE_LABELS = ["\u00BC", "\u00BD", "1", "2", "3", "4"];
const DIV_NAMES   = ["Straight","Triplet","Dotted"];
const RATE_STEPS  = [1,.5,.25,.125,.0625,.03125,.015625];
const RATE_LABELS = ["1/1","1/2","1/4","1/8","1/16","1/32","1/64"];
const PCT = new Set([P.RAND_LENGTH, P.RAND_VELOCITY,
  P.HUMANIZE, P.RAND_OCTAVE]);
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
// so what the graph must draw.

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

function setTuning(connected){
  const el = document.getElementById("mts-status");
  if (!el) return;
  // Short enough not to set the width of the whole menu on its own.
  el.textContent = connected ? "Master connected" : "No master · 12-TET";
  el.style.color = connected ? "var(--move)" : "var(--ink-faint)";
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
  // Mutes reads "m of k", and k is Steps -- so moving Steps changes what the
  // Mutes knob SAYS without changing what it holds. It is the only readout in
  // the plugin that depends on another control, and without this it sat there
  // showing a denominator that was no longer true.
  if (id === P.MOVEMENT_STEPS)
    subs.forEach(s => { if (s.id === P.MUTES) s.fn(state[P.MUTES]); });
  renderSequence();
}
function gesture(id, fn){
  Swell.send({type:"gestureBegin", id}); fn(); Swell.send({type:"gestureEnd", id});
}

/* ===== Formatting — mirrors ParameterManager::valueToString ===== */
function fmt(id, v){
  if (PCT.has(id))    return Math.round(v * 100) + "%";
  if (SIGNED.has(id)) { const i = Math.round(v); return (i > 0 ? "+" : "") + i; }
  switch (id){
    case P.DIVISION:   return DIV_NAMES[Math.round(v)];
    case P.SPREAD:     return ["Normal", "\u00B11 oct", "\u00B12 oct"][Math.round(v)];
    // "k of n", like Hits and Mutes: one of a known number of variants.
    case P.SEED:       return (Math.round(v) + 1) + " of 8";
    // "12 of 32" rather than a percentage: Euclidean is k hits placed in n
    // steps, and showing k and n says that without naming the algorithm.
    case P.MOVEMENT_STEPS: return Math.round(v * COLS) + " of " + COLS;
    // Mutes is m of the k steps Steps just laid down, so it reads against k and
    // not against the grid -- the host's generic readout can only show a
    // percentage here, because it formats one parameter knowing nothing of the
    // other. This is the readout that tells the truth.
    case P.MUTES: {
      const hits = Math.round(state[P.MOVEMENT_STEPS] * COLS);
      if (hits < 2) return "0 of " + hits;
      return Math.max(0, Math.min(hits - 1, Math.round(v * (hits - 1)))) + " of " + hits;
    }
    case P.WAVE_DRIFT: { const i = Math.round(v);
      return i > 0 ? "Forward" : (i < 0 ? "Back" : "Off"); }
    // A fraction of the 32-step grid, not of the loop -- the loop's length is
    // the Length handle's business and must not change what Cycle means.
    case P.WAVE_CYCLE: return ["1/4 grid", "1/2 grid", "1 grid",
      "2 grids", "3 grids", "4 grids"][Math.round(v)];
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
const { WEYL_A, WEYL_B, weyl01 } = Seabed;

/* ===== Sequence model — mirrors Arpeggiator::stepSequencer ===== */
function buildSequence(){
  const pat = ANCHOR[state[P.ANCHOR_PATTERN]];
  const shp = SHAPES[state[P.MOVEMENT_SHAPE]];
  const steps = effective(P.STEPS), dens = effective(P.MOVEMENT_STEPS);
  // Rotate and Shift are retired; the wave sits where the pattern puts it.
  const shift = 0;
  // renderSequence() re-runs whenever the loop counter changes, so the picture
  // walks along with what you are hearing.
  const baseRot = 0;
  const rot = baseRot + driftOffset();
  // Wrapped into [0, steps) so rotation is a true carousel, matching
  // MovementEngine::generateMovement. A trigger leaving the last step
  // reappears on the first instead of walking into new ground.
  const wrapStep = (v, span) => ((v % span) + span) % span;
  const anchorOn = state[P.ANCHOR_ON] > .5, moveOn = state[P.MOVEMENT_ON] > .5;
  // Matches the engine: one seed behind every chance decision, and the Seed
  // control is the only thing that moves it.
  const seed = (0x5E91AB5 ^ Math.imul(Math.round(state[P.SEED]), 2654435761)) >>> 0;
  // And the same dial as a rotation, for the three controls that are now
  // arrangements rather than scatterings. A variant is five steps -- coprime
  // with the 32-step span, so the eight land on eight different rotations.
  // The preview never advances per loop, so this is the variant alone,
  // matching the engine with loopCount at 0.
  const phase = Math.round(state[P.SEED]) * 5;
  const mutes = effective(P.MUTES);
  const rRat = 0;   // Divide retired: every step fires exactly once
  const rOct = state[P.RAND_OCTAVE], oRange = Math.round(state[P.SPREAD]);
  const ev = [];

  // Mirrors the per-note chance in Arpeggiator::stepSequencer, using the same
  // hash streams, so the picture is a true sample of what sounds.
  const baseVel = Math.max(1, Math.min(127, state[P.VELOCITY]));
  const rVel = state[P.RAND_VELOCITY], rLen = state[P.RAND_LENGTH];
  const rTim = state[P.HUMANIZE], swing = state[P.SHUFFLE] - 0.5;


  // Run the full 32 columns: the steps past the length are the loop
  // continuing, drawn behind the half-transparent tail so you can see
  // what extending the pattern would give you.
  for (let s = 0; s < COLS; s++){
    // Mutes never removes a step from the picture: a muted note is drawn in
    // place as an outline, so the figure holds still as you turn the knob.
    // Which steps EXIST is Hits' decision, and that one does add and remove.
    const anchorPlays = true;

    // The wave's own place on the carousel: its rotation, plus whatever Drift
    // has walked it to by now, wrapped back round.
    //
    // Everything is keyed to the full 32-column grid, never to Steps. Steps
    // decides where the loop ends and nothing else, so dragging the handle
    // cannot move a note -- it only moves where the pattern comes round.
    const g = wrapStep(s - rot, COLS);
    const wavePlays = true;

    // Rolls are a wave control: the Anchor always fires once. Keyed on the
    // wave's rotated step so a roll travels with the phrase.
    // 2 or 4 only: a step split in three lands off every subdivision the rest
    // of the pattern uses, so a stray triplet reads as a mistake.
    const rolls = () => 1;   // Divide retired: every step fires exactly once
    const nA = 1, nM = rolls(g);

    // Mirrors ModifierEngine::octaveJump exactly: Euclid over the 32-step span
    // for WHICH steps are thrown, a nested Euclid for which go two octaves, and
    // alternating direction. Keyed on the wave's step so the jumps travel with
    // the phrase, and rotated by the Seed.
    const gj = g;
    let jump = 0;
    if (oRange > 0 && rOct > 0){
      const SPAN = 32;
      // Full Spread is an even share of every band, home included: a third
      // each at +/-2, half and half at +/-1. So the ceiling on thrown steps is
      // range/(range+1) of the span, not all of it.
      const maxThrown = Math.floor((SPAN * oRange) / (oRange + 1));
      const kk = Math.max(0, Math.min(maxThrown, Math.round(rOct * maxThrown)));
      if (kk > 0){
        const i = wrapStep(gj + phase, SPAN);
        if ((i * kk) % SPAN < kk){
          const idx = Math.floor((i * kk) / SPAN);
          // How far and which way come off the same even sequences Velocity
          // and Length use. Anything modular here resonates with the wave's
          // own ladder -- a 4-cycle by rank put every +2 on one rung, and made
          // +/-2 span NARROWER than +/-1. An irrational slope cannot.
          const band = (oRange >= 2 && weyl01(WEYL_B, idx) < 0.5) ? 2 : 1;
          jump = (weyl01(WEYL_A, idx) < 0.5) ? band : -band;
        }
      }
    }

    const push = (tone, voice, muted) => {
      const n = voice === "a" ? nA : nM;
      for (let r = 0; r < n; r++){
        // A ratchet is rhythm only: repeats restrike the same pitch.
        // Octave Jump moves Movement only; the Anchor holds its register.
        const j = voice === "m" ? jump : 0;
        const k = (s * 61 + r * 7 + 1) >>> 0;
        // The engine's weyl01 index: consecutive steps consecutive, ratchet
        // repeats offset by a stride within the same sequence.
        // The wave's Voices values ride its rotated step g, like its pitch and
        // octave jump, so Rotate moves a note with its length and velocity.
        // The Anchor does not rotate and keeps its cell. Humanise is Feel and
        // stays on the grid, like swing. Mirrors Arpeggiator::stepSequencer.
        const wi = (voice === "m" ? g : s) + phase + r * 13;
        const ti = s + phase + r * 13;
        ev.push({
          step:s, tone, jump:j, voice, slot:r, slots:n,
          vel:    Math.max(1, Math.min(127, baseVel +
                    (rVel > 0 ? (weyl01(WEYL_A, wi) * 2 - 1) * rVel * 45 : 0))),
          lenMul: 1 + (rLen > 0 ? (weyl01(WEYL_B, wi) * 2 - 1) * rLen * 0.75 : 0),
          nudge:  (rTim > 0 ? weyl01(WEYL_A, ti + (1 << 20)) * rTim * 0.33 : 0)   /* engine's weylTiming */
                  + (s % 2 === 1 ? swing : 0),
          // Mutes is a wave control, so the Anchor is never muted.
          muted:  voice === "a" ? false : !!muted,
          live:   s < steps,
          plays:  voice === "a" ? anchorPlays : wavePlays
        });
      }
    };

    if (anchorOn && pat[s % 16] >= 0) push(0, "a");

    // Hits: Euclidean, mirroring movement.cpp -- k hits spread as evenly as the
    // grid allows. Nothing to do with the Seed; this is arithmetic.
    const hits = Math.round(dens * COLS);
    const onGrid = hits > 0 && (hits >= COLS || (g * hits) % COLS < hits);

    // Mutes, also mirroring movement.cpp: m of the k hits, spread Euclidean
    // across the hits themselves. The rank of this step among the sounding ones
    // is the same Bresenham tally read as a count. The +1 phase puts the hole at
    // the END of each group, so the downbeat is not the first thing to go.
    //
    // Kept SEPARATE from the gate above, because the two mean different things
    // to the picture. A step Hits never placed has no note at all. A step Mutes
    // dropped still has one -- it is simply not sounding -- so it is drawn in
    // place, hollow.
    //
    // Removing them outright was the mistake. The wave's pitch comes from its
    // contour, which repeats every few steps, so deleting every fourth note
    // leaves a DIFFERENT subset of the contour visible: the survivors keep
    // their pitches and their columns, but the line you read across the top of
    // them changes shape, and the whole pattern looks shuffled. Exactly the
    // illusion Rotate produced when the old Skip was cutting most of the notes.
    // Drawing the holes in place makes it plain that nothing moved.
    let muted = false;
    if (onGrid && mutes > 0 && hits > 1){
      const m = Math.max(0, Math.min(hits - 1, Math.round(mutes * (hits - 1))));
      if (m > 0 && (((g * hits / COLS | 0) + 1) * m) % hits < m) muted = true;
    }
    if (moveOn && onGrid){
      let e = g % shp.length; if (e < 0) e += shp.length;
      // Shift is Rotate's other axis: Rotate slides the shape along time, Shift
      // slides it up and down the three slots, so the contour moves as a body.
      let slot = (shp[e] + shift) % 3; if (slot < 0) slot += 3;
      push(slot, "m", muted);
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
  // The loop counter no longer changes anything that is drawn -- Skip is fixed
  // per Seed now -- so turning over a loop is not on its own a reason to redraw.
  if (loop !== undefined) playLoop = loop;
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
      n.style.setProperty("--fade", Math.round(stepMillis() * (end - from)) + "ms");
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
function jumpClass(j){
  return j === 0 ? "" : " jumped j" + (j > 0 ? "up" : "dn") + (Math.abs(j) > 1 ? "2" : "");
}
function jumpLabel(j){
  return j === 0 ? "" : (j > 0 ? "+" : "\u2212") + Math.abs(j);
}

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

function buildLanes(){
  const host = document.getElementById("lanes");
  host.innerHTML = "";
  LADDER.forEach((L) => {
    const row = document.createElement("div");
    row.className = "lane";
    row.innerHTML = '<div class="lname">' + GLYPH_M + '<span>' + L.label
      + '</span></div><div class="ltrack">' + gridLines() + '</div>';
    host.appendChild(row);
  });
  // The Anchor owns the bottom rung and nothing else can reach it. Its mark
  // says "root" on its own -- the word would only repeat the icon.
  const row = document.createElement("div");
  row.className = "lane band-start anchor-lane";
  row.innerHTML = '<div class="lname">' + GLYPH_A + '</div>'
    + '<div class="ltrack">' + gridLines() + '</div>';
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
  ["a", "m"].forEach(voice => {
    const own = ev.filter(x => x.voice === voice)
                  .sort((x, y) => leftOf(x) - leftOf(y));
    own.forEach((x, k) => nextOn.set(x, k + 1 < own.length ? leftOf(own[k + 1]) : 100));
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
    const lenSteps = e.slots > 1 ? lenCap * e.lenMul
                   : Math.max(0.25, Math.round(lenCap * e.lenMul / 0.25) * 0.25);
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
    n.style.left = "calc(var(--cellw, 1px) * " + (left / w).toFixed(5) + " + var(--hair, 1px))";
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
    const drawnW = Math.min(unitW * lenSteps, untilStolen, 100 - left);
    // The hairline comes off ONCE, at the end, so every note ends exactly on a
    // column line and the space to the next one is that line, whatever the
    // length. Scaling the hairline with the length instead made the gap after
    // a two-cell note twice the gap after a one-cell note -- visible along the
    // anchor row, where lengths differ from note to note. The height below is
    // what a half-length note is drawn at, so that one is still exactly square.
    n.style.width = "calc(var(--cellw, 1px) * " + (drawnW / w).toFixed(5) + " - var(--hair, 1px))";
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
    n.style.opacity = (0.35 + 0.65 * vel01).toFixed(3);
    // The flare scales with velocity too, so a quiet note flares quietly. It
    // used to strike at full whatever it played, which made the graph's
    // dynamics disappear the moment the transport rolled.
    n.style.setProperty("--lit", (0.35 + 0.65 * vel01).toFixed(3));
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
    if (n.getBoundingClientRect().width >= 13) n.textContent = txt;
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
let ticks = [], tickStride = 0;
function buildRuler(){
  document.getElementById("ruler").appendChild(handle);
  updateRuler();
}
function updateRuler(){
  const ruler = document.getElementById("ruler");
  const steps = state[P.STEPS], w = 100 / COLS;

  // Rate and Division cannot move notes on a pattern grid, but they do decide
  // how long a step lasts -- so they retitle the axis in bars and beats. Ticks
  // are placed on beat boundaries, otherwise a fixed 4-step spacing lands
  // between beats at triplet rates and the labels repeat.
  const perBeat = Math.max(1, Math.round(0.25 / (state[P.RATE] *
                    [1, 2/3, 3/2][Math.round(state[P.DIVISION])])));
  const stride = perBeat * Math.max(1, Math.round(COLS / (perBeat * 8)));

  if (stride !== tickStride){
    tickStride = stride;
    ticks.forEach(t => t.remove());
    ticks = [];
    for (let s = 0; s < COLS; s += stride){
      const t = document.createElement("div");
      t.className = "tick"; t.style.left = (s * w) + "%";
      t.dataset.step = s;
      ruler.insertBefore(t, handle);
      ticks.push(t);
    }
  }

  ticks.forEach(t => {
    const s = +t.dataset.step;
    t.classList.toggle("dim", s >= steps);
    const beat = Math.floor(s / perBeat);
    t.textContent = (Math.floor(beat / 4) + 1) + "." + (beat % 4 + 1);
  });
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
handle.title = "Drag to set the pattern length";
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
  function draw(v){
    const n = (v - p.min) / (p.max - p.min), a = A0 + n * (A1 - A0);
    if (bipolar){
      const mid = A0 + 0.5 * (A1 - A0);
      arc.setAttribute("d", a >= mid ? arcPath(20,20,15,mid,Math.max(a,mid+.001))
                                     : arcPath(20,20,15,Math.min(a,mid-.001),mid));
    } else arc.setAttribute("d", arcPath(20,20,15,A0,Math.max(a,A0+.001)));
    ind.setAttribute("x1", 20+7*Math.cos(a));  ind.setAttribute("y1", 20+7*Math.sin(a));
    ind.setAttribute("x2", 20+14*Math.cos(a)); ind.setAttribute("y2", 20+14*Math.sin(a));
    val.textContent = fmt(id, v);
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
    val.textContent = fmt(id, v);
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
function hostMenu(el, id){
  el.addEventListener("contextmenu", e => {
    e.preventDefault();
    e.stopPropagation();
    Swell.send({ type: "contextmenu", id,
                  x: Math.round(e.clientX), y: Math.round(e.clientY) });
  });
}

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

/* The picker's shape is a setting, so it is built through a function that can
   run again. 4x3 is twelve to a bank in four banks; 4x2 is eight in six, and
   costs the chassis one 33px cell plus the 8px gap above it. */
const PICKER_LAYOUTS = {
  "4x3": { rows: 3, perBank: 12, height: 520 },
  "4x2": { rows: 2, perBank:  8, height: 479 },
};
// 4x2 by default -- six banks of eight -- as chosen after seeing both. The
// window is 41px shorter for it, which is one picker row and the gap above it.
let pickerLayout = "4x2";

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

function setPickerLayout(name){
  if (!PICKER_LAYOUTS[name] || name === pickerLayout) return;
  pickerLayout = name;
  buildPickers();
  // Ask the host for a window of the new shape. It owns the window and may
  // refuse, in which case the page simply scales into whatever it has.
  Swell.send({ type:"designheight", h: PICKER_LAYOUTS[name].height });
}

/* Declared HERE, not beside the call that builds the pickers. buildSize() runs
   while the settings menu is constructed -- earlier in this file -- and reads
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
  Seabed.snapColumns(k, {
    ruler:  document.getElementById("ruler"),
    tracks: [...document.querySelectorAll(".ltrack")],
    names:  [...document.querySelectorAll(".lname")],
    lanes:  [...document.querySelectorAll(".lane")],
    cols: COLS, gutter: GUTTER
  });
  // One cell, in design pixels, for anything that must land on the grid.
  {
    const t = document.querySelector(".ltrack");
    if (t && k > 0)
      document.documentElement.style.setProperty(
        "--cellw", (t.getBoundingClientRect().width / k / COLS).toFixed(5) + "px");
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
      const nh = Math.max(2, cellw / 2 - hair);
      document.querySelectorAll(".lane").forEach(row => {
        const t = row.querySelector(".ltrack"); if (!t) return;
        const inner = t.getBoundingClientRect().height / k;
        row.style.setProperty("--nh", nh.toFixed(4) + "px");
        row.style.setProperty("--nt", ((inner - nh) / 2).toFixed(4) + "px");
      });
    }
  }
  document.querySelectorAll(".grid").forEach(g =>
    Seabed.snapTiles(k, g, 4, PICKER_LAYOUTS[pickerLayout].rows));
  Seabed.snapFlexRow(k, document.getElementById("bottom"));
  sizeHandleLine(k);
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
  const START = 15;                       // where the line begins, below the grip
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

// The web view's own menu -- Reload, Inspect, Back -- is not part of this
// plugin and offering it is worse than offering nothing. Suppressed everywhere;
// the handlers that DO have something to show call the host themselves and this
// listener only stops the browser's default from following them.
document.addEventListener("contextmenu", e => e.preventDefault());

window.addEventListener("resize", fit);

/* ===== Build ===== */
makePower(document.getElementById("pw-anchor"), P.ANCHOR_ON,   "pAnchor");
makePower(document.getElementById("pw-move"),   P.MOVEMENT_ON, "pMove");
// Where the Waves sit over the Anchor: the octave they start in, and whether
// the root an octave up joins them (C E G held: E G E without it, E G C with).
makeSeg (document.getElementById("s-woct"),  P.WAVE_OCTAVE, ["0","+1"],   [0,1]);
makeSeg (document.getElementById("s-wroot"), P.WAVE_ROOT,   ["Off","On"], [0,1]);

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
makeKnob(document.getElementById("k-len"),    P.NOTE_LENGTH,   "Length",   "var(--ink)");
makeKnob(document.getElementById("k-rlen"),   P.RAND_LENGTH,   "Random",   "var(--ink-dim)");
makeKnob(document.getElementById("k-vel"),    P.VELOCITY,      "Velocity", "var(--ink)");
makeKnob(document.getElementById("k-rvel"),   P.RAND_VELOCITY, "Random",   "var(--ink-dim)");

makeKnob(document.getElementById("k-spread"), P.SPREAD,        "Octaves",  "var(--ink)");
makeKnob(document.getElementById("k-roct"),   P.RAND_OCTAVE,   "Spread",   "var(--ink)");
// Spread has no range to throw into while Octaves reads Normal.
(function(){
  const cell = document.getElementById("k-roct").querySelector(".ctl");
  const mark = v => cell.classList.toggle("inert", Math.round(v) === 0);
  mark(state[P.SPREAD]); onChange(P.SPREAD, mark);
})();

makeKnob(document.getElementById("k-prob"),   P.MUTES,        "Mutes",    "var(--move)");

makeSeg (document.getElementById("s-rate"),   P.RATE,     RATE_LABELS, RATE_STEPS);
makeSeg (document.getElementById("s-div"),    P.DIVISION, DIV_NAMES,   [0,1,2]);
makeKnob(document.getElementById("k-hum"), P.HUMANIZE, "Human", "var(--ink)");

/* Re-roll Random Seed: click the dice for another arrangement of every chance
   in the plugin, or drag it to walk through them in order so one you liked is
   reachable again. Named for what it actually moves -- the seed behind Skip,
   the two Randoms, Human and Spread -- and not for the knobs, which it leaves
   exactly where you set them. */
/* Seed: which of the eight variants is playing.

   This was a dice, and a dice was the right gesture when the seed indexed 64
   unrelated scatterings -- you threw it and got something else. It is a
   rotation now, so there is an ORDER to walk, and stepping through it is the
   useful move rather than the hidden one. The number sits between its arrows,
   which is the whole control: where you are, and the way to either side. */
function buildSeed(host){
  const f = document.createElement("div"); f.className = "field";
  const l = document.createElement("div"); l.className = "clabel";
  l.textContent = "Seed";
  f.appendChild(l);

  const row = document.createElement("div"); row.className = "stepper";
  row.setAttribute("role", "group");
  row.setAttribute("aria-label", "Seed");
  hostMenu(row, P.SEED);

  const COUNT = 8;
  const stepBy = d => gesture(P.SEED, () =>
    setValue(P.SEED, (Math.round(state[P.SEED]) + d + COUNT) % COUNT));

  const arrow = (glyph, delta, label) => {
    const box = document.createElement("div"); box.className = "seg";
    const b = document.createElement("button");
    b.type = "button"; b.textContent = glyph;
    b.setAttribute("aria-label", label);
    b.addEventListener("click", () => stepBy(delta));
    hostMenu(b, P.SEED);
    box.appendChild(b); row.appendChild(box);
  };

  const val = document.createElement("div"); val.className = "cval";
  hostMenu(val, P.SEED);

  arrow("‹", -1, "Previous seed");
  row.appendChild(val);
  arrow("›", +1, "Next seed");

  f.appendChild(row);
  host.appendChild(f);

  const draw = v => {
    val.textContent = String(Math.round(v) + 1);
    row.setAttribute("aria-valuenow", Math.round(v) + 1);
    row.setAttribute("aria-valuemin", 1);
    row.setAttribute("aria-valuemax", COUNT);
  };
  draw(state[P.SEED]); onChange(P.SEED, draw);
  return f;
}

/* Size: the plugin asking the host for a window, which is the other half of
   CLAP's resize protocol. Deliberately NOT a parameter -- the window belongs to
   the host, which already remembers how big you left it, and putting it in the
   parameter list would offer to automate the size of a window.

   So these buttons ask and do not tell. The host may refuse (200% does not fit
   on a small screen), and the answer is read off the window afterwards rather
   than assumed: whichever step matches the scale the page is actually drawn at
   is the one shown as current, including when you got there by dragging. */
/* The Size ladder is seabed's now -- see ../seabed/ui/size.js. Swell offered
   four steps starting at the design size, which is too coarse and has nothing
   to say to a laptop screen; the shared ladder runs 50% to 400%. */
function buildSize(host){
  const l = document.createElement("div");
  l.className = "clabel"; l.textContent = "Size";
  host.appendChild(l);
  sizeCtl = Seabed.Size.build(host, scale => Swell.send({type:"resize", scale}), 100);
  sizeCtl.set(DESIGN_H ? (document.getElementById("plugin").getBoundingClientRect().width / 960) * 100 : 100);

  /* Banks: how the 48 patterns are dealt out, and therefore how tall the
     window is. Four rows of three is twelve to a bank; two rows is eight in
     six banks and a chassis 41px shorter. */
  const l2 = document.createElement("div");
  l2.className = "clabel"; l2.textContent = "Banks";
  l2.style.marginTop = "8px";
  host.appendChild(l2);
  const wrap = document.createElement("div");
  host.appendChild(wrap);
  const seg = document.createElement("div"); seg.className = "seg";
  [["4x3","4 x 12"],["4x2","6 x 8"]].forEach(([key, label]) => {
    const b = document.createElement("button");
    b.type = "button"; b.textContent = label;
    b.setAttribute("aria-pressed", String(key === pickerLayout));
    b.addEventListener("click", () => {
      [...seg.children].forEach(c => c.setAttribute("aria-pressed", "false"));
      b.setAttribute("aria-pressed", "true");
      setPickerLayout(key);
    });
    seg.appendChild(b);
  });
  wrap.appendChild(seg);
}

/* Settings menu: the switches that are set once and then left alone.
   Grouped, because they answer three unrelated questions -- what restarts the
   pattern, what re-rolls the chance decisions, and how notes are tuned. */
(function(){
  const gear = document.getElementById("gear"), menu = document.getElementById("gearmenu");

  const group = () => {
    const g = document.createElement("div");
    g.className = "mgroup";
    menu.appendChild(g);
    return g;
  };
  const toggle = (host, id, label, names) => {
    const f = document.createElement("div"); f.className = "field";
    const l = document.createElement("div"); l.className = "clabel"; l.textContent = label;
    f.append(l); host.appendChild(f);
    // Values follow the names, so a three-way reads 0,1,2 rather than being
    // clipped to the two this helper started life assuming.
    const labels = names || ["Off","On"];
    makeSeg(f, id, labels, labels.map((_, i) => i));
    return f;
  };

  // Naming the groups rather than only ruling between them. One heading on the
  // Distribution group alone would have read as a stray label, so all four are
  // named -- the rules were already dividing the menu into sections, and this
  // only says what the sections are.
  const heading = (host, text) => {
    const h = document.createElement("div");
    h.className = "mtitle"; h.textContent = text;
    host.appendChild(h);
  };

  // What restarts the pattern from step 1 when a new chord arrives.
  const g1 = group();
  heading(g1, "Trigger");
  toggle(g1, P.RETRIG,       "Retrigger");
  toggle(g1, P.SYNC_TO_SONG, "Sync to Song");

  // Distribution: which variant of the chance figures is playing, and whether
  // it stays put. Both controls are the same idea from opposite ends -- one
  // picks where to start, the other decides whether it moves on.
  // Named for the maths, because the maths is the point: nothing in this
  // group is random. Seed picks which of eight rotations of one Weyl walk is
  // playing; "New seed" advances to the next one each loop. It was called
  // "Rotate", which collided with the Motion panel's Rotate -- two controls
  // with one name, doing different things, in the same window.
  const g2 = group();
  heading(g2, "Weyl Distribution");
  const pair = document.createElement("div"); pair.className = "pair";
  g2.appendChild(pair);
  toggle(pair, P.REROLL_PER_LOOP, "New seed");
  buildSeed(pair);

  // How the interface is drawn. Cosmetic only -- the engine never reads it.
  const g3 = group();
  heading(g3, "Interface");
  toggle(g3, P.APPEARANCE, "Appearance", ["System","Light","Dark"]);
  buildSize(g3);

  // Tuning, on its own -- it has nothing to do with any of the above.
  const g4 = group();
  heading(g4, "Tuning");
  const mts = toggle(g4, P.MTS_ENABLE, "MTS-ESP Tuning");
  const st = document.createElement("div");
  st.className = "clabel"; st.id = "mts-status";
  mts.appendChild(st);
  setTuning(0);

  const close = () => { menu.hidden = true; gear.setAttribute("aria-expanded","false"); };
  gear.addEventListener("click", e => {
    e.stopPropagation();
    menu.hidden = !menu.hidden;
    gear.setAttribute("aria-expanded", menu.hidden ? "false" : "true");
  });
  document.addEventListener("click", e => { if (!menu.contains(e.target)) close(); });
  document.addEventListener("keydown", e => { if (e.key === "Escape") close(); });
})();
makeKnob(document.getElementById("k-swing"), P.SHUFFLE, "Swing", "var(--ink)");

buildPickers();

[P.RATE, P.DIVISION, P.STEPS].forEach(id => onChange(id, updateRuler));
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
  const scale = rowEl.getBoundingClientRect().width / rowEl.offsetWidth || 1;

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

/* Appearance is a class on <html>, so every rule above is a plain override and
   nothing has to be re-rendered when it changes -- only re-measured, because the
   window radius and the loss of the panel gaps change how much room the
   32-column grid has. */
// 0 System, 1 Light, 2 Dark. System removes the stamp entirely rather than
// resolving it here: the CSS already answers prefers-color-scheme, so the theme
// then follows the machine live, including a change made while the window is
// open. Stamping a resolved value would freeze it at whatever it was on load.
function applyAppearance(v){
  const mode = Math.round(v);
  const root = document.documentElement;
  if (mode === 1)      root.setAttribute("data-theme", "light");
  else if (mode === 2) root.setAttribute("data-theme", "dark");
  else                 root.removeAttribute("data-theme");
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

applyAppearance(state[P.APPEARANCE]);
onChange(P.APPEARANCE, applyAppearance);

// System mode follows the machine live, and the ground colour has to follow it
// too -- otherwise switching the Mac to light leaves the view painted black
// behind a light interface, which shows on the next resize.
if (window.matchMedia){
  const mq = window.matchMedia("(prefers-color-scheme: dark)");
  const onScheme = () => { if (Math.round(state[P.APPEARANCE]) === 0) reportGround(); };
  if (mq.addEventListener) mq.addEventListener("change", onScheme);
  else if (mq.addListener)  mq.addListener(onScheme);
}

renderSequence(); fit(); drawLinks();

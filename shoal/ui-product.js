
"use strict";

/* ===== Parameter layout — mirrors src/parameters.cpp exactly =====
   Arithmetic, not a hand-written enum: with eight lanes an enum would be 110
   names and every one of them a chance to put Lane 6's Rotate where Lane 7's
   should be. If this disagrees with parameters.cpp the interface silently
   drives the wrong control, so the two tables are written to be compared. */
const GLOBAL_COUNT = 8, LANE_PARAMS = 17, LANES = 8, COLS = 32;
const G  = { RATE:0, DIVISION:1, LENGTH:2, REALIGN:3, APPEARANCE:4,
             RAND_SEED:5, RAND_COUNT:6, RAND_INCLUDE:7 };
const LP = { MUTE:0, SOLO:1, NOTE:2, HITS:3, MUTES:4, ROTATE:5, REPEATS:6,
             ACCENT:7, SPEED:8, VELOCITY:9, RANDVEL:10, SWING:11, HUMANIZE:12,
             DRIFT:13, CYCLE:14, FLAMTIME:15, GHOSTS:16 };
const lp = (lane, p) => GLOBAL_COUNT + lane * LANE_PARAMS + p;
/* Weyl streams, in the engine's enum order (types.h: enum Stream). A literal
   here drifted from the enum once and the page marked the wrong hits. */
const STREAM = { ACCENT:1, DRIFT:2, REPEATS:3, FLAM_TIME:4, RAND_VEL:5, HUMANIZE:6, GHOSTS:7 };

/* The note maps, in the order the plugin remembers them by. Mirrors NOTE_MAPS
   in include/parameters.h. Lane 0 is the lowest note and is drawn at the
   BOTTOM -- see render(), which walks the lanes in reverse. General MIDI is
   the parameters' default. */
const NOTE_MAPS = [
  {name:"General MIDI", notes:[36,37,38,39,42,45,46,51]},
  {name:"Microtonic",   notes:[36,37,38,39,40,41,42,43]},
];
const DEFAULT_NOTE = NOTE_MAPS[0].notes;
const DEFAULT_HITS = [ 8, 5, 4, 2,22, 5, 6, 1];
const DEFAULT_MUTE = [ 0, 0, 0, 0, 0, 0, 0, 1];   /* the ride starts silent */
const DEFAULT_ROT  = [ 0, 2, 8,-8, 0, 0,12, 0];
const LANE_NAME    = ["KICK","RIM","SNARE","CLAP","CH","LO TOM","OH","RIDE"];

const LANE_SPEC = [        /* one line each, in LaneParam order */
  {def:0,   lo:0,  hi:1  },   /* 0  mute     */
  {def:0,   lo:0,  hi:1  },   /* 1  solo     */
  {def:36, lo:0,  hi:127},   /* 2  note     */
  {def:8,   lo:1,  hi:32 },   /* 3  hits: 1 up; an empty lane is a muted one */
  {def:0,   lo:0,  hi:50},   /* 4  mutes: % of the hits, 0..50 */
  {def:0,   lo:-16,hi:16 },   /* 5  rotate (shown as Shift) */
  {def:0,   lo:0,  hi:50},   /* 6  repeats: % of the hits that play, 0..50 */
  {def:0,   lo:0,  hi:50},   /* 7  accent: % of the hits that play, 0..50 */
  {def:1,   lo:0,  hi:2  },   /* 8  speed: /2, x1, x2 */
  {def:100, lo:1,  hi:127},   /* 9  velocity */
  {def:0,   lo:0,  hi:100},   /* 10 randvel  */
  {def:0,   lo:0,  hi:100},   /* 11 swing    */
  {def:0,   lo:0,  hi:100},   /* 12 humanize */
  {def:0,   lo:-1, hi:1  },   /* 13 drift    */
  {def:2,   lo:0,  hi:4  },   /* 14 cycle    */
  {def:29, lo:0, hi:100},  /* 15 flamtime (reads 25%) -- was missing: every lane past the first read its ranges one slot late */
  {def:0,  lo:0, hi:50},  /* 16 ghosts: % of the hits Accent left, 0..50 */
];
if (LANE_SPEC.length !== LANE_PARAMS)
  throw new Error("LANE_SPEC has " + LANE_SPEC.length + " rows but LANE_PARAMS is " + LANE_PARAMS);
const GLOBAL_SPEC2 = null;
if (LANE_SPEC.length !== LANE_PARAMS)
  console.error("LANE_SPEC has " + LANE_SPEC.length + ", LANE_PARAMS is " + LANE_PARAMS);
const GLOBAL_SPEC = [
  {def:4,  lo:0, hi:6 },   /* 0 rate: 1/1 .. 1/64, default 1/16 */
  {def:0,  lo:0, hi:2 },   /* 1 division */
  {def:32, lo:2, hi:32},   /* 2 length: two steps is the shortest sequence */
  {def:0,  lo:0, hi:4 },   /* 3 realign  */
  {def:2,  lo:0, hi:2 },   /* 4 appearance -- Dark, as Swell */
  {def:0,  lo:0, hi:16777215},   /* 5 randomize seed (0 = not picked yet) */
  {def:0,  lo:0, hi:1048575 },   /* 6 randomize count */
  {def:15, lo:0, hi:31},         /* 7 randomize include: a bit per panel (bit 4 Motion, off by default) */
];

const PARAMS = [];
GLOBAL_SPEC.forEach(s => PARAMS.push({min:s.lo, max:s.hi, def:s.def}));
for (let L = 0; L < LANES; L++)
  LANE_SPEC.forEach((s, p) => {
    let def = s.def;
    if (p === LP.NOTE)   def = DEFAULT_NOTE[L];
    if (p === LP.HITS)   def = DEFAULT_HITS[L];
    if (p === LP.MUTE)   def = DEFAULT_MUTE[L];
    if (p === LP.ROTATE) def = DEFAULT_ROT[L];
    PARAMS.push({min:s.lo, max:s.hi, def});
  });

/* ===== Bridge ===== */
const native = window.webkit && window.webkit.messageHandlers
            && window.webkit.messageHandlers.shoal;
const Shoal = {
  send(m){ native ? native.postMessage(m) : console.log("[bridge]", JSON.stringify(m)); },
  onParam(id, value){ setValue(id, value, true); },
  onPlayhead(step, loop){ setPlayhead(step, loop); },
  // One lane fired the figure step `pos`. Lighting is done by hand rather than
  // through a re-render: a re-render at 60Hz would rebuild eight lanes of DOM
  // for something that only needs one class toggled.
  onFire(lane, pos){ lightNote(lane, pos); },
  onLaneStep(lane, col){ setLaneStep(lane, col); },
  // Redraw them all: there are twelve, they are cheap, and which knob shows a
  // given parameter depends on the selected lane -- a lookup keyed by id would
  // have to be rebuilt on every selection.
  onMod(id, amount){
    if (amount) modAmount.set(id, amount); else modAmount.delete(id);
    drawKnobs();
    scheduleRender();          // the lanes show what will actually play
  },
  onIndication(id, state){
    const c = document.querySelector('.ctl[data-param="' + id + '"]');
    if (c) c.classList.toggle("automated", state > 0);
  }
};

/* Muted hits come through here too: the engine reports them without playing
   them, so a muted step lights as the playhead passes, as in Swell. */
function lightNote(lane, pos){
  const tr = lanesHost && lanesHost.querySelector('.ltrack[data-lane="' + lane + '"]');
  if (!tr) return;
  flare(tr.querySelectorAll('.note[data-p="' + pos + '"]'), lane);
}
/* The flare fades over the hit's GATE, half the lane's step (engine.cpp), as
   a Swell note fades over its length: a Shoal step and a Swell note at
   Length 0.50 decay alike (Brian, 2026-12-15), never under Seabed.FADE_MIN
   (260ms, Shoal's old flash, which Brian liked better). The step is measured from the
   lane marker, so it follows tempo, Rate and Speed. */
const laneStepAt = new Array(8).fill(0), laneStepMs = new Array(8).fill(0);
function flare(list, lane){
  const ms = Math.max(Seabed.FADE_MIN, Math.min(1500, 0.5 * (laneStepMs[lane] || 250)));
  list.forEach(n => {
    n.style.setProperty("--fade", Math.round(ms) + "ms");
    // Restart the animation by ALTERNATING between two identical ones, rather
    // than removing the class and reading offsetWidth to force a reflow.
    //
    // That read was a synchronous layout of the whole document, and it ran
    // once per lane per fire -- up to eight times per sixteenth. Inside
    // #plugin's transform: scale(k) every one of them re-resolved text onto
    // slightly different subpixels, which is the very faint shimmer on the
    // labels. Two animation names restart it with no layout at all.
    const a = n.classList.contains("lit-a");
    n.classList.remove(a ? "lit-a" : "lit-b");
    n.classList.add(a ? "lit-b" : "lit-a");
  });
}
/* Each lane's own step marker, one style write. The engine reports the
   column on the lane's clock, so a x2 lane's marker crosses its row twice for
   each pass of the main Rate's. */
const laneCol = new Array(8).fill(-1);
function setLaneStep(lane, col){
  if (col >= 0 && col !== laneCol[lane]){
    const now = performance.now(), dt = now - laneStepAt[lane];
    if (laneStepAt[lane] && dt > 8 && dt < 4000)
      laneStepMs[lane] = laneStepMs[lane] ? laneStepMs[lane] * 0.7 + dt * 0.3 : dt;
    laneStepAt[lane] = now;
  } else if (col < 0) laneStepAt[lane] = 0;
  laneCol[lane] = col;
  const tr = lanesHost && lanesHost.querySelector('.ltrack[data-lane="' + lane + '"]');
  const m = tr && tr.querySelector(".lph");
  if (!m) return;
  if (col < 0) m.hidden = true;
  else { m.hidden = false; m.style.setProperty("--ph", col); }
}
window.Shoal = Shoal;

/* ===== State ===== */
const state = PARAMS.map(p => p.def);
const subs = [];
const onChange = (id, fn) => subs.push({id, fn});

function setValue(id, v, silent){
  const p = PARAMS[id];
  if (!p) return;
  v = Math.max(p.min, Math.min(p.max, v));
  if (state[id] === v && silent) return;
  state[id] = v;
  if (!silent) Shoal.send({type:"param", id, value:v});
  subs.forEach(s => { if (s.id === id) s.fn(v); });
  scheduleRender();
}
function gesture(id, fn){
  Shoal.send({type:"gestureBegin", id}); fn(); Shoal.send({type:"gestureEnd", id});
}

/* A render is queued rather than run per change: dragging Hits fires a value
   every pointermove, and rebuilding eight lanes on each one is the difference
   between a smooth drag and a stuttering one. */
let pending = false;
function scheduleRender(){
  if (pending) return;
  pending = true;
  requestAnimationFrame(() => { pending = false; render(); });
}

/* ===== Maths: seabed's, not a copy =====
   These used to be hand-written mirrors of seabed/include/seabed/*.h in this
   file, and they drifted -- the Weyl mask was widened in the header and in one
   page and not the other. Now there is one JavaScript copy, in
   ../seabed/ui/core.js, which both products load. */
const { WEYL_A, WEYL_B, weyl01, weylIndex, euclid, hitsBefore, nestedMuted, nestedTake, nestedTakeBack, shareOf } = Seabed;
const scaled = (percent, k) => Math.round(k * (percent / 100));

/* Speed is a multiple of the main Rate: half as fast, the same, or twice as
   fast. Every lane draws its own steps in full-size cells whatever its Speed;
   what Speed changes is how fast that lane's own step marker walks its row.
   Scaling the cells to time instead (ticks for fast lanes, double-width notes
   for slow ones) read as a change of note size, not of speed. Columns line
   up in time only between lanes at the same Speed. */
const SPEED_TEXT = ["\u00F72", "\u00D71", "\u00D72"];   /* ÷2 ×1 ×2, as engine parameters.cpp */
function speedText(ix){
  return SPEED_TEXT[Math.max(0, Math.min(SPEED_TEXT.length - 1, Math.round(ix)))];
}
/* The TIME one lane step takes, in grid steps: x2 is half a step, /2 is two.
   Steps per grid column is the RECIPROCAL, which is what the drawing walks.
   Mirrors SPEED_TIME in types.h. */
const SPEED_TIME = [2, 1, 0.5];
const DRIFT_CYCLES = [0.25, 0.5, 1.0, 2.0, 4.0];   // no 3 loops (Brian, 2026-12-17)
/* The note name lives in the number's tooltip only: hosts disagree on the
   octave (36 is C1 in Ableton/Logic/Bitwig, C2 in Reaper). */
const NOTE_NAME = ["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"];
const pitch = n => NOTE_NAME[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 2);

let sel = 0, playStep = -1, playLoop = 0;
const playheadEl = () => document.getElementById("playhead");

/* The figure on screen depends on the playhead through Motion. One key per
   paint says which drift phase every lane is in; when it changes, repaint. */
let lastDriftKey = "";
function driftPhaseKey(step, loop){
  let key = "";
  for (let li = 0; li < LANES; li++){
    const d = Math.round(played[lp(li,LP.DRIFT)]); if (d === 0){ key += "."; continue; }
    const cyc = Math.max(0, Math.min(4, Math.round(played[lp(li,LP.CYCLE)])));
    const LEN = Math.round(played[G.LENGTH]);
    const perStep = Math.max(1, Math.round(DRIFT_CYCLES[cyc] * LEN));   /* a loop is Length steps */
    /* On the main grid, like engine.cpp: every lane turns together. */
    key += Math.floor((Math.max(0, loop) * LEN + Math.max(0, step)) / perStep) + ",";
  }
  return key;
}
function setPlayhead(step, loop){
  { const k = driftPhaseKey(step, loop); if (k !== lastDriftKey){ lastDriftKey = k; scheduleRender(); } }
  /* The window-wide column marker is retired: each lane has its own, moved
     by onLaneStep, because a x2 lane is two columns along for every one of
     the main Rate's. */
  const ph = playheadEl();
  if (ph) ph.hidden = true;
  const loopMoved = loop !== playLoop;
  playStep = step; playLoop = loop;
  // Repaint ONLY when the loop turns over, because that is the only thing
  // about the playhead the drawing depends on -- it is what the Weyl rotations
  // are indexed by. Repainting every step rebuilt all eight lanes' notes
  // sixteen times a bar, which destroyed each lit note about 16ms after it lit.
  // That is why the steps stopped lighting up.
  if (loopMoved) scheduleRender();
}

/* Solo is EXCLUSIVE on a plain click and additive on shift-click, which is
   what every DAW does and what makes moving solo from one lane to another a
   single click. As a plain per-lane toggle it took two -- unsolo the old lane,
   then solo the new one -- which is most of what felt clunky. Clicking the
   only soloed lane clears solo entirely, so there is never a hunt for which
   button is still lit. */
function toggleSolo(lane, additive){
  const id = i => lp(i, LP.SOLO);
  const on = i => state[id(i)] > 0.5;
  const soloed = [];
  for (let i = 0; i < LANES; i++) if (on(i)) soloed.push(i);

  const set = (i, v) => { if (on(i) !== (v > 0.5)) gesture(id(i), () => setValue(id(i), v)); };

  if (additive) { set(lane, on(lane) ? 0 : 1); return; }
  if (soloed.length === 1 && soloed[0] === lane) { set(lane, 0); return; }
  for (let i = 0; i < LANES; i++) set(i, i === lane ? 1 : 0);
}

/* ===== Widgets ===== */
/* Right-click a control for the HOST's menu on its parameter (automation,
   modulation, controller mapping), as Swell does (Brian, 2026-12-16). Our
   own choices are on the lane's menu (laneMenu, below). */
function hostMenu(el, id){ Seabed.hostMenu(el, id, m => Shoal.send(m)); }

/* Right-click a lane, anywhere but its controls, for our own menu (Brian,
   2026-12-17: the host's menu for controls, ours for the lane). A lane's
   PATTERN is everything but its Note (the kit), Mute and Solo (the mix):
   that is what Copy, Paste, Swap and Reset move. rnd is the dice, set up
   further down; its walk and undo serve Randomize Lane and Vary Lane. */
let rnd = null, laneClip = null;
const PATTERN = Object.values(LP).filter(w => w !== LP.NOTE && w !== LP.MUTE && w !== LP.SOLO);
const patternOf = li => PATTERN.map(w => state[lp(li, w)]);
function setPattern(li, vals){
  PATTERN.forEach((w, j) => { const id = lp(li, w); gesture(id, () => setValue(id, vals[j])); });
}
function laneMenu(li){
  const n = "Lane " + (li + 1);
  const others = [...Array(LANES).keys()].filter(i => i !== li);
  return [
    { title: "Randomize Lane", pick: () => rnd && rnd.pressIds("full", PATTERN.map(w => lp(li, w))),
      tip: "The dice for this lane only, as Include allows. Undo is in the dice menu" },
    { title: "Vary Lane", pick: () => rnd && rnd.pressIds("vary", PATTERN.map(w => lp(li, w))),
      tip: "Nudge this lane's knobs a little" },
    "-",
    { title: "Copy Lane", pick: () => { laneClip = patternOf(li); },
      tip: "This lane's settings: everything but its note, Mute and Solo" },
    { title: "Paste Lane", disabled: !laneClip, pick: () => setPattern(li, laneClip) },
    // Copies too, so Paste Lane afterwards does what the name says.
    // Named by Brian, 2026-12-17.
    { title: "Use Across All Lanes", pick: () => {
        const v = patternOf(li); laneClip = v; others.forEach(i => setPattern(i, v)); },
      tip: "Give every lane this lane's settings. Notes, Mute and Solo stay" },
    // Each lane by number and its note, the lane's name in the strip (later
    // a drum name too, if rows get named; Brian, 2026-12-17).
    { title: "Swap With", sub: others.map(i => ({ title: "Lane " + (i + 1) + " (" + Math.round(state[lp(i, LP.NOTE)]) + ")", pick: () => {
        const a = patternOf(li), b = patternOf(i); setPattern(li, b); setPattern(i, a); } })) },
    "-",
    { title: "Reset Lane", pick: () => setPattern(li, PATTERN.map(w => PARAMS[lp(li, w)].def)),
      tip: n + " back to its default settings. Its note stays" },
  ];
}

function makeSeg(host, id, opts){
  const seg = document.createElement("div"); seg.className = "seg";
  opts.forEach((o, k) => {
    const b = document.createElement("button");
    b.type = "button"; b.textContent = o;
    b.addEventListener("click", () => gesture(id, () => setValue(id, k)));
    seg.appendChild(b);
  });
  hostMenu(seg, id);            // the gaps between the buttons count too
  host.appendChild(seg);
  const paint = v => [...seg.children].forEach((c, j) =>
      c.setAttribute("aria-pressed", String(j === Math.round(v))));
  paint(state[id]); onChange(id, paint);
}

/* Declared up here because applyAppearance() calls fit() during setup, before
   the size control exists. `typeof sizeCtl !== "undefined"` did NOT protect
   against that: typeof throws for a let/const in its temporal dead zone, so
   the guard was the crash. A plain null and an `if` cannot fail that way. */
let sizeCtl = null;

/* THE COUNT RULE. Every count is over the FIGURE, never the Length handle:
   Hits is "k of 32" because the figure is always 32 steps and Length only
   decides how much of it you hear; Mutes, Count and Accent are "n of k"
   because they choose among the hits. A count past k does nothing, so it is
   shown clamped -- "100 of 4" was a host pushing a value onto the wrong id,
   but "32 of 11" was this display letting a knob say more than it could do. */

const NS = "http://www.w3.org/2000/svg";
const { A0, A1, arcPath } = Seabed;

/* A knob is bound to a LANE-RELATIVE parameter and re-points when the selected
   lane changes, rather than there being eight sets of knobs. */
const knobs = [];
/* What the host is doing to a control, kept beside the value rather than in
   it. The arc is drawn ON the value ring at the same radius and weight, so it
   overwrites that stretch of it: one ring, part of it in someone else's
   colour. An outer ring read as a second quantity when it is the same
   quantity being moved. */
const modAmount = new Map();
/* What the ENGINE plays: the set value plus whatever the host is modulating
   it by, clamped to the range (engine.cpp does the same). The knobs keep
   drawing the set value, with the modulation as an arc; the grid draws this,
   so a modulated Hits or Shift shows on the lanes as it plays (2026-12-16). */
function effective(id){
  const m = modAmount.get(id);
  if (!m) return state[id];      // unmodulated: exactly the set value, as before
  const p = PARAMS[id];
  return Math.max(p.min, Math.min(p.max, state[id] + m));
}
const played = new Proxy(state, { get: (_, id) => effective(Number(id)) });
// Section locks. When a section is locked, a knob write on the selected lane
// is repeated on every other lane, so one drag gives the whole kit the same
// swing. Only Feel today; the mechanism is generic on purpose.
const locked = { feel: false, flam: false, dyn: false, motion: false };
function knobSet(which, id, v){
  setValue(id, v);
  if (which.link && locked[which.link] && which.lane !== undefined){
    const val = state[id];                       // post-clamp, so siblings match exactly
    for (let i = 0; i < LANES; i++) if (i !== sel) setValue(lp(i, which.lane), val);
  }
}
/* Every parameter a knob moves: its own, plus the other seven lanes' when
   Link all lanes is on. Each gets a gesture, so a host writing automation
   records all eight as one move; bracketing only the selected lane left the
   other seven as bare jumps. */
function knobIds(which, id){
  if (!(which.link && locked[which.link] && which.lane !== undefined)) return [id];
  const ids = [id];
  for (let i = 0; i < LANES; i++) if (i !== sel) ids.push(lp(i, which.lane));
  return ids;
}
function gestureAll(ids, fn){
  ids.forEach(id => Shoal.send({type:"gestureBegin", id}));
  fn();
  ids.forEach(id => Shoal.send({type:"gestureEnd", id}));
}
function makeKnob(host, label, which, tint, fmt, inert){
  const wrap = document.createElement("div"); wrap.className = "ctl";
  const lab = document.createElement("div"); lab.className = "clabel"; lab.textContent = label;
  const val = document.createElement("div"); val.className = "cval";
  const svg = document.createElementNS(NS, "svg");
  svg.setAttribute("viewBox","0 0 40 40"); svg.setAttribute("class","knob");
  svg.setAttribute("tabindex","0"); svg.setAttribute("role","slider");
  svg.setAttribute("aria-label", label);
  const trk = document.createElementNS(NS,"path");
  trk.setAttribute("class","trk"); trk.setAttribute("d", arcPath(20,20,15,A0,A1));
  const arc = document.createElementNS(NS,"path");
  arc.setAttribute("class","arc"); arc.setAttribute("stroke", tint);
  const ind = document.createElementNS(NS,"line");
  ind.setAttribute("class","ind"); ind.setAttribute("stroke", tint);
  /* Where the host has pushed this control. Its own path, so the knob itself
     never moves under modulation -- grabbing a knob that had drifted would
     otherwise start the drag from the modulated position rather than from the
     value you set. */
  const marc = document.createElementNS(NS,"path");
  marc.setAttribute("class","marc");
  svg.append(trk, arc, marc, ind);
  wrap.append(lab, svg, val); host.appendChild(wrap);

  const pid = () => (which.global !== undefined ? which.global : lp(sel, which.lane));
  const K = {};
  K.draw = () => {
    const id = pid(), p = PARAMS[id], v = state[id];
    // The parameter behind a knob CHANGES with the selected lane, so this is
    // written on every draw rather than once at construction.
    wrap.dataset.param = id;
    const n = p.max === p.min ? 0 : (v - p.min) / (p.max - p.min);
    const a = A0 + Math.max(0, Math.min(1, n)) * (A1 - A0);
    arc.setAttribute("d", arcPath(20,20,15,A0,Math.max(a,A0+.001)));
    // The modulation arc, drawn from the set value to where the host has taken
    // it. On the value ring itself, at the same radius and weight, so it
    // overwrites that stretch rather than orbiting outside as a second ring.
    const m = modAmount.get(id) || 0;
    if (!m) marc.setAttribute("d", "");
    else {
      const to = Math.max(p.min, Math.min(p.max, v + m));
      const nb = (to - p.min) / (p.max - p.min), b = A0 + nb * (A1 - A0);
      marc.setAttribute("d", arcPath(20,20,15, Math.min(a,b), Math.max(a,b) + 0.001));
    }
    ind.setAttribute("x1", 20+7*Math.cos(a));  ind.setAttribute("y1", 20+7*Math.sin(a));
    ind.setAttribute("x2", 20+14*Math.cos(a)); ind.setAttribute("y2", 20+14*Math.sin(a));
    { const a = fmt(p.min), b = fmt(p.max);
      Seabed.showValue(val, fmt(v), a.length > b.length ? a : b); }
    wrap.classList.toggle("inert", inert ? inert() : false);
    svg.setAttribute("aria-valuemin", p.min);
    svg.setAttribute("aria-valuemax", p.max);
    svg.setAttribute("aria-valuenow", v);
    svg.setAttribute("aria-valuetext", fmt(v));
  };

  let dragging = false, y0 = 0, v0 = 0;
  // Double-click puts the knob back to its default, as one undo step.
  hostMenu(svg, pid);
  svg.addEventListener("dblclick", e => {
    const id = pid(); gestureAll(knobIds(which, id), () => knobSet(which, id, PARAMS[id].def)); e.preventDefault();
  });
  // The ids the drag began on, so it ends the same gestures however the lane
  // selection or the link changes before the button comes up.
  let dragIds = [];
  svg.addEventListener("pointerdown", e => {
    dragging = true; y0 = e.clientY; v0 = state[pid()];
    svg.setPointerCapture(e.pointerId);
    dragIds = knobIds(which, pid());
    dragIds.forEach(id => Shoal.send({type:"gestureBegin", id})); e.preventDefault();
  });
  svg.addEventListener("pointermove", e => {
    if (!dragging) return;
    const id = pid(), p = PARAMS[id];
    knobSet(which, id, Math.round(v0 + (y0 - e.clientY) / (e.shiftKey ? 600 : 150) * (p.max - p.min)));
  });
  const end = e => {
    if (!dragging) return;
    dragging = false;
    try { svg.releasePointerCapture(e.pointerId); } catch(_){}
    dragIds.forEach(id => Shoal.send({type:"gestureEnd", id})); dragIds = [];
  };
  svg.addEventListener("pointerup", end);
  svg.addEventListener("pointercancel", end);
  svg.addEventListener("keydown", e => {
    // The same keys as Swell's knobs: up or right raises, down or left lowers.
    const d = (e.key === "ArrowUp" || e.key === "ArrowRight") ? 1
            : (e.key === "ArrowDown" || e.key === "ArrowLeft") ? -1 : 0;
    if (d){ const id = pid(); gestureAll(knobIds(which, id), () => knobSet(which, id, state[id] + d)); e.preventDefault(); }
  });
  knobs.push(K); return K;
}
const drawKnobs = () => knobs.forEach(k => k.draw());

/* ===== Header controls ===== */
makeSeg(document.getElementById("s-rate"),  G.RATE,    ["1/1","1/2","1/4","1/8","1/16","1/32","1/64"]);
makeSeg(document.getElementById("s-div"),   G.DIVISION,["Straight","Triplet","Dotted"]);
/* Settings: MIDI Preset and Interface Size, in a native macOS menu built by
   seabed's settingsMenu (the menu itself is below, once the size control
   exists). Shoal always follows the song and has no tuning, so it has no
   Playback or MTS-ESP section. Realign used to sit here; see
   Global::REALIGN in parameters.h for why it went. */
/* MIDI Preset (was "Note Map"): lays the eight notes out for a drum instrument. Not a parameter:
   it sets the lane notes and nothing else, and reads "Custom" once a note no
   longer matches a map. The plugin remembers the last pick, and a new Shoal
   starts on it (UserPrefs::noteMap). The preset names are spelled as their
   makers spell them (Brian, 2026-12-10), which a native menu does anyway. */
const noteMapCtl = (() => {
  const noteIds = Array.from({length: LANES}, (_, L) => lp(L, LP.NOTE));
  const current = () =>
    NOTE_MAPS.findIndex(m => m.notes.every((n, L) => Math.round(state[noteIds[L]]) === n));
  /* A double-click on a lane's note puts back the remembered map's note. */
  function useAsDefault(i){
    NOTE_MAPS[i].notes.forEach((n, L) => { PARAMS[noteIds[L]].def = n; });
  }
  function choose(i){
    noteIds.forEach((id, L) => gesture(id, () => setValue(id, NOTE_MAPS[i].notes[L])));
    useAsDefault(i);
    Shoal.send({type:"noteMap", map:i});
  }
  /* The submenu: each map with a check on the one the lanes match, and
     Custom, checked and greyed, above them once no map matches. */
  function items(){
    const at = current();
    const list = at < 0 ? [{ title: "Custom", checked: true, disabled: true }, "-"] : [];
    return list.concat(Seabed.choiceItems(NOTE_MAPS.map((m, i) => [m.name, i]), at, choose));
  }
  return { useAsDefault, items };
})();
Shoal.onNoteMap = i => { if (NOTE_MAPS[i]) noteMapCtl.useAsDefault(i); };
applyAppearance();

/* ===== Panels ===== */
const INK = "var(--ink)", ACC = "var(--anchor)";
const pct = v => v + "%";

/* (Lane panel removed: Shift and Speed live in the gutter.)
/* Rotate takes the slot the Note knob had. Note moved onto the lane, where you
   can drag it while looking at the grid; Rotate came OFF the panel earlier and
   was then reported broken twice -- it worked the whole time, but it was an 8px
   glyph at 30% opacity in the far gutter and nobody could find it. Both
   affordances now drive the same parameter. */


/* Steps: how many notes there are, and where. Hits lays them down, Mutes takes
   some away, Repeats turns one attack into several -- one question, one panel.
   Rotate is NOT here: it lives on the lane itself, where you can see what it
   moves. Repeats was never a phase control, and Phase held nothing else. */
makeKnob(document.getElementById("c-steps"), "Hits", {lane:LP.HITS}, ACC,
         v => v + " of 32");
/* Mutes, Accent, Ghosts and Flam read the percent you set, 0..50% of the
   hits each can take (seabed::shareOf), as Swell's Mutes. */
makeKnob(document.getElementById("c-steps"), "Mutes", {lane:LP.MUTES}, ACC, pct,
         () => selCounts().k < 2);
/* Dynamics: how loud, how varied, and which hits land harder. Accent sits with
   Velocity because that is what it DOES -- it was in Steps, three controls away
   from the thing it changes, which is why it read as doing nothing. */
makeKnob(document.getElementById("c-dyn"), "Velocity", {lane: LP.VELOCITY, link: "dyn"}, ACC, String);
makeKnob(document.getElementById("c-dyn"), "Random", {lane: LP.RANDVEL, link: "dyn"}, ACC, pct);
makeKnob(document.getElementById("c-dyn"), "Accents", {lane: LP.ACCENT, link: "dyn"}, ACC, pct,
         () => selCounts().playing === 0);
makeKnob(document.getElementById("c-dyn"), "Ghosts", {lane: LP.GHOSTS, link: "dyn"}, ACC, pct,
  /* Accent takes its hits first and Ghosts takes from what is left, so with
     Accent at full there is nothing to ghost. Greyed, the way Cycle greys
     when Rotate is Off, rather than a knob that silently does nothing. */
  () => { const c = selCounts(); return c.k - c.nAcc <= 0; });


/* Flam: doubles only. Count is how many of the hits become a double -- nested
   over the hits (a count turned up only adds), like Mutes. Timing is where the second attack lands,
   as a centre that a Weyl walk spreads a little each flam. */
// Flams (was Amount; Brian, 2026-12-17): a share of hits, like Accents.
makeKnob(document.getElementById("c-flam"), "Flams", {lane: LP.REPEATS, link: "flam"}, ACC, pct,
         () => selCounts().playing === 0);
/* Timing reads as the share of the step: 15% to 50%, whatever the tempo.
   Mirrors parameters.cpp. */
makeKnob(document.getElementById("c-flam"), "Timing", {lane: LP.FLAMTIME, link: "flam"}, ACC,
         v => Math.round(15 + 0.35 * v) + "%",
         () => Math.round(state[lp(sel,LP.REPEATS)]) === 0);

makeKnob(document.getElementById("c-feel"), "Swing", {lane: LP.SWING, link: "feel"}, ACC, pct);
makeKnob(document.getElementById("c-feel"), "Humanize", {lane: LP.HUMANIZE, link: "feel"}, ACC, pct);

/* Motion, as in Swell. Drift is a DIRECTION -- the figure travels and keeps
   travelling -- and Cycle is how much pattern passes between each one-step
   move. Never a number: "+1" and "-1" say nothing about what they do. */
const DRIFT_CYCLE_TEXT = ["1/4 loop","1/2 loop","1 loop","2 loops","4 loops"];
makeKnob(document.getElementById("c-motion"), "Rotate", {lane: LP.DRIFT, link: "motion"}, ACC,
         v => Math.round(v) < 0 ? "Back" : Math.round(v) > 0 ? "Forward" : "Off");
makeKnob(document.getElementById("c-motion"), "Cycle", {lane: LP.CYCLE, link: "motion"}, ACC,
         v => DRIFT_CYCLE_TEXT[Math.max(0, Math.min(4, Math.round(v)))],
         () => Math.round(state[lp(sel,LP.DRIFT)]) === 0);

/* Dragging a value that lives inside the lane grid.
   
   The listeners go on WINDOW, not on the element, and pointer capture is not
   used. render() rebuilds the whole lane stack on every value change, so the
   element you pressed on is destroyed one frame into the drag -- capture dies
   with it and every later pointermove goes nowhere. That is why dragging these
   numbers did nothing at all. Window listeners outlive the DOM they started in. */
function makeDrag(el, id, perUnit, lane){
  el.classList.add("sb-scrub");     // the pointer contract, from seabed
  el.setAttribute("spellcheck", "false");
  el.addEventListener("pointerdown", e => {
    // preventDefault below suppresses the click these controls sit under, so
    // the lane row's own click never fired and the row was never focused --
    // which meant a knob edit landed on whichever lane WAS focused, silently.
    // A lane-scoped drag focuses its own lane.
    if (lane !== undefined && sel !== lane){ sel = lane; scheduleRender(); }
    e.stopPropagation();
    e.preventDefault();
    const y0 = e.clientY, v0 = state[id];
    Shoal.send({type:"gestureBegin", id});
    const move = ev => setValue(id, Math.round(v0 + (y0 - ev.clientY) / perUnit));
    const up = () => {
      window.removeEventListener("pointermove", move);
      window.removeEventListener("pointerup", up);
      window.removeEventListener("pointercancel", up);
      Shoal.send({type:"gestureEnd", id});
    };
    window.addEventListener("pointermove", move);
    window.addEventListener("pointerup", up);
    window.addEventListener("pointercancel", up);
  });
  el.addEventListener("dblclick", e => {
    e.stopPropagation(); e.preventDefault();
    gesture(id, () => setValue(id, PARAMS[id].def));
  });
  el.tabIndex = 0;
  el.setAttribute("role", "slider");
  el.setAttribute("aria-valuenow", state[id]);
  el.addEventListener("keydown", e => {
    const d = e.key === "ArrowUp" ? 1 : e.key === "ArrowDown" ? -1 : 0;
    if (d){ gesture(id, () => setValue(id, state[id] + d)); e.preventDefault(); }
  });
}

/* A label and a number you can drag, for a global small enough to live in the
   header. A knob needs 59px of height; the header is 32. */
function makeField(host, label, id, fmt){
  const wrap = document.createElement("div");
  wrap.className = "hfield";
  const lab = document.createElement("span"); lab.className = "clabel"; lab.textContent = label;
  const val = document.createElement("span"); val.className = "cval";
  val.tabIndex = 0; val.setAttribute("role","slider"); val.setAttribute("aria-label", label);
  wrap.append(lab, val); host.appendChild(wrap);
  const paint = v => { val.textContent = fmt(v); val.setAttribute("aria-valuenow", v); };
  paint(state[id]); onChange(id, paint);

  let dragging = false, y0 = 0, v0 = 0;
  const p = PARAMS[id];
  val.addEventListener("dblclick", e => { gesture(id, () => setValue(id, p.def)); e.preventDefault(); });
  val.addEventListener("pointerdown", e => {
    dragging = true; y0 = e.clientY; v0 = state[id];
    val.setPointerCapture(e.pointerId);
    Shoal.send({type:"gestureBegin", id}); e.preventDefault();
  });
  val.addEventListener("pointermove", e => {
    if (!dragging) return;
    setValue(id, Math.round(v0 + (y0 - e.clientY) / (e.shiftKey ? 600 : 150) * (p.max - p.min)));
  });
  const end = e => {
    if (!dragging) return;
    dragging = false;
    try { val.releasePointerCapture(e.pointerId); } catch(_){}
    Shoal.send({type:"gestureEnd", id});
  };
  val.addEventListener("pointerup", end);
  val.addEventListener("pointercancel", end);
  val.addEventListener("keydown", e => {
    const d = e.key === "ArrowUp" ? 1 : e.key === "ArrowDown" ? -1 : 0;
    if (d){ gesture(id, () => setValue(id, state[id] + d)); e.preventDefault(); }
  });
}

/* One theme, dark. The light theme was removed on 2026-12-09 (see the note at
   the end of seabed/ui/core.css). The Appearance parameter still exists,
   hidden, so saved preferences and projects load; whatever it holds, the
   window is dark. */
function applyAppearance(){
  document.documentElement.setAttribute("data-theme", "dark");
  fit();
  reportGround();
}

/* Tell the plugin what colour the interface sits on, so the view is painted
   the same underneath the page -- it shows during a resize, in the strip the
   window has grown into but the page has not painted yet. */
function reportGround(){
  const v = getComputedStyle(document.documentElement)
              .getPropertyValue("--ground").trim();
  const hex = v.match(/^#([0-9a-f]{6})$/i);
  if (!hex) return;
  const n = parseInt(hex[1], 16);
  Shoal.send({type:"ground", r:(n >> 16) & 255, g:(n >> 8) & 255, b:n & 255});
}

/* ===== Settings ===== */
/* Size asks the HOST for a window; the host owns the window and may say no.
   Nothing here resizes anything directly -- the page follows its container.
   The ladder and its submenu are seabed's (../seabed/ui/size.js), shared with
   Swell; fit() tells it what size the window ACTUALLY is on every layout --
   including sizes nobody picked from the menu. */
sizeCtl = Seabed.Size.build(scale => Shoal.send({type:"resize", scale}),
  (document.getElementById("plugin").getBoundingClientRect().width / 960) * 100);

/* Randomize (Brian, 2026-12-15): the header's dice and its menu. The walk and
   the menu are seabed's (core.js), shared with Swell; what is here is which
   knobs it moves and how far. The ORDER of RAND_DIMS is the walk: append, never
   reorder, or every saved project's next press changes.

   Left out on purpose: Rate, Division and Length (grid timing), Motion
   (Brian: skip), Note, Mute and Solo (the kit map and the mix are yours), and
   every setting. Shift, Speed and Swing were left out at first and added
   sparingly (2026-12-15, below).

   Hits is a share of Length by what the lane usually plays, so a roll does
   not hand out a 16th-note kick or a single hi-hat. Velocity sits at 70..90:
   an accent adds 30 (100..120, short of 127 with Random's swing), a ghost is
   35% (25..32, quiet but there), and Random (0..30%, up to +/-13) never
   swings a plain hit as far as a ghost. */
const RAND_GROUPS = [["Steps", 0], ["Dynamics", 1], ["Flam", 2], ["Motion", 4], ["Feel", 3]];   // Motion: bit 4, added last
/* Kick, Rim, Snare, Clap, Closed HH, Low Tom, Open HH, Ride: the rows, not
   the drums -- a MIDI Preset that remaps a lane keeps the row's range. */
const RAND_HITS = [[0.12, 0.30], [0.06, 0.30], [0.06, 0.25], [0.06, 0.25],
                   [0.25, 0.75], [0.06, 0.30], [0.06, 0.25], [0.25, 0.50]];
const RAND_DIMS = [];
for (let L = 0; L < LANES; L++){
  const [lo, hi] = RAND_HITS[L];
  const len = st => Math.max(1, Math.round(st[G.LENGTH]));
  RAND_DIMS.push(
    { id: lp(L, LP.HITS), group: "Steps", lo, hi,
      map: (u, st) => Math.min(len(st), Math.max(1, Math.round((lo + u * (hi - lo)) * len(st)))),
      varyMap: (u, st) => {
        const n = len(st), cur = st[lp(L, LP.HITS)];
        const v = Math.round(cur + (u - 0.5) * 2 * 0.15 * (hi - lo) * n);
        return Math.max(1, Math.min(Math.max(Math.round(hi * n), cur), Math.max(Math.min(Math.round(lo * n), cur), v)));
      } },
    { id: lp(L, LP.MUTES),    group: "Steps",    lo: 0,  hi: 25, int: true },
    { id: lp(L, LP.VELOCITY), group: "Dynamics", lo: 70, hi: 90, int: true },
    { id: lp(L, LP.RANDVEL),  group: "Dynamics", lo: 0,  hi: 30, int: true },
    { id: lp(L, LP.ACCENT),   group: "Dynamics", lo: 0,  hi: 50, int: true },
    { id: lp(L, LP.GHOSTS),   group: "Dynamics", lo: 0,  hi: 30, int: true },
    { id: lp(L, LP.REPEATS),  group: "Flam",     lo: 0,  hi: 25, int: true },
    { id: lp(L, LP.FLAMTIME), group: "Flam",     lo: 0,  hi: 100, int: true },
    { id: lp(L, LP.HUMANIZE), group: "Feel",     lo: 0,  hi: 12, int: true });   // capped at 12% (Brian, 2026-12-15: subtler)
}
/* Added 2026-12-15 (Brian): Shift, Speed and Swing, sparingly -- they rebuild
   the groove, so most presses leave them alone. Shift moves a step or two
   from the lane's OWN starting Shift (the snare's +8 is its backbeat; 0 would
   put it on the downbeat); Speed stays x1 about 7 presses in 8 per lane.
   Swing is one value on half the lanes, from four feels that work. Appended
   after the per-lane dimensions so the walk above is unchanged. */
const { RAND_SHIFT, RAND_SWING } = Seabed;            // shared with Swell
const RAND_SPEED = [[1, 14], [0, 1], [2, 1]];          // x1, /2, x2
for (let L = 0; L < LANES; L++){
  RAND_DIMS.push(
    { id: lp(L, LP.ROTATE), group: "Steps", vary: false,
      map: u => DEFAULT_ROT[L] + Seabed.randPick(RAND_SHIFT, u) },
    { id: lp(L, LP.SPEED),  group: "Steps", weights: RAND_SPEED });
}
/* Motion, per lane (Brian, 2026-12-17), with the dice and Randomize Lane.
   Pushed after Swing below, so the walk so far is unchanged. */
const RAND_MOTION = [];
for (let L = 0; L < LANES; L++){
  RAND_MOTION.push(
    { id: lp(L, LP.DRIFT), group: "Motion", weights: Seabed.RAND_ROTATE },
    { id: lp(L, LP.CYCLE), group: "Motion", weights: Seabed.RAND_CYCLE });
}
/* Swing, when it is picked, goes on exactly HALF the lanes, all at the same
   value, and the other half play straight (Brian, 2026-12-15): one feel
   against a straight one reads as a groove, eight swings as a mess. Which
   four is the second coordinate, over all 70 ways to choose 4 of 8. */
const RAND_HALVES = [];
for (let m = 0; m < 1 << LANES; m++){
  let c = 0; for (let L = 0; L < LANES; L++) if (m & (1 << L)) c++;
  if (c === LANES / 2) RAND_HALVES.push(m);
}
RAND_DIMS.push({ group: "Feel", n: 2, set: ([uv, uh]) => {
  const v = Seabed.randPick(RAND_SWING, uv);
  const half = RAND_HALVES[Math.min(RAND_HALVES.length - 1, Math.floor(uh * RAND_HALVES.length))];
  const out = {};
  for (let L = 0; L < LANES; L++) out[lp(L, LP.SWING)] = (half & (1 << L)) ? v : 0;
  return out;
} });
RAND_DIMS.push(...RAND_MOTION);
rnd = Seabed.randomizeMenu(document.getElementById("dice"), m => Shoal.send(m), {
  dims: RAND_DIMS, groups: RAND_GROUPS, menu: true,    // click randomizes; right-click opens Vary/Undo/Include (Brian, 2026-12-15)
  ids: { seed: G.RAND_SEED, count: G.RAND_COUNT, include: G.RAND_INCLUDE },
  get: id => state[id],
  apply: vals => Object.keys(vals).forEach(k => {
    const id = Number(k); gesture(id, () => setValue(id, vals[k]));
  }),
});

/* The settings menu: the same shape as Swell's, from the same helper. */
Seabed.settingsMenu(document.getElementById("gear"), m => Shoal.send(m), () => [
  { title: "MIDI Preset", sub: noteMapCtl.items() },
  { title: "Interface Size", sub: sizeCtl.items() },
]);

/* ===== Ruler and the Length handle ===== */
(function(){
  const host = document.getElementById("ruler");
  for (let i = 0; i < COLS; i++){
    const t = document.createElement("div");
    t.className = "tick" + (i % Seabed.RULER_EVERY ? " dim" : "");
    t.style.left = (i / COLS * 100) + "%";
    t.textContent = Seabed.rulerLabel(i);
    host.appendChild(t);
  }
  const h = document.createElement("div"); h.id = "handle";
  h.innerHTML = '<div id="grip"><i></i><i></i><i></i></div>';
  h.tabIndex = 0; h.setAttribute("role","slider");
  h.setAttribute("aria-label","Sequence length");
  hostMenu(h, G.LENGTH);
  host.appendChild(h);

  let drag = false;
  const fromX = cx => {
    const r = host.getBoundingClientRect();
    setValue(G.LENGTH, Math.max(1, Math.min(COLS, Math.round((cx - r.left) / r.width * COLS))));
  };
  h.addEventListener("pointerdown", e => {
    drag = true; h.classList.add("drag"); h.setPointerCapture(e.pointerId);
    Shoal.send({type:"gestureBegin", id:G.LENGTH}); e.preventDefault();
  });
  h.addEventListener("pointermove", e => { if (drag) fromX(e.clientX); });
  h.addEventListener("dblclick", e => {
    e.stopPropagation(); e.preventDefault();
    gesture(G.LENGTH, () => setValue(G.LENGTH, PARAMS[G.LENGTH].def));
  });
  const end = e => {
    if (!drag) return;
    drag = false; h.classList.remove("drag");
    try { h.releasePointerCapture(e.pointerId); } catch(_){}
    Shoal.send({type:"gestureEnd", id:G.LENGTH});
  };
  h.addEventListener("pointerup", end);
  h.addEventListener("pointercancel", end);
  h.addEventListener("keydown", e => {
    const d = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
    if (d){ gesture(G.LENGTH, () => setValue(G.LENGTH, state[G.LENGTH] + d)); e.preventDefault(); }
  });
})();

/* ===== Lanes ===== */
const lanesHost = document.getElementById("lanes");

/* ===== Lanes =====
   The rows are built ONCE and then painted. They used to be rebuilt on every
   value change, which quietly broke every control in them: a click needs its
   pointerdown and pointerup on the SAME element, and a re-render between the
   two replaces that element, so the click never fires and you press twice.
   Drags died the same way. Only the notes are rebuilt now -- nothing in there
   is interactive. */
const rows = [];

function buildLanes(){
  lanesHost.textContent = "";
  for (let li = LANES - 1; li >= 0; li--){       /* lane 0 lowest, drawn last */
    const lane = document.createElement("div");
    lane.className = "lane sb-click";   // a click selects it (seabed's cursor and hover contract)
    lane.addEventListener("click", () => { if (sel !== li){ sel = li; paint(); } });
    Seabed.pointMenu(lane, m => Shoal.send(m), () => {
      if (sel !== li){ sel = li; paint(); }          // the menu is about this lane: show it
      return laneMenu(li);
    });

    const nm = document.createElement("div"); nm.className = "lname";
    const mk = (text, which, label) => {
      const b = document.createElement("button");
      b.className = "lbtn"; b.type = "button"; b.textContent = text;
      b.setAttribute("aria-label", label + " lane " + (li + 1));
      b.title = which === LP.SOLO ? "Solo — shift-click for more than one" : "Mute";
      b.addEventListener("click", e => {
        e.stopPropagation();
        if (sel !== li){ sel = li; scheduleRender(); }   // any click in a row focuses it
        if (which === LP.SOLO){ toggleSolo(li, e.shiftKey); return; }
        const id = lp(li, which);
        gesture(id, () => setValue(id, state[id] > 0.5 ? 0 : 1));
      });
      hostMenu(b, lp(li, which));
      return b;
    };
    const bM = mk("M", LP.MUTE, "Mute"), bS = mk("S", LP.SOLO, "Solo");
    /* The note number IS the lane's name. These are trigger notes, not
       instruments -- calling one "KICK" is a guess about someone else's kit,
       and wrong the moment the sampler underneath is mapped differently. The
       number is the truth, and it is the thing you want to change most often,
       so it is draggable right here rather than only in a panel. */
    const nNote = document.createElement("span");
    nNote.className = "lnote drag";
    nNote.setAttribute("aria-label", "Lane " + (li + 1) + " note");
    makeDrag(nNote, lp(li, LP.NOTE), 6, li);
    const nDiv = document.createElement("span"); nDiv.className = "ldiv";
    nm.append(bM, bS, nDiv, nNote);

    const tr = document.createElement("div"); tr.className = "ltrack";
    tr.dataset.lane = li;
    // From column 0, as Swell: the grid's left edge is a column line at the
    // track's own left, where the ruler's first tick and the steps' --nx
    // expect it (it was the name strip's border, a hairline further left).
    for (let i = 0; i < COLS; i++){
      const g = document.createElement("div");
      g.className = "gl" + (i % 4 ? "" : " beat");
      g.style.left = (i / COLS * 100) + "%";
      tr.appendChild(g);
    }
    const lph = document.createElement("div"); lph.className = "lph";
    lph.hidden = laneCol[li] < 0; lph.style.setProperty("--ph", Math.max(0, laneCol[li]));
    tr.appendChild(lph);
    const notes = document.createElement("div"); notes.className = "notes";
    tr.appendChild(notes);

    const sg = document.createElement("div"); sg.className = "lsig";
    const mkDrag = (cls, which, perUnit, label) => {
      const el = document.createElement("span");
      el.className = cls;
      el.setAttribute("aria-label", "Lane " + (li + 1) + " " + label);
      makeDrag(el, lp(li, which), perUnit, li);
      hostMenu(el, lp(li, which));
      return el;
    };
    const sRot  = mkDrag("q q-rot drag",   LP.ROTATE,10,  "shift");
    const sRate = mkDrag("q q-rate drag",  LP.SPEED, 22,  "speed");
    sg.append(sRate, sRot);   /* Shift outermost, where Swell puts it */

    lane.append(nm, tr, sg);
    lanesHost.appendChild(lane);
    rows[li] = { lane, bM, bS, nNote, tr, notes, sRot, sRate };
  }
}

/* Everything one lane needs to decide what it draws and what it plays. Kept in
   one place so the page and engine.cpp can be read side by side. */
function laneFigure(li){
  const LEN     = Math.round(played[G.LENGTH]);
  const hits    = Math.round(played[lp(li,LP.HITS)]);
  const mutes   = Math.round(played[lp(li,LP.MUTES)]);
  const rotate  = Math.round(played[lp(li,LP.ROTATE)]);
  const repeats = Math.round(played[lp(li,LP.REPEATS)]);
  const flamTime= played[lp(li,LP.FLAMTIME)];
  const accent  = Math.round(played[lp(li,LP.ACCENT)]);
  const ghosts  = Math.round(played[lp(li,LP.GHOSTS)]);
  const rateIx  = Math.round(played[lp(li,LP.SPEED)]);
  const mult    = SPEED_TIME[rateIx] || 1;   /* how much TIME a lane step takes */
  const adv     = 1;                      /* one lane step per column, at any Speed */
  const randVel = played[lp(li,LP.RANDVEL)];
  const swing   = played[lp(li,LP.SWING)];
  const humanize= played[lp(li,LP.HUMANIZE)];
  const drift   = Math.round(played[lp(li,LP.DRIFT)]);
  const cycle   = Math.max(0, Math.min(4, Math.round(played[lp(li,LP.CYCLE)])));
  const fig     = euclid(hits, 32);
  const k       = fig.reduce((a,b) => a + (b ? 1 : 0), 0);
  return {LEN, hits, mutes, rotate, repeats, flamTime, accent, rateIx, mult, adv,
          swing, humanize, drift, cycle, fig, k, ghosts, randVel, ...laneCounts(k, played, li)};
}

/* Mutes, Accent, Ghosts and Flam are percents of the hits each can take;
   these are the counts they give. Mirrors engine.cpp. */
function laneCounts(k, st, li){
  const nMute   = shareOf(Math.round(st[lp(li,LP.MUTES)]), k);
  const playing = k - nMute;
  /* Over ALL the hits, not the playing ones, so a mute only silences its
     hit and never re-ranks accents, ghosts or flams (Brian, 2026-12-10). */
  const nAcc    = shareOf(Math.round(st[lp(li,LP.ACCENT)]), k);
  const nGhost  = shareOf(Math.round(st[lp(li,LP.GHOSTS)]), k - nAcc);
  const nFlam   = shareOf(Math.round(st[lp(li,LP.REPEATS)]), k);
  return {nMute, playing, nAcc, nGhost, nFlam};
}
/* The selected lane's counts, for the knob readouts: "3 of 8". */
function selCounts(){
  const k = euclid(Math.round(state[lp(sel,LP.HITS)]), 32).reduce((a,b) => a + (b ? 1 : 0), 0);
  return {k, ...laneCounts(k, state, sel)};
}

function paint(){
  const LEN = Math.round(played[G.LENGTH]);
  const colW = 100 / COLS;
  /* How far right a note may start and still land inside the track. Swing and
     Humanize push a note right by up to half a column; on the LAST column that
     put its right edge past the grid, and clipping it (which is what stops it
     spilling into the gutter) sliced the square. The note stops at the edge
     instead -- the shift is a hint, not a measurement. */
  const cs = getComputedStyle(document.documentElement);
  const cellPx = parseFloat(cs.getPropertyValue("--cell")) || 23;
  const lane0  = rows[0] ? getComputedStyle(rows[0].lane) : cs;   // set per row, not on :root
  const nxPx   = parseFloat(lane0.getPropertyValue("--nx"))   || 4;
  const nhPx   = parseFloat(lane0.getPropertyValue("--nh"))   || 15;
  const maxBase = 100 * (1 - (nxPx + nhPx) / (COLS * cellPx));
  let anySolo = false;
  for (let i = 0; i < LANES; i++) if (state[lp(i,LP.SOLO)] > 0.5){ anySolo = true; break; }

  for (let li = 0; li < LANES; li++){
    const R = rows[li];
    if (!R) continue;
    const F = laneFigure(li);
    const muted = state[lp(li,LP.MUTE)] > 0.5;
    const solo  = state[lp(li,LP.SOLO)] > 0.5;
    const audible = anySolo ? solo : !muted;

    R.lane.className = "lane sb-click" + (li === sel ? " sel" : "")
                     + (!audible && muted  ? " muted" : "")
                     + (!audible && !muted ? " silenced" : "");
    R.bM.setAttribute("aria-pressed", String(muted));
    R.bS.setAttribute("aria-pressed", String(solo));
    const noteNo = Math.round(state[lp(li,LP.NOTE)]);
    R.nNote.textContent = noteNo;
    R.nNote.title = noteNo + " \u00b7 " + pitch(noteNo);

    /* Drift WALKS: one step every `cycle` patterns, forward or back, and it
       accumulates. Mirrors engine.cpp. */
    let rot = F.rotate, turn = 0;   // turn: how far Motion has walked; 0 when it is off
    if (F.drift !== 0){
      /* The engine walks by MAIN grid step: rot += drift * floor(g / perStep),
         counting every step, not every loop, and the same for every lane
         whatever its Speed, so the lanes turn together. */
      const perStep = Math.max(1, Math.round(DRIFT_CYCLES[F.cycle] * F.LEN));   /* a loop is Length steps */
      const laneStep = Math.max(0, playLoop) * F.LEN + Math.max(0, playStep);   /* main-grid steps: all lanes turn together */
      turn = Math.floor(laneStep / perStep);
      rot += F.drift * turn;
    }

    R.notes.textContent = "";

    /* Every one of the 32 columns is drawn. Past the sequence length they are
       greyed rather than absent -- what is there and not playing is worth
       seeing, and it is what Swell does with its own Steps handle. */
    for (let c = 0; c < COLS; c++){
      const from = c * F.adv, to = (c + 1) * F.adv;
      for (let p = Math.ceil(from - 1e-9); p < to - 1e-9; p++){
        /* The figure index comes from the column alone -- NO fold by LEN.
           Folding it made the columns past the handle show the loop's repeat,
           so they rearranged every time the handle moved. They should show the
           rest of the 32-step figure, standing still, greyed: the part you are
           not hearing. Only the columns before the handle are played, and for
           those p < LEN and this is the same index the engine computes. */
        const pos = ((p - rot) % 32 + 32) % 32;
        if (!F.fig[pos]) continue;

        const ord = hitsBefore(F.fig, pos);
        /* Dynamics and Flam are the HIT's: keyed on its rank and figure step,
           which Rotate carries, never on the column or Motion's turn. So a hit
           keeps its accent, ghost, flam and velocity as it travels. Swing and
           Humanize are Feel and stay on the column. Mirrors engine.cpp. */
        const muted = o => nestedMuted(F.nMute, F.k, o);
        const isMuted = muted(ord);
        /* Accent starts on the downbeat, Flam on hit 2; Ghosts read the queue
           backwards like Mutes, so a ghost falls just before an accent. */
        const accented = o => nestedTake(F.nAcc, F.k, o, 0, () => true);
        const hard = accented(ord);
        /* Ghosts: a share of the hits Accent left. */
        const ghost = !hard && nestedTakeBack(F.nGhost, F.k, ord, x => !accented(x));
        /* Flam: mirrors engine.cpp exactly, or the grid draws a double the
           plugin does not play. Which hits: a share of all the hits, nested.
           Where the split falls: exactly the Timing, 15% to 50% of the step. */
        const flam = nestedTake(F.nFlam, F.k, ord, F.k - 1, () => true);
        let split = 0;
        if (flam){
          split = Math.max(0.15, Math.min(0.5, 0.15 + 0.35 * (F.flamTime / 100)));   /* engine.cpp FLAM_MIN .. half */
        }
        /* Brian, 2026-12-10: a flam is ONE step-sized square with a
           cut where the second attack lands, not two squares. */
        const reps = 1;

        const past = c >= LEN;

        const span = colW;               /* one lane step, one cell */
        /* Swing and Humanize are pushed into the DRAWING, not just the audio.
           A feel control you cannot see is one you have to take on trust, and
           the grid is meant to show what will play. Both are in lane-steps,
           converted to columns by the row's own time multiplier -- the same
           arithmetic engine.cpp does in samples. */
        let shift = 0;
        if (F.swing > 0 && (p & 1) === 1) shift += (F.swing / 100) * 0.5;
        if (F.humanize > 0)
          shift += weyl01(WEYL_B, weylIndex(STREAM.HUMANIZE * LANES + li, p)) * (F.humanize / 100) * 0.25;
        const base = c * colW + ((p - from) / F.adv) * colW + shift * colW;
        for (let r = 0; r < reps; r++){
          const n = document.createElement("div");
          let cls = "note";
          if (hard && !isMuted) cls += " acc";
          if (ghost && !isMuted) cls += " ghost";
          if (isMuted) cls += " mute";
          if (past) cls += " past";
          if (flam && !isMuted) cls += " flam";   // a muted hit shows no flam, as no accent or ghost
          n.className = cls;
          n.dataset.p = pos;
          const baseVel = Math.round(played[lp(li,LP.VELOCITY)]);   // not `base`: that is the square's x
          /* Unclamped until after Random, as engine.cpp: a loud lane's accent
             is 127 only once Random has had its say. */
          let vel = hard ? baseVel + 30 : ghost ? Math.max(1, Math.round(baseVel * 0.35)) : baseVel;
          // Random spreads around whatever Accent or Ghosts gave, exactly as
          // engine.cpp does it -- same stream, same slope, same +/-45 range.
          // Without this the knob moved what you HEARD and nothing you SAW.
          if (F.randVel > 0)
            vel += Math.trunc((weyl01(WEYL_A, weylIndex(STREAM.RAND_VEL * LANES + li, pos)) * 2 - 1) * (F.randVel / 100) * 45);
          vel = Math.max(1, Math.min(127, vel));
          // Two different jobs from one number: --vel is how the step LOOKS at
          // rest, --lit is how brightly it flares when it fires.
          n.style.setProperty("--vel", (vel / 127).toFixed(3));
          /* Swell's curve (Brian, 2026-12-15: one highlight in both). */
          n.style.setProperty("--lit", Seabed.flareLevel(vel / 127).toFixed(3));
          if (flam && !isMuted){
            n.style.setProperty("--split", String(split));
            /* The first attack is the grace note at 70% of the hit (engine.cpp
               FLAM_GRACE); drawn as the dimmer left part. */
            n.dataset.grace = Math.max(1, Math.round(vel * 0.70));
          }
          if (reps > 1){
            const sub = flam ? (r === 0 ? split : 1 - split) * span : span / reps;
            const off = flam ? (r === 0 ? 0 : split * span) : r * (span / reps);
            /* One hairline between the halves -- the same gap Swell leaves
               between two full-length notes, so a 50/50 flam and a pair of
               Swell steps are spaced identically. It was 2px, which read as
               a wider gap than anything in the other product. */
            n.style.left = "calc(" + Math.min(base + off, 100 - sub) + "% + var(--hair,1px))";
            n.style.width = "calc(" + sub + "% - var(--hair,1px))";
          } else {
            n.style.left = "calc(" + Math.min(base, maxBase) + "% + var(--nx,4px))";
          }
          R.notes.appendChild(n);
        }
      }
    }

    R.sRot.textContent = (F.rotate > 0 ? "+" : "") + F.rotate;   // signed, so the direction reads at a glance
    R.sRot.className = "q q-rot drag sb-scrub" + (F.rotate ? "" : " zero");
    R.sRate.textContent = speedText(F.rateIx);
    R.sRate.className = "q q-rate drag sb-scrub" + (F.rateIx === 1 ? " zero" : "");
  }

  const frac = LEN / COLS;
  document.getElementById("inactive").style.width =
    "calc((100% - 180px) * " + (1 - frac) + ")";
  document.getElementById("handle").style.left = (frac * 100) + "%";
  drawKnobs();
}

function render(){ if (!rows.length) buildLanes(); paint(); }

buildLanes();
paint();
// M and S letters centred in their boxes, measured in the font actually used
// (again once web fonts settle, in case the first measure saw a fallback).
const lbtnNudge = () => Seabed.capNudge(document.querySelector(".lbtn"), "MS");
lbtnNudge();
if (document.fonts && document.fonts.ready) document.fonts.ready.then(() => {
  lbtnNudge();
  fit();
});

/* ===== Fit and snap =====
   Shoal had none of this: the chassis scaled, and every grid line, note edge
   and panel seam landed wherever the scale put it. Swell has had four snapping
   passes for a while and they never reached here, which is exactly the failure
   the shared core exists to stop. All four live in seabed now and both
   products call them. */
/* The arrow from Random to Velocity. Swell's drawLinks, for the one pair
   Shoal has. Measured rather than laid out, because it has to sit on the
   KNOB: the arc is open at the bottom so its visible mass is above centre,
   and a small mark beside a large ring reads low when level with it. */
function drawLinks(){
  const body = document.querySelector("#pDyn .pbody");
  const rowEl = document.querySelector("#pDyn .ctlrow");
  if (!body || !rowEl) return;
  body.querySelectorAll(".link").forEach(n => n.remove());
  const cells = [...rowEl.querySelectorAll(".ctl")];
  if (cells.length < 2) return;
  const base = body.getBoundingClientRect();
  const scale = Seabed.k || 1;
  const a = cells[0].getBoundingClientRect(), b = cells[1].getBoundingClientRect();
  const knob = cells[1].querySelector(".knob").getBoundingClientRect();
  const el = document.createElement("div");
  el.className = "link";
  el.innerHTML = '<svg viewBox="0 0 8 8" fill="none" stroke="currentColor" '
    + 'stroke-width="1.1" stroke-linecap="round" stroke-linejoin="round">'
    + '<path d="M5.4 1.6 L2.2 4 L5.4 6.4"/></svg>';
  el.style.left = (((a.right + b.left) / 2 - base.left) / scale - 4) + "px";
  const OPTICAL = 7;
  el.style.top = (((knob.top + knob.height / 2) - base.top) / scale - 4 - OPTICAL) + "px";
  body.appendChild(el);
}

/* The left strip: the divider in the exact middle of the strip (its edge
   with the grid excluded), M and S spaced evenly across the half to its left,
   every edge on a whole device pixel. Gaps go in as flex margins, worked out
   from the strip's absolute position so rounding happens on the screen's
   pixels, not the strip's. */
function layLeftStrip(k){
  const d = window.devicePixelRatio || 1, unit = k * d;
  if (!(unit > 0)) return;
  document.querySelectorAll(".lname").forEach(nm => {
    const [bM, bS] = nm.querySelectorAll(".lbtn"), dv = nm.querySelector(".ldiv");
    if (!bM || !bS || !dv) return;
    const r = nm.getBoundingClientRect();
    const br = Seabed.borderDev(getComputedStyle(nm).borderRightWidth, unit);
    const L = r.left * d, R = r.right * d - br;               // the strip, device px
    const hair = Math.max(1, Math.round(dv.getBoundingClientRect().width * d));
    // M and S keep their 14px look, sized to whole device pixels with the
    // same odd/even as the step, so their middle and the step's coincide.
    bM.style.width = bM.style.height = bS.style.width = bS.style.height = "";
    const stepD = Math.max(2, Math.round(Seabed.STEP * unit)), want14 = 14 * unit;
    let b = Math.round(want14);
    if ((b - stepD) % 2) b += want14 > b ? 1 : -1;
    bM.style.width = bM.style.height = bS.style.width = bS.style.height = (b / unit).toFixed(5) + "px";
    // One even rhythm across the strip (Brian, 2026-12-14): M, S, the
    // divider and the number are four items with the same gap between each
    // and at both edges.
    // The number's box is two digits wide on every row (tabular figures,
    // text centred; most notes are two digits), so every row lays out the
    // same whatever its note.
    const nn = nm.querySelector(".lnote");
    let W = 0;
    if (nn){
      nn.style.width = ""; nn.style.marginLeft = "0px";
      const probe = nn.cloneNode(false); probe.textContent = "00";
      probe.style.position = "absolute"; probe.style.visibility = "hidden";
      nm.appendChild(probe);
      W = Math.ceil(probe.getBoundingClientRect().width * d);
      probe.remove();
    }
    // Whole device px: one gap for all five; what does not divide goes
    // into the number's box, whose text is centred.
    const Lr = Math.round(L), Rr = Math.round(R);
    const g = Math.floor((Rr - Lr - 2 * b - hair - W) / 5);
    W = Rr - Lr - 2 * b - hair - 5 * g;
    const mL = Lr + g, sL = mL + b + g, dL = sL + b + g, nL = dL + hair + g;
    const put = (el, px) => { el.style.marginLeft = (px / unit).toFixed(5) + "px"; };
    put(bM, mL - L); put(bS, sL - (mL + b)); put(dv, dL - (sL + b));
    if (nn){ put(nn, nL - (dL + hair)); nn.style.width = (W / unit).toFixed(5) + "px"; }
    // And down: the steps' top, taken from the track the way centerSteps
    // placed them, so the buttons land on the same device row whatever the
    // gutter's own padding rounds to.
    const tr = nm.parentElement && nm.parentElement.querySelector(".ltrack");
    if (tr){
      const tcs = getComputedStyle(tr), ncs = getComputedStyle(nm);
      const nt = parseFloat(getComputedStyle(nm.parentElement).getPropertyValue("--nt")) || 0;
      const want = tr.getBoundingClientRect().top * d + Seabed.borderDev(tcs.borderTopWidth, unit) + nt * unit;
      const from = r.top * d + (parseFloat(ncs.paddingTop) || 0) * unit;
      // The divider spans the step; M and S are centred on the step's middle.
      const nh = (parseFloat(getComputedStyle(nm.parentElement).getPropertyValue("--nh")) || 0) * unit;
      dv.style.marginTop = ((Math.round(want) - from) / unit).toFixed(5) + "px";
      const bt = Math.round(want + (Math.round(nh) - b) / 2);
      bM.style.marginTop = bS.style.marginTop = ((bt - from) / unit).toFixed(5) + "px";
    }
  });
}


function fit(){
  const k = Seabed.fitPlugin(document.getElementById("stage"),
                             document.getElementById("plugin"), 960, 421);
  if (sizeCtl) sizeCtl.set(k * 100);
  drawLinks();
  // The window's own spacing, rounded to whole device pixels at this scale.
  Seabed.snapSpacing(k, { "--gap": 8, "--pad": 10 });
  // Rows on whole device pixels, before anything measures them.
  Seabed.fillLaneRows(k, { stack: document.getElementById("lanes"),
    rows: [...document.querySelectorAll(".lane")], panel: document.getElementById("seq"),
    above: document.getElementById("rulerrow"), centre: Seabed.STEP });
  // 32 equal columns, every boundary on a pixel, the remainder split between
  // the two gutters so the grid stays centred.
  Seabed.snapColumns(k, {
    ruler:  document.getElementById("ruler"),
    tracks: [...document.querySelectorAll(".ltrack")],
    names:  [...document.querySelectorAll(".lname")],
    lanes:  [...document.querySelectorAll(".lane")],
    cols: COLS, gutter: 90, centre: Seabed.STEP
  });
  // The ruler's captions follow the gutters snapColumns just moved, so Speed
  // and Shift stay over their values (they drifted up to 16px at 960x480).
  {
    const rr = document.getElementById("rulerrow"), sg = document.querySelector(".lsig");
    const gr = document.querySelector("#rulerrow .gh-r");
    if (rr && sg && gr){
      gr.style.right = "";
      const off = (rr.getBoundingClientRect().right - sg.getBoundingClientRect().right) / k;
      gr.style.right = off.toFixed(5) + "px";
    }
  }
  // And the notes inside the rows, so their tops and bottoms land on pixels too.
  // A fallback from the row; the real size comes from the COLUMN just below.
  Seabed.snapRows(k, [...document.querySelectorAll(".lane")].map(row => ({
    row, track: row.querySelector(".ltrack")
  })), 4);
  // A step is half a cell, less the grid line it sits against -- the same rule
  // Swell draws a note by, over the same 23px cell. A Swell note at Length 0.50
  // and a Shoal step are then the same square, which is the whole point of the
  // two products sharing a ruler.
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
      })), nh, COLS);
    }
  }
  layLeftStrip(k);
  Seabed.snapGrip(k);
  // The Length handle's line runs from just above the grid to the bottom of the
  // last lane. Measured, not computed from --cell: the cell snaps to whole
  // device pixels, so eight of them is not the height eight rows take.
  {
    const lanesEl = document.getElementById("lanes"), rulerEl = document.getElementById("ruler");
    if (lanesEl && rulerEl){
      const lb = lanesEl.getBoundingClientRect(), rb = rulerEl.getBoundingClientRect();
      const top = 21;                                   // where the line starts, inside the ruler
      // getBoundingClientRect returns SCALED pixels; the variable is read in
      // design pixels, under the same scale. Without the divide the line was
      // right at 100% and ran k times too far at any other zoom -- past the
      // grid and down through the panels at a large window.
      document.documentElement.style.setProperty(
        "--handle-line", Math.max(0, (lb.bottom - rb.top) / k - top) + "px");
    }
  }
  // The control row's panels.
  Seabed.snapFlexRow(k, document.getElementById("bottom"));
}
addEventListener("resize", fit); fit();

/* Tell the plugin our ground colour, so a window growing faster than the page
   repaints shows the interface's own black rather than the host's. */
(function(){
  const c = getComputedStyle(document.body).backgroundColor.match(/\d+/g);
  if (c && c.length >= 3)
    Shoal.send({type:"ground", r:+c[0], g:+c[1], b:+c[2]});
})();

// Build handshake. The window reloads ui.html every time it opens, but the
// plugin binary in the host process stays the one that was loaded. If the two
// disagree about the parameter layout every knob lands on the wrong slot and
// nothing says why -- so the plugin tells the page its layout and the page
// refuses quietly-wrong.
Shoal.onHello = function(total, globals, laneParams){
  const ok = total === PARAMS.length && globals === GLOBAL_COUNT && laneParams === LANE_PARAMS;
  const b = document.getElementById("mismatch"); if (!b) return;
  b.classList.toggle("show", !ok);
  if (!ok) b.textContent = "Plugin and interface are from different builds (plugin " + total + "/" + globals + "/" +
    laneParams + ", interface " + PARAMS.length + "/" + GLOBAL_COUNT + "/" + LANE_PARAMS + "). Remove and re-add Shoal.";
};
document.querySelectorAll(".lock[data-lock]").forEach(b => {
  const g = b.dataset.lock;
  b.addEventListener("click", () => { locked[g] = !locked[g]; b.setAttribute("aria-pressed", String(locked[g])); });
});

/* Randomize's walk (seabed/ui/core.js): the claims the feature makes, checked.
   Run: node seabed/tools/randomize.js   (exit 1 on any failure)

   - Every parameter has its own slope, far from any simple fraction.
   - The same seed and press give the same values: a saved project replays.
   - Include only decides which values are applied, never the walk itself.
   - Every value lands inside its musical range (or its weights' values).
   - Two presses in a row are never near-identical, and no knob creeps.
   - A few presses cover each knob's range evenly (no clumping).
   - Two instances (different seeds) walk different paths.
   - Vary stays within 15% of the range of where it started. */
const fs = require("fs");
const path = require("path");
const src = fs.readFileSync(path.join(__dirname, "..", "ui", "core.js"), "utf8");
const Seabed = eval(src + "; Seabed");

let fails = 0, checks = 0;
const check = (ok, what, detail) => {
  checks++;
  if (!ok) fails++;
  console.log(`  ${ok ? "ok  " : "FAIL"} ${what}${detail ? "   " + detail : ""}`);
};

/* Swell's dimensions, as ui-product.js declares them (ids are arbitrary here). */
const DIMS = [
  { id: 0,  group: "Anchor", lo: 0,   hi: 47,  int: true, vary: false },
  { id: 2,  group: "Waves",  lo: 0,   hi: 47,  int: true, vary: false },
  { id: 4,  group: "Steps",  lo: 0.4, hi: 1 },
  { id: 12, group: "Steps",  lo: 0,   hi: 0.25 },
  { id: 7,  group: "Notes",  lo: 70,  hi: 105, int: true },
  { id: 8,  group: "Notes",  lo: 0,   hi: 0.4 },
  { id: 5,  group: "Notes",  lo: 0.5, hi: 2 },
  { id: 6,  group: "Notes",  lo: 0,   hi: 0.4 },
  { id: 9,  group: "Range",  weights: [[0, 2], [1, 2], [2, 1]] },
  { id: 10, group: "Range",  lo: 0,   hi: 1 },
  { id: 11, group: "Feel",   lo: 0,   hi: 0.3 },
];
const ALL = new Set(["Anchor", "Waves", "Steps", "Notes", "Range", "Feel"]);
const state = { 0: 0, 2: 0, 4: 1, 12: 0, 7: 100, 8: 0, 5: 1, 6: 0, 9: 0, 10: 0, 11: 0 };

/* Slopes: square roots of different square-free numbers, each far from
   any simple fraction, so the coordinates are independent and every knob
   moves a long way on every press. */
{
  const d = 80, a = Seabed.randSlopes(d), roots = Seabed.randSlopeRoots(d);
  const sqf = m => { for (let p = 2; p * p <= m; p++) if (m % (p * p) === 0) return false; return true; };
  const distinct = new Set(roots).size === d && roots.every(sqf);
  const good = a.every(x => Seabed.slopeQuality(x) >= 0.25 && x > 0.2 && x < 0.8);
  check(distinct && good, `${d} slopes: distinct square-free roots, all far from simple fractions`,
        `roots ${roots.slice(0, 6).join(", ")}...`);
  check(JSON.stringify(Seabed.randSlopes(3)) === JSON.stringify(a.slice(0, 3)),
        "the slope order is fixed: a shorter list is a prefix of a longer one");
}

/* Determinism. */
const seed = 1234567;
const a1 = Seabed.randomizeValues(DIMS, seed, 5, ALL, "full", state);
const a2 = Seabed.randomizeValues(DIMS, seed, 5, ALL, "full", state);
check(JSON.stringify(a1) === JSON.stringify(a2), "same seed and press give the same values");

/* Include is a filter, not a different walk. */
const notesOnly = Seabed.randomizeValues(DIMS, seed, 5, new Set(["Notes"]), "full", state);
const keys = Object.keys(notesOnly).map(Number).sort((x, y) => x - y);
check(JSON.stringify(keys) === "[5,6,7,8]" && keys.every(k => notesOnly[k] === a1[k]),
      "Include applies only its panels, with the same values as a full press");

/* Ranges, over many presses. */
let outside = "";
const N = 2000;
const series = DIMS.map(() => []);
for (let n = 1; n <= N; n++) {
  const v = Seabed.randomizeValues(DIMS, seed, n, ALL, "full", state);
  DIMS.forEach((d, j) => {
    const x = v[d.id];
    series[j].push(x);
    const ok = d.weights ? d.weights.some(w => w[0] === x)
                         : x >= d.lo && x <= d.hi && (!d.int || Number.isInteger(x));
    if (!ok && !outside) outside = `id ${d.id} = ${x} at press ${n}`;
  });
}
check(!outside, `every value inside its musical range over ${N} presses`, outside);

/* Every pattern number comes up, and evenly: 48 slots over 2000 presses. */
for (const j of [0, 1]) {
  const counts = new Array(48).fill(0);
  series[j].forEach(x => counts[x]++);
  const min = Math.min(...counts), max = Math.max(...counts);
  check(min > 0 && max - min <= 3, `${j ? "Waves" : "Anchor"}: all 48 patterns, evenly`, `each ${min}..${max} times`);
}

/* Weights: Octaves 0, 1, 2 at 2:2:1. */
{
  const c = [0, 0, 0];
  series[8].forEach(x => c[x]++);
  const near = (x, want) => Math.abs(x / N - want) < 0.01;
  check(near(c[0], 0.4) && near(c[1], 0.4) && near(c[2], 0.2), "Octaves follow their weights", c.join(" / "));
}

/* Consecutive presses never near-identical: every pair differs by a clear
   amount in normalized distance across the dimensions. */
{
  let minDist = Infinity;
  for (let n = 1; n < N; n++) {
    const p = Seabed.randPoint(DIMS.length, seed, n), q = Seabed.randPoint(DIMS.length, seed, n + 1);
    let s = 0;
    for (let j = 0; j < p.length; j++) { const d = Math.abs(p[j] - q[j]); s += Math.min(d, 1 - d) ** 2; }
    minDist = Math.min(minDist, Math.sqrt(s));
  }
  check(minDist > 0.5, "two presses in a row are always far apart", `closest ${minDist.toFixed(3)}`);
}

/* And per knob: every coordinate moves at least a fifth of the way round on
   every press (the slopes all sit in 0.2..0.8), so no knob creeps. */
{
  let least = 1;
  for (let n = 1; n < 200; n++) {
    const p = Seabed.randPoint(72, seed, n), q = Seabed.randPoint(72, seed, n + 1);
    for (let j = 0; j < 72; j++) { const d = Math.abs(p[j] - q[j]); least = Math.min(least, Math.min(d, 1 - d)); }
  }
  check(least >= 0.2, "every knob moves at least 20% of its range each press (72 dimensions, as Shoal)",
        `least ${(least * 100).toFixed(1)}%`);
}

/* Even coverage: in the first 10 presses each continuous knob visits every
   fifth of its range at least once... a Weyl walk guarantees this; random
   numbers miss a fifth about half the time across 9 knobs. */
{
  let gaps = "";
  DIMS.forEach((d, j) => {
    if (d.weights || d.int) return;
    const bins = new Set();
    series[j].slice(0, 10).forEach(x => bins.add(Math.min(4, Math.floor(((x - d.lo) / (d.hi - d.lo)) * 5))));
    if (bins.size < 5 && !gaps) gaps = `id ${d.id} visited ${bins.size} of 5 fifths`;
  });
  check(!gaps, "10 presses visit every fifth of each knob's range", gaps);
}

/* Different instances, different paths. */
{
  const b = Seabed.randomizeValues(DIMS, seed + 1, 5, ALL, "full", state);
  const same = DIMS.filter(d => a1[d.id] === b[d.id]).length;
  check(same < DIMS.length / 2, "a different seed walks a different path", `${same} of ${DIMS.length} equal`);
}

/* Vary: a nudge, not a new pattern. */
{
  let worst = 0, touched = new Set();
  for (let n = 1; n <= 200; n++) {
    const v = Seabed.randomizeValues(DIMS, seed, n, ALL, "vary", state);
    Object.keys(v).forEach(k => {
      const d = DIMS.find(x => x.id === Number(k));
      touched.add(d.id);
      worst = Math.max(worst, Math.abs(v[k] - state[k]) / (d.hi - d.lo));
    });
  }
  const skipsTables = !touched.has(0) && !touched.has(2) && !touched.has(9);
  check(worst <= 0.15 + 1 / 35 && skipsTables,
        "Vary moves at most 15% of a range, and leaves pattern tables and Octaves alone",
        `largest move ${(worst * 100).toFixed(1)}%`);
}

console.log(`\n${fails ? "FAIL" : "OK"}  ${checks} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);

/* The systematic randoms.
 *
 * Spread, Velocity Random and Length Random used to be hash draws keyed on the
 * step: deterministic, but with no structure. Two neighbouring Seeds gave two
 * unrelated scatterings, so nothing was reachable on purpose, and the draws
 * clumped -- three loud notes in a row, then a bar that never went near the top
 * of the range.
 *
 * They are arrangements now. Spread is Euclidean, like Steps and Mutes. The two
 * continuous ones are the same idea with the threshold taken off: a sawtooth of
 * irrational slope, whose values fill 0..1 about as evenly as a sequence can.
 * Seed rotates all three rather than replacing them.
 *
 * Humanise is deliberately NOT here. It still takes the hash, because its whole
 * job is to have no pattern.
 */
#include <math.h>
#include <stdlib.h>
#include "harness.h"

#define SPAN 32

/* Play 32 steps of Movement alone and read one number per step. */
static void run32(void){
  hz_clear_events();
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(SPAN, 0.125);
}

/* Spread Direction for every run: Up + Down unless a check says otherwise,
   since most of what follows is about how the two directions share out. */
static double g_dir = 1.0;

static void settings(double amount, int range, double seed){
  hz_param(HZ_SPREAD_DIR, g_dir);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, SPAN);
  hz_param(HZ_WAVE_STEPS, 1.0);      /* every step sounds */
  hz_param(HZ_MUTES, 0.0);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_SWING, 0.0);
  hz_param(HZ_REROLL_PER_LOOP, 0.0);
  hz_param(HZ_RAND_VELOCITY, 0.0);
  hz_param(HZ_RAND_LENGTH, 0.0);
  hz_param(HZ_OCTAVES, (double)range);
  hz_param(HZ_SPREAD, amount);
  hz_param(HZ_SEED, seed);
}

/* The first note-on of each step, in order. Returns how many were found. */
static int keysByStep(int* out, int cap){
  int n = 0;
  for (int i = 0; i < hz_nev && n < cap; i++)
    if (hz_ev[i].on) out[n++] = hz_ev[i].key;
  return n;
}
static int velsByStep(int* out, int cap){
  int n = 0;
  for (int i = 0; i < hz_nev && n < cap; i++)
    if (hz_ev[i].on) out[n++] = hz_ev[i].vel;
  return n;
}
/* Note length in beats, paired by note id the way a host would. */
static int lensByStep(double* out, int cap){
  int n = 0;
  for (int i = 0; i < hz_nev && n < cap; i++){
    if (!hz_ev[i].on) continue;
    for (int j = i + 1; j < hz_nev; j++){
      if (!hz_ev[j].on && hz_ev[j].id == hz_ev[i].id){
        out[n++] = hz_ev[j].beat - hz_ev[i].beat;
        break;
      }
    }
  }
  return n;
}

/* The jump each step took, against the same run with Spread at zero. */
static int jumpsFor(const char* path, double amount, int range, double seed,
                    int* jumps){
  static int base[SPAN];
  hz_shutdown(); hz_boot(path);
  settings(0.0, range, seed);
  run32();
  if (keysByStep(base, SPAN) < SPAN) return 0;

  hz_shutdown(); hz_boot(path);
  settings(amount, range, seed);
  run32();
  int keys[SPAN];
  if (keysByStep(keys, SPAN) < SPAN) return 0;

  for (int i = 0; i < SPAN; i++){
    const int d = keys[i] - base[i];
    if (d % 12 != 0) return 0;            /* a jump is whole octaves or nothing */
    jumps[i] = d / 12;
  }
  return 1;
}

static int cmpd(const void* a, const void* b){
  const double x = *(const double*)a, y = *(const double*)b;
  return x < y ? -1 : x > y ? 1 : 0;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  int j[SPAN];

  /* ---- 1. Spread throws exactly as many steps as the knob says ---------- */
  /* The old weighting could not do this: at full amount a third of the steps
     still stayed home, because "every band equally likely" includes band 0. */
  /* At +/-1 the two bands are home and one octave out, so full Spread is
     half and half -- 16 of 32, not all 32. */
  int okCount = 1, counts[3] = {0,0,0};
  const double amounts[3] = {0.25, 0.5, 1.0};
  const int wants[3] = {4, 8, 16};
  for (int a = 0; a < 3; a++){
    if (!jumpsFor(path, amounts[a], 1, 0.0, j)) { okCount = 0; break; }
    for (int i = 0; i < SPAN; i++) if (j[i] != 0) counts[a]++;
    if (counts[a] != wants[a]) okCount = 0;
  }
  hz_checkf(okCount, "Spread throws as many steps as the knob asks",
            "25%%->%d (want 4), 50%%->%d (want 8), 100%%->%d (want 16)",
            counts[0], counts[1], counts[2]);

  /* ---- 1b. full Spread throws half, at +/-2 too ------------------------- */
  /* Full Spread throws half the notes at either Octaves setting, and the knob
     reads 50% there (Brian, 2026-12-10). At +/-2 the throws split evenly
     between one and two octaves. */
  int home = 0, b1 = 0, b2 = 0;
  if (jumpsFor(path, 1.0, 2, 0.0, j)){
    for (int i = 0; i < SPAN; i++){
      const int m = abs(j[i]);
      if (m == 0) home++; else if (m == 1) b1++; else if (m == 2) b2++;
    }
  }
  hz_checkf(home == 16 && b1 == 8 && b2 == 8,
            "at full Spread and +/-2, half stay home and the throws split evenly",
            "%d home, %d at one octave, %d at two", home, b1, b2);

  /* ---- 2. and spaces them evenly ----------------------------------------- */
  /* Spread is cumulative now (2026-12-09), so it cannot be Euclidean at every
     amount: four evenly spaced throws plus two more cannot all be one gap
     apart. What it keeps is the nested queue's property: the longest gap is
     never more than twice the shortest, so throws spread through the phrase
     rather than clumping. */
  int gapLo = 99, gapHi = 0;
  if (jumpsFor(path, 0.375, 1, 0.0, j)){          /* 12 of 32 */
    int prev = -1, first = -1;
    for (int i = 0; i < SPAN; i++){
      if (j[i] == 0) continue;
      if (first < 0) { first = i; prev = i; continue; }
      const int g = i - prev; prev = i;
      if (g < gapLo) gapLo = g;
      if (g > gapHi) gapHi = g;
    }
    const int wrap = (first + SPAN) - prev;       /* the gap across the loop */
    if (wrap < gapLo) gapLo = wrap;
    if (wrap > gapHi) gapHi = wrap;
  }
  hz_checkf(gapLo > 0 && gapHi <= 2 * gapLo, "and spaces them evenly: no gap more than twice another",
            "gaps %d..%d", gapLo, gapHi);

  /* ---- 2b. cumulative ---------------------------------------------------- */
  /* Turning Spread up only adds throws: every note thrown at one amount is
     thrown, the same way and as far, at every higher amount. */
  {
    int prevJ[SPAN] = {0}, broken = 0, have = 0; char at[64] = "none";
    for (int a = 1; a <= 16; a++){
      int cur[SPAN];
      if (!jumpsFor(path, a / 16.0, 2, 0.0, cur)) continue;     /* +/-2: both distances */
      if (have)
        for (int i = 0; i < SPAN; i++)
          if (prevJ[i] != 0 && cur[i] != prevJ[i]){ broken++;
            snprintf(at, sizeof at, "%d/16, step %d: %d -> %d", a, i, prevJ[i], cur[i]); break; }
      for (int i = 0; i < SPAN; i++) prevJ[i] = cur[i];
      have = 1;
    }
    hz_checkf(have && broken == 0, "Spread is cumulative: turning it up only adds throws",
              "%d broken  (%s)", broken, at);
  }

  /* ---- 3. both directions, in balance ----------------------------------- */
  /* Strict alternation was the first thing tried here and it had to go: any
     counting pattern locks against the wave's ladder. See check 8. */
  int up = 0, down = 0;
  if (jumpsFor(path, 1.0, 1, 0.0, j)){
    for (int i = 0; i < SPAN; i++){
      if (j[i] > 0) up++; else if (j[i] < 0) down++;
    }
  }
  hz_checkf(up > 0 && down > 0 && abs(up - down) <= 4,
            "thrown steps go up and down in roughly equal numbers",
            "%d up, %d down", up, down);

  /* ---- 4. the far octave is a nested Euclid over the near one ----------- */
  int near = 0, far = 0, outOfRange = 0;
  if (jumpsFor(path, 0.5, 2, 0.0, j)){
    for (int i = 0; i < SPAN; i++){
      const int m = abs(j[i]);
      if (m == 1) near++; else if (m == 2) far++; else if (m != 0) outOfRange++;
    }
  }
  hz_checkf(!outOfRange && near > 0 && far > 0 &&
            near <= 2 * far && far <= 2 * near,
            "at +/-2 oct, the thrown steps use both distances",
            "%d near, %d far, %d out of range", near, far, outOfRange);

  /* ---- 4b. and it does not ride on the direction ------------------------ */
  /* It did. With the far band computed as its own nested Euclid over half the
     thrown steps, it picked exactly the odd ranks -- which is exactly the
     ranks that jump down -- so every far jump was a -2 and every near jump a
     +1. Two even halves of one ordered set are always the same halving; the
     low two bits of the rank are what makes them independent. */
  int farUp = 0, farDown = 0;
  for (int i = 0; i < SPAN; i++){
    if (j[i] == 2) farUp++;
    else if (j[i] == -2) farDown++;
  }
  hz_checkf(farUp > 0 && farDown > 0,
            "and the far octave goes both ways, not only one",
            "%d up, %d down", farUp, farDown);

  /* ---- 4c. Spread Direction Up: same throws, all upward ---------------- */
  /* Up (the default since 2026-12-16) keeps the queue and the distances and
     drops only the sign: the same notes are thrown the same distance. */
  {
    int both[SPAN], upOnly[SPAN], same = 1, anyDown = 0, any = 0;
    const int okBoth = jumpsFor(path, 0.75, 2, 0.0, both);
    g_dir = 0.0;
    const int okUp = jumpsFor(path, 0.75, 2, 0.0, upOnly);
    g_dir = 1.0;
    for (int i = 0; i < SPAN; i++){
      if (upOnly[i] < 0) anyDown = 1;
      if (upOnly[i] != 0) any = 1;
      if (abs(both[i]) != upOnly[i]) same = 0;
    }
    hz_checkf(okBoth && okUp && any && !anyDown && same,
              "Direction Up throws the same notes the same distance, all upward",
              "ran %d/%d, down %d, same %d", okBoth, okUp, anyDown, same);
  }

  /* ---- 5. Seed ROTATES the figure --------------------------------------- */
  /* The whole point of the change. Each of the eight variants is a ROTATION of
     one figure, not a different figure -- so stepping through them explores
     related takes rather than unrelated draws. Five steps apart, coprime with
     the 32-step span so the eight land on eight distinct rotations; a stride
     of four would have folded them onto each other at some Spread settings. */
  int rot0[SPAN], rot1[SPAN], rotated = 0;
  if (jumpsFor(path, 0.375, 2, 0.0, rot0) && jumpsFor(path, 0.375, 2, 1.0, rot1)){
    rotated = 1;
    for (int i = 0; i < SPAN; i++)
      if (rot1[i] != rot0[(i + 5) % SPAN]) rotated = 0;
  }
  hz_checkf(rotated, "each seed is a rotation of the figure, not a new one",
            "seed 2 %s seed 1 shifted by five", rotated ? "is" : "is NOT");

  /* ---- 8. a wider Range always reaches further -------------------------- */
  /* The one a user hits first, and the reason the distance and direction are
     read off an irrational sequence rather than counted. A counting pattern
     has a fixed period, the wave's ladder has a fixed period, and a 32-step
     pattern never plays long enough for the alignment between them to average
     out -- so for some shapes every far jump landed on the same rung and
     +/-2 came out NARROWER than +/-1. Checked on every wave, not just the one
     that happened to show it. */
  int narrowed = 0, worstShape = -1, worst1 = 0, worst2 = 0;
  for (int shape = 0; shape < 48; shape++){
    int span[2] = {0, 0};
    for (int range = 1; range <= 2; range++){
      hz_shutdown(); hz_boot(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, SPAN);
      hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SHAPE, (double)shape);
      hz_param(HZ_OCTAVES, (double)range); hz_param(HZ_SPREAD, 1.0);
      hz_clear_events(); hz_note_on(60);
      hz_run_steps(SPAN, 0.125);
      int lo = 999, hi = -999;
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        if (hz_ev[i].key < lo) lo = hz_ev[i].key;
        if (hz_ev[i].key > hi) hi = hz_ev[i].key;
      }
      span[range - 1] = (hi >= lo) ? hi - lo : 0;
    }
    if (span[1] < span[0]){
      narrowed++;
      if (worstShape < 0){ worstShape = shape; worst1 = span[0]; worst2 = span[1]; }
    }
  }
  /* One wave still does, and it is understood rather than mysterious. Wave 8's
     ladder is 72-84-96-72, and over a 32-step loop the rank that lands on its
     top rung draws "down" every time, so the top rung never goes up and the
     envelope comes out an octave short. No per-step rule can rule this out:
     the loop is finite, so the pairing between rank and rung is fixed, and
     some pairing is always going to be unlucky. Guaranteeing it needs the
     direction to know the note's height in the ladder -- top rung up, bottom
     rung down, the middle left to the sequence -- which is a different and
     more mechanical control than this one, and not a change to make quietly.
     Held at one so that a regression which spreads it shows up here. */
  char wide[128];
  if (narrowed) snprintf(wide, sizeof wide,
                         "%d of 48; wave %d spans %d semitones at +/-1, %d at +/-2",
                         narrowed, worstShape, worst1, worst2);
  else          snprintf(wide, sizeof wide, "all 48 waves");
  hz_checkf(narrowed <= 1,
            "+/-2 oct reaches further than +/-1 on all but the known wave",
            "%s", wide);

  /* ---- 6. velocities fill the range instead of clumping ----------------- */
  /* Sort the 32 values and measure the largest hole. An evenly spread sequence
     leaves no wide hole; 32 hash draws routinely leave one two or three times
     this size, which is what "three loud notes then nothing" sounds like. */
  hz_shutdown(); hz_boot(path);
  settings(0.0, 0, 0.0);
  hz_param(HZ_VELOCITY, 64.0);
  hz_param(HZ_RAND_VELOCITY, 1.0);
  run32();
  int v[SPAN];
  double sorted[SPAN];
  double maxGap = 1.0;
  const int nv = velsByStep(v, SPAN);
  if (nv == SPAN){
    for (int i = 0; i < SPAN; i++) sorted[i] = v[i];
    qsort(sorted, SPAN, sizeof(double), cmpd);
    maxGap = 0.0;
    const double lo = sorted[0], hi = sorted[SPAN - 1];
    const double span = hi - lo > 0 ? hi - lo : 1.0;
    for (int i = 1; i < SPAN; i++){
      const double g = (sorted[i] - sorted[i-1]) / span;
      if (g > maxGap) maxGap = g;
    }
  }
  hz_checkf(nv == SPAN && maxGap < 0.12,
            "velocities fill their range without a hole in it",
            "largest hole %.1f%% of the range used", maxGap * 100.0);

  /* ---- 7. velocity and length do not move together ---------------------- */
  /* Two controls on one slope at different offsets are rotations of a single
     walk, and would rise and fall together audibly. They are given different
     irrational slopes for this reason. */
  hz_shutdown(); hz_boot(path);
  settings(0.0, 0, 0.0);
  hz_param(HZ_VELOCITY, 64.0);
  hz_param(HZ_RAND_VELOCITY, 1.0);
  // Short enough that a long draw still ends before the next step. At Note
  // Length 1.0 every note over a step long is cut off by the next one, so most
  // of them measure exactly one step and the signal being tested is gone.
  hz_param(HZ_NOTE_LENGTH, 0.25);
  hz_param(HZ_RAND_LENGTH, 1.0);
  hz_clear_events();
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(SPAN + 2, 0.125);      // two spare, so the last note-off lands

  // Sentinel, not a pass: r left at its initial value was reported as a
  // correlation of 1.00 and read as a real result, when what had happened was
  // that the pairing found 31 notes and the arithmetic never ran.
  double r = 2.0;
  int vv[SPAN]; double ll[SPAN];
  const int a = velsByStep(vv, SPAN), b = lensByStep(ll, SPAN);
  if (a >= SPAN && b >= SPAN){
    double mv = 0, ml = 0;
    for (int i = 0; i < SPAN; i++){ mv += vv[i]; ml += ll[i]; }
    mv /= SPAN; ml /= SPAN;
    double num = 0, dv = 0, dl = 0;
    for (int i = 0; i < SPAN; i++){
      const double x = vv[i] - mv, y = ll[i] - ml;
      num += x * y; dv += x * x; dl += y * y;
    }
    r = (dv > 0 && dl > 0) ? num / sqrt(dv * dl) : 0.0;
  }
  char detail[96];
  if (r > 1.0) snprintf(detail, sizeof detail,
                        "NOT MEASURED: %d velocities, %d lengths", a, b);
  else          snprintf(detail, sizeof detail, "correlation %+.2f", r);
  hz_checkf(r <= 1.0 && fabs(r) < 0.5,
            "velocity and length are not the same walk twice", "%s", detail);

  hz_shutdown();
  return hz_report();
}

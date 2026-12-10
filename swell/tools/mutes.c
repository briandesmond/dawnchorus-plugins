/* Steps and Mutes: one decision about which of the wave's steps sound.
 *
 * Steps lays down k hits, spread Euclidean over the 32-column grid. Mutes then
 * drops m of THOSE hits, spread Euclidean over the hits themselves. Both are
 * arithmetic; neither consults the seed.
 *
 * The properties worth pinning down are the ones that make it a musical control
 * rather than a thinning knob: the holes are evenly spaced, the downbeat is not
 * the first thing to go, the voice is never silenced outright, the Anchor is
 * never touched, and the whole figure travels with Rotate.
 */
#include <math.h>
#include <stdlib.h>
#include "harness.h"

#define COLS 32
static const double R = 0.125;

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* Which of the 32 columns the wave sounded on. Wave alone, so nothing else can
   put a note in a column. Returns the count. */
static int sounded(const char* path, double steps, double mutes, int rotate,
                   int* grid){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, COLS);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_MOTION_ROTATE, rotate ? 1.0 : 0.0);
  hz_param(HZ_WAVE_STEPS, steps);
  hz_param(HZ_MUTES, mutes);
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(COLS, R);

  for (int c = 0; c < COLS; c++) grid[c] = 0;
  const double sps = hz_sps(R);
  int n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    if (st >= 0 && st < COLS && !grid[st]){ grid[st] = 1; n++; }
  }
  return n;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  int g[COLS], g2[COLS];

  /* ---- 1. the holes are evenly spaced ----------------------------------- */
  /* With Steps at full every column is a hit, so a muted column IS a muted hit
     and the spacing is directly readable. Mutes is NESTED (seabed::nestedPlace), so
     no gap between holes is more than twice another. */
  {
    int ragged = 0; char worst[64] = "none";
    for (int m = 1; m <= 20; m++){
      double mutes = (double)m / 31.0;          /* m of the 31 available */
      int n = sounded(path, 1.0, mutes, 0, g);
      int holes[COLS], h = 0;
      for (int c = 0; c < COLS; c++) if (!g[c]) holes[h++] = c;
      if (h < 2) continue;
      int lo = COLS, hi = 0;
      for (int i = 1; i < h; i++){
        int d = holes[i] - holes[i-1];
        if (d < lo) lo = d;
        if (d > hi) hi = d;
      }
      if (hi > 2 * lo){ ragged++; snprintf(worst, sizeof worst,
          "%d holes, gaps %d..%d (n=%d)", h, lo, hi, n); }
    }
    hz_checkf(ragged == 0, "the mutes are spread evenly, not clumped",
              "%d of 20 settings ragged  (%s)", ragged, worst);
  }

  /* ---- 2. the downbeat is not the first thing to go ---------------------- */
  /* The naive nesting mutes hit 0 at every count, so column 0 empties the
     moment Mutes leaves zero -- .xxx.xxx instead of xxx.xxx. The mask is
     rotated by one hit to prevent exactly that. */
  {
    int lost = 0;
    for (int m = 1; m <= 20; m++){
      sounded(path, 1.0, (double)m / 31.0, 0, g);
      if (!g[0]) lost++;
    }
    hz_checkf(lost == 0, "the downbeat survives every Mutes setting",
              "%d of 20 settings silenced column 1", lost);
  }

  /* ---- 3. never silent, and never a no-op -------------------------------- */
  {
    int full = sounded(path, 1.0, 0.0, 0, g);
    int most = sounded(path, 1.0, 1.0, 0, g2);
    hz_checkf(full == COLS, "Mutes at zero leaves every step sounding",
              "%d of %d", full, COLS);
    hz_checkf(most == full / 2, "Mutes at full (50%) rests exactly half the hits",
              "%d note(s)", most);
    hz_checkf(most < full, "Mutes at full has actually removed notes",
              "%d of %d remain", most, full);
  }

  /* ---- 4. monotonic ------------------------------------------------------ */
  /* Turning Mutes up must never bring notes BACK. A nesting that reads the mask
     against a changing modulus can do exactly that. */
  {
    int reversals = 0, prev = COLS + 1;
    for (int m = 0; m <= 31; m++){
      int n = sounded(path, 1.0, (double)m / 31.0, 0, g);
      if (n > prev) reversals++;
      prev = n;
    }
    hz_checkf(reversals == 0, "turning Mutes up never brings notes back",
              "%d reversals", reversals);
  }

  /* ---- 4b. nested -------------------------------------------------------- */
  /* Every rest at m is still a rest at m+1: more Mutes only adds rests, the
     ones you have never move (Brian, 2026-12-10). */
  {
    int moved = 0, prevg[COLS]; for (int c = 0; c < COLS; c++) prevg[c] = 1;
    for (int m = 0; m <= 31; m++){
      sounded(path, 1.0, (double)m / 31.0, 0, g);
      for (int c = 0; c < COLS; c++) if (!prevg[c] && g[c]) { moved++; break; }
      for (int c = 0; c < COLS; c++) prevg[c] = g[c];
    }
    hz_checkf(moved == 0, "more Mutes keeps every rest it already had",
              "%d steps moved a rest", moved);
  }

  /* ---- 5. Mutes never touches the Anchor --------------------------------- */
  /* The Anchor holds the bar still. Skip was wave-only for that reason and
     Mutes inherits it. */
  {
    fresh(path);
    hz_param(HZ_WAVES_ON, 0.0);            /* Anchor alone */
    hz_param(HZ_STEPS, COLS); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_MUTES, 0.0);
    hz_note_on(60);
    hz_run_steps(COLS, R);
    const int openA = hz_count(1);

    fresh(path);
    hz_param(HZ_WAVES_ON, 0.0);
    hz_param(HZ_STEPS, COLS); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_MUTES, 1.0);
    hz_note_on(60);
    hz_run_steps(COLS, R);
    const int mutedA = hz_count(1);

    hz_checkf(openA > 0 && openA == mutedA, "Mutes never touches the Anchor",
              "%d notes at 0%%, %d at full", openA, mutedA);
  }

  /* ---- 6. Steps + Mutes is not just a smaller Steps ----------------------- */
  /* The claim that justifies having both controls. 16 steps with 4 muted is
     eighth notes with every fourth dropped; 12 steps is a different
     subdivision. If these came out identical, Mutes would be redundant. */
  {
    int a = sounded(path, 16.0 / 32.0, 4.0 / 15.0, 0, g);   /* 4 of the 15 available */
    int b = sounded(path, 12.0 / 32.0, 0.0, 0, g2);
    int differs = 0;
    for (int c = 0; c < COLS; c++) if (g[c] != g2[c]) differs++;
    hz_checkf(a == b && differs > 0,
              "Steps 16 with mutes is a different rhythm from Steps 12",
              "%d notes each, %d of %d columns differ", a, differs, COLS);
  }

  /* ---- 7. the whole figure travels with Rotate ---------------------------- */
  /* Mutes lives in the gate now, keyed to the rotated step, so a phrase and its
     rests slide together. This is the property that was wrong when the mask was
     pinned to the bar: the survivors changed rung instead of moving. */
  {
    int still = sounded(path, 0.5, 0.4, 0, g);
    int moved = sounded(path, 0.5, 0.4, 1, g2);
    hz_checkf(still > 0 && moved == still,
              "Rotate carries the mutes with the notes -- the count holds",
              "%d notes still, %d rotating", still, moved);
  }

  hz_shutdown();
  return hz_report();
}

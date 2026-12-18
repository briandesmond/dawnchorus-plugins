/* Where notes land in time.
 *
 * Covers: steps sit exactly on the grid; Swing delays every second step and
 * nothing else; Humanise only ever pushes late; the pattern locks to song
 * position; and changing Sequence Length never moves a note.
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* The set of keys sounding on each step, sorted. Two voices fire on the same
   step and the order they are emitted in is not part of the contract, so
   recording only the first key seen compares emission order rather than the
   pattern -- which is a property of the test, not of the plugin. */
#define KPS 4
static void keysByStep(double rate, signed char grid[][KPS], int steps){
  memset(grid, -1, (size_t)steps * KPS);
  double sps = hz_sps(rate);
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    if (st < 0 || st >= steps) continue;
    for (int k = 0; k < KPS; k++)
      if (grid[st][k] < 0){ grid[st][k] = (signed char)hz_ev[i].key; break; }
  }
  for (int st = 0; st < steps; st++)
    for (int a = 0; a < KPS; a++) for (int b = a+1; b < KPS; b++)
      if (grid[st][b] >= 0 && (grid[st][a] < 0 || grid[st][b] < grid[st][a])){
        signed char t = grid[st][a]; grid[st][a] = grid[st][b]; grid[st][b] = t; }
}
static int sameSteps(signed char a[][KPS], signed char b[][KPS], int from, int to,
                     int* comparedOut){
  int compared = 0, same = 0;
  for (int st = from; st < to; st++){
    if (a[st][0] < 0 && b[st][0] < 0) continue;   /* both silent: nothing to say */
    compared++;
    if (memcmp(a[st], b[st], KPS) == 0) same++;
  }
  *comparedOut = compared;
  return same;
}

/* Phase of each note-on within its step. On a clean grid every one of these is
   the same number -- the offset the chord happened to start at. */
static int phases(double rate, double* out, long* stepOut, int cap){
  double sps = hz_sps(rate);
  int n = 0;
  for (int i = 0; i < hz_nev && n < cap; i++){
    if (!hz_ev[i].on) continue;
    out[n] = fmod((double)hz_ev[i].at, sps);
    if (stepOut) stepOut[n] = (long)(hz_ev[i].at / sps);
    n++;
  }
  return n;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  const double R = 0.125, SPS = hz_sps(R);
  static double ph[4096]; static long st[4096];

  /* ---- 1. steps land on the grid ---------------------------------------- */
  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SWING, 0.0);
  hz_note_on(60);
  hz_run_steps(24, R);
  {
    int n = phases(R, ph, st, 4096);
    double lo = 1e18, hi = -1e18;
    for (int i = 0; i < n; i++){ if (ph[i] < lo) lo = ph[i]; if (ph[i] > hi) hi = ph[i]; }
    hz_checkf(n > 10 && hi - lo < 1.0, "every step lands on the grid",
              "%d notes, phase spread %.1f samples", n, n ? hi - lo : 0.0);
  }
  double gridPhase = ph[0];

  /* ---- 2. Swing delays every second step, and only every second step ----- */
  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SWING, 0.5);
  hz_note_on(60);
  hz_run_steps(24, R);
  {
    int n = phases(R, ph, st, 4096);
    int evenOff = 0, oddOn = 0, odd = 0, even = 0;
    double oddPhase = -1;
    for (int i = 0; i < n; i++){
      if (st[i] % 2 == 0){ even++; if (fabs(ph[i] - gridPhase) > 1.0) evenOff++; }
      else { odd++; oddPhase = ph[i]; if (fabs(ph[i] - gridPhase) < 1.0) oddOn++; }
    }
    hz_checkf(even > 0 && evenOff == 0, "swing leaves the downbeats alone",
              "%d of %d even steps moved", evenOff, even);
    hz_checkf(odd > 0 && oddOn == 0, "swing delays the offbeats",
              "%d of %d odd steps stayed put", oddOn, odd);
    /* Swing 50% is a quarter of a step of delay (100% is half a step). */
    double expect = gridPhase + 0.25 * SPS;
    hz_checkf(odd > 0 && fabs(oddPhase - expect) < 2.0, "the delay is the amount asked for",
              "offbeat at %.0f, expected %.0f", oddPhase, expect);
  }

  /* ---- 3. Humanise only ever pushes late --------------------------------- */
  /* An early nudge would put a note ahead of the beat the host is counting,
     which reads as sloppy rather than human. */
  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 1.0); hz_param(HZ_SWING, 0.0);
  hz_note_on(60);
  hz_run_steps(40, R);
  {
    int n = phases(R, ph, st, 4096);
    int early = 0, moved = 0;
    for (int i = 0; i < n; i++){
      if (ph[i] < gridPhase - 1.0) early++;
      if (ph[i] > gridPhase + 1.0) moved++;
    }
    hz_checkf(n > 10 && early == 0, "Humanize never pulls a note early",
              "%d of %d notes early", early, n);
    hz_checkf(moved > 0, "Humanize actually moves notes", "%d of %d pushed late", moved, n);
  }

  /* ---- 4. the pattern locks to song position ----------------------------- */
  /* Come in late and the pattern should be where the timeline says, not where
     a fresh count would put it. Same absolute step must give the same note. */
  static signed char gridA[64][KPS], gridB[64][KPS];
  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_SYNC, 1.0); hz_param(HZ_HUMANIZE, 0.0);
  hz_note_on(60);
  hz_run_steps(24, R);
  keysByStep(R, gridA, 64);

  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_SYNC, 1.0); hz_param(HZ_HUMANIZE, 0.0);
  hz_run_steps(8, R);            /* eight steps of silence first */
  hz_note_on(60);
  hz_run_steps(24, R);
  keysByStep(R, gridB, 64);
  {
    int compared = 0;
    /* Skip the entry step itself: coming in mid-pattern legitimately sounds
       the step you arrive on. Compare the steady state after it. */
    int same = sameSteps(gridA, gridB, 10, 24, &compared);
    hz_checkf(compared > 6 && same == compared, "the sequence locks to song position",
              "%d of %d steps matched a run that started 8 steps earlier", same, compared);
  }

  /* ---- 5. Sequence Length never moves a note ----------------------------- */
  /* Length sets where the loop ends, nothing else: the first steps of a
     16-step pattern must be identical to the first steps of a 32-step one. */
  static signed char g16[32][KPS], g32[32][KPS];
  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
  hz_note_on(60);
  hz_run_steps(14, R);
  keysByStep(R, g16, 32);

  fresh(path);
  hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
  hz_note_on(60);
  hz_run_steps(14, R);
  keysByStep(R, g32, 32);
  {
    int compared = 0;
    int same = sameSteps(g16, g32, 0, 12, &compared);
    hz_checkf(compared > 6 && same == compared, "Sequence Length never moves a note",
              "%d of %d steps identical at length 16 and 32", same, compared);
  }

  hz_shutdown();
  /* ---- Swing moves starts, not on-beat lengths --------------------------- */
  /* Brian, 2026-12-10: at Swing 100% some mid notes got longer. A note's
     length is capped on the GRID at the gap to its line's next note, so a
     swung neighbour cannot stretch it. Only a swung offbeat before an on-beat
     note gets shorter (it must end where that note starts). */
  {
    double lenOf[2][32];
    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_STEPS, 32); hz_param(HZ_SHAPE, 0); hz_param(HZ_WAVE_STEPS, 24 / 32.0);
      hz_param(HZ_RAND_LENGTH, 0.15); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_ANCHOR_ON, 0.0);
      hz_param(HZ_SWING, pass ? 1.0 : 0.0);
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(40, 0.125);
      const double sps = hz_sps(0.125);
      for (int c = 0; c < 32; c++) lenOf[pass][c] = -1;
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        const long st = (long)(hz_ev[i].at / sps + 0.01);
        if (st < 0 || st >= 32) continue;
        for (int j = i + 1; j < hz_nev; j++)
          if (!hz_ev[j].on && hz_ev[j].key == hz_ev[i].key){
            lenOf[pass][st] = (hz_ev[j].at - hz_ev[i].at) / sps; break; }
      }
    }
    int changed = 0, onbeats = 0; char first[64] = "none";
    for (int c = 0; c < 32; c += 2){
      if (lenOf[0][c] < 0) continue;
      onbeats++;
      if (fabs(lenOf[0][c] - lenOf[1][c]) > 0.01){
        if (!changed) snprintf(first, sizeof first, "step %d: %.2f -> %.2f", c, lenOf[0][c], lenOf[1][c]);
        changed++;
      }
    }
    hz_checkf(onbeats > 0 && changed == 0, "Swing leaves every on-beat note's length alone",
              "%d of %d changed (%s)", changed, onbeats, first);
  }

  return hz_report();
}

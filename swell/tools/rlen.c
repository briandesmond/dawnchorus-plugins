/* Random Length has to do something everywhere on its travel.
 *
 * It used to quantise the RESULT of a continuous scaling, so a small Random
 * moved a note by less than half a quarter-step and rounded straight back to
 * where it started. The first third of the knob did nothing at Length 0.5, and
 * the first two thirds at Length 0.25 -- reported by hand as "the first 33% of
 * the note length randomize knob doesn't seem to do anything".
 *
 * The check is not "lengths differ from each other" -- one long note among
 * thirty-two identical ones would pass that. It is that turning the knob up
 * from silence changes the spread of lengths, at every Length setting.
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* How many distinct note lengths come out, and how wide is the spread, in
   quarter-steps. Wave notes only: the two voices are set to the same Length. */
static int lengths(const char* path, double noteLen, double rnd,
                   double* spreadQ, int* quantised){
  const double R = 0.125;
  fresh(path);
  hz_param(HZ_STEPS, 32);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_NOTE_LENGTH, noteLen);
  hz_param(HZ_RAND_LENGTH, rnd);
  hz_param(HZ_ANCHOR_ON, 0.0);          /* wave alone, one note per step */
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(32, R);

  const double quantum = 0.25 * hz_sps(R);
  double seen[64]; int n = 0;
  double lo = 1e18, hi = -1e18;
  *quantised = 1;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    for (int j = i + 1; j < hz_nev; j++){
      if (hz_ev[j].on || hz_ev[j].id != hz_ev[i].id) continue;
      double dur = (double)(hz_ev[j].at - hz_ev[i].at);
      if (dur < lo) lo = dur;
      if (dur > hi) hi = dur;
      /* on the quarter-step grid? */
      double q = dur / quantum;
      if (fabs(q - floor(q + 0.5)) > 0.01) *quantised = 0;
      int fresh_ = 1;
      for (int m = 0; m < n; m++) if (fabs(seen[m] - dur) < 1.0){ fresh_ = 0; break; }
      if (fresh_ && n < 64) seen[n++] = dur;
      break;
    }
  }
  *spreadQ = (n ? (hi - lo) / quantum : 0.0);
  return n;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  /* ---- 1. every part of the travel does something ------------------------ */
  /* Walk the knob up in tenths at three Lengths. Each setting must produce at
     least as much spread as the one below it, and the FIRST step off zero must
     already move notes -- that is the bug, precisely. */
  const double lens[3] = { 0.25, 0.5, 1.0 };
  int deadLow = 0, wentBackwards = 0;
  double firstStepSpread[3];

  for (int L = 0; L < 3; L++){
    double prev = -1.0;
    for (int s = 0; s <= 10; s++){
      double rnd = s / 10.0;
      double spread; int quantised;
      int n = lengths(path, lens[L], rnd, &spread, &quantised);
      if (s == 1){
        firstStepSpread[L] = spread;
        if (spread <= 0.0 || n < 2) deadLow++;
      }
      if (s > 0 && spread + 0.001 < prev) wentBackwards++;
      prev = spread;
    }
  }
  hz_checkf(deadLow == 0, "Random Length moves notes at its very first setting",
            "%d of 3 Lengths dead at 10%%  (spread at 10%%: %.0f, %.0f, %.0f quarter-steps)",
            deadLow, firstStepSpread[0], firstStepSpread[1], firstStepSpread[2]);
  hz_checkf(wentBackwards == 0, "turning Random Length up never narrows the spread",
            "%d reversals", wentBackwards);

  /* ---- 2. the whole first third is live, at every Length ----------------- */
  /* The reported symptom was a dead zone, so check the zone itself: below a
     third of travel, each Length must still vary. */
  {
    int dead = 0; char detail[256]; int off = 0;
    for (int L = 0; L < 3; L++){
      for (int s = 1; s <= 3; s++){
        double spread; int quantised;
        lengths(path, lens[L], s / 10.0, &spread, &quantised);
        if (spread <= 0.0) dead++;
      }
      double spread; int quantised;
      lengths(path, lens[L], 0.1, &spread, &quantised);
      off += snprintf(detail + off, sizeof detail - off, "%sL%.2f:%.0fq",
                      L ? ", " : "", lens[L], spread);
    }
    hz_checkf(dead == 0, "no dead zone in the first third of the travel",
              "%d dead settings  (%s)", dead, detail);
  }

  /* ---- 3. lengths still land on the quarter-step grid --------------------- */
  /* The reason quantisation exists at all: a length Random hands out has to be
     one you could dial in by hand. Fixing the dead zone must not lose that. */
  {
    int offGrid = 0;
    for (int L = 0; L < 3; L++)
      for (int s = 1; s <= 10; s += 3){
        double spread; int quantised;
        lengths(path, lens[L], s / 10.0, &spread, &quantised);
        if (!quantised) offGrid++;
      }
    hz_check(offGrid == 0, "random lengths stay on the quarter-step grid", "");
  }

  /* ---- 4. off means off ---------------------------------------------------- */
  {
    double spread; int quantised;
    int n = lengths(path, 0.5, 0.0, &spread, &quantised);
    hz_checkf(n == 1, "Random Length at zero leaves every note the same length",
              "%d distinct lengths", n);
  }

  hz_shutdown();
  return hz_report();
}

/* Re-roll Each Loop: off, the pattern is fixed for a given Seed; on, every
 * chance in the plugin is thrown again on each pass.
 *
 * "Every chance" is the point of the setting, so this checks all of them --
 * Octave Spread, Length Random, Velocity Random and Humanise -- not just the
 * one it started life as. And with the setting off, each of them must be
 * *stable* loop to loop, or the plugin has a source of change no control asked
 * for.
 *
 * Mutes is deliberately NOT in that list any more. It used to be Skip, a dice
 * roll, and Re-roll threw it again with the rest; it is Euclidean arithmetic
 * now, so it has to hold still whatever Re-roll is set to. That is checked
 * below as its own property rather than quietly dropped.
 */
#include <math.h>
#include "harness.h"

#define LOOPS 4
#define COLS  32

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

static void setup(double reroll){
  hz_param(HZ_ANCHOR_ON, 0.0);        /* wave alone: the Anchor never skips */
  hz_param(HZ_STEPS, COLS);
  hz_param(HZ_MOTION_ROTATE, 0.0);    /* Motion off, or IT is what changes */
  hz_param(HZ_REROLL_PER_LOOP, reroll);
}

/* Collect one attribute per (loop, step) and report how many later loops differ
   from the first. `what`: 0 = sounded, 1 = velocity, 2 = length, 3 = phase. */
static int loopsDiffering(const char* path, double reroll, int what, int* firstLoopCount){
  fresh(path);
  setup(reroll);
  switch (what){
    case 0: hz_param(HZ_SPREAD, 1.0); hz_param(HZ_OCTAVES, 2.0); break;
    case 1: hz_param(HZ_RAND_VELOCITY, 1.0); break;
    case 2: hz_param(HZ_RAND_LENGTH, 1.0); hz_param(HZ_NOTE_LENGTH, 1.0);
            hz_param(HZ_WAVE_STEPS, 8.0 / 32.0); break;   /* gaps, so length is free */
    case 3: hz_param(HZ_HUMANIZE, 1.0); break;
  }
  hz_note_on(60);
  hz_run_steps(LOOPS * COLS + 1, 0.125);

  double sps = hz_sps(0.125);
  static double grid[LOOPS][COLS];
  for (int L = 0; L < LOOPS; L++) for (int c = 0; c < COLS; c++) grid[L][c] = -1;

  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    long L = st / COLS, c = st % COLS;
    if (L < 0 || L >= LOOPS) continue;
    double v = -1;
    if (what == 0) v = hz_ev[i].key;
    else if (what == 1) v = hz_ev[i].vel;
    else if (what == 3) v = fmod((double)hz_ev[i].at, sps);
    else {
      for (int b = i + 1; b < hz_nev; b++)
        if (!hz_ev[b].on && hz_ev[b].id == hz_ev[i].id){
          v = (double)(hz_ev[b].at - hz_ev[i].at); break;
        }
    }
    if (grid[L][c] < 0) grid[L][c] = v;
  }

  if (firstLoopCount){
    int n = 0;
    for (int c = 0; c < COLS; c++) if (grid[0][c] >= 0) n++;
    *firstLoopCount = n;
  }

  int differing = 0;
  for (int L = 1; L < LOOPS; L++){
    int same = 1;
    for (int c = 0; c < COLS; c++){
      double a = grid[0][c], b = grid[L][c];
      if ((a < 0) != (b < 0)){ same = 0; break; }
      if (a >= 0 && fabs(a - b) > 1.0){ same = 0; break; }
    }
    if (!same) differing++;
  }
  return differing;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  const char* names[4] = { "Octave Spread", "Velocity Random", "Length Random", "Humanise" };
  for (int what = 0; what < 4; what++){
    int n0 = 0;
    int off = loopsDiffering(path, 0.0, what, &n0);
    int on  = loopsDiffering(path, 1.0, what, NULL);
    char label[96];
    snprintf(label, sizeof label, "%s is fixed with Re-roll off", names[what]);
    hz_checkf(off == 0, label, "%d of %d later loops differed", off, LOOPS - 1);
    snprintf(label, sizeof label, "%s is thrown again with Re-roll on", names[what]);
    hz_checkf(on > 0, label, "%d of %d later loops differed", on, LOOPS - 1);
  }

  /* Mutes holds still whichever way Re-roll is set: it is arithmetic, and the
     dice do not reach it. */
  {
    fresh(path);
    setup(0.0); hz_param(HZ_MUTES, 0.5);
    hz_note_on(60); hz_run_steps(LOOPS * COLS + 1, 0.125);
    const int fixedOff = hz_count(1);

    fresh(path);
    setup(1.0); hz_param(HZ_MUTES, 0.5);
    hz_note_on(60); hz_run_steps(LOOPS * COLS + 1, 0.125);
    const int fixedOn = hz_count(1);

    hz_checkf(fixedOff > 0 && fixedOff == fixedOn,
              "Re-roll Each Loop never moves Mutes -- it is arithmetic",
              "%d notes with Re-roll off, %d with it on", fixedOff, fixedOn);

    /* A gate that let nothing through, or everything, would satisfy that while
       doing nothing useful. */
    fresh(path);
    setup(0.0); hz_param(HZ_MUTES, 0.0);
    hz_note_on(60); hz_run_steps(COLS + 1, 0.125);
    const int wide = hz_count(1);
    hz_checkf(fixedOff / LOOPS > 4 && fixedOff / LOOPS < wide,
              "Mutes at 50% actually thins the pattern",
              "%d of %d steps sounded", fixedOff / LOOPS, wide);
  }

  hz_shutdown();
  return hz_report();
}

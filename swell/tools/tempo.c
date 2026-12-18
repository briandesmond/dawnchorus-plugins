/* What happens to a running pattern when the host changes tempo.
 *
 * A step is a number of SAMPLES, derived from the tempo. Change the tempo and
 * that number changes underneath a step that is already part-way through, so
 * the question is whether the sequencer lands back on the beat afterwards or
 * keeps playing at an offset from it.
 *
 * Measured in BEATS, not samples, because that is the thing that has to stay
 * true: step k of the pattern belongs at beat k * (rate * 4), whatever the
 * tempo did in between. The harness records each note's song position at the
 * moment it is emitted, since it cannot be reconstructed afterwards.
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_tempo = 120.0; hz_boot(path); hz_clear_events(); }

/* SPREAD of the phase, not its absolute value.
 *
 * The chord-settle window deliberately delays the first step, so every note
 * carries a constant offset from the grid -- about 0.07 beats at 120bpm. That
 * offset is by design and is not what a tempo test is looking for. Drift is:
 * a phase that keeps moving. So measure how far the phase wanders, which is
 * zero for a steady offset and grows for a pattern walking off the beat. */
static double phaseSpread(double rate, int fromIndex, double* meanOut, int* countOut){
  const double beatsPerStep = rate * 4.0;
  double lo = 1e9, hi = -1e9, sum = 0; int n = 0;
  for (int i = fromIndex; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    double ph = fmod(hz_ev[i].beat, beatsPerStep);
    if (ph > beatsPerStep / 2) ph -= beatsPerStep;    /* nearest boundary */
    if (ph < lo) lo = ph;
    if (ph > hi) hi = ph;
    sum += ph; n++;
  }
  if (meanOut) *meanOut = n ? sum / n : 0;
  if (countOut) *countOut = n;
  return n ? hi - lo : 0;
}

/* Median beats between consecutive note-ons -- should equal one step. */
static double stepInBeats(int fromIndex){
  static double g[4096]; int n = 0;
  double prev = -1;
  for (int i = fromIndex; i < hz_nev && n < 4096; i++){
    if (!hz_ev[i].on) continue;
    if (prev >= 0){
      double d = hz_ev[i].beat - prev;
      if (d > 1e-9) g[n++] = d;
    }
    prev = hz_ev[i].beat;
  }
  for (int a = 0; a < n; a++) for (int b = a+1; b < n; b++)
    if (g[b] < g[a]){ double t = g[a]; g[a] = g[b]; g[b] = t; }
  return n ? g[n/2] : -1;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  const double R = 0.125;                 /* 1/8 notes: half a beat per step */
  const double BPS = R * 4.0;
  hz_boot(path);

  /* ---- 1. a step is the right length at a given tempo -------------------- */
  {
    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_ANCHOR_ON, 0.0);
    hz_note_on(60);
    hz_run_blocks(400);
    double got = stepInBeats(0);
    hz_checkf(fabs(got - BPS) < 0.01, "a step is one grid division of the beat",
              "%.4f beats, expected %.4f", got, BPS);
  }

  /* ---- 2. the step length follows a tempo change ------------------------- */
  /* In BEATS the step must not change at all -- an eighth note is an eighth
     note at any tempo. In samples it must halve when the tempo doubles. */
  {
    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_ANCHOR_ON, 0.0);
    hz_note_on(60);
    hz_run_blocks(200);
    int mark = hz_nev;
    long sampleMark = hz_clock;
    hz_tempo = 240.0;                     /* double time, mid-pattern */
    hz_run_blocks(400);

    double afterBeats = stepInBeats(mark);
    hz_checkf(fabs(afterBeats - BPS) < 0.01,
              "a step is still one grid division after a tempo change",
              "%.4f beats, expected %.4f", afterBeats, BPS);

    /* and in samples it really did get shorter */
    long firstAfter = -1, secondAfter = -1;
    for (int i = mark; i < hz_nev; i++){
      if (!hz_ev[i].on || hz_ev[i].at <= sampleMark) continue;
      if (firstAfter < 0) firstAfter = hz_ev[i].at;
      else if (hz_ev[i].at > firstAfter){ secondAfter = hz_ev[i].at; break; }
    }
    double gap = (secondAfter > 0) ? (double)(secondAfter - firstAfter) : -1;
    hz_checkf(gap > 5500 && gap < 6500, "at double tempo a step is half the samples",
              "%.0f samples, expected ~6000", gap);
  }

  /* ---- 3. the pattern is still ON THE BEAT after a tempo change ---------- */
  /* The one that matters. A step that was part-way through when the tempo
     changed has to finish against the new grid, not carry its old offset
     forward for the rest of the take. */
  {
    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_ANCHOR_ON, 0.0);
    hz_param(HZ_SYNC, 1.0);
    hz_note_on(60);
    hz_run_blocks(200);
    double before = phaseSpread(R, 0, NULL, NULL);
    int mark = hz_nev;
    hz_tempo = 157.0;                     /* deliberately not a neat ratio */
    hz_run_blocks(600);
    double mean; int n;
    double after = phaseSpread(R, mark, &mean, &n);
    hz_checkf(before < 0.02, "the sequence holds a steady phase before the change",
              "phase wandered %.4f beats", before);
    hz_checkf(n > 20, "notes kept coming after the change", "%d notes", n);
    hz_checkf(after < 0.02, "and holds a steady phase after it",
              "wandered %.4f beats (%.1f%% of a step), mean offset %.4f",
              after, 100.0 * after / BPS, mean);
  }

  /* ---- 4. a tempo ramp, the way a real automation lane moves ------------- */
  {
    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_ANCHOR_ON, 0.0);
    hz_param(HZ_SYNC, 1.0);
    hz_note_on(60);
    hz_run_blocks(50);
    int mark = hz_nev;
    for (int i = 0; i < 600; i++){
      hz_tempo = 90.0 + 70.0 * (i / 600.0);   /* 90 -> 160 over the take */
      hz_block();
    }
    double mean; int n;
    double worst = phaseSpread(R, mark, &mean, &n);
    hz_checkf(n > 20, "a ramp does not stop the sequencer", "%d notes", n);
    hz_checkf(worst < 0.05, "a tempo ramp does not walk the sequence off the beat",
              "wandered %.4f beats (%.1f%% of a step), mean offset %.4f",
              worst, 100.0 * worst / BPS, mean);
  }

  /* ---- 5. nothing is lost or doubled at the transition ------------------- */
  {
    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
    hz_note_on(60);
    hz_run_blocks(150);
    hz_tempo = 200.0;
    hz_run_blocks(150);
    hz_tempo = 80.0;
    hz_run_blocks(150);
    hz_note_off(60);
    hz_run_blocks(60);
    hz_checkf(hz_unmatched() == 0, "every note is still closed across tempo changes",
              "%d unmatched of %d", hz_unmatched(), hz_count(1));
    hz_checkf(hz_max_simultaneous() <= 2, "still duophonic across tempo changes",
              "peak %d", hz_max_simultaneous());
    /* two notes on the same beat would mean the change fired a step twice */
    int dupes = 0;
    for (int i = 0; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      for (int j = i + 1; j < hz_nev; j++){
        if (!hz_ev[j].on) continue;
        if (hz_ev[j].at == hz_ev[i].at && hz_ev[j].key == hz_ev[i].key) dupes++;
      }
    }
    hz_checkf(dupes == 0, "the change does not fire a step twice", "%d duplicates", dupes);
  }

  hz_shutdown();
  return hz_report();
}

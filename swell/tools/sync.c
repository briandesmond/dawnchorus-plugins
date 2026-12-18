/* Sync to Song: the pattern belongs to the bar, not to your fingers.
 *
 * Reported by hand as "it goes out of sync sometimes and doesn't snap back into
 * its original timing". It did not drift -- it started wrong and stayed wrong.
 * Sync to Song set which STEP the sequencer began on, but the phase WITHIN that
 * step came from the moment of the key press, so a chord pressed a third of a
 * step late ran a third of a step late for as long as it was held, and nothing
 * ever pulled it back. Even a press exactly on the beat came out a settle
 * window late.
 *
 * The three properties that have to hold together, and the reason this is not
 * a one-line check: the note lands on the grid, a rolled chord still gathers
 * before the Anchor picks a root, and switching Sync OFF still starts the
 * pattern when you play rather than making you wait for a bar line.
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* Press a chord `offset` of a step after a grid line and report how far the
   notes sit from the grid, in beats. */
static double phaseAfterPress(const char* path, double offset, double R, double sync){
  const double bps = R * 4.0;
  fresh(path);
  hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SWING, 0.0);
  hz_param(HZ_SYNC, sync); hz_param(HZ_WAVES_ON, 0.0);
  hz_run_samples((long)(offset * hz_sps(R)));
  hz_clear_events();
  hz_note_on(60);
  hz_run_steps(16, R);
  double worst = 0.0; int n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    double ph = fmod(hz_ev[i].beat, bps);
    if (ph > bps / 2) ph -= bps;
    if (fabs(ph) > worst) worst = fabs(ph);
    n++;
  }
  return n ? worst : -1.0;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  /* ---- 1. wherever you press, the notes land on the grid ----------------- */
  {
    double worst = 0.0, at = 0.0;
    for (int p = 0; p < 12; p++){
      const double off = p / 12.0;
      const double ph = phaseAfterPress(path, off, 0.125, 1.0);
      if (ph < 0) { worst = 99; at = off; break; }
      if (ph > worst){ worst = ph; at = off; }
    }
    hz_checkf(worst < 0.002, "however late you press, the sequence lands on the grid",
              "worst %.4f beats off, pressing %.2f of a step late", worst, at);
  }

  /* ---- 2. and at other rates ------------------------------------------- */
  {
    const double rates[3] = { 0.0625, 0.25, 0.5 };
    double worst = 0.0; double atRate = 0;
    for (int r = 0; r < 3; r++)
      for (int p = 0; p < 6; p++){
        const double ph = phaseAfterPress(path, p / 6.0, rates[r], 1.0);
        if (ph > worst){ worst = ph; atRate = rates[r]; }
      }
    hz_checkf(worst < 0.002, "the same at every rate",
              "worst %.4f beats off at 1/%.0f", worst, 1.0 / atRate);
  }

  /* ---- 3. the settle survived ------------------------------------------- */
  /* Landing on the grid must not cost the gathering window: rolled in from the
     top, the Anchor still has to find the root rather than the first key down.
     Grid-locking the first step is exactly the change that could break this,
     because it moves when the step fires. */
  {
    fresh(path);
    hz_param(HZ_SYNC, 1.0); hz_param(HZ_WAVES_ON, 0.0);
    hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_note_on(67); hz_block();
    hz_note_on(64); hz_block();
    hz_note_on(60);
    hz_run_steps(24, 0.125);
    int keys[16];
    const int n = hz_distinct_keys(keys, 16);
    hz_checkf(n >= 1 && keys[0] == 60,
              "a rolled chord still anchors on the root when synced",
              "lowest key %d, %d distinct", n ? keys[0] : -1, n);
  }

  /* ---- 4. Sync OFF still starts when you play ---------------------------- */
  /* The other half of the contract. Grid-locking everything would mean an
     unsynced arp made you wait for a bar line that it is not following. */
  {
    fresh(path);
    hz_param(HZ_SYNC, 0.0); hz_param(HZ_WAVES_ON, 0.0);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
    hz_run_samples((long)(0.5 * hz_sps(0.125)));   /* press mid-step */
    hz_clear_events();
    const long pressedAt = hz_clock;   /* the clock keeps running; measure from the press */
    hz_note_on(60);
    hz_run_steps(4, 0.125);
    long first = -1;
    for (int i = 0; i < hz_nev; i++)
      if (hz_ev[i].on){ first = hz_ev[i].at - pressedAt; break; }
    /* Promptly: within a settle window and a block, not at the next bar line. */
    hz_checkf(first >= 0 && first < (long)(0.05 * hz_sr) + (long)hz_frames,
              "with Sync off the pattern starts when you play",
              "first note %ld samples after the press", first);
  }

  /* ---- 5. a chord straight off the grid sounds ON the grid ---------------- */
  /* How the plugin is actually driven in a DAW: notes come from a clip, so they
     land exactly on grid lines and arrive together in one block. The first note
     has to SOUND on that line -- reported by hand as "I need to hear that first
     note if I start the sequence on the grid".
     This is the check that the settle window must not be allowed to break: it
     used to skip to the next line whenever the current one was nearer than the
     gathering time, which on a clip is every single note. */
  {
    const double R = 0.125;
    int late = 0, offGrid = 0, wrongRoot = 0; long worst = 0;
    for (int line = 0; line < 6; line++){
      fresh(path);
      hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SYNC, 1.0);
      hz_block();
      hz_beatpos = line * (R * 4.0);      /* exactly on a line, as a clip gives it */
      hz_clear_events();
      const long pressedAt = hz_clock;
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(8, R);
      long first = -1; double beat = 0.0;
      for (int i = 0; i < hz_nev; i++)
        if (hz_ev[i].on){ first = hz_ev[i].at - pressedAt; beat = hz_ev[i].beat; break; }
      if (first < 0 || first > (long)hz_frames){ late++; if (first > worst) worst = first; }
      double ph = fmod(beat, R * 4.0);
      if (ph > (R * 4.0) / 2) ph -= R * 4.0;
      if (fabs(ph) > 0.002) offGrid++;
      if (hz_lowest_key() != 60) wrongRoot++;
    }
    hz_checkf(late == 0, "a chord landing on the grid sounds immediately, not a step later",
              "%d of 6 lines late, worst %ld samples", late, worst);
    hz_checkf(offGrid == 0, "and that first note is on the grid", "%d of 6 off", offGrid);
    hz_checkf(wrongRoot == 0, "and still anchors on the root", "%d of 6 wrong", wrongRoot);
  }

  /* ---- 6. two presses at different points play the same pattern ---------- */
  /* The audible form of the bug: the same chord, held twice, should give the
     same thing against the bar both times. */
  {
    static signed char a[20], b[20];
    const double R = 0.125, sps = hz_sps(R);
    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_SYNC, 1.0); hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
      hz_run_samples((long)((pass ? 0.4 : 0.1) * sps));
      hz_clear_events();
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(16, R);
      signed char* g = pass ? b : a;
      memset(g, -1, 20);
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        /* column on the SONG timeline, which is the thing that must match */
        long col = (long)floor(hz_ev[i].beat / (R * 4.0) + 0.5);
        if (col >= 0 && col < 20 && g[col] < 0) g[col] = (signed char)hz_ev[i].key;
      }
    }
    /* Compare where BOTH runs were actually playing. A press after a grid line
       joins at the next one, so the later press starts a column further in and
       ends a column further out -- that is the behaviour under test, not a
       disagreement. What must match is every column they both reached. */
    int loA = 20, hiA = -1, loB = 20, hiB = -1;
    for (int c = 0; c < 20; c++){
      if (a[c] >= 0){ if (c < loA) loA = c; hiA = c; }
      if (b[c] >= 0){ if (c < loB) loB = c; hiB = c; }
    }
    const int lo = loA > loB ? loA : loB;
    const int hi = hiA < hiB ? hiA : hiB;
    int diff = 0;
    for (int c = lo; c <= hi; c++) if (a[c] != b[c]) diff++;
    hz_checkf(hi - lo >= 10 && diff == 0,
              "the same chord pressed at two different moments plays alike",
              "%d of columns %d..%d differ", diff, lo, hi);
  }

  /* ---- 7. a rate change leaves the pattern where the bar says ------------ */
  /* Reported by hand: go 1/8 -> 1/16 and back, and the Anchor is no longer
     where it should be. It was not a phase problem -- the notes stayed exactly
     on the grid -- so the existing "changing Rate re-lands on the beat" check,
     which measures phase alone, passed throughout. The pattern was simply
     playing the wrong STEP: re-phasing set currentStep to the step the
     transport was inside rather than the one about to sound.
     Compared against a run that never touches the rate, folded into the bar. */
  {
    const double R = 0.125, bar = 16 * R * 4.0;   /* 16 steps of 1/8 = 8 beats */
    double ctl[32], got[32]; int nc = 0, ng = 0;

    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SYNC, 1.0);
    hz_param(HZ_WAVES_ON, 0.0); hz_param(HZ_ANCHOR_PATTERN, 0);
    hz_note_on(60);
    hz_run_steps(16, R);
    hz_clear_events();
    hz_run_steps(16, R);
    for (int i = 0; i < hz_nev && nc < 32; i++)
      if (hz_ev[i].on) ctl[nc++] = fmod(hz_ev[i].beat, bar);

    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SYNC, 1.0);
    hz_param(HZ_WAVES_ON, 0.0); hz_param(HZ_ANCHOR_PATTERN, 0);
    hz_note_on(60);
    hz_run_steps(16, R);
    hz_param(HZ_RATE, 0.0625);  hz_run_steps(16, 0.0625);   /* out to 1/16 */
    hz_param(HZ_RATE, R);                                    /* and back */
    hz_clear_events();
    hz_run_steps(16, R);
    for (int i = 0; i < hz_nev && ng < 32; i++)
      if (hz_ev[i].on) got[ng++] = fmod(hz_ev[i].beat, bar);

    /* Same positions in the bar, in some rotation -- every control position has
       to appear in the round-tripped run. */
    int missing = 0; double firstMissing = -1;
    for (int i = 0; i < nc; i++){
      int found = 0;
      for (int j = 0; j < ng; j++) if (fabs(ctl[i] - got[j]) < 0.01){ found = 1; break; }
      if (!found){ missing++; if (firstMissing < 0) firstMissing = ctl[i]; }
    }
    hz_checkf(nc > 0 && ng > 0 && missing == 0,
              "a rate change and back leaves the Anchor where the bar says",
              "%d of %d positions moved (first: beat %.2f)", missing, nc, firstMissing);
  }

  /* ---- a host LOOPING a section -------------------------------------------
     The transport jumps backward every time the loop turns over. Nothing in
     setTransportInfo notices: it stores the new position and moves on, while
     currentStep and stepsElapsed keep climbing. So the question is whether
     "the pattern belongs to the bar" survives the bar coming round again --
     which, in a DAW, it does constantly.

     Checked by where the notes LAND: after the jump, a step must still sit on
     a grid line of the song, and the pattern must be playing the step the song
     is standing on rather than continuing from wherever it had got to. */
  {
    hz_shutdown(); hz_boot(path); hz_clear_events();
    hz_param(HZ_ANCHOR_ON, 0.0);
    hz_param(HZ_STEPS, 16);
    hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_WAVE_STEPS, 1.0);
    hz_param(HZ_SPREAD, 0.0);
    hz_param(HZ_MUTES, 0.0);
    hz_param(HZ_SYNC, 1.0);
    hz_beatpos = 0.0;
    hz_note_on(60);
    hz_run_steps(20, 0.125);            /* play into the loop ... */

    const int before = hz_nev;
    hz_beatpos -= 8.0;                  /* ... and the host loops back 8 beats */
    hz_run_steps(16, 0.125);

    /* Every note after the jump should sit on a 1/8 line of the song. */
    int off = 0, counted = 0;
    for (int i = before; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      const double inSteps = hz_ev[i].beat / 0.5;
      const double frac = inSteps - (double)(long long)(inSteps + 0.5);
      if (fabs(frac) > 0.02) off++;
      counted++;
    }
    hz_checkf(counted > 4 && off == 0,
              "a host looping the section keeps the pattern on the grid",
              "%d of %d notes off the grid after the jump", off, counted);
  }

  hz_shutdown();
  return hz_report();
}

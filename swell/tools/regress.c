/* Every problem reported by hand, still fixed.
 *
 * This file used to carry its own dlopen boilerplate and raw numeric parameter
 * ids. When the three retired parameters were finally deleted every id below
 * them shifted, and the raw numbers silently started writing to the wrong
 * control -- old 13 was Divide, new 13 is Rate. It is on the shared harness and
 * named constants now, which is the only reason that class of mistake stops.
 *
 * It also lost the checks that the newer suites cover better, so what remains
 * is only what nothing else tests:
 *
 *   Length never moves a note ................ timing.c
 *   Rotate turns once per cycle .............. motion.c
 *   Note Length is linear .................... wave.c
 *   never more than two notes ................ notes.c
 *   Divide never double-fires ................ Divide no longer exists
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  const double R = 0.125;
  hz_boot(path);

  /* -- "the root note sometimes changes its note" ------------------------- */
  /* Octave Spread is Movement's alone. It used to relocate the Anchor too, so
     the root jumped register at random -- the same note name an octave away,
     which reads as the Anchor changing note. */
  {
    fresh(path);
    hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_OCTAVES, 2.0); hz_param(HZ_SPREAD, 1.0);
    hz_note_on(60); hz_note_on(64); hz_note_on(67);
    hz_run_steps(32, R);
    /* The root is 60 because that is what was pressed -- NOT the lowest note
       heard. With Spread at two octaves the wave drops below the Anchor, so
       inferring the Anchor from the lowest key is exactly the sort of harness
       assumption that reports a bug where there is none.
       The wave's pool excludes the root, so no wave note can share its pitch
       class: every C in the output must be the Anchor's own C4. */
    const int ROOT = 60;
    int off = 0, total = 0;
    for (int i = 0; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      if (hz_ev[i].key % 12 == ROOT % 12){ total++; if (hz_ev[i].key != ROOT) off++; }
    }
    hz_checkf(total > 0 && off == 0,
              "the Anchor never leaves the root, whatever Spread does",
              "%d of %d root-class notes off C4", off, total);
  }

  /* -- "one note sends the wave into the ceiling" ------------------------- */
  /* A single held note has nothing above it to dance with, so the wave borrows
     the octave above. That used to be applied twice -- once by danceNotes and
     again by the base octave -- and a held C came out near the top of MIDI. */
  {
    fresh(path);
    hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_OCTAVES, 0.0);           /* Range Normal: no throws at all */
    hz_note_on(60);
    hz_run_steps(32, R);
    int top = 0;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].key > top) top = hz_ev[i].key;
    hz_checkf(top > 0 && top <= 96, "a single held note stays in a usable register",
              "top note %d (a held C4; the ceiling bug put it near 120)", top);
  }

  /* -- "I can get my notes off timing by changing the rate or division" ---- */
  /* Changing Rate changes how long a step is while one is part-way through, so
     the count no longer means what it did. rephaseToBeat re-derives it. */
  {
    fresh(path);
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SYNC, 1.0);
    hz_note_on(60);
    hz_run_steps(8, 0.125);
    const int mark = hz_nev;
    hz_param(HZ_RATE, 0.0625);            /* 1/8 -> 1/16 mid-pattern */
    hz_run_steps(24, 0.0625);
    /* Phase in BEATS, which is the thing that has to stay true across a rate
       change. Spread, not absolute value: the settle window is a deliberate
       constant offset. */
    const double bps = 0.0625 * 4.0;
    double lo = 1e9, hi = -1e9; int n = 0;
    for (int i = mark; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      double ph = fmod(hz_ev[i].beat, bps);
      if (ph > bps/2) ph -= bps;
      if (ph < lo) lo = ph;
      if (ph > hi) hi = ph;
      n++;
    }
    hz_checkf(n > 8 && (hi - lo) < 0.02, "changing Rate re-lands the sequencer on the beat",
              "%d notes, phase wandered %.4f beats", n, n ? hi - lo : 0.0);
  }

  /* -- "make Probability only affect wavers" ------------------------------ */
  /* Skip drops WAVE steps. Dropping the Anchor as well took the pulse out from
     under the pattern -- the one voice whose job is to hold the bar still. */
  {
    fresh(path);
    hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_WAVE_STEPS, 1.0);
    hz_param(HZ_MUTES, 0.0);
    hz_note_on(60);
    hz_run_steps(32, R);
    const int anchorKey = hz_lowest_key();
    int anchorFull = 0, waveFull = 0;
    for (int i = 0; i < hz_nev; i++)
      if (hz_ev[i].on){ if (hz_ev[i].key == anchorKey) anchorFull++; else waveFull++; }

    fresh(path);
    hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_WAVE_STEPS, 1.0);
    hz_param(HZ_MUTES, 0.5);
    hz_note_on(60);
    hz_run_steps(32, R);
    int anchorCut = 0, waveCut = 0;
    for (int i = 0; i < hz_nev; i++)
      if (hz_ev[i].on){ if (hz_ev[i].key == anchorKey) anchorCut++; else waveCut++; }

    hz_checkf(anchorCut == anchorFull, "Mutes never touches the Anchor",
              "%d notes at 0%% Mutes, %d at 50%%", anchorFull, anchorCut);
    hz_checkf(waveFull > 0 && waveCut == waveFull / 2, "Mutes at 50% (its top) rests half the wave",
              "%d wave notes at 0%%, %d at 50%%", waveFull, waveCut);
  }

  /* ---- Rotate turned where your fingers landed, not on the beat ----------
     Reported 2026-09-01: "I turned on rotate and it was happening on the 3rd
     and 7th beat not the 4th and 8th."

     Two clocks. With Sync to Song on, the PATTERN aligns to the song --
     armFirstStep sets the first step from songPosBeats -- while the rotation
     counted stepsElapsed, which starts at zero when the chord starts. Play a
     chord partway into a bar, as anyone does, and every turn thereafter sat
     wherever your hands had been.

     Rotate is now reckoned from the song step the pattern was armed to, so the
     turn belongs to the music. The detailed checks are in motion.c; this is the
     one-line guard that the reported symptom does not come back. */
  {
    signed char plain[128], rot[128];
    double turn[2] = { -1, -1 };
    const double pressedAt[2] = { 0.0, 1.0 };   /* on the bar, and a beat late */

    for (int i = 0; i < 2; i++){
      for (int pass = 0; pass < 2; pass++){
        hz_shutdown(); hz_boot(path); hz_clear_events();
        hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32);
        hz_param(HZ_HUMANIZE, 0.0);  hz_param(HZ_WAVE_STEPS, 1.0);
        hz_param(HZ_SPREAD, 0.0);    hz_param(HZ_MUTES, 0.0);
        hz_param(HZ_SYNC, 1.0);      hz_param(HZ_CYCLE, 2);
        hz_param(HZ_MOTION_ROTATE, pass ? 1.0 : 0.0);
        hz_beatpos = pressedAt[i];
        hz_note_on(60);
        hz_run_steps(97, 0.125);
        signed char* g = pass ? rot : plain;
        memset(g, -1, sizeof plain);
        double sps = hz_sps(0.125);
        static double bt[128];
        for (int e = 0; e < hz_nev; e++){
          if (!hz_ev[e].on) continue;
          long st = (long)(hz_ev[e].at / sps);
          if (st < 0 || st >= 96) continue;
          if (g[st] < 0 || hz_ev[e].key < g[st]) g[st] = (signed char)hz_ev[e].key;
          bt[st] = hz_ev[e].beat;
        }
        if (pass){
          for (int st = 0; st < 96; st++)
            if (plain[st] >= 0 && rot[st] >= 0 && plain[st] != rot[st]){
              turn[i] = bt[st]; break;
            }
        }
      }
    }
    hz_checkf(turn[0] > 0 && turn[1] > 0 && fabs(turn[0] - turn[1]) < 0.05,
              "Rotate turns on the song's division, not where you pressed",
              "pressed on the bar: beat %.2f; a beat later: beat %.2f",
              turn[0], turn[1]);
  }

  hz_shutdown();
  return hz_report();
}

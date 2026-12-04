/* The contract every note the plugin emits has to keep.
 *
 * Covers: it sounds a held chord at all; every note-on is closed; releasing the
 * keys stops everything; it never exceeds two voices; and the first note is
 * prompt rather than waiting for the next step boundary.
 */
#include "harness.h"

/* Fresh plugin per check, so one check's leftovers cannot colour the next. */
static void fresh(const char* path){
  hz_shutdown();
  hz_boot(path);
  hz_clear_events();
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  /* ---- 1. a held chord produces notes ---------------------------------- */
  fresh(path);
  hz_param(HZ_STEPS, 16);
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(16, 0.125);
  hz_checkf(hz_count(1) > 8, "a held chord sounds notes", "%d note-ons in 16 steps", hz_count(1));

  /* ---- 2. every note-on is closed out ----------------------------------- */
  /* Release the keys and let it settle, so nothing is legitimately still held. */
  hz_note_off(60); hz_note_off(64); hz_note_off(67);
  hz_run_steps(4, 0.125);
  hz_checkf(hz_unmatched() == 0, "every note-on gets its note-off",
            "%d unmatched of %d ons", hz_unmatched(), hz_count(1));

  /* ---- 3. releasing the chord stops everything -------------------------- */
  {
    int before = hz_nev;
    hz_run_steps(8, 0.125);
    hz_checkf(hz_nev == before, "nothing sounds once the keys are up",
              "%d event(s) after release", hz_nev - before);
  }

  /* ---- 4. never more than two notes at once ----------------------------- */
  /* The hardest case for duophony: a wide chord, rolls at full tilt, maximum
     octave spread -- every source of extra notes turned up at once. */
  fresh(path);
  hz_param(HZ_STEPS, 32);
  hz_param(HZ_NOTE_LENGTH, 4.0);      /* long notes overlap the next step */
  hz_param(HZ_OCTAVES, 2.0);
  hz_param(HZ_SPREAD, 1.0);
  hz_param(HZ_WAVE_STEPS, 1.0);
  for (int k = 48; k <= 84; k += 3) hz_note_on(k);
  hz_run_steps(32, 0.125);
  hz_checkf(hz_max_simultaneous() <= 2, "never more than two notes sound at once",
            "peak %d", hz_max_simultaneous());

  /* ---- 5. the first note is prompt --------------------------------------- */
  /* A step at 1/8 is 12000 samples. Waiting for the next boundary would put the
     first note most of a step away; it should arrive within one block. */
  fresh(path);
  hz_param(HZ_STEPS, 16);
  hz_note_on(60);
  hz_run_blocks(4);
  hz_checkf(hz_count(1) > 0, "a note arrives in the first four blocks", "%d", hz_count(1));
  if (hz_count(1) > 0){
    long first = -1;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on){ first = hz_ev[i].at; break; }
    hz_checkf(first >= 0 && first < (long)hz_sps(0.125) / 2,
              "the first note does not wait for the next step",
              "%ld samples in, step is %.0f", first, hz_sps(0.125));
  }

  /* ---- 6. a single held key still works --------------------------------- */
  /* Duophony with one note in the chord is the case that produced a doubled
     octave lift once; both voices must still behave. */
  fresh(path);
  hz_param(HZ_STEPS, 16);
  hz_note_on(60);
  hz_run_steps(16, 0.125);
  hz_checkf(hz_count(1) > 8, "one held key still drives the sequencer",
            "%d note-ons", hz_count(1));
  hz_checkf(hz_max_simultaneous() <= 2, "one held key stays duophonic",
            "peak %d", hz_max_simultaneous());

  hz_shutdown();
  return hz_report();
}

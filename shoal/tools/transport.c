/* Shoal against the song: loops, jumps, resets, and a Length being automated.
 *
 * All of these came from the bug hunt of 2026-12-23. Each one is a place where
 * the sequence met the host's transport and a hit was lost, doubled, or left
 * sounding:
 *   - Length automated on the bar line dropped the downbeat;
 *   - a buffer running past the host's loop end played the loop's first step
 *     twice, one sample apart, at tempos where the end falls between samples;
 *   - stop and replay inside one step, or a loop one step long, stayed silent;
 *   - a host reset left sounding notes without a note-off, and switching the
 *     plugin off and on played what had been scheduled before.
 */
#include <math.h>
#include "harness.h"

/* One lane, hitting on every step. Built with the transport stopped. */
static void fresh(const char* path){
  hz_shutdown();
  hz_tempo = 120.0; hz_frames = 512; hz_playing = 0;
  hz_boot(path);
  for (int l = 1; l < HZ_LANES; l++) hz_param(hz_lane(l, HZ_L_MUTE), 1);
  hz_param(hz_lane(0, HZ_L_HITS), 32);
  hz_block();
}
static void play(void){ hz_playing = 1; hz_clock = 0; hz_beatpos = 0.0; hz_clear_events(); }

static int onsBetween(long a, long b){
  int n = 0;
  for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].at >= a && hz_ev[i].at < b) n++;
  return n;
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: transport <plugin>\n"); return 2; }
  const char* path = argv[1];
  hz_boot(path);

  /* ---- 1. Length automated on a step ------------------------------------ */
  {
    fresh(path); play();
    hz_run_blocks(187);                              /* 95744 */
    hz_at = 96000 - 95744; hz_param(HZ_G_LENGTH, 16);
    hz_run_blocks(188);
    hz_checkf(onsBetween(95999, 96002) == 1, "a new Length keeps the hit on the step it lands on",
              "%d hits there", onsBetween(95999, 96002));
    hz_checkf(onsBetween(0, 191999) == 32, "and neither adds nor loses one",
              "%d of 32", onsBetween(0, 191999));
  }
  {
    /* An offline bounce: the first block ever is already playing. */
    hz_shutdown(); hz_playing = 1; hz_boot(path); hz_beatpos = 0.0;
    hz_param(HZ_G_LENGTH, 16);
    hz_block();
    hz_checkf(onsBetween(0, 10) > 0, "a project that opens playing has its first downbeat",
              "%d hits at 0", onsBetween(0, 10));
  }

  /* ---- 2. a buffer running past the loop end ----------------------------- */
  {
    static const double bpm[] = { 93.5, 100, 120, 125, 128, 140, 174 };
    int doubled = 0, wrong = 0; double at = 0;
    for (int t = 0; t < 7; t++){
      fresh(path);
      hz_tempo = bpm[t];
      play();
      hz_loop_lo = 0.0; hz_loop_hi = 4.0;
      hz_run_samples((long)(hz_sr * 60.0 / bpm[t] * 4.0 * 20));   /* 20 passes */
      long prev = -100; int n = 0;
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        if (hz_ev[i].at - prev < 100){ doubled++; at = bpm[t]; }
        prev = hz_ev[i].at; n++;
      }
      if (n < 319 || n > 321) { wrong++; at = bpm[t]; }
      hz_loop_hi = 0.0;
    }
    hz_checkf(doubled == 0, "the first step of a host loop plays once per pass",
              "%d doubled in 140 passes (last at %.1f BPM)", doubled, at);
    hz_checkf(wrong == 0, "and no step of the loop goes missing", "%d of 7 tempos wrong", wrong);
  }

  /* ---- 3. the same step again -------------------------------------------- */
  {
    fresh(path); hz_param(HZ_G_RATE, 0); hz_block(); play();
    hz_loop_lo = 0.0; hz_loop_hi = 4.0;              /* Rate 1/1: the loop is one step */
    hz_run_samples(48000 * 8);
    hz_checkf(hz_count(1) == 4, "a loop one step long plays every pass", "%d of 4", hz_count(1));
    hz_loop_hi = 0.0;

    fresh(path); hz_param(HZ_G_RATE, 2); hz_block(); play();
    hz_run_blocks(20);
    hz_playing = 0; hz_run_blocks(5);
    play();
    hz_run_blocks(20);
    hz_checkf(hz_count(1) == 1, "stop, back to the start, play: the first hit sounds again",
              "%d hits", hz_count(1));

    /* Pausing inside a step is not going back: nothing plays until the next. */
    hz_playing = 0; hz_run_blocks(5);
    hz_playing = 1; hz_clear_events();
    hz_run_blocks(5);
    hz_checkf(hz_count(1) == 0, "pause and resume inside a step does not repeat it",
              "%d hits", hz_count(1));
  }

  /* ---- 4. reset and reactivation ----------------------------------------- */
  {
    fresh(path);
    hz_param(hz_lane(0, HZ_L_HUMANIZE), 100);
    hz_param(hz_lane(0, HZ_L_FLAM_TIME), 100);
    hz_param(hz_lane(0, HZ_L_REPEATS), 50);
    int hung = 0, ghost = 0;
    for (int t = 0; t < 60; t++){
      play();
      hz_run_blocks(37 + t % 7);
      hz_plugin->reset(hz_plugin);
      hz_run_blocks(1);
      hz_playing = 0; hz_run_blocks(100);
      hung += hz_unmatched();
    }
    hz_checkf(hung == 0, "a host reset closes what is sounding", "%d of 60 left on", hung);
    for (int t = 0; t < 60; t++){
      play();
      hz_run_blocks(37 + t % 7);
      hz_plugin->stop_processing(hz_plugin);
      hz_plugin->deactivate(hz_plugin);
      hz_plugin->activate(hz_plugin, hz_sr, 32, hz_frames);
      hz_plugin->start_processing(hz_plugin);
      hz_playing = 0; hz_clear_events();
      hz_run_blocks(100);
      ghost += hz_nev;
    }
    hz_checkf(ghost == 0, "off and on again, nothing left over plays", "%d events", ghost);
  }

  hz_shutdown();
  return hz_report();
}

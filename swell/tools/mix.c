/* Mix: Bypass and Blend (experiment, Brian 2026-12-18).
 *
 * Blend plays the held chord along with Swell: every note Swell would play,
 * unchanged, at half its velocity, and the chord passed through at half of
 * its own. It began as an Amount knob, which "only really sounds good at 50%".
 *
 * Bypass stops Swell's own notes and hands the held chord straight through.
 */
#include <math.h>
#include <stdlib.h>
#include "harness.h"

#define COLS 32
static const double R = 0.125;

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* Waves alone, every column a hit, so a column that sounds is a kept hit. */
static int sounded(const char* path, double blend, int* grid){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, COLS);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_WAVE_STEPS, 1.0);
  hz_param(HZ_MUTES, 0.0);
  hz_param(HZ_BLEND, blend);
  hz_param(HZ_VELOCITY, 50.0);       /* the dry chord plays at 101 */
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(COLS, R);
  for (int c = 0; c < COLS; c++) grid[c] = 0;
  const double sps = hz_sps(R);
  int n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on || hz_ev[i].vel != 50) continue;
    long st = (long)(hz_ev[i].at / sps + 0.25);
    if (st >= 0 && st < COLS && !grid[st]){ grid[st] = 1; n++; }
  }
  return n;
}

static int keyOpen(int key){
  int d = 0;
  for (int i = 0; i < hz_nev; i++) if (hz_ev[i].key == key) d += hz_ev[i].on ? 1 : -1;
  return d;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  int g[COLS];

  /* ---- 1. off is all Swell, as it was ----------------------------------- */
  {
    int full = sounded(path, 0.0, g);
    int other = 0;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].vel != 50) other++;
    hz_checkf(full == COLS && other == 0, "Blend off plays every note and no chord",
              "%d of %d, %d other notes", full, COLS, other);
  }

  /* ---- 2. on, the same notes at half velocity, and the chord at half ------- */
  {
    sounded(path, 0.0, g);
    int keys[COLS]; for (int c = 0; c < COLS; c++) keys[c] = -1;
    const double sps = hz_sps(R);
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on){
      long st = (long)(hz_ev[i].at / sps + 0.25);
      if (st >= 0 && st < COLS) keys[st] = hz_ev[i].key;
    }
    sounded(path, 1.0, g);
    int wet = 0, same = 0, dry = 0, other = 0;
    for (int i = 0; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      if (hz_ev[i].vel == 25){
        wet++;
        long st = (long)(hz_ev[i].at / sps + 0.25);
        if (st >= 0 && st < COLS && keys[st] == hz_ev[i].key) same++;
      } else if (hz_ev[i].vel == 51) dry++;        /* 101 x 50% */
      else other++;
    }
    hz_checkf(wet == COLS && same == COLS, "Blend on plays the same notes at half velocity",
              "%d of %d notes, %d on the same keys", wet, COLS, same);
    hz_checkf(dry == 3 && other == 0, "and the held chord comes through at half its own",
              "%d chord notes, %d others", dry, other);
    hz_param(HZ_BLEND, 0.0);
    hz_run_steps(2, R);
    hz_note_off(60); hz_note_off(64); hz_note_off(67);
    hz_run_steps(4, R);
    int open = 0;
    for (int k = 0; k < 128; k++) if (keyOpen(k) > 0) open++;
    hz_checkf(open == 0, "Blend off again and let go, nothing hangs", "%d keys open", open);
  }

  /* ---- 5. Bypass passes the held chord through ----------------------------- */
  {
    fresh(path);
    hz_param(HZ_BYPASS, 1.0);
    hz_note_on(60); hz_note_on(64); hz_note_on(67);
    hz_run_steps(COLS, R);
    int ons = hz_count(1), offs = hz_count(0);
    int right = keyOpen(60) == 1 && keyOpen(64) == 1 && keyOpen(67) == 1;
    hz_checkf(ons == 3 && offs == 0 && right, "Bypass plays the held chord, nothing else",
              "%d on, %d off", ons, offs);
    hz_clear_events();
    hz_note_off(64);
    hz_run_steps(2, R);
    hz_checkf(hz_count(0) == 1 && hz_count(1) == 0 && keyOpen(64) == -1,
              "a released key is released through Bypass", "%d off, %d on", hz_count(0), hz_count(1));
  }

  /* ---- 6. switching Bypass mid-play leaves nothing hanging ------------------ */
  {
    fresh(path);
    hz_note_on(60); hz_note_on(64); hz_note_on(67);
    hz_run_steps(5.5, R);
    hz_param(HZ_BYPASS, 1.0);
    hz_run_steps(4, R);
    int on60 = keyOpen(60), on64 = keyOpen(64), on67 = keyOpen(67), other = 0;
    for (int k = 0; k < 128; k++) if (k != 60 && k != 64 && k != 67 && keyOpen(k)) other++;
    hz_checkf(on60 == 1 && on64 == 1 && on67 == 1 && other == 0,
              "Bypass on closes Swell's notes and opens the chord",
              "60:%d 64:%d 67:%d, %d other keys open", on60, on64, on67, other);
    hz_param(HZ_BYPASS, 0.0);
    hz_run_steps(0.5, R);
    hz_clear_events();
    hz_run_steps(8, R);
    hz_note_off(60); hz_note_off(64); hz_note_off(67);
    hz_run_steps(8, R);
    int open = 0;
    for (int k = 0; k < 128; k++) if (keyOpen(k) > 0) open++;
    hz_checkf(hz_count(1) > 0 && open == 0, "Bypass off hands back to Swell, nothing hangs",
              "%d note-ons, %d keys left open", hz_count(1), open);
  }

  hz_shutdown();
  return hz_report();
}

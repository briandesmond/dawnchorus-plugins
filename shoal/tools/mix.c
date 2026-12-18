/* Mix: Bypass and Amount (experiment, Brian 2026-12-18), as in Swell.
 *
 * Amount is dry/wet on the whole output (Brian, 2026-12-18): every hit
 * Shoal plays at Amount% of its velocity, what you play passed through at the
 * rest. At 0 only your notes; at 100 only Shoal.
 * Bypass plays nothing of Shoal's and passes the notes you play through.
 */
#include <stdlib.h>
#include <string.h>
#include "harness.h"

#define COLS 32
static const double R = 0.0625;     /* the default Rate, 1/16 */

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* Lane 1 alone, a hit on every step, nothing that adds or moves a note. */
static void laneOne(void){
  hz_param(hz_lane(0, HZ_L_SOLO), 1.0);
  hz_param(hz_lane(0, HZ_L_MUTE), 0.0);
  hz_param(hz_lane(0, HZ_L_HITS), 32.0);
  hz_param(hz_lane(0, HZ_L_MUTES), 0.0);
  hz_param(hz_lane(0, HZ_L_REPEATS), 0.0);
  hz_param(hz_lane(0, HZ_L_ROTATE), 0.0);
  hz_param(hz_lane(0, HZ_L_HUMANIZE), 0.0);
  hz_param(hz_lane(0, HZ_L_SWING), 0.0);
  hz_param(hz_lane(0, HZ_L_DRIFT), 0.0);
}

static int sounded(const char* path, double amount, int* grid){
  fresh(path);
  laneOne();
  hz_param(HZ_G_AMOUNT, amount);
  hz_run_steps(COLS, R);
  for (int c = 0; c < COLS; c++) grid[c] = 0;
  const double sps = hz_sps(R);
  int n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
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

  {
    int full = sounded(path, 100.0, g);
    hz_checkf(full == COLS, "Amount at 100% plays every hit", "%d of %d", full, COLS);
  }
  /* The same hits at 40%, each at 40% of its velocity (lane 1 plays 100). */
  {
    int n = sounded(path, 40.0, g), quiet = 1;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].vel != 40) quiet = 0;
    hz_checkf(n == COLS && quiet, "at 40% every hit plays, at 40% velocity", "%d of %d", n, COLS);
  }
  {
    fresh(path);
    hz_param(HZ_G_AMOUNT, 0.0);
    hz_note_on(60);
    hz_run_steps(COLS, R);
    hz_checkf(hz_count(1) == 1 && keyOpen(60) == 1 && hz_ev[0].vel == 101,
              "Amount at 0% plays only what you play, at its own velocity",
              "%d note-ons", hz_count(1));
    hz_clear_events();
    hz_param(HZ_G_AMOUNT, 50.0);
    hz_note_on(62);
    hz_run_steps(COLS, R);
    int dry = 0;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].key == 62) dry = hz_ev[i].vel;
    hz_checkf(keyOpen(62) == 1 && dry == 51 && hz_count(1) > 1,
              "at 50% your notes come through at half velocity, with the lanes",
              "key 62 at %d, %d note-ons", dry, hz_count(1));
    hz_clear_events();
    hz_param(HZ_G_AMOUNT, 100.0);
    hz_run_steps(2, R);
    hz_checkf(keyOpen(60) == -1 && keyOpen(62) == -1, "back at 100% your notes are let go",
              "60:%d 62:%d", keyOpen(60), keyOpen(62));
  }

  /* Bypass: what you play, and nothing of Shoal's. */
  {
    fresh(path);
    hz_param(HZ_G_BYPASS, 1.0);
    hz_note_on(60); hz_note_on(64);
    hz_run_steps(COLS, R);
    int ons = hz_count(1);
    hz_checkf(ons == 2 && keyOpen(60) == 1 && keyOpen(64) == 1,
              "Bypass passes what you play through, and plays nothing else",
              "%d note-ons", ons);
    hz_clear_events();
    hz_note_off(64);
    hz_run_steps(2, R);
    hz_checkf(hz_count(0) == 1 && hz_count(1) == 0 && keyOpen(64) == -1,
              "a released key is released through Bypass", "%d off, %d on", hz_count(0), hz_count(1));
  }
  {
    fresh(path);
    hz_note_on(60);
    hz_run_steps(COLS + 0.5, R);
    const int played = hz_count(1);
    hz_param(HZ_G_BYPASS, 1.0);
    hz_run_steps(4, R);
    int open = 0;
    for (int k = 0; k < 128; k++) if (k != 60 && keyOpen(k) > 0) open++;
    hz_checkf(played > 0 && open == 0 && keyOpen(60) == 1,
              "Bypass on closes Shoal's notes and passes the held key",
              "%d lane keys open, key 60 at %d", open, keyOpen(60));
    hz_param(HZ_G_BYPASS, 0.0);
    hz_run_steps(COLS, R);
    hz_note_off(60);
    hz_run_steps(2, R);
    hz_playing = 0; hz_run_steps(2, R);
    open = 0;
    for (int k = 0; k < 128; k++) if (keyOpen(k) > 0) open++;
    hz_checkf(open == 0 && keyOpen(60) == 0, "Bypass off hands back to Shoal, nothing hangs",
              "%d keys left open", open);
    hz_playing = 1;
  }

  hz_shutdown();
  return hz_report();
}

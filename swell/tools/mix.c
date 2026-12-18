/* Mix: Bypass and Amount (experiment, Brian 2026-12-18).
 *
 * Amount is a dry/wet mix (Brian, 2026-12-18: "0% plays your notes"). It
 * thins the hits Swell plays, evenly and cumulatively, the downbeat last, and
 * the gaps it makes go to the held chord: on a step where Amount took a hit
 * and nothing plays, the chord comes in; the next step that plays takes it
 * back. At 0% the chord is all you hear.
 *
 * Bypass stops Swell's own notes and hands the held chord straight through, so
 * a track sounds the chord you play when the plugin is bypassed.
 */
#include <math.h>
#include <stdlib.h>
#include "harness.h"

#define COLS 32
static const double R = 0.125;

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* Waves alone, every column a hit, so a column that sounds is a kept hit. */
static double g_len = 1.0;
static int sounded(const char* path, double amount, int* grid){
  fresh(path);
  hz_param(HZ_NOTE_LENGTH, g_len);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, COLS);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_WAVE_STEPS, 1.0);
  hz_param(HZ_MUTES, 0.0);
  hz_param(HZ_AMOUNT, amount);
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

/* Samples during which at least one note sounds, pairing on/off by key. */
static long sounding(void){
  long since[128]; int depth[128] = {0}; long total = 0; int live = 0; long from = 0;
  for (int k = 0; k < 128; k++) since[k] = 0;
  for (int i = 0; i < hz_nev; i++){
    const HzEv* e = &hz_ev[i];
    if (e->on){ if (live++ == 0) from = e->at; depth[e->key]++; since[e->key] = e->at; }
    else if (depth[e->key] > 0){ depth[e->key]--; if (--live == 0) total += e->at - from; }
  }
  (void)since;
  return total;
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
  int g[COLS], g2[COLS];

  /* ---- 1. 100% changes nothing ------------------------------------------- */
  {
    int full = sounded(path, 100.0, g);
    hz_checkf(full == COLS, "Amount at 100% plays every hit", "%d of %d", full, COLS);
  }

  /* ---- 2. 0% is all dry: the held chord, once, and nothing of Swell's ----- */
  {
    fresh(path);
    hz_param(HZ_AMOUNT, 0.0);
    hz_note_on(60); hz_note_on(64); hz_note_on(67);
    hz_run_steps(COLS, R);
    int ons = hz_count(1), offs = hz_count(0);
    hz_checkf(ons == 3 && offs == 0 && keyOpen(60) == 1 && keyOpen(64) == 1 && keyOpen(67) == 1,
              "Amount at 0% plays the held chord and nothing else", "%d on, %d off", ons, offs);
    hz_clear_events();
    hz_note_off(60); hz_note_off(64); hz_note_off(67);
    hz_run_steps(2, R);
    hz_checkf(hz_count(0) == 3 && hz_count(1) == 0, "letting go of the chord ends it",
              "%d off, %d on", hz_count(0), hz_count(1));
  }

  /* ---- 3. even, cumulative, downbeat last ---------------------------------- */
  {
    int moved = 0, short_ = 0, downbeat = 0, ragged = 0;
    int prev[COLS]; for (int c = 0; c < COLS; c++) prev[c] = 0;
    for (int a = 0; a <= 100; a += 5){
      int n = sounded(path, (double)a, g);
      int want = (a * COLS + 50) / 100;
      if (n != want) short_++;
      for (int c = 0; c < COLS; c++) if (prev[c] && !g[c]) { moved++; break; }
      if (n > 0 && !g[0]) downbeat++;
      if (n >= 2){
        int lo = COLS, hi = 0, last = -1, first = -1;
        for (int c = 0; c < COLS; c++) if (g[c]){
          if (last >= 0){ int gap = c - last; if (gap < lo) lo = gap; if (gap > hi) hi = gap; }
          else first = c;
          last = c;
        }
        int wrap = first + COLS - last; if (wrap < lo) lo = wrap; if (wrap > hi) hi = wrap;
        if (hi > 2 * lo) ragged++;
      }
      for (int c = 0; c < COLS; c++) prev[c] = g[c];
    }
    hz_checkf(short_ == 0, "Amount keeps its share of the hits", "%d settings off", short_);
    hz_checkf(moved == 0, "raising Amount only adds hits", "%d settings dropped one", moved);
    hz_checkf(downbeat == 0, "the downbeat is the last hit to go", "%d settings lost it", downbeat);
    hz_checkf(ragged == 0, "kept hits are evenly spaced", "%d settings ragged", ragged);
  }

  /* ---- 4. the gaps go to the chord, and nothing overlaps ------------------ */
  /* Thin every other hit: the line and the chord take turns, so something
     always sounds, no key ever sounds twice at once, and nothing hangs. */
  {
    g_len = 4.0;
    sounded(path, 100.0, g);  long full = sounding();
    sounded(path, 50.0, g2);  long half = sounding();
    int twice = 0, depth[128] = {0};
    for (int i = 0; i < hz_nev; i++){
      int* d = &depth[hz_ev[i].key];
      if (hz_ev[i].on){ if (++*d > 1) twice++; } else if (*d > 0) --*d;
    }
    int dry = 0;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].vel == 101) dry++;
    hz_checkf(half > full * 9 / 10 && dry > 0, "the chord fills the gaps Amount makes",
              "%ld of %ld samples sounding, %d dry notes", half, full, dry);
    hz_checkf(twice == 0, "no key sounds twice at once", "%d overlaps", twice);
    hz_note_off(60); hz_note_off(64); hz_note_off(67);
    hz_run_steps(4, R);
    int open = 0;
    for (int k = 0; k < 128; k++) if (keyOpen(k) > 0) open++;
    hz_checkf(open == 0, "letting go leaves nothing hanging", "%d keys open", open);
    g_len = 1.0;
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

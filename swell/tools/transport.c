/* Swell against the song: tempo, loops, jumps, Play, and a new chord.
 *
 * All of these came from the bug hunt of 2026-12-23:
 *   - a tempo or Rate change put the running step on the beat of a moment ago,
 *     up to a buffer stale, so every note after it was late;
 *   - with Start on Song, a host loop shorter than the sequence, a jump, a new
 *     Length, or Play with the chord already held left it on the wrong step or
 *     off the grid;
 *   - with Start on Chord, a chord that touches the one before it carried on
 *     where that one was instead of starting over;
 *   - a humanized note could begin before the one it replaces had ended.
 */
#include <math.h>
#include "harness.h"

static const int CHORD[4] = { 60, 64, 67, 71 };
static void press(void){ for (int i = 0; i < 4; i++) hz_note_on(CHORD[i]); }
static void lift(void){ for (int i = 0; i < 4; i++) hz_note_off(CHORD[i]); }

/* The Waves alone, a note on every step, Length 16 at 1/8: eight beats. */
static void fresh(const char* path, double sync){
  hz_shutdown();
  hz_tempo = 120.0; hz_frames = 512; hz_playing = 1;
  hz_boot(path);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_STEPS, 16);
  hz_param(HZ_SYNC, sync);
}

/* Where in the song event `i` landed. A block that runs past the loop end is
   already playing the loop start; so is an event cut to the sample before it. */
static double songBeat(int i){
  const double b = hz_ev[i].beat;
  return hz_loop_hi > hz_loop_lo && b >= hz_loop_hi - 1e-4 ? b - (hz_loop_hi - hz_loop_lo) : b;
}

/* How far the furthest note from event `from` on sits from a grid line, ms. */
static double offGrid(int from, double step, int* n){
  double worst = 0.0; *n = 0;
  for (int i = from; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    const double x = songBeat(i) / step;
    const double d = fabs(x - floor(x + 0.5)) * step * 60000.0 / hz_tempo;
    if (d > worst) worst = d;
    (*n)++;
  }
  return worst;
}

static int ref[16];
/* Every note from event `from` on against what the bar plays there. */
static void checkBar(const char* what, int from, int length){
  int n = 0, wrong = 0, i;
  const double off = offGrid(from, 0.5, &n);
  for (i = from; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    const int step = (int)floor(songBeat(i) * 2.0 + 0.5);
    if (hz_ev[i].key != ref[((step % length) + length) % length]) wrong++;
  }
  hz_checkf(n >= 8 && wrong == 0 && off < 0.1, what,
            "%d of %d on the wrong step, worst %.2f ms off the grid", wrong, n, off);
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: transport <plugin>\n"); return 2; }
  const char* path = argv[1];
  hz_boot(path);

  /* ---- 1. tempo and Rate land on the beat of now -------------------------- */
  {
    int n = 0;
    fresh(path, 1.0); press();
    hz_run_blocks(200);
    hz_tempo = 121.0;
    hz_block();
    int mark = hz_nev;
    hz_run_blocks(300);
    double off = offGrid(mark, 0.5, &n);
    hz_checkf(n > 8 && off < 0.1, "after a tempo change the notes are on the beat",
              "worst %.2f ms off", off);

    fresh(path, 1.0); press();
    hz_run_blocks(100);
    mark = hz_nev;
    for (int b = 0; b < 200; b++){ hz_tempo = 120.0 + b * 0.1; hz_block(); }
    off = offGrid(mark, 0.5, &n);
    hz_checkf(n > 4 && off < 0.1, "and all through a tempo ramp", "worst %.2f ms off", off);

    /* At many moments, so some fall right beside a step. */
    int extra = 0, skipped = 0;
    for (int ph = 0; ph < 60; ph++){
      fresh(path, 1.0); press();
      hz_run_blocks(94 + ph);
      hz_tempo = 121.0;
      hz_run_blocks(100);
      double prev = -9;
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        if (prev > -9 && hz_ev[i].beat - prev < 0.3) extra++;
        if (prev > -9 && hz_ev[i].beat - prev > 0.7) skipped++;
        prev = hz_ev[i].beat;
      }
    }
    hz_checkf(extra == 0 && skipped == 0, "whatever moment it changes, one note per step",
              "%d extra, %d skipped in 60", extra, skipped);

    fresh(path, 1.0); press();
    hz_run_blocks(200);
    hz_at = 400; hz_param(HZ_RATE, 0.0625);
    hz_block();
    mark = hz_nev;
    hz_run_blocks(200);
    off = offGrid(mark, 0.25, &n);
    hz_checkf(n > 8 && off < 0.1, "Rate automated inside a buffer lands on the beat",
              "worst %.2f ms off", off);
  }

  /* ---- 2. Start on Song: the bar decides ---------------------------------- */
  {
    fresh(path, 1.0); press();
    hz_run_samples(48000 * 8);
    for (int i = 0; i < hz_nev; i++)
      if (hz_ev[i].on){
        const int step = (int)floor(songBeat(i) * 2.0 + 0.5);
        if (step >= 0 && step < 16) ref[step] = hz_ev[i].key;
      }
    checkBar("a chord held from the start plays the bar", 0, 16);

    /* Half as long as the sequence, then not a whole number of steps. */
    fresh(path, 1.0); press();
    hz_loop_lo = 0.0; hz_loop_hi = 4.0;
    hz_run_samples(48000 * 12);
    checkBar("a host loop shorter than the sequence", 0, 16);
    fresh(path, 1.0); press();
    hz_loop_lo = 0.0; hz_loop_hi = 3.25;
    hz_run_samples(48000 * 12);
    checkBar("a host loop that ends inside a step", 0, 16);

    /* A clip's chord, pressed again at every turn of the loop. */
    fresh(path, 1.0); press();
    hz_frames = 480; hz_beatpos = 0.0;
    hz_loop_lo = 0.0; hz_loop_hi = 4.0;
    double prev = -1.0;
    for (int b = 0; b < 1200; b++){
      if (hz_beatpos < prev - 1.0){ lift(); press(); }
      prev = hz_beatpos;
      hz_block();
    }
    checkBar("the same with the chord pressed again each pass", 0, 16);
    hz_loop_hi = 0.0;

    fresh(path, 1.0); press();
    hz_run_samples(48000 * 2 + 7000);
    hz_beatpos = 17.3;
    int mark = hz_nev;
    hz_run_samples(48000 * 6);
    checkBar("a jump to somewhere else in the song", mark, 16);

    fresh(path, 1.0);
    hz_playing = 0; press();
    hz_run_samples(48000 * 2 + 7000);
    hz_playing = 1; hz_beatpos = 0.0;
    mark = hz_nev;
    hz_run_samples(48000 * 6);
    checkBar("Play pressed with the chord already held", mark, 16);

    fresh(path, 1.0); press();
    hz_run_samples(48000 * 2);
    hz_param(HZ_STEPS, 12); hz_run_samples(48000 * 4);
    hz_param(HZ_STEPS, 16); hz_block();
    mark = hz_nev;
    hz_run_samples(48000 * 6);
    checkBar("Length changed and put back", mark, 16);
  }

  /* ---- 3. Start on Chord: every chord starts over ------------------------- */
  {
    int keys[2][8], n[2] = { 0, 0 };
    for (int gap = 0; gap < 2; gap++){
      fresh(path, 0.0); press();
      hz_run_samples(60000);
      lift();
      if (gap) hz_block();
      press();
      const int mark = hz_nev;
      hz_run_samples(48000 * 3);
      for (int i = mark; i < hz_nev && n[gap] < 8; i++)
        if (hz_ev[i].on) keys[gap][n[gap]++] = hz_ev[i].key;
      lift(); hz_run_blocks(20);
      hz_checkf(hz_unmatched() == 0, gap ? "every note closed, with a gap" : "every note closed, touching",
                "%d left on", hz_unmatched());
    }
    int diff = 0;
    for (int i = 0; i < 8; i++) if (keys[0][i] != keys[1][i]) diff++;
    hz_checkf(n[0] == 8 && n[1] == 8 && diff == 0,
              "a chord touching the last one starts over, as one after a gap",
              "%d of 8 notes differ", diff);
  }

  /* ---- 4. one line is one voice, at every buffer size --------------------- */
  {
    int over = 0, ons = 0;
    const double hum[3] = { 0.1, 0.4, 1.0 }, len[2] = { 1.0, 4.0 };
    for (int fr = 64; fr <= 2048; fr *= 2)
      for (int h = 0; h < 3; h++)
        for (int l = 0; l < 2; l++){
          fresh(path, 1.0);
          hz_frames = (uint32_t)fr;
          hz_param(HZ_ANCHOR_ON, 1.0); hz_param(HZ_WAVES_ON, 0.0);
          hz_param(HZ_HUMANIZE, hum[h]); hz_param(HZ_NOTE_LENGTH, len[l]);
          hz_param(HZ_RATE, 0.0625);
          press();
          hz_run_samples(48000 * 4);
          int sounding = -1;
          for (int i = 0; i < hz_nev; i++){
            if (hz_ev[i].on){ ons++; if (sounding >= 0) over++; sounding = hz_ev[i].id; }
            else if (hz_ev[i].id == sounding) sounding = -1;
          }
        }
    hz_checkf(ons > 200 && over == 0, "with Humanize, each Anchor note ends before the next begins",
              "%d of %d overlap", over, ons);
  }

  hz_shutdown();
  return hz_report();
}

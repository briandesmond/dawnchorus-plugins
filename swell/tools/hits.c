/* Hits places the wave's notes; the shape decides what they are.
 *
 * The Nth hit plays the shape's Nth slot whatever Hits is set to, so the
 * contour the thumbnail draws is the contour you hear. Before this, the pitch
 * came from the STEP, and Hits sampled a melody running underneath at the
 * full grid: shape 2-1-0 at 12 hits played 2 2 2 0 0 0 1 1 1.
 *
 * What is pinned down here:
 *   1. the Nth note at any Hits is the Nth note at full Hits, for all 48 shapes
 *   2. Mutes leaves rests: a surviving note keeps the pitch it had unmuted
 *   3. Random Velocity and Length belong to the note: the Nth note keeps them
 *   4. Spread throws its share of the NOTES, at any Hits
 *   5. Shift slides the whole figure, pitch and all, round the 32-step grid
 *   6. Shift moves the Waves only; the Anchor stays where it was
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "harness.h"

#define COLS 32
static const double R = 0.125;

typedef struct { int key[COLS]; int vel[COLS]; long len[COLS]; int n; int col[COLS]; } Run;

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* One pass of the 32-step grid, Waves alone unless anchor is set. Records the
   wave's notes in order: key, velocity, length and the column each sat in. */
static void run(const char* path, int shape, int hits, double mutes, int shift,
                double rvel, double rlen, int octaves, double spread, int anchor,
                Run* out){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, anchor ? 1.0 : 0.0);
  hz_param(HZ_STEPS, COLS);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_SHAPE, shape);
  hz_param(HZ_WAVE_STEPS, hits / (double)COLS);
  hz_param(HZ_MUTES, mutes);
  hz_param(HZ_WAVE_SHIFT, shift);
  hz_param(HZ_RAND_VELOCITY, rvel);
  hz_param(HZ_RAND_LENGTH, rlen);
  hz_param(HZ_OCTAVES, octaves);
  hz_param(HZ_SPREAD, spread);
  /* Half a step, so even a Random-lengthened note ends before the next step
     and no length is cut short by the voice that follows it. */
  hz_param(HZ_NOTE_LENGTH, 0.5);
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(COLS, R);

  const double sps = hz_sps(R);
  memset(out, 0, sizeof *out);
  for (int c = 0; c < COLS; c++) out->key[c] = -1;
  int order[COLS], n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    if (anchor && hz_ev[i].key == 60) continue;       /* the Anchor's root */
    long st = (long)(hz_ev[i].at / sps);
    if (st < 0 || st >= COLS || out->key[st] >= 0) continue;
    out->key[st] = hz_ev[i].key;
    out->vel[st] = hz_ev[i].vel;
    long off = -1;                                    /* its note-off */
    for (int j = i + 1; j < hz_nev; j++)
      if (!hz_ev[j].on && hz_ev[j].id == hz_ev[i].id){ off = hz_ev[j].at; break; }
    out->len[st] = off < 0 ? -1 : off - hz_ev[i].at;
    order[n++] = (int)st;
  }
  out->n = n;
  for (int i = 0; i < n; i++) out->col[i] = order[i];
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  static Run full, r, r2;
  const int HITS[] = {3, 5, 8, 10, 12, 16, 20, 24, 28};
  const int NH = (int)(sizeof HITS / sizeof HITS[0]);

  /* ---- 1. the Nth note is the shape's Nth note at every Hits ------------ */
  {
    int bad = 0; char worst[96] = "none";
    for (int s = 0; s < 48; s++){
      run(path, s, COLS, 0, 0, 0, 0, 0, 0, 0, &full);
      for (int h = 0; h < NH; h++){
        run(path, s, HITS[h], 0, 0, 0, 0, 0, 0, 0, &r);
        if (r.n != HITS[h]){ bad++; snprintf(worst, sizeof worst,
            "shape %d hits %d: %d notes", s + 1, HITS[h], r.n); continue; }
        for (int i = 0; i < r.n; i++)
          if (r.key[r.col[i]] != full.key[full.col[i]]){
            bad++; snprintf(worst, sizeof worst, "shape %d hits %d note %d: %d, not %d",
                s + 1, HITS[h], i, r.key[r.col[i]], full.key[full.col[i]]);
            break;
          }
      }
    }
    hz_checkf(bad == 0, "every Hits setting plays the shape in order",
              "%d of %d wrong  (%s)", bad, 48 * NH, worst);
  }

  /* ---- 2. Mutes leaves rests, it does not reorder ----------------------- */
  {
    int bad = 0, holes = 0; char worst[96] = "none";
    for (int s = 0; s < 48; s += 5)
      for (int h = 0; h < NH; h++){
        run(path, s, HITS[h], 0, 0, 0, 0, 0, 0, 0, &r);
        run(path, s, HITS[h], 0.4, 0, 0, 0, 0, 0, 0, &r2);
        holes += r.n - r2.n;
        for (int c = 0; c < COLS; c++)
          if (r2.key[c] >= 0 && r2.key[c] != r.key[c]){ bad++;
            snprintf(worst, sizeof worst, "shape %d hits %d col %d", s + 1, HITS[h], c); break; }
      }
    hz_checkf(bad == 0 && holes > 0, "a muted note leaves a rest; the rest keep their pitch",
              "%d moved, %d muted  (%s)", bad, holes, worst);
  }

  /* ---- 3. Random Velocity and Length travel with the note --------------- */
  {
    int bad = 0; char worst[96] = "none";
    run(path, 4, COLS, 0, 0, 0.8, 0.8, 0, 0, 0, &full);
    for (int h = 0; h < NH; h++){
      run(path, 4, HITS[h], 0, 0, 0.8, 0.8, 0, 0, 0, &r);
      for (int i = 0; i < r.n; i++){
        const int a = r.col[i], b = full.col[i];
        if (r.vel[a] != full.vel[b] || labs(r.len[a] - full.len[b]) > 2){
          bad++; snprintf(worst, sizeof worst, "hits %d note %d: vel %d/%d len %ld/%ld",
              HITS[h], i, r.vel[a], full.vel[b], r.len[a], full.len[b]); break; }
      }
    }
    hz_checkf(bad == 0, "the Nth note keeps its Random velocity and length at any Hits",
              "%d of %d settings differ  (%s)", bad, NH, worst);
  }

  /* ---- 4. Spread throws its share of the notes -------------------------- */
  /* Full Spread at +/-1 is half and half: half the NOTES thrown. Over the grid
     it was half the STEPS, which at 8 hits landed on every note or none. */
  {
    int bad = 0; char worst[96] = "none";
    for (int h = 0; h < NH; h++){
      if (HITS[h] < 4) continue;
      run(path, 0, HITS[h], 0, 0, 0, 0, 0, 0, 0, &r);
      run(path, 0, HITS[h], 0, 0, 0, 0, 1, 1.0, 0, &r2);
      int thrown = 0;
      for (int c = 0; c < COLS; c++)
        if (r.key[c] >= 0 && r2.key[c] != r.key[c]) thrown++;
      const int want = HITS[h] / 2;
      if (thrown != want){ bad++; snprintf(worst, sizeof worst,
          "hits %d: %d thrown, want %d", HITS[h], thrown, want); }
    }
    hz_checkf(bad == 0, "full Spread throws half the notes at every Hits",
              "%d wrong  (%s)", bad, worst);
  }

  /* ---- 5. Shift slides the figure round the grid ------------------------ */
  {
    int bad = 0; char worst[96] = "none";
    const int SH[] = {1, 3, -2, 16, -16};
    for (int h = 0; h < NH; h += 2){
      run(path, 12, HITS[h], 0.3, 0, 0.5, 0, 1, 0.5, 0, &r);
      for (int k = 0; k < 5; k++){
        run(path, 12, HITS[h], 0.3, SH[k], 0.5, 0, 1, 0.5, 0, &r2);
        for (int c = 0; c < COLS; c++){
          const int from = ((c - SH[k]) % COLS + COLS) % COLS;
          if (r2.key[c] != r.key[from] || (r2.key[c] >= 0 && r2.vel[c] != r.vel[from])){
            bad++; snprintf(worst, sizeof worst, "hits %d shift %d col %d: %d, not %d",
                HITS[h], SH[k], c, r2.key[c], r.key[from]); break; }
        }
      }
    }
    hz_checkf(bad == 0, "Shift slides every note, with its pitch and velocity",
              "%d wrong  (%s)", bad, worst);
  }

  /* ---- 6. the Anchor stays put ------------------------------------------ */
  {
    int a0[COLS], a1[COLS];
    for (int pass = 0; pass < 2; pass++){
      int* a = pass ? a1 : a0;
      fresh(path);
      hz_param(HZ_STEPS, COLS); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_ANCHOR_PATTERN, 5);
      hz_param(HZ_WAVES_ON, 0.0);
      hz_param(HZ_WAVE_SHIFT, pass ? 5 : 0);
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(COLS, R);
      for (int c = 0; c < COLS; c++) a[c] = 0;
      const double sps = hz_sps(R);
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        long st = (long)(hz_ev[i].at / sps);
        if (st >= 0 && st < COLS) a[st] = 1;
      }
    }
    hz_checkf(memcmp(a0, a1, sizeof a0) == 0, "Shift leaves the Anchor where it was", "");
  }

  return hz_report();
}

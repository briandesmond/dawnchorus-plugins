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
 *   5. the three Waves Shifts together slide the whole figure, pitch and all
 *   6. Waves Shifts leave the Anchor alone; Anchor Shift slides the Anchor
 *   7. one row's Shift moves that row's notes only, each with its velocity
 *      and length; nothing in another row is covered or cut
 *   8. with every Shift equal the Waves stay one line (never two at once)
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
static int SH3[3];   /* per-row shift, low/mid/high; used when shift == 99 */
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
  if (shift == 99){ hz_param(HZ_SHIFT_LOW, SH3[0]); hz_param(HZ_SHIFT_MID, SH3[1]);
                    hz_param(HZ_SHIFT_HIGH, SH3[2]); }
  else { hz_param(HZ_SHIFT_LOW, shift); hz_param(HZ_SHIFT_MID, shift); hz_param(HZ_SHIFT_HIGH, shift); }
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

typedef struct { int col, key, vel; long len; } NoteRec;
static int cmpRec(const void* a, const void* b){
  const NoteRec *x = a, *y = b;
  return x->col != y->col ? x->col - y->col : x->key - y->key;
}
/* Every Waves note of one pass (not only the first per column), with the row
   shifts in SH3, Length 0.5 so nothing is cut, Random velocity and length on. */
static double NL = 0.5;
static int notes(const char* path, int shape, int hits, NoteRec* out){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, COLS); hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_SHAPE, shape); hz_param(HZ_WAVE_STEPS, hits / (double)COLS);
  hz_param(HZ_RAND_VELOCITY, 0.8); hz_param(HZ_RAND_LENGTH, 0.8); hz_param(HZ_NOTE_LENGTH, NL);
  hz_param(HZ_SHIFT_LOW, SH3[0]); hz_param(HZ_SHIFT_MID, SH3[1]); hz_param(HZ_SHIFT_HIGH, SH3[2]);
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(COLS + 8, R);   /* past the grid, so the last notes' offs arrive */
  const double sps = hz_sps(R);
  int n = 0;
  for (int i = 0; i < hz_nev && n < 256; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    if (st < 0 || st >= COLS) continue;
    long off = -1;
    for (int j = i + 1; j < hz_nev; j++)
      if (!hz_ev[j].on && hz_ev[j].id == hz_ev[i].id){ off = hz_ev[j].at; break; }
    out[n].col = (int)st; out[n].key = hz_ev[i].key; out[n].vel = hz_ev[i].vel;
    out[n].len = off < 0 ? -1 : off - hz_ev[i].at; n++;
  }
  return n;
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
    hz_checkf(bad == 0, "equal Shifts slide every note, with its pitch and velocity",
              "%d wrong  (%s)", bad, worst);
  }

  /* ---- 5b. Shift wraps round the loop, not the 32-step grid -------------- */
  /* At Length 16 a note shifted past step 16 comes back at step 1, and only
     the loop's own notes are ever moved. Anchor too. */
  {
    int bad = 0; char worst[96] = "none";
    for (int h = 0; h < NH; h += 2)
      for (int d = -5; d <= 7; d += 4){
        int col[2][16], acol[2][16];
        for (int pass = 0; pass < 2; pass++){
          fresh(path);
          hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_ANCHOR_PATTERN, 6);
          hz_param(HZ_SHAPE, 9); hz_param(HZ_WAVE_STEPS, HITS[h] / (double)COLS);
          const int sh = pass ? d : 0;
          hz_param(HZ_SHIFT_LOW, sh); hz_param(HZ_SHIFT_MID, sh); hz_param(HZ_SHIFT_HIGH, sh);
          hz_param(HZ_SHIFT_ANCHOR, sh);
          hz_note_on(60); hz_note_on(64); hz_note_on(67);
          hz_run_steps(16, R);
          for (int c = 0; c < 16; c++) col[pass][c] = acol[pass][c] = -1;
          const double sps = hz_sps(R);
          for (int i = 0; i < hz_nev; i++){
            if (!hz_ev[i].on) continue;
            long st = (long)(hz_ev[i].at / sps);
            if (st < 0 || st >= 16) continue;
            if (hz_ev[i].key == 60) acol[pass][st] = 1; else col[pass][st] = hz_ev[i].key;
          }
        }
        for (int c = 0; c < 16; c++){
          const int from = ((c - d) % 16 + 16) % 16;
          if (col[1][c] != col[0][from] || acol[1][c] != acol[0][from]){ bad++;
            snprintf(worst, sizeof worst, "hits %d shift %d col %d", HITS[h], d, c); break; }
        }
      }
    hz_checkf(bad == 0, "at Length 16, Shift rotates the loop's own notes round the loop",
              "%d wrong  (%s)", bad, worst);
  }

  /* ---- 6. the Anchor has its own Shift ---------------------------------- */
  {
    int a[3][COLS];
    const int ws[3] = {0, 5, 0}, as[3] = {0, 0, 3};
    for (int pass = 0; pass < 3; pass++){
      fresh(path);
      hz_param(HZ_STEPS, COLS); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_ANCHOR_PATTERN, 5);
      hz_param(HZ_WAVES_ON, 0.0);
      hz_param(HZ_SHIFT_LOW, ws[pass]); hz_param(HZ_SHIFT_MID, ws[pass]);
      hz_param(HZ_SHIFT_HIGH, ws[pass]); hz_param(HZ_SHIFT_ANCHOR, as[pass]);
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(COLS, R);
      for (int c = 0; c < COLS; c++) a[pass][c] = 0;
      const double sps = hz_sps(R);
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        long st = (long)(hz_ev[i].at / sps);
        if (st >= 0 && st < COLS) a[pass][st] = 1;
      }
    }
    hz_checkf(memcmp(a[0], a[1], sizeof a[0]) == 0, "Waves Shift leaves the Anchor where it was", "");
    int moved = 1;
    for (int c = 0; c < COLS; c++) if (a[2][c] != a[0][((c - 3) % COLS + COLS) % COLS]) moved = 0;
    hz_checkf(moved, "Anchor Shift slides the Anchor's pattern", "");
  }

  /* ---- 7. one row at a time --------------------------------------------- */
  /* Shifting a row moves that row's notes, each with its own velocity and
     length, and leaves every other row's notes exactly as they were -- none
     covered, none cut. Where two rows land on one step both sound. */
  {
    int bad = 0, stacked = 0, tried = 0; char worst[160] = "none";
    static NoteRec base[256], moved[256];
    for (int L = 0; L < 2; L++)
    for (int s = 0; s < 48; s += 3)
      for (int h = 2; h < NH; h += 3)
        for (int row = 0; row < 3; row++)
          for (int d = -3; d <= 5; d += 4){
            const int KEY[3] = {64, 67, 76};
            /* Length 0.5, and Length 2 with Random, where notes run into the
               next one and a cut by the moved row would show. */
            NL = L ? 2.0 : 0.5;
            SH3[0] = SH3[1] = SH3[2] = 0;
            int nb = notes(path, s, HITS[h], base);
            SH3[row] = d;
            int nm = notes(path, s, HITS[h], moved);
            tried++;
            /* expected: the base list with the moved row's columns shifted */
            for (int i = 0; i < nb; i++)
              if (base[i].key == KEY[row]) base[i].col = ((base[i].col + d) % COLS + COLS) % COLS;
            qsort(base, nb, sizeof base[0], cmpRec);
            qsort(moved, nm, sizeof moved[0], cmpRec);
            for (int i = 1; i < nm; i++) if (moved[i].col == moved[i-1].col) stacked++;
            int ok = nb == nm;
            for (int i = 0; ok && i < nb; i++)
              if (base[i].col != moved[i].col || base[i].key != moved[i].key ||
                  base[i].vel != moved[i].vel || labs(base[i].len - moved[i].len) > 2) ok = 0;
            if (!ok && getenv("HITS_DEBUG") && bad < 3){
              for (int i = 0; i < nb && i < nm; i++)
                if (base[i].col != moved[i].col || base[i].key != moved[i].key ||
                    base[i].vel != moved[i].vel || labs(base[i].len - moved[i].len) > 2){
                  fprintf(stderr, "L%.1f s%d h%d row%d d%d  want c%d k%d v%d len%ld  got c%d k%d v%d len%ld\n",
                    NL, s, HITS[h], row, d, base[i].col, base[i].key, base[i].vel, base[i].len,
                    moved[i].col, moved[i].key, moved[i].vel, moved[i].len); break; }
            }
            if (!ok){ bad++; snprintf(worst, sizeof worst,
                "len %.1f shape %d hits %d row %d shift %d: %d notes, want %d", NL, s + 1, HITS[h], row, d, nm, nb); }
          }
    hz_checkf(bad == 0 && stacked > 0,
              "a row's Shift moves only its notes, each with its velocity and length; nothing is covered",
              "%d of %d wrong, %d stacked  (%s)", bad, tried, stacked, worst);
  }

  /* ---- 8. equal Shifts stay one line ------------------------------------ */
  /* Rows at the same Shift are one line: long notes are cut by the next note,
     so the Waves never sound two notes at once. */
  {
    int peak = 0;
    for (int d = -4; d <= 4; d += 4){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, COLS); hz_param(HZ_NOTE_LENGTH, 4.0);
      hz_param(HZ_RAND_LENGTH, 0.8); hz_param(HZ_SHAPE, 4); hz_param(HZ_WAVE_STEPS, 0.5);
      hz_param(HZ_SHIFT_LOW, d); hz_param(HZ_SHIFT_MID, d); hz_param(HZ_SHIFT_HIGH, d);
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(COLS, R);
      const int p = hz_max_simultaneous(); if (p > peak) peak = p;
    }
    hz_checkf(peak <= 1, "with every Shift equal the Waves are one line", "peak %d", peak);
  }

  return hz_report();
}

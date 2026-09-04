/* The wave's own controls: Density, Note Length, the two Randoms, and the
 * octave Range/Spread pair.
 *
 * Density is Euclidean, which is a stronger claim than "roughly that many
 * notes": k hits placed as evenly as 32 steps allow, the same every time, and
 * not a function of Seed.
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* Which of the 32 steps of the first loop sounded. */
static int stepsThatSounded(double rate, int* out, int cap){
  double sps = hz_sps(rate);
  int n = 0;
  int seen[64]; memset(seen, 0, sizeof seen);
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    if (st < 0 || st >= 32 || seen[st]) continue;
    seen[st] = 1;
    if (n < cap) out[n++] = (int)st;
  }
  for (int a = 0; a < n; a++) for (int b = a+1; b < n; b++)
    if (out[b] < out[a]){ int t = out[a]; out[a] = out[b]; out[b] = t; }
  return n;
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  const double R = 0.125, SPS = hz_sps(R);

  /* ---- 1. Density puts out the number of hits it says -------------------- */
  {
    int wrong = 0, worstK = -1, worstGot = -1;
    for (int k = 4; k <= 32; k += 4){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0);            /* wave alone */
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, (double)k / 32.0);
      hz_note_on(60);
      hz_run_steps(32, R);
      int st[64];
      int got = stepsThatSounded(R, st, 64);
      if (got != k){ wrong++; if (worstK < 0){ worstK = k; worstGot = got; } }
    }
    hz_checkf(wrong == 0, "Density sounds exactly the number of steps it reads",
              wrong ? "%d of 8 settings wrong (first: asked %d, got %d)"
                    : "all 8 settings exact", wrong, worstK, worstGot);
  }

  /* ---- 2. those hits are spread evenly ----------------------------------- */
  /* Euclidean means the gaps between hits take at most two distinct values.
     A hash gate would scatter them and produce many different gaps. */
  {
    int notEuclidean = 0;
    for (int k = 5; k <= 29; k += 4){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, (double)k / 32.0);
      hz_note_on(60);
      hz_run_steps(32, R);
      int st[64];
      int n = stepsThatSounded(R, st, 64);
      if (n < 2) continue;
      int gaps[64], ng = 0;
      for (int i = 1; i < n; i++) gaps[ng++] = st[i] - st[i-1];
      gaps[ng++] = 32 - st[n-1] + st[0];        /* wrap gap closes the circle */
      int distinct = 0, vals[8];
      for (int i = 0; i < ng; i++){
        int seen = 0;
        for (int j = 0; j < distinct; j++) if (vals[j] == gaps[i]) seen = 1;
        if (!seen && distinct < 8) vals[distinct++] = gaps[i];
      }
      if (distinct > 2) notEuclidean++;
    }
    hz_checkf(notEuclidean == 0, "the hits are spread evenly, not scattered",
              "%d setting(s) had more than two gap lengths", notEuclidean);
  }

  /* ---- 3. Density ignores Seed ------------------------------------------- */
  /* Seed re-rolls every chance in the plugin; Density is not a chance. */
  {
    int ref[64], refN = -1, differ = 0;
    for (int seed = 0; seed < 6; seed++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, 11.0 / 32.0);
      hz_param(HZ_SEED, seed);
      hz_note_on(60);
      hz_run_steps(32, R);
      int st[64];
      int n = stepsThatSounded(R, st, 64);
      if (refN < 0){ refN = n; memcpy(ref, st, sizeof(int) * n); }
      else if (n != refN || memcmp(ref, st, sizeof(int) * n) != 0) differ++;
    }
    hz_checkf(differ == 0, "Density is not a function of Seed",
              "%d of 5 seeds moved the hits", differ);
  }

  /* ---- 4. Note Length is linear ------------------------------------------ */
  /* 0.25 to 4 steps. Measured as the gap from a note-on to the note-off that
     closes that same note id. */
  {
    double got[5]; int idx = 0; int bad = 0;
    /* 4.0 was the old ceiling. It is 2.0 now: past two steps a note is
       stolen by the next one in any pattern dense enough to hear it, so the
       knob promised what it could not do. The last entry asks for MORE than
       the maximum, and must come back as the maximum. */
    const double lens[5] = { 0.25, 0.5, 1.0, 1.5, 2.0 };
    for (int i = 0; i < 5; i++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_RAND_LENGTH, 0.0);
      hz_param(HZ_NOTE_LENGTH, lens[i]);
      /* Sparse hits, one every eight steps. Each voice steals from itself, so
         at full Density a note is always cut off by the next one and nothing
         longer than a single step can ever be measured -- which is correct
         duophony, and would make this a test of the stealing rather than of
         Note Length. */
      hz_param(HZ_WAVE_STEPS, 4.0 / 32.0);
      hz_note_on(60);
      hz_run_steps(40, R);
      /* median duration, so one clipped note at the end cannot skew it */
      double durs[256]; int nd = 0;
      for (int a = 0; a < hz_nev && nd < 256; a++){
        if (!hz_ev[a].on) continue;
        for (int b = a + 1; b < hz_nev; b++)
          if (!hz_ev[b].on && hz_ev[b].id == hz_ev[a].id){
            durs[nd++] = (double)(hz_ev[b].at - hz_ev[a].at); break;
          }
      }
      for (int a = 0; a < nd; a++) for (int b = a+1; b < nd; b++)
        if (durs[b] < durs[a]){ double t = durs[a]; durs[a] = durs[b]; durs[b] = t; }
      got[idx++] = nd ? durs[nd/2] : -1;
      double want = lens[i] * SPS;
      /* Within 3%: humanise is off, so the only slack is block quantisation. */
      if (got[idx-1] < 0 || fabs(got[idx-1] - want) > want * 0.03) bad++;
    }
    hz_checkf(bad == 0, "Note Length is linear from 0.25 to its 2-step maximum",
              "0.25->%.0f 0.5->%.0f 1->%.0f 1.5->%.0f 2->%.0f (step %.0f)",
              got[0], got[1], got[2], got[3], got[4], SPS);
  }

  /* ---- 5. the Randoms actually vary, and only when turned up ------------- */
  {
    /* Length Random off: every note the same length. On: not. */
    int distinctOff = 0, distinctOn = 0;
    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_NOTE_LENGTH, 1.0);
      hz_param(HZ_RAND_LENGTH, pass ? 1.0 : 0.0);
      hz_note_on(60);
      hz_run_steps(32, R);
      long seen[64]; int ns = 0;
      for (int a = 0; a < hz_nev; a++){
        if (!hz_ev[a].on) continue;
        for (int b = a + 1; b < hz_nev; b++)
          if (!hz_ev[b].on && hz_ev[b].id == hz_ev[a].id){
            long d = hz_ev[b].at - hz_ev[a].at;
            int dup = 0;
            for (int j = 0; j < ns; j++) if (labs(seen[j] - d) < 50) dup = 1;
            if (!dup && ns < 64) seen[ns++] = d;
            break;
          }
      }
      if (pass) distinctOn = ns; else distinctOff = ns;
    }
    hz_checkf(distinctOff == 1, "Length Random off gives one length",
              "%d distinct", distinctOff);
    hz_checkf(distinctOn > 3, "Length Random on varies the length",
              "%d distinct", distinctOn);

    /* ...and every one of those lengths is reachable by hand. Length moves in
       quarter-steps, so a random 0.83 of a step is a value you could never dial
       in and could not keep if you liked it. */
    {
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_NOTE_LENGTH, 2.0);
      hz_param(HZ_RAND_LENGTH, 1.0);
      /* 8 hits per loop leaves a 4-step gap, and the longest a randomised
         2.0 can reach is 3.5 -- so nothing is cut short by the next note, and
         a long enough run gives a decent sample. */
      hz_param(HZ_WAVE_STEPS, 8.0 / 32.0);
      hz_note_on(60);
      hz_run_steps(96, R);
      int checked = 0, offGrid = 0; double worst = 0;
      for (int a = 0; a < hz_nev; a++){
        if (!hz_ev[a].on) continue;
        for (int b = a + 1; b < hz_nev; b++)
          if (!hz_ev[b].on && hz_ev[b].id == hz_ev[a].id){
            double steps = (double)(hz_ev[b].at - hz_ev[a].at) / SPS;
            double err = fabs(steps / 0.25 - floor(steps / 0.25 + 0.5));
            checked++;
            if (err > 0.02){ offGrid++; if (err > worst) worst = err; }
            break;
          }
      }
      hz_checkf(checked > 8 && offGrid == 0,
                "every random length lands on a quarter step",
                "%d of %d off the grid, worst %.3f of a quantum", offGrid, checked, worst);
    }

    /* Velocity Random the same way. */
    int velOff = 0, velOn = 0;
    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_RAND_VELOCITY, pass ? 1.0 : 0.0);
      hz_note_on(60);
      hz_run_steps(32, R);
      int seen[130]; memset(seen, 0, sizeof seen); int ns = 0;
      for (int a = 0; a < hz_nev; a++){
        if (!hz_ev[a].on) continue;
        int v = hz_ev[a].vel; if (v < 0) v = 0; if (v > 127) v = 127;
        if (!seen[v]){ seen[v] = 1; ns++; }
      }
      if (pass) velOn = ns; else velOff = ns;
    }
    hz_checkf(velOff == 1, "Velocity Random off gives one velocity", "%d distinct", velOff);
    hz_checkf(velOn > 3, "Velocity Random on varies the velocity", "%d distinct", velOn);
  }

  /* ---- 6. Range bounds the octave jumps, Spread decides how many --------- */
  {
    int base = -1;
    /* Normal: no jumps at all, whatever Spread says. */
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_OCTAVES, 0.0); hz_param(HZ_SPREAD, 1.0);
    hz_note_on(60);
    hz_run_steps(32, R);
    int keys[32];
    int n0 = hz_distinct_keys(keys, 32);
    int lo0 = keys[0], hi0 = keys[n0-1];
    base = lo0;
    hz_checkf(hi0 - lo0 <= 24, "Range Normal keeps the wave in its own ladder",
              "span %d semitones", hi0 - lo0);

    /* +/-1 octave: nothing may exceed one octave past the Normal span. */
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_OCTAVES, 1.0); hz_param(HZ_SPREAD, 1.0);
    hz_note_on(60);
    hz_run_steps(32, R);
    int n1 = hz_distinct_keys(keys, 32);
    int lo1 = keys[0], hi1 = keys[n1-1];
    hz_checkf(lo1 >= base - 12 && hi1 <= hi0 + 12, "Range +/-1 stays within one octave",
              "low %d (floor %d), high %d (ceiling %d)", lo1, base - 12, hi1, hi0 + 12);

    /* +/-2 octaves: wider than +/-1, and still bounded. */
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_OCTAVES, 2.0); hz_param(HZ_SPREAD, 1.0);
    hz_note_on(60);
    hz_run_steps(32, R);
    int n2 = hz_distinct_keys(keys, 32);
    int lo2 = keys[0], hi2 = keys[n2-1];
    hz_checkf(lo2 >= base - 24 && hi2 <= hi0 + 24, "Range +/-2 stays within two octaves",
              "low %d (floor %d), high %d (ceiling %d)", lo2, base - 24, hi2, hi0 + 24);
    hz_checkf(n2 >= n1, "a wider Range does not narrow the spread",
              "%d keys at +/-1, %d at +/-2", n1, n2);

    /* Spread at zero must not throw anything, even with Range wide open. */
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_OCTAVES, 2.0); hz_param(HZ_SPREAD, 0.0);
    hz_note_on(60);
    hz_run_steps(32, R);
    int nz = hz_distinct_keys(keys, 32);
    hz_checkf(keys[0] == lo0 && keys[nz-1] == hi0,
              "Spread at zero throws nothing however wide the Range",
              "span %d..%d, Normal was %d..%d", keys[0], keys[nz-1], lo0, hi0);
  }

  hz_shutdown();
  return hz_report();
}

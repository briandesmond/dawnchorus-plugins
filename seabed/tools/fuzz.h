/* Every parameter, moved at random while the plugin plays, for a long time.
 *
 * Ten minutes of song at 120 BPM in 256-sample blocks. Every block, a few
 * parameters jump to random values in their range (what automation and a
 * restless hand do); now and then the tempo changes, the transport stops and
 * starts, the playhead jumps, and (via the product's hook) notes are held and
 * released. Then everything is let go and the transport stopped.
 *
 * Fails on: any event outside the block that produced it, a key or velocity
 * out of range, a note-off for a note that was not on, a note still on at the
 * end, or a crash (the harness never returns). Deterministic: a failure is a
 * seed that fails again (FUZZ_SEED=n picks another).
 *
 * Include after the product's harness.h.
 */
#ifndef SEABED_FUZZ_H
#define SEABED_FUZZ_H
#include <math.h>

static unsigned fz_lcg = 777u;
static unsigned fz_next(void){ fz_lcg = fz_lcg * 1103515245u + 12345u; return fz_lcg >> 8; }
static double fz_01(void){ return (fz_next() & 0xFFFFFF) / 16777216.0; }

typedef struct { clap_id id; double lo, hi; int stepped; } FzParam;

/* hook(block) may queue notes with hz_note_on/off; return keys it holds in
   held[] so the end can release them. */
static int fuzz_main(const char* path, int (*hook)(long block, int* held, int maxHeld),
                     const char* const* skipNames){
  /* FUZZ_SEED=n tries another run; the default is the one CI pins. */
  if (getenv("FUZZ_SEED")) fz_lcg = (unsigned)strtoul(getenv("FUZZ_SEED"), NULL, 10);
  /* CI passes its run number, so each run covers new ground; a failure says
     how to replay it. */
  printf("  seed %u: FUZZ_SEED=%u replays this run\n", fz_lcg, fz_lcg);
  hz_frames = 256;
  hz_boot(path);
  const clap_plugin_params_t* p = (const clap_plugin_params_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  static FzParam ps[512]; int np = 0;
  for (uint32_t i = 0; p && i < p->count(hz_plugin) && np < 512; i++){
    clap_param_info_t inf; memset(&inf, 0, sizeof inf);
    if (!p->get_info(hz_plugin, i, &inf)) continue;
    int skip = 0;
    for (int s = 0; skipNames && skipNames[s]; s++) if (strcmp(skipNames[s], inf.name) == 0) skip = 1;
    if (skip) continue;
    ps[np].id = inf.id; ps[np].lo = inf.min_value; ps[np].hi = inf.max_value;
    ps[np].stepped = (inf.flags & CLAP_PARAM_IS_STEPPED) != 0; np++;
  }

  static int open[128][2048];          /* open note count per key, by note id mod 2048 */
  memset(open, 0, sizeof open);
  long outside = 0, badKey = 0, orphanOff = 0, events = 0;
  int held[64], nHeld = 0;
  const long blocks = (long)(600.0 * hz_sr / hz_frames);
  char firstBad[160] = "";

  for (long b = 0; b < blocks; b++){
    const int changes = (int)(fz_next() % 4);
    for (int c = 0; c < changes && np; c++){
      const FzParam* q = &ps[fz_next() % (unsigned)np];
      double v = q->lo + fz_01() * (q->hi - q->lo);
      if (q->stepped) v = floor(v + 0.5);
      hz_param_raw(q->id, v);   /* host units: the range came from get_info */
    }
    if (fz_next() % 2000 == 0) hz_tempo = 60.0 + fz_01() * 180.0;
    if (fz_next() % 3000 == 0) hz_playing = !hz_playing;
    if (fz_next() % 2500 == 0) hz_beatpos = floor(fz_01() * 256.0);   /* the playhead jumps */
    if (hook) nHeld = hook(b, held, 64);

    const long from = hz_clock, n0 = hz_nev;
    hz_block();
    for (long i = n0; i < hz_nev; i++){
      const HzEv* e = &hz_ev[i];
      events++;
      if (e->at < from || e->at >= from + (long)hz_frames){
        if (!outside++ && !firstBad[0]) snprintf(firstBad, sizeof firstBad, "block %ld: event at +%ld of %u", b, e->at - from, hz_frames);
      }
      if (e->key < 0 || e->key > 127 || e->vel < 0 || e->vel > 127){ badKey++; continue; }
      int* slot = &open[e->key][((unsigned)e->id) % 2048u];
      if (e->on) (*slot)++;
      else if (*slot > 0) (*slot)--;
      else orphanOff++;
    }
    if (hz_nev > HZ_MAX_EV - 4096) hz_clear_events();
  }

  /* Let go of everything, stop, and give it a few seconds to close out. */
  for (int i = 0; i < nHeld; i++) hz_note_off(held[i]);
  hz_playing = 0;
  {
    const long n0 = hz_nev;
    hz_run_samples((long)(hz_sr * 4));
    for (long i = n0; i < hz_nev; i++){
      const HzEv* e = &hz_ev[i];
      if (e->key < 0 || e->key > 127) continue;
      int* slot = &open[e->key][((unsigned)e->id) % 2048u];
      if (e->on) (*slot)++; else if (*slot > 0) (*slot)--; else orphanOff++;
    }
  }
  long stuck = 0;
  for (int k = 0; k < 128; k++) for (int j = 0; j < 2048; j++) stuck += open[k][j];

  hz_checkf(events > 1000, "the fuzz actually played", "%ld note events in 10 minutes", events);
  hz_checkf(outside == 0, "every event lands inside its own block", outside ? "%ld outside, first %s" : "%ld", outside, firstBad);
  hz_checkf(badKey == 0, "every key and velocity is in range", "%ld out of range", badKey);
  hz_checkf(orphanOff == 0, "no note-off for a note that was not on", "%ld", orphanOff);
  hz_checkf(stuck == 0, "no note is left hanging", "%ld still on after release and stop", stuck);
  hz_shutdown();
  return hz_report();
}
#endif

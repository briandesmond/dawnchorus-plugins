/* Swell's test scaffolding: the shared harness, plus what only Swell has.
 *
 * The generic half -- the host stub, the transport, the event capture, the
 * checks -- moved to ../../seabed/tools/harness.h and is shared with Shoal.
 * Nothing in the test files changed; this shim keeps the same include path.
 */
#pragma once
#define HZ_PLUGIN_ID "llc.dawnchorus.swell"
#define HZ_HOST_NAME "swell-tests"

/* The checks are written in musical units: Rate as the note (0.125 is 1/8),
   Hits as a share of 32, the percent knobs as 0..1 (Mutes 0..0.5, Jumps 0..1
   for 0..50%). The host units changed on 2026-12-18 (Rate an index, Hits a
   count, percents 0..100; state version 3), and every hz_param goes through
   this on its way in, so ~250 settings read as they did. A check that reads a
   value back with get_value sees host units. Mirrors fromVersion2 in
   src/parameters.cpp. */
#include <math.h>
static double hz_swell_units(unsigned id, double v){
  switch (id){
    case 13: return v > 0 ? fmin(6.0, fmax(0.0, round(-log2(v)))) : 0.0;   /* Rate */
    case 4:  return round(v * 32.0);                                      /* Hits */
    case 10: return v * 50.0;                                             /* Jumps */
    case 12: return round(v * 100.0);                                     /* Mutes */
    case 6: case 8: case 11: case 16: return v * 100.0;                   /* Random x2, Humanize, Swing */
    default: return v;
  }
}
#define HZ_PARAM_UNITS(id, v) hz_swell_units((id), (v))
/* The other way: a host value as state version 2 wrote it, for checks that
   build an old project by hand. */
static double hz_swell_old_units(unsigned id, double v){
  switch (id){
    case 13: return pow(2.0, -v);
    case 4:  return v / 32.0;
    case 10: return v / 50.0;
    case 12: case 6: case 8: case 11: case 16: return v / 100.0;
    default: return v;
  }
}
#include "../../seabed/tools/harness.h"

/* Swell's parameter ids, mirroring src/parameters.cpp. */
enum {
  HZ_ANCHOR_PATTERN = 0, HZ_ANCHOR_ON = 1,
  HZ_SHAPE = 2, HZ_WAVES_ON = 3, HZ_WAVE_STEPS = 4,
  HZ_NOTE_LENGTH = 5, HZ_RAND_LENGTH = 6, HZ_VELOCITY = 7, HZ_RAND_VELOCITY = 8,
  HZ_OCTAVES = 9, HZ_SPREAD = 10,
  HZ_HUMANIZE = 11, HZ_MUTES = 12,
  HZ_RATE = 13, HZ_DIVISION = 14, HZ_STEPS = 15, HZ_SWING = 16,
  HZ_RETRIG = 17, HZ_SYNC = 18, HZ_MTS = 19,
  HZ_MOTION_ROTATE = 20, HZ_CYCLE = 21, HZ_SEED = 22, HZ_REROLL_PER_LOOP = 23,
  HZ_APPEARANCE = 24,
  HZ_WAVE_OCTAVE = 25, HZ_WAVE_ROOT = 26,
  HZ_SHIFT_HIGH = 27, HZ_SHIFT_MID = 28, HZ_SHIFT_LOW = 29, HZ_SHIFT_ANCHOR = 30,
  HZ_RAND_SEED = 31, HZ_RAND_COUNT = 32, HZ_RAND_INCLUDE = 33,
  HZ_SPREAD_DIR = 34,
  HZ_PARAM_COUNT = 35
};


/* The lowest key seen -- the Anchor, which by design holds one rung. */
static int hz_lowest_key(void){
  int lo = 999;
  for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].key < lo) lo = hz_ev[i].key;
  return lo == 999 ? -1 : lo;
}


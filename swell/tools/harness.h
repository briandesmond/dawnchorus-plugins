/* Swell's test scaffolding: the shared harness, plus what only Swell has.
 *
 * The generic half -- the host stub, the transport, the event capture, the
 * checks -- moved to ../../seabed/tools/harness.h and is shared with Shoal.
 * Nothing in the test files changed; this shim keeps the same include path.
 */
#pragma once
#define HZ_PLUGIN_ID "llc.dawnchorus.swell"
#define HZ_HOST_NAME "swell-tests"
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
  HZ_SPREAD_DIR = 34, HZ_BYPASS = 35, HZ_AMOUNT = 36,
  HZ_PARAM_COUNT = 37
};


/* The lowest key seen -- the Anchor, which by design holds one rung. */
static int hz_lowest_key(void){
  int lo = 999;
  for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].key < lo) lo = hz_ev[i].key;
  return lo == 999 ? -1 : lo;
}


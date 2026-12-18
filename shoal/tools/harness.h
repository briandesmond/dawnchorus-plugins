/* Shoal's test scaffolding: the shared harness, plus what only Shoal has.
 *
 * The generic half -- the host stub, the transport, the event capture, the
 * checks -- lives in ../../seabed/tools/harness.h and is shared with Swell.
 */
#pragma once
#define HZ_PLUGIN_ID "llc.dawnchorus.shoal"
#define HZ_HOST_NAME "shoal-tests"
#include "../../seabed/tools/harness.h"

/* Shoal's parameter layout, mirroring src/parameters.cpp: four globals, then
   fifteen per lane. Arithmetic rather than 124 hand-written names. */
enum { HZ_GLOBAL_COUNT = 10, HZ_LANE_PARAMS = 17, HZ_LANES = 8 };
enum {
  HZ_G_RATE = 0, HZ_G_DIVISION, HZ_G_LENGTH, HZ_G_REALIGN, HZ_G_APPEARANCE,
  HZ_G_BYPASS = 8, HZ_G_AMOUNT = 9
};
enum {
  HZ_L_MUTE = 0, HZ_L_SOLO, HZ_L_NOTE, HZ_L_HITS, HZ_L_MUTES, HZ_L_ROTATE,
  HZ_L_REPEATS, HZ_L_ACCENT, HZ_L_RATE, HZ_L_VELOCITY, HZ_L_RANDVEL,
  HZ_L_SWING, HZ_L_HUMANIZE, HZ_L_DRIFT, HZ_L_CYCLE, HZ_L_FLAM_TIME
};
static inline uint32_t hz_lane(int lane, int which) {
  /* Stable ids, decoupled from index: 1000 + lane*100 + param. This was the
     old index formula for a while -- every id it made was ignored by indexOf(),
     and no test noticed because none read the value back. params.c does. */
  return (uint32_t)(1000 + lane * 100 + which);
}

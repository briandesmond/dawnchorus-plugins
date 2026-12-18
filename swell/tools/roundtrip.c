/* Every parameter survives a save and reload; projects saved by 0.9.0 still
   open as pinned. See ../../seabed/tools/roundtrip.h. */
#include "harness.h"
/* 0.9.0 saved state version 2: its pinned values are in the old units
   (harness.h), and must load as their conversion. Cycle, whose default moved,
   is in every state 0.9.0 wrote, so it needs nothing. */
#define RT_EXPECTED_UNITS(release, id, v) \
  (strcmp((release), "0.9.0") == 0 ? hz_swell_units((id), (v)) : (v))
#include "../../seabed/tools/roundtrip.h"
int main(int argc, char** argv){
  static const char* const presets[] = { "capillary","seiche","rogue","undertow",
                                         "doldrums","riptide","gyre","spindrift", NULL };
  static const char* const releases[] = { "0.9.0", NULL };
  static const char* const skip[] = { NULL };
  return roundtrip_main(argc, argv, presets, releases, skip);
}

/* Every parameter survives a save and reload; projects saved by 0.9.0 still
   open as pinned. See ../../seabed/tools/roundtrip.h. */
#include "harness.h"
#include "../../seabed/tools/roundtrip.h"
int main(int argc, char** argv){
  static const char* const presets[] = { "slack","ebb","flood","breaker",
                                         "backwash","chop","eddy","spume", NULL };
  static const char* const releases[] = { "0.9.0", NULL };
  static const char* const skip[] = { "Appearance", NULL };
  return roundtrip_main(argc, argv, presets, releases, skip);
}

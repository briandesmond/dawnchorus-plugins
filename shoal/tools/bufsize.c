/* The host's block size must not change what Shoal plays: knob moves at exact
   samples, off every block edge, played at four block sizes
   (seabed/tools/bufsize.h). Before 2026-12-18 every change landed at the start
   of its block. */
#include "harness.h"
#include "../../seabed/tools/bufsize.h"

static void prep(void){
  hz_param(hz_lane(0, HZ_L_HITS), 4);
  hz_param(hz_lane(2, HZ_L_MUTE), 0);
  hz_param(hz_lane(1, HZ_L_VELOCITY), 100);
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: bufsize <plugin>\n"); return 2; }
  hz_boot(argv[1]);
  const HzSched s[] = {
    { 13001, HZ_S_PARAM, hz_lane(0, HZ_L_HITS), 7 },
    { 29017, HZ_S_PARAM, hz_lane(1, HZ_L_VELOCITY), 40 },
    { 45013, HZ_S_PARAM, hz_lane(2, HZ_L_MUTE), 1 },
    { 61007, HZ_S_PARAM, hz_lane(0, HZ_L_HITS), 3 },
  };
  const uint32_t sizes[] = { 512, 32, 100, 333 };
  hz_bufsize("same notes at every block size", s, (int)(sizeof s / sizeof s[0]),
             96000, sizes, 4, prep);
  hz_shutdown();
  return hz_report();
}

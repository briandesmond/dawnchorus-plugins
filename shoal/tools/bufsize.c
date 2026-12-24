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

  /* A knob being automated all the way through, at the value it already has:
     the block runs in dozens of pieces, and nothing may move. Each piece used
     to postpone hits from the pieces before it, up to a block late (bug hunt,
     2026-12-23). The grid says where they belong: 1/16 at 120 is 6000
     samples, and hz_rewind starts 1920 before the first beat. */
  static HzSched d[1200]; int n = 0;
  for (long at = 41; at < 96000; at += 97){
    d[n].at = at; d[n].kind = HZ_S_PARAM; d[n].id = hz_lane(1, HZ_L_VELOCITY); d[n].v = 100; n++;
  }
  hz_bufsize("the same under dense automation", d, n, 96000, sizes, 4, prep);
  int late = 0, ons = 0; long worst = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    const long off = (hz_ev[i].at + 6000 - 1920) % 6000;
    ons++;
    if (off > 0){ late++; if (off > worst) worst = off; }
  }
  hz_checkf(ons > 0 && late == 0, "and every hit is on its step",
            "%d of %d off the grid, worst %ld samples", late, ons, worst);
  hz_shutdown();
  return hz_report();
}

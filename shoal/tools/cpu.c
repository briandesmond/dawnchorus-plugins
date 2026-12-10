/* Shoal at its busiest stays well inside its CPU budget. See
   ../../seabed/tools/cpu.h for the budget and why. */
#include "harness.h"
#include "../../seabed/tools/cpu.h"

static void busiest(void){
  hz_param(HZ_G_RATE, 6);                      /* 1/64 */
  hz_param(HZ_G_LENGTH, 32);
  for (int L = 0; L < HZ_LANES; L++){
    hz_param(hz_lane(L, HZ_L_HITS), 32);
    hz_param(hz_lane(L, HZ_L_RATE), 2);        /* x2 */
    hz_param(hz_lane(L, HZ_L_REPEATS), 50);    /* flams */
    hz_param(hz_lane(L, HZ_L_ACCENT), 50);
    hz_param(hz_lane(L, HZ_L_RANDVEL), 100);
    hz_param(hz_lane(L, HZ_L_HUMANIZE), 100);
    hz_param(hz_lane(L, HZ_L_SWING), 100);
    hz_param(hz_lane(L, HZ_L_DRIFT), 1);
  }
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: cpu <Shoal binary>\n"); return 2; }
  return cpu_main(argv[1], busiest);
}

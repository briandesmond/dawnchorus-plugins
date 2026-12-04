/* One attack per step, with the wave rotating.
 *
 * The motion test records the LOWEST key on each step, which is enough to
 * identify the phrase and blind to a step that fires twice: a duplicate note
 * at the same step and the same key changes nothing it looks at. This counts
 * the attacks instead, at every Cycle and every pattern length, with the
 * anchor off (so the count is the wave alone) and on (so the anchor's root is
 * accounted for exactly once per anchor step).
 *
 * Reported as "every other loop plays all the notes twice"; not reproduced,
 * and this is the check that would see it if it comes back.
 */
#include <string.h>
#include "harness.h"

static void run(int len, int rot, int cycle, int anchorOn, const char* path){
  hz_boot(path);
  hz_param(HZ_ANCHOR_ON, anchorOn); hz_param(HZ_STEPS, len);
  hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_WAVE_STEPS, 1.0);
  hz_param(HZ_SPREAD, 0.0);    hz_param(HZ_MUTES, 0.0);
  hz_param(HZ_MOTION_ROTATE, rot); hz_param(HZ_CYCLE, cycle);
  hz_param(HZ_RATE, 0.0625);   hz_param(HZ_DIVISION, 0);
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_clear_events();
  const double sps = hz_sps(0.0625);
  hz_run_samples((long)(sps * len * 6));

  int perStep[256]; memset(perStep, 0, sizeof perStep);
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    if (st >= 0 && st < 256) perStep[st]++;
  }
  const int want = anchorOn ? 2 : 1;   /* the anchor may add its root to a step */
  int worst = 0, worstAt = -1, loops = 6;
  for (int s = 0; s < len * loops && s < 256; s++)
    if (perStep[s] > worst){ worst = perStep[s]; worstAt = s; }
  static const char* NAME[6] = {"1/4","1/2","1","2","3","4"};
  hz_checkf(worst <= want, "one attack per step while the wave rotates",
            "len %d, cycle %s, anchor %d: step %d had %d attacks",
            len, NAME[cycle], anchorOn, worstAt, worst);

  /* And every loop carries the same number of attacks: a loop that plays its
     notes twice has twice the count, whatever the phrase is. */
  int first = -1, bad = -1, badN = 0;
  for (int g = 0; g < loops; g++){
    int tot = 0;
    for (int s = 0; s < len; s++) tot += perStep[g * len + s];
    if (g == 0) first = tot;
    else if (tot != first && bad < 0){ bad = g; badN = tot; }
  }
  hz_checkf(bad < 0, "and every loop carries the same number of attacks",
            "len %d, cycle %s, anchor %d: loop 0 had %d, loop %d had %d",
            len, NAME[cycle], anchorOn, first, bad, badN);
  hz_shutdown();
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: double <plugin>\n"); return 2; }
  for (int cycle = 0; cycle < 6; cycle++)
    for (int anchorOn = 0; anchorOn <= 1; anchorOn++)
      for (int len = 32; len >= 8; len /= 2)
        run(len, 1, cycle, anchorOn, argv[1]);
  run(32, 0, 3, 1, argv[1]);          /* and with the wave standing still */
  return hz_report();
}

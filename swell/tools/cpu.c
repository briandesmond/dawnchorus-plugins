/* Swell at its busiest stays well inside its CPU budget. See
   ../../seabed/tools/cpu.h for the budget and why. */
#include "harness.h"
#include "../../seabed/tools/cpu.h"

static void busiest(void){
  hz_param(HZ_RATE, 0.015625);                 /* 1/64 */
  hz_param(HZ_ANCHOR_ON, 1); hz_param(HZ_WAVES_ON, 1);
  hz_param(HZ_WAVE_STEPS, 1.0);                /* every hit */
  hz_param(HZ_STEPS, 32);
  hz_param(HZ_SPREAD, 0.5); hz_param(HZ_OCTAVES, 2);
  hz_param(HZ_RAND_LENGTH, 1); hz_param(HZ_RAND_VELOCITY, 1);
  hz_param(HZ_HUMANIZE, 1); hz_param(HZ_SWING, 1); hz_param(HZ_MUTES, 0.5);
  hz_param(HZ_SHIFT_HIGH, 3); hz_param(HZ_SHIFT_MID, -5); hz_param(HZ_SHIFT_LOW, 7);
  hz_param(HZ_NOTE_LENGTH, 4);
  hz_note_on(48); hz_note_on(55); hz_note_on(60); hz_note_on(64);
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: cpu <Swell binary>\n"); return 2; }
  return cpu_main(argv[1], busiest);
}

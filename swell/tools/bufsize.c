/* The host's block size must not change what Swell plays: a chord change and
   two knob moves at exact samples, off every block edge, played at four block
   sizes (seabed/tools/bufsize.h). Before 2026-12-18 every event landed at the
   start of its block, and this chord change gave a different note at 32 and
   512 frames. */
#include "harness.h"
#include "../../seabed/tools/bufsize.h"

static void prep(void){
  hz_note_off(60); hz_note_off(64); hz_note_off(67);
  hz_note_off(65); hz_note_off(69); hz_note_off(72);
  hz_param(HZ_VELOCITY, 0.8); hz_param(HZ_MUTES, 0.0);
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: bufsize <plugin>\n"); return 2; }
  hz_boot(argv[1]);
  const HzSched s[] = {
    {   307, HZ_S_ON,  60, 0 }, {   307, HZ_S_ON,  64, 0 }, {   307, HZ_S_ON,  67, 0 },
    { 14069, HZ_S_OFF, 60, 0 }, { 14069, HZ_S_OFF, 64, 0 }, { 14069, HZ_S_OFF, 67, 0 },
    { 14069, HZ_S_ON,  65, 0 }, { 14069, HZ_S_ON,  69, 0 }, { 14069, HZ_S_ON,  72, 0 },
    { 30011, HZ_S_PARAM, HZ_VELOCITY, 0.3 },
    { 52003, HZ_S_PARAM, HZ_MUTES, 0.4 },
    { 70001, HZ_S_OFF, 65, 0 }, { 70001, HZ_S_OFF, 69, 0 }, { 70001, HZ_S_OFF, 72, 0 },
  };
  const uint32_t sizes[] = { 512, 32, 100, 333 };
  hz_bufsize("same notes at every block size", s, (int)(sizeof s / sizeof s[0]),
             96000, sizes, 4, prep);
  hz_shutdown();
  return hz_report();
}

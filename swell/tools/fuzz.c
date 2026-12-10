/* Every parameter moved at random while Swell plays chords, for ten minutes
   of song. See ../../seabed/tools/fuzz.h for what fails it. */
#include "harness.h"
#include "../../seabed/tools/fuzz.h"

/* Now and then let go of the chord and play another of one to four notes. */
static int chords(long block, int* held, int maxHeld){
  static int n = 0, keys[4];
  if (block == 0 || fz_next() % 400 == 0){
    for (int i = 0; i < n; i++) hz_note_off(keys[i]);
    n = 1 + (int)(fz_next() % 4);
    for (int i = 0; i < n; i++){ keys[i] = 36 + (int)(fz_next() % 49); hz_note_on(keys[i]); }
  }
  /* Uniform draws leave Rate slow (most of its range is half notes and
     longer) and switch a voice off half the time, so the fuzz hears little.
     Every so often bring both voices back at a busy rate. */
  if (fz_next() % 300 == 0){
    static const double busy[] = { 0.0625, 0.03125, 0.015625, 0.125 };
    hz_param(HZ_RATE, busy[fz_next() % 4]);
    hz_param(HZ_ANCHOR_ON, 1); hz_param(HZ_WAVES_ON, 1);
  }
  for (int i = 0; i < n && i < maxHeld; i++) held[i] = keys[i];
  return n;
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: fuzz <Swell binary>\n"); return 2; }
  return fuzz_main(argv[1], chords, NULL);
}

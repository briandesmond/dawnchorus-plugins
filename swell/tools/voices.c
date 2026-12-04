/* The two voices: what the Anchor is allowed to play, and that each voice can
 * be switched off without disturbing the other.
 *
 * The Anchor exists to be the fixed thing you hear the wave against. That makes
 * three properties non-negotiable: it only ever plays a note you are holding,
 * it never relocates that note by an octave, and it fires at most once per step.
 */
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* The Anchor sits on the bottom rung; the wave rides an octave above it, so the
   lowest key in a run is the Anchor's and nothing else can reach it. */
static int anchorKey(void){ return hz_lowest_key(); }

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  const double R = 0.125;

  /* ---- 1. the Anchor only plays notes you are holding -------------------- */
  /* Sweep every pattern in the bank: one bad entry in forty-eight is exactly the
     kind of thing that only shows up on the preset nobody tried. */
  {
    int offChord = 0, wandered = 0, patterns = 0, silent = 0;
    for (int pat = 0; pat < 48; pat++){
      fresh(path);
      hz_param(HZ_ANCHOR_PATTERN, pat);
      hz_param(HZ_WAVES_ON, 0.0);        /* Anchor alone, so every note is its own */
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(32, R);
      patterns++;
      int ons = hz_count(1);
      if (ons == 0){ silent++; continue; }
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        int k = hz_ev[i].key;
        if (k != 60 && k != 64 && k != 67){
          /* Same pitch class in another register is the "root changes note"
             bug; anything else is off the chord entirely. */
          if (k % 12 == 0 || k % 12 == 4 || k % 12 == 7) wandered++;
          else offChord++;
        }
      }
    }
    hz_checkf(patterns == 48, "all 48 anchor patterns were exercised", "%d", patterns);
    hz_checkf(silent == 0, "no anchor pattern is silent", "%d silent", silent);
    hz_checkf(offChord == 0, "the Anchor never plays a note off the chord", "%d notes", offChord);
    hz_checkf(wandered == 0, "the Anchor never relocates the root by an octave",
              "%d notes", wandered);
  }

  /* ---- 2. the Anchor holds one rung ------------------------------------- */
  {
    fresh(path);
    hz_param(HZ_WAVES_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_note_on(60); hz_note_on(64); hz_note_on(67);
    hz_run_steps(32, R);
    int keys[16];
    int n = hz_distinct_keys(keys, 16);
    hz_checkf(n == 1 && keys[0] == 60, "the Anchor holds the root and only the root",
              "%d distinct key(s), lowest %d", n, n ? keys[0] : -1);
  }

  /* ---- 3. a rolled chord still finds the root ---------------------------- */
  /* Play the chord in as an arpeggio rather than a block. The settle window
     exists so the Anchor picks the root of the finished chord, not of whatever
     single note happened to arrive first. */
  {
    fresh(path);
    hz_param(HZ_WAVES_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_note_on(67); hz_block();          /* highest first, deliberately */
    hz_note_on(64); hz_block();
    hz_note_on(60);
    hz_run_steps(24, R);
    int keys[16];
    int n = hz_distinct_keys(keys, 16);
    hz_checkf(n >= 1 && keys[0] == 60, "a rolled chord still anchors on the root",
              "lowest key %d, %d distinct", n ? keys[0] : -1, n);
  }

  /* ---- 4. the Anchor fires at most once per step ------------------------- */
  /* The "40 notes instead of 32" report: a third note appearing after every
     two. Checked across the whole bank, not just the pattern that showed it. */
  {
    int worst = 0, worstPat = -1;
    for (int pat = 0; pat < 48; pat++){
      fresh(path);
      hz_param(HZ_ANCHOR_PATTERN, pat);
      hz_param(HZ_WAVES_ON, 0.0);
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_note_on(60);
      hz_run_steps(32, R);
      int perStep[40]; memset(perStep, 0, sizeof perStep);
      double sps = hz_sps(R);
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        long st = (long)(hz_ev[i].at / sps);
        if (st >= 0 && st < 40) perStep[st]++;
      }
      for (int st = 0; st < 32; st++)
        if (perStep[st] > worst){ worst = perStep[st]; worstPat = pat; }
    }
    hz_checkf(worst <= 1, "the Anchor never fires twice in one step",
              "worst %d notes in a step (pattern %d)", worst, worstPat + 1);
  }

  /* ---- 5. choosing an Anchor leaves the wave alone ----------------------- */
  {
    static signed char waveA[40], waveB[40];
    double sps = hz_sps(R);
    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_PATTERN, pass ? 37 : 0);
      hz_param(HZ_ANCHOR_ON, 0.0);       /* wave alone: the Anchor cannot mask it */
      hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
      hz_note_on(60);
      hz_run_steps(32, R);
      signed char* g = pass ? waveB : waveA;
      memset(g, -1, 40);
      for (int i = 0; i < hz_nev; i++){
        if (!hz_ev[i].on) continue;
        long st = (long)(hz_ev[i].at / sps);
        if (st >= 0 && st < 40 && g[st] < 0) g[st] = (signed char)hz_ev[i].key;
      }
    }
    hz_check(memcmp(waveA, waveB, 32) == 0,
             "choosing an Anchor pattern leaves the wave alone", "");
  }

  /* ---- 6. the two voices switch off independently ------------------------ */
  {
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 1.0); hz_param(HZ_WAVES_ON, 0.0);
    hz_param(HZ_STEPS, 16); hz_note_on(60);
    hz_run_steps(16, R);
    int anchorOnly = hz_count(1);
    int lowA = hz_lowest_key();

    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_WAVES_ON, 1.0);
    hz_param(HZ_STEPS, 16); hz_note_on(60);
    hz_run_steps(16, R);
    int waveOnly = hz_count(1);
    int lowW = hz_lowest_key();

    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_WAVES_ON, 0.0);
    hz_param(HZ_STEPS, 16); hz_note_on(60);
    hz_run_steps(16, R);
    int neither = hz_count(1);

    hz_checkf(anchorOnly > 0, "the Anchor sounds on its own", "%d notes", anchorOnly);
    hz_checkf(waveOnly > 0, "the wave sounds on its own", "%d notes", waveOnly);
    hz_checkf(neither == 0, "both off is silent", "%d notes", neither);
    hz_checkf(lowA == 60 && lowW > 60, "each voice keeps its own register",
              "anchor %d, wave %d", lowA, lowW);
  }

  hz_shutdown();
  return hz_report();
}

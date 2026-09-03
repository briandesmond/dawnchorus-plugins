/* The sequencer at sample rates other than 48k, and under a hostile transport.
 *
 * Everything else in this suite runs at 48000 and at a sane tempo, which is the
 * one configuration a bug in this area would not show up in. A step is derived
 * from the sample rate and the tempo, so both are load-bearing:
 *
 *   samplesPerStep = (60 * sampleRate / tempo) * 4 * rate
 *
 * A host is also free to hand over nonsense. Tempo zero arrives routinely while
 * a transport is being set up, and a plugin that divides by it is a plugin that
 * stops for the rest of the session.
 */
#include <math.h>
#include "harness.h"

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  const double R = 0.125;

  /* ---- 1. the grid holds at every sample rate ---------------------------- */
  /* Phase is measured as a SPREAD, not an absolute: the settle window is a
     deliberate constant offset, so what matters is that every note sits the
     same distance from the grid, not that the distance is zero. */
  {
    const double rates[5] = { 44100, 48000, 88200, 96000, 192000 };
    double worst = 0.0; double worstAt = 0;
    int silent = 0;
    for (int i = 0; i < 5; i++){
      hz_sr = rates[i];
      hz_shutdown(); hz_boot(path); hz_clear_events();
      hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVES_ON, 0.0);
      hz_note_on(60);
      hz_run_steps(16, R);
      const double sps = hz_sps(R);
      double lo = 1e18, hi = -1e18; int n = 0;
      for (int k = 0; k < hz_nev; k++){
        if (!hz_ev[k].on) continue;
        double ph = fmod((double)hz_ev[k].at, sps);
        if (ph > sps / 2) ph -= sps;
        if (ph < lo) lo = ph;
        if (ph > hi) hi = ph;
        n++;
      }
      if (n == 0){ silent++; continue; }
      const double spread = (hi - lo) / sps;      /* as a fraction of a step */
      if (spread > worst){ worst = spread; worstAt = rates[i]; }
    }
    hz_sr = 48000;
    hz_checkf(silent == 0, "the sequencer sounds at every sample rate",
              "%d of 5 silent", silent);
    hz_checkf(worst < 0.01, "and lands on the grid at every one",
              "worst spread %.4f of a step, at %.0f Hz", worst, worstAt);
  }

  /* ---- 2. a step is the same LENGTH in seconds, whatever the rate --------- */
  /* The one thing a sample-rate bug changes: 1/8 at 120bpm is 250ms whether
     the card runs at 44.1k or 192k. Measured in samples and converted back. */
  {
    double worstErr = 0.0; double worstAt = 0;
    const double rates[4] = { 44100, 48000, 96000, 192000 };
    for (int i = 0; i < 4; i++){
      hz_sr = rates[i];
      hz_shutdown(); hz_boot(path); hz_clear_events();
      hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVES_ON, 0.0); hz_param(HZ_ANCHOR_PATTERN, 0);
      hz_note_on(60);
      hz_run_steps(16, R);
      long first = -1, second = -1;
      for (int k = 0; k < hz_nev; k++){
        if (!hz_ev[k].on) continue;
        if (first < 0) { first = hz_ev[k].at; continue; }
        if (hz_ev[k].at > first){ second = hz_ev[k].at; break; }
      }
      if (first < 0 || second < 0) continue;
      /* Pattern 0 fires every fourth step, so the gap is four steps of 1/8:
         four times 250ms at 120bpm. */
      const double seconds = (double)(second - first) / rates[i];
      const double err = fabs(seconds - 1.0);
      if (err > worstErr){ worstErr = err; worstAt = rates[i]; }
    }
    hz_sr = 48000;
    hz_checkf(worstErr < 0.002, "a step lasts the same TIME at every rate",
              "worst %.4f s off one second, at %.0f Hz", worstErr, worstAt);
  }

  /* ---- 3. nonsense from the host does not end the session ---------------- */
  /* Tempo zero shows up while a transport is being set up. The failure mode
     worth guarding is not a crash -- it is a sequencer that divides by it,
     lands on a NaN, and never fires again for the rest of the session. */
  {
    const double bad[4]  = { 0.0, -120.0, 1e9, 0.0001 };
    const char*  nm[4]   = { "0", "-120", "1e9", "0.0001" };
    int stopped = 0; const char* firstStopped = "";
    for (int b = 0; b < 4; b++){
      hz_shutdown(); hz_boot(path); hz_clear_events();
      hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0);
      hz_note_on(60);
      hz_run_steps(4, R);

      hz_tempo = bad[b];
      hz_run_samples(48000);                  /* a second of nonsense */
      hz_tempo = 120.0;

      hz_clear_events();
      hz_run_steps(8, R);
      if (hz_count(1) == 0){ stopped++; if (!firstStopped[0]) firstStopped = nm[b]; }
    }
    hz_checkf(stopped == 0, "a nonsense tempo does not stop the sequencer for good",
              "%d of 4 never recovered%s%s", stopped,
              stopped ? ", first: tempo " : "", firstStopped);
  }

  /* ---- 4. and neither does a tempo that keeps moving ---------------------- */
  /* A ramp is the realistic version of the above: the host changes tempo every
     block for the length of a rit. */
  {
    hz_shutdown(); hz_boot(path); hz_clear_events();
    hz_param(HZ_STEPS, 16); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_SYNC, 1.0);
    hz_note_on(60);
    hz_run_steps(4, R);
    for (int i = 0; i < 60; i++){
      hz_tempo = 120.0 - i * 0.8;             /* 120 down to 72 */
      hz_block();
    }
    hz_tempo = 120.0;
    hz_clear_events();
    hz_run_steps(8, R);
    hz_checkf(hz_count(1) > 0, "a tempo ramp leaves the sequencer running",
              "%d notes after the ramp", hz_count(1));
  }

  hz_shutdown();
  return hz_report();
}

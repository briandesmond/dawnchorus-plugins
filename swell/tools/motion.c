/* Motion: the only control allowed to change the pattern over time.
 *
 * Rotate slides the wave through the grid one step at a time; Cycle says how
 * often. The exact claim, and the one that kept breaking, is that the rotation
 * in force on step s is floor(s / perStep) -- so the wave on step s is the
 * unrotated wave on step (s - rotation), and the turn happens ON the boundary
 * rather than a step early.
 *
 *   Cycle    0      1      2     3      4      5
 *   grids   1/4    1/2     1     2      3      4
 *   steps    8     16     32    64     96    128
 */
#include <math.h>
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

static const int PER_STEP[6] = { 8, 16, 32, 64, 96, 128 };

/* Lowest wave key on each step, or -1 for silence. One number per step is
   enough to identify the phrase, and it is stable under the octave spread
   being off. */
/* The SONG position of each step. Measuring a turn as an index into the
   capture cannot see this bug: both runs report the same number by
   construction, because each is counted from its own start. The whole question
   is where the turn lands in the SONG. */
static double beatAt[288];

static void keyPerStep(double rate, signed char* g, int steps){
  memset(g, -1, (size_t)steps);
  double sps = hz_sps(rate);
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    long st = (long)(hz_ev[i].at / sps);
    if (st < 0 || st >= steps) continue;
    if (g[st] < 0 || hz_ev[i].key < g[st]) g[st] = (signed char)hz_ev[i].key;
    if (st < 288) beatAt[st] = hz_ev[i].beat;
  }
}

/* Run the wave alone for `steps` steps at the given Rotate/Cycle. */
static void capture(const char* path, int rotate, int cycle,
                    signed char* g, int steps){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, 32);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_WAVE_STEPS, 1.0);
  hz_param(HZ_SPREAD, 0.0);        /* no octave throws: one key per step */
  hz_param(HZ_MUTES, 0.0);
  hz_param(HZ_MOTION_ROTATE, rotate);
  hz_param(HZ_CYCLE, cycle);
  hz_note_on(60);
  hz_run_steps(steps + 1, 0.125);
  keyPerStep(0.125, g, steps);
}

/* The same, but the chord is pressed `startBeat` into the song with Sync to
   Song ON -- which is simply what happens when you play by hand. */
static void captureFrom(const char* path, int rotate, int cycle,
                        double startBeat, signed char* g, int steps){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, 32);
  hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_WAVE_STEPS, 1.0);
  hz_param(HZ_SPREAD, 0.0);
  hz_param(HZ_MUTES, 0.0);
  hz_param(HZ_SYNC, 1.0);
  hz_param(HZ_MOTION_ROTATE, rotate);
  hz_param(HZ_CYCLE, cycle);
  hz_beatpos = startBeat;           /* fingers land here, not on the barline */
  hz_note_on(60);
  hz_run_steps(steps + 1, 0.125);
  keyPerStep(0.125, g, steps);
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  /* A full revolution at the fastest Cycle is 32 turns of 8 steps. */
static signed char base[288], moved[288];

  /* ---- 1. Rotate off means nothing moves --------------------------------- */
  capture(path, 0, 2, base, 96);
  {
    int differ = 0, compared = 0;
    for (int s = 32; s < 96; s++){
      if (base[s] < 0 && base[s % 32] < 0) continue;
      compared++;
      if (base[s] != base[s % 32]) differ++;
    }
    hz_checkf(compared > 30 && differ == 0, "with Rotate off the pattern repeats exactly",
              "%d of %d steps differed from the first loop", differ, compared);
  }

  /* ---- 2. the rotation in force is floor(step / perStep) ----------------- */
  /* Checked for each Cycle setting that fits in a reasonable run. */
  for (int cyc = 0; cyc <= 3; cyc++){
    int per = PER_STEP[cyc];
    int steps = per * 3 < 150 ? per * 3 : 144;
    capture(path, 1, cyc, moved, steps);
    int wrong = 0, compared = 0, firstWrong = -1;
    for (int s = 0; s < steps; s++){
      int rot = s / per;
      int src = ((s - rot) % 32 + 32) % 32;
      if (moved[s] < 0 && base[src] < 0) continue;
      compared++;
      if (moved[s] != base[src]){
        wrong++;
        if (firstWrong < 0) firstWrong = s;
      }
    }
    hz_checkf(compared > 8 && wrong == 0, "Rotate slides the phrase by exactly one step per cycle",
              "cycle %d (%d steps): %d of %d wrong%s", cyc, per, wrong, compared,
              firstWrong >= 0 ? "" : "");
    if (wrong) hz_checkf(0, "  first disagreement", "step %d", firstWrong);
  }

  /* ---- 3. the turn happens ON the boundary, not a step early ------------- */
  /* The complaint was "motion changes on the 16th step and the 1st step". So:
     every step before the first boundary must match the unrotated pattern, and
     the step AT the boundary must be the one that moves. */
  for (int cyc = 0; cyc <= 1; cyc++){
    int per = PER_STEP[cyc];
    capture(path, 1, cyc, moved, per * 2 + 2);
    int earlyMoves = 0;
    for (int s = 0; s < per; s++)
      if (base[s] >= 0 && moved[s] != base[s]) earlyMoves++;
    hz_checkf(earlyMoves == 0, "nothing moves before the cycle boundary",
              "cycle %d: %d of the first %d steps moved early", cyc, earlyMoves, per);
    /* And at the boundary it really is shifted by one. */
    int atBoundary = moved[per];
    int expect = base[((per - 1) % 32 + 32) % 32];
    hz_checkf(atBoundary == expect, "the step at the boundary is the shifted one",
              "cycle %d: step %d gave %d, expected %d", cyc, per, atBoundary, expect);
  }

  /* ---- 4. Back is the mirror of Forward ---------------------------------- */
  {
    capture(path, -1, 0, moved, 48);
    int wrong = 0, compared = 0;
    for (int s = 0; s < 48; s++){
      int rot = -(s / PER_STEP[0]);
      int src = ((s - rot) % 32 + 32) % 32;
      if (moved[s] < 0 && base[src] < 0) continue;
      compared++;
      if (moved[s] != base[src]) wrong++;
    }
    hz_checkf(compared > 8 && wrong == 0, "Rotate Back slides the other way",
              "%d of %d wrong", wrong, compared);
  }

  /* ---- 5. it is a carousel: a full sweep comes home ---------------------- */
  /* 32 rotations returns the wave to where it started, rather than running off
     the end of the pattern. */
  {
    int per = PER_STEP[0];              /* 8 steps per turn */
    int steps = per * 32 + 4;           /* one whole revolution: 260 steps */
    capture(path, 1, 0, moved, steps);
    int home = per * 32;
    {
      int wrong = 0, compared = 0;
      for (int s = home; s < steps && s < home + 4; s++){
        int src = s % 32;
        if (moved[s] < 0 && base[src] < 0) continue;
        compared++;
        if (moved[s] != base[src]) wrong++;
      }
      hz_checkf(compared > 0 && wrong == 0, "a full revolution brings the wave home",
                "%d of %d steps wrong after 32 turns", wrong, compared);
    }
  }

  /* ---- 6. octave jumps travel with the phrase ---------------------------- */
  /* Spread is Movement's alone, so a jump has to move with the note it belongs
     to. If it were keyed to absolute time the notes would slide but the jumps
     would stay nailed to the timeline, and a shaped phrase would come apart. */
  {
    static signed char jumpBase[64], jumpMoved[64];
    /* Capture the octave (key / 12) rather than the key, so we are looking at
       the jump and not the contour. */
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_WAVE_STEPS, 1.0); hz_param(HZ_OCTAVES, 2.0); hz_param(HZ_SPREAD, 1.0);
    hz_param(HZ_MOTION_ROTATE, 0.0);
    hz_note_on(60);
    hz_run_steps(34, 0.125);
    keyPerStep(0.125, jumpBase, 64);

    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_WAVE_STEPS, 1.0); hz_param(HZ_OCTAVES, 2.0); hz_param(HZ_SPREAD, 1.0);
    hz_param(HZ_MOTION_ROTATE, 1.0); hz_param(HZ_CYCLE, 0.0);
    hz_note_on(60);
    hz_run_steps(34, 0.125);
    keyPerStep(0.125, jumpMoved, 64);

    int wrong = 0, compared = 0;
    for (int s = 0; s < 32; s++){
      int rot = s / PER_STEP[0];
      int src = ((s - rot) % 32 + 32) % 32;
      if (jumpMoved[s] < 0 && jumpBase[src] < 0) continue;
      compared++;
      if (jumpMoved[s] != jumpBase[src]) wrong++;
    }
    hz_checkf(compared > 8 && wrong == 0, "octave jumps travel with the phrase",
              "%d of %d steps kept their jump", compared - wrong, compared);
  }

  /* ---- 7. the holes travel with the notes -------------------------------- */
  /* Skip is a wave control, so a skipped step has to move with the wave. Keyed
     to the absolute step instead, the mask stayed pinned to the bar while the
     contour slid underneath it, and at Skip 90%% -- where only about three of
     thirty-two notes survive -- the audible notes changed RUNG each rotation
     instead of moving. Rotate looked like it was shuffling notes rather than
     sliding a phrase. */
  {
    static signed char plain[160], skipped[160];
    /* With Skip off, rotation is a clean slide; with Skip on, the notes that
       DO sound must be a subset of that same slide, at the same rungs. */
    capture(path, 1, 0, plain, 96);

    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_WAVE_STEPS, 1.0); hz_param(HZ_SPREAD, 0.0); hz_param(HZ_MUTES, 0.9);
    hz_param(HZ_MOTION_ROTATE, 1.0); hz_param(HZ_CYCLE, 0.0);
    hz_note_on(60);
    hz_run_steps(97, 0.125);
    keyPerStep(0.125, skipped, 96);

    int sounded = 0, wrongPitch = 0;
    for (int s = 0; s < 96; s++){
      if (skipped[s] < 0) continue;         /* dropped this step: fine */
      sounded++;
      if (skipped[s] != plain[s]) wrongPitch++;   /* but if it sounds, same note */
    }
    hz_checkf(sounded > 4 && wrongPitch == 0,
              "a skipped wave still travels: what sounds is the unskipped note",
              "%d of %d surviving notes on the wrong rung", wrongPitch, sounded);
  }

  /* ---- 7. the turn belongs to the SONG, not to your fingers -------------- */
  /* Reported: "I turned on rotate and it was happening on the 3rd and 7th beat
     not the 4th and 8th." Two clocks. With Sync to Song on the PATTERN is
     aligned to the song -- armFirstStep sets currentStep from songPosBeats --
     but the rotation counted stepsElapsed, which starts at zero when the chord
     starts. Press the keys halfway through a bar and every turn thereafter
     landed halfway through a bar.

     The turn is found by comparing a rotated run against an UNROTATED one from
     the same start: the first step they disagree on is the turn. Comparing
     consecutive steps of one run instead finds the melody moving, which is
     every other step, and says nothing. */
  {
    static signed char still[288], turning[288];
    const int per = PER_STEP[2];                     /* 1 loop at Length 32 = 32 steps */
    const double starts[2] = { 0.0, 1.0 };           /* on the bar, and a beat late */
    double turnBeat[2] = { -1, -1 };

    for (int i = 0; i < 2; i++){
      captureFrom(path, 0, 2, starts[i], still,   per * 3);
      captureFrom(path, 1, 2, starts[i], turning, per * 3);
      for (int st = 0; st < per * 3; st++)
        if (still[st] >= 0 && turning[st] >= 0 && still[st] != turning[st]){
          turnBeat[i] = beatAt[st];
          break;
        }
    }

    const double cycleBeats = per * 0.5;             /* a 1/8 step is half a beat */
    hz_checkf(turnBeat[0] > 0 && turnBeat[1] > 0 &&
              fabs(turnBeat[0] - turnBeat[1]) < 0.05,
              "Rotate turns with the song, not with when you pressed the keys",
              "pressed on the bar it turned at beat %.2f, pressed a beat later "
              "at beat %.2f", turnBeat[0], turnBeat[1]);
    hz_checkf(turnBeat[0] > 0 && fabs(fmod(turnBeat[0] + 1e-6, cycleBeats)) < 0.05,
              "and it lands on a division of the song, not between them",
              "beat %.2f, cycle is %.0f beats", turnBeat[0], cycleBeats);
  }

  /* ---- 8. and it survives a length change mid-flight --------------------- */
  /* Reported straight after the fix above: changing Sequence Length while it
     plays leaves Rotate out of place.

     The reason is the shape of that fix. The song step is recorded ONCE, when
     the pattern is armed, and everything after is that anchor plus the steps
     taken. But rephaseToBeat re-derives currentStep from the song whenever the
     Length or the Rate changes -- and it did not touch the anchor, so the two
     stopped agreeing the moment you turned either dial. */
  {
    static signed char plainL[288], rotL[288];
    const int per = PER_STEP[2];                     /* 1 loop at Length 32 = 32 steps */
    double turnBeat = -1;

    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0);
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, 1.0);
      hz_param(HZ_SPREAD, 0.0);
      hz_param(HZ_MUTES, 0.0);
      hz_param(HZ_SYNC, 1.0);
      hz_param(HZ_CYCLE, 2);
      hz_param(HZ_MOTION_ROTATE, pass ? 1.0 : 0.0);
      hz_beatpos = 0.0;
      hz_note_on(60);
      hz_run_steps(12, 0.125);                       /* play a while ... */
      hz_param(HZ_STEPS, 16);                        /* ... then shorten it */
      hz_run_steps(per * 3 - 12 + 1, 0.125);
      keyPerStep(0.125, pass ? rotL : plainL, per * 3);
    }
    for (int st = 0; st < per * 3; st++)
      if (plainL[st] >= 0 && rotL[st] >= 0 && plainL[st] != rotL[st]){
        turnBeat = beatAt[st]; break;
      }

    /* Cycle counts loops of Length since 2026-12-10, so after the change to
       16 steps "1 loop" is 16 steps: the turn must land on a whole loop of
       the NEW length, counted from the song's start. */
    const double cycleBeats = 16 * 0.5;
    hz_checkf(turnBeat > 0 && fabs(fmod(turnBeat + 1e-6, cycleBeats)) < 0.05,
              "after a Length change, Rotate turns on whole loops of the new Length",
              "turned at beat %.2f; the cycle is %.0f beats, so it should land "
              "on a multiple of that", turnBeat, cycleBeats);
  }

  /* ---- 9. and a RATE change mid-flight ----------------------------------- */
  /* This is the one the anchor is actually vulnerable to. The drift is
     reckoned as "the song step the pattern started on, plus the steps taken
     since" -- and a Rate change alters what a step is WORTH, so the steps
     counted before the change no longer measure the same distance as the ones
     after. Length is safe for exactly the opposite reason: it changes where the
     loop ends, not how long a step lasts. */
  {
    static signed char plainR[288], rotR[288];
    const int per = PER_STEP[2];
    double turnBeat = -1;

    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0);
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, 1.0);
      hz_param(HZ_SPREAD, 0.0);
      hz_param(HZ_MUTES, 0.0);
      hz_param(HZ_SYNC, 1.0);
      hz_param(HZ_CYCLE, 2);
      hz_param(HZ_MOTION_ROTATE, pass ? 1.0 : 0.0);
      hz_beatpos = 0.0;
      hz_note_on(60);
      hz_run_steps(8, 0.125);            /* eight steps at 1/8 ... */
      hz_param(HZ_RATE, 0.0625);         /* ... then double the speed */
      hz_run_steps(8, 0.0625);
      hz_param(HZ_RATE, 0.125);          /* ... and back again */
      hz_run_steps(per * 3, 0.125);
      keyPerStep(0.125, pass ? rotR : plainR, per * 3);
    }
    for (int st = 0; st < per * 3; st++)
      if (plainR[st] >= 0 && rotR[st] >= 0 && plainR[st] != rotR[st]){
        turnBeat = beatAt[st]; break;
      }
    const double cycleBeats = per * 0.5;
    hz_checkf(turnBeat > 0 && fabs(fmod(turnBeat + 1e-6, cycleBeats)) < 0.05,
              "a Rate change mid-flight does not move where Rotate turns",
              "turned at beat %.2f; cycle is %.0f beats", turnBeat, cycleBeats);
  }

  /* ---- 10. and a host LOOPING the section --------------------------------
     The transport jumps backward every time a loop turns over, and nothing in
     setTransportInfo notices -- it stores the new position while stepsElapsed
     keeps climbing. The anchor is "song step at arm time plus steps taken", so
     a backward jump leaves it describing a position the song has already left.

     Jumped by 5 beats, deliberately not a whole number of pattern loops: an
     8-beat jump on a 16-step pattern comes back to an equivalent place and
     hides the problem. */
  {
    static signed char plainJ[288], rotJ[288];
    const int per = PER_STEP[2];
    double turnBeat = -1;

    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0);
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, 1.0);
      hz_param(HZ_SPREAD, 0.0);
      hz_param(HZ_MUTES, 0.0);
      hz_param(HZ_SYNC, 1.0);
      hz_param(HZ_CYCLE, 2);
      hz_param(HZ_MOTION_ROTATE, pass ? 1.0 : 0.0);
      hz_beatpos = 0.0;
      hz_note_on(60);
      hz_run_steps(10, 0.125);
      hz_beatpos -= 5.0;                 /* the host loops back */
      hz_run_steps(per * 3, 0.125);
      keyPerStep(0.125, pass ? rotJ : plainJ, per * 3);
    }
    for (int st = 0; st < per * 3; st++)
      if (plainJ[st] >= 0 && rotJ[st] >= 0 && plainJ[st] != rotJ[st]){
        turnBeat = beatAt[st]; break;
      }
    const double cycleBeats = per * 0.5;
    hz_checkf(turnBeat > 0 && fabs(fmod(turnBeat + 1e-6, cycleBeats)) < 0.05,
              "a host looping the section does not move where Rotate turns",
              "turned at beat %.2f; cycle is %.0f beats", turnBeat, cycleBeats);
  }

  /* ---- 11. a host loop of two pattern lengths turns Rotate ONCE per pass --
     Reported: Rate 1/8, Cycle 1 grid, a host loop of eight bars. Each pass of
     the pattern turned the wave once, but every second pass -- the host's
     loop point -- turned it twice, a step apart. The re-anchor after the jump
     took the loop start for the step AFTER the next one, so from then on the
     turn came a step early, and at the loop end it turned once more before the
     jump put it back.

     The rotation on any step must be what the SONG position says, so a looped
     run has to match an unlooped one step for step at the same song beat. The
     harness wraps at block ends, which is the harder case: the step on the
     loop start sounds before the host reports the jump. */
  {
    static signed char plainL[288], loopL[288];
    const double lo = 0.0, hi = 32.0;           /* eight bars of 4/4 */
    const int songSteps = 64;                   /* hi / 0.5 at 1/8 */
    for (int pass = 0; pass < 2; pass++){
      fresh(path);
      hz_param(HZ_ANCHOR_ON, 0.0);
      hz_param(HZ_STEPS, 32);
      hz_param(HZ_HUMANIZE, 0.0);
      hz_param(HZ_WAVE_STEPS, 1.0);
      hz_param(HZ_SPREAD, 0.0);
      hz_param(HZ_MUTES, 0.0);
      hz_param(HZ_SYNC, 1.0);
      hz_param(HZ_CYCLE, 2);
      hz_param(HZ_MOTION_ROTATE, 1.0);
      hz_beatpos = 0.0;
      if (pass){ hz_loop_lo = lo; hz_loop_hi = hi; }
      hz_note_on(60);
      hz_run_steps(pass ? songSteps * 4 : songSteps, 0.125);
      keyPerStep(0.125, pass ? loopL : plainL, pass ? songSteps * 4 : songSteps);
    }
    int wrong = 0, compared = 0, firstWrong = -1;
    for (int st = 0; st < songSteps * 4; st++){
      if (loopL[st] < 0) continue;
      double b = fmod(beatAt[st] - lo + 1e-6, hi - lo);
      int song = (int)lround(b / 0.5) % songSteps;
      if (plainL[song] < 0) continue;
      compared++;
      if (loopL[st] != plainL[song]){ wrong++; if (firstWrong < 0) firstWrong = st; }
    }
    hz_checkf(compared > 150 && wrong == 0,
              "a host loop turns Rotate once per cycle, never twice",
              "%d of %d steps off the song's rotation (first at step %d)",
              wrong, compared, firstWrong);
  }

  /* ---- 12. a rotated note keeps its length and velocity ------------------
     Random Length and Random Velocity belong to the note, like its pitch and
     octave jump. They used to be keyed to the cell, so every turn of Rotate
     moved the notes along and handed each one the length and velocity of the
     cell it landed in -- the phrase kept its pitches and changed its shapes.

     Cycle 1 grid: the second pass is the first turned one step. Every note in
     it must be the note one step earlier in the first pass, in key, velocity
     and length. */
  {
    const int per = PER_STEP[2];
    fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0);
    hz_param(HZ_STEPS, 32);
    hz_param(HZ_HUMANIZE, 0.0);
    hz_param(HZ_WAVE_STEPS, 1.0);
    hz_param(HZ_SPREAD, 0.0);
    hz_param(HZ_MUTES, 0.0);
    hz_param(HZ_SWING, 0.0);
    hz_param(HZ_RAND_LENGTH, 0.8);
    hz_param(HZ_RAND_VELOCITY, 0.8);
    hz_param(HZ_CYCLE, 2);
    hz_param(HZ_MOTION_ROTATE, 1.0);
    hz_note_on(60);
    hz_run_steps(per * 2 + 4, 0.125);
    const double sps = hz_sps(0.125);
    static int key[2][32], vel[2][32]; static long len[2][32];
    for (int p = 0; p < 2; p++) for (int s2 = 0; s2 < 32; s2++){ key[p][s2] = -1; len[p][s2] = -1; }
    for (int i = 0; i < hz_nev; i++){
      if (!hz_ev[i].on) continue;
      long st = (long)(hz_ev[i].at / sps);
      if (st < 0 || st >= 2 * per) continue;
      long off = -1;
      for (int j = i + 1; j < hz_nev; j++)
        if (!hz_ev[j].on && hz_ev[j].id == hz_ev[i].id){ off = hz_ev[j].at; break; }
      const int p = (int)(st / per), s2 = (int)(st % per);
      key[p][s2] = hz_ev[i].key; vel[p][s2] = hz_ev[i].vel;
      len[p][s2] = off < 0 ? -1 : off - hz_ev[i].at;
    }
    int wrong = 0, compared = 0, lens = 0, vels = 0;
    for (int s2 = 0; s2 < per; s2++){
      const int from = (s2 + per - 1) % per;   /* turned one step forward */
      if (key[1][s2] < 0 || key[0][from] < 0) continue;
      if (len[1][s2] < 0 || len[0][from] < 0) continue;
      compared++;
      if (key[1][s2] != key[0][from] || vel[1][s2] != vel[0][from]
          || labs(len[1][s2] - len[0][from]) > 1) wrong++;
      if (len[0][s2] != len[0][from]) lens++;
      if (vel[0][s2] != vel[0][from]) vels++;
    }
    hz_checkf(compared > 8 && lens > 0 && vels > 0 && wrong == 0,
              "Rotate carries each note's length and velocity with it",
              "%d of %d notes changed shape when turned", wrong, compared);
  }

  hz_shutdown();
  return hz_report();
}

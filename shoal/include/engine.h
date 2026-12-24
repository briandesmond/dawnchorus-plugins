#pragma once
#include "types.h"
#include "parameters.h"
#include <vector>

namespace Shoal {

// Eight independent lanes over one clock.
//
// Each lane keeps its OWN step counter and its own phase, rather than being
// indexed off a shared one. That is what makes Rate a polyrhythm control
// instead of a display option: a x2 lane genuinely runs twice through its
// figure while a x1 lane crosses once. With Speed limited to /2, x1 and x2,
// every lane is back at its first step together every two main loops.
class Engine {
public:
  void setSampleRate(double sr);
  void reset();

  // Called once per block, before process(), with the host's parameter values.
  void readParams(const double* values);

  // Advance by `frames` samples and append every note-on and note-off that
  // falls inside the block, each carrying its offset within it.
  // songBeats is the host's position. When the host gives one, every step
  // index is DERIVED from it rather than accumulated -- which is what makes
  // return-to-zero work, and makes an offline bounce identical to playback.
  // loop / loopStart / loopEnd: the host's loop region, when it has one on.
  void process(uint32_t frames, double tempo, double songBeats, bool haveBeats,
               std::vector<Note>& out, bool loop = false,
               double loopStart = 0.0, double loopEnd = 0.0);
  void allNotesOff(std::vector<Note>& out);

  // What the interface draws. Read on the main thread, written here.
  int  currentStep() const { return uiStep; }
  int  currentLoop() const { return uiLoop; }
  // What the interface lights up. seq increments once per fire, so the page
  // can tell a repeat of the same step from a step that has not moved; pos is
  // the figure index that fired, which is what the page tagged its notes with.
  uint32_t fireSeq(int lane) const { return st[lane].fireSeq; }
  int      firePos(int lane) const { return st[lane].firePos; }
  // The column each lane is on, on its OWN clock: a x2 lane walks its row
  // twice as fast as the main playhead, a /2 lane half as fast. -1 before the
  // lane has taken a step.
  int laneColumn(int lane) const {
    const LaneState& s = st[lane];
    if (s.lastIdx < 0 || seqLength <= 0) return -1;
    return static_cast<int>(((s.step % seqLength) + seqLength) % seqLength);
  }

private:
  struct LaneState {
    long long step     = 0;     // the lane step index this position implies
    long long lastIdx  = -1;    // so a step fires once, on the sample it starts
    bool     rearm     = false; // the song just went back: lastIdx may play again
    int32_t  noteId    = -1;    // the note currently sounding, if any
    double   remaining = 0.0;   // samples until it must be closed
    double   onIn      = 0.0;   // samples until it starts (Humanize can put it ahead)
    static constexpr long long NO_GRACE = -(1LL << 62);
    long long graceFor = NO_GRACE;   // the step whose flam grace was played early, if any
    int32_t  graceId   = -1;
    // That grace again, kept across a host jump once it has SOUNDED: a DAW
    // loop wrap lands right after it, and the hit there is its main attack.
    bool     graceKept = false;
    double   graceIn   = 0.0;   // samples until the grace sounds; <= 0 once it has
    uint8_t  key       = 0;
    uint32_t fireSeq   = 0;
    int      firePos   = -1;
  };

  // Everything about one lane step that does not depend on WHEN it is asked:
  // whether it is a hit, and if so its rank, dynamics, flam, velocity and
  // Humanize delay. A pure function of the parameters, the step and the main
  // grid step (for Motion), so the step BEFORE a flam can ask about it and
  // play its grace note early.
  struct Hit {
    bool hit = false, hard = false, ghost = false, flam = false;
    bool rest = false;     // a hit Mutes silenced: nothing plays, the page still lights it
    int pos = -1;
    double split = 0.0;    // flam Timing as a share of the step
    int vel = 0;           // the hit's velocity, after Accent/Ghosts/Random
    int32_t late = 0;      // Humanize, in samples
  };
  Hit hitAt(int lane, long long step, long long grid, double stepSamples) const;
  void fireLaneStep(int lane, int32_t offset, double stepSamples,
                    std::vector<Note>& out);
  void closeLane(int lane, int32_t offset, std::vector<Note>& out);
  // atToo: also drop a note-on AT `at` (a flam grace the main hit caught up
  // with, after a tempo change).
  void retireLane(int lane, int32_t at, std::vector<Note>& out, bool atToo = false);

  double  sampleRate = 48000.0;
  Lane    lanes[LANES];
  LaneState st[LANES];
  // Notes that belong to a LATER block than the one that produced them: a
  // flam's second attack, a humanized or swung note. Held here and emitted
  // in the block they fall in. Pre-sized; the audio thread never allocates.
  std::vector<Note> pending;
  int32_t curFrames = 0;   // this block's length, for retireLane
  double lastBeats = 0.0; bool haveLast = false;   // where the previous block ended, to see a jump
  double sampleBeats = 0.0;   // the last sample played, to see the song go back
  // The host's loop this block, so a flam's grace at the loop end is for the
  // step at the loop start, where the host goes next.
  bool   hostLoop = false;
  double hostLoopStart = 0.0, hostLoopEnd = 0.0, hostGridBeats = 1.0;

  bool  anySolo   = false;
  int   seqLength = 32;
  int   drift[LANES]{};
  int   cycle[LANES]{};
  float globalRate = 0.25f;     // beats per grid step
  float divisionF  = 1.0f;

  long long gridStep = 0;       // the shared clock, for Realign and the UI
  double    internalBeats = 0.0;  // only used when the host offers no timeline
  int32_t   nextNoteId = 1;
  int uiStep = 0, uiLoop = 0;
};

} // namespace Shoal

#pragma once

#include "types.h"
#include "chord_state.h"
#include "anchor.h"
#include "movement.h"
#include "modifiers.h"
#include <array>
#include <vector>

namespace Arpeggio {

class Arpeggiator {
public:
  explicit Arpeggiator(double sampleRate);

  void setSampleRate(double sampleRate);
  void setTempo(double bpm);

  // Generates note events for one process block.
  void process(std::vector<Note>& outputNotes, uint32_t sampleCount);

  void updateAnchorParams(int pattern, bool enabled, float noteLength,
                          uint8_t velocity, int8_t octave);
  void updateMovementParams(int shape, bool enabled, float density, float mutes,
                            float noteLength, uint8_t velocity,
                            int8_t octave, bool withRoot = false);

  // length / velocity / timing / octave, each 0..1.
  // octaveRange is 0, 1 or 2 -- how far Octave Spread is allowed to throw.
  void updateRandomParams(float len, float vel, float humanize,
                          float octave, int octaveRange, bool rerollPerLoop,
                          bool spreadBothWays = false);
  // Amount, the mix control: 0..100 percent of each voice's hits play
  // (seabed::amountKept). 100 plays everything.
  void setMixAmount(int pct) { mixAmount = pct < 0 ? 0 : (pct > 100 ? 100 : pct); }

  // Where the sequencer is right now, for the UI playhead. -1 when idle.
  // The step that last SOUNDED. currentStep has already advanced past it by
  // the time anyone asks, which made the playhead sit one column early.
  int playStep() const { return chordState.hasNotes() ? lastFired : -1; }
  // The loop the LAST FIRED step belonged to -- not the one the sequencer has
  // since moved into. loopCount increments the instant currentStep wraps, so
  // for the whole of a loop's final step the pair (lastFired, loopCount) named
  // a position that never existed: a step from the old loop with the new
  // loop's number. Rotate read that pair and took a step it never took.
  int playLoop() const { return lastFiredLoop; }
  // The rotation the LAST FIRED step actually used. Asking driftOffset() live
  // answers for the step about to play, not the one that just did: stepsElapsed
  // has already moved on, so at every cycle boundary the interface turned one
  // step before the sound did.
  int playDrift() const { return lastFiredDrift; }
  void updateGlobalParams(float rate, int steps, float shuffle,
                          bool retrig, bool syncToSongPos);
  // Drift: how far the wave slides, in steps (0 = off). Cycle: index into
  // {2,4,8,16}, the number of pattern loops one full sweep takes.
  void updateDriftParams(int drift, int cycle);
  // Shift, per row: the Waves' high, mid and low rows and the Anchor, each a
  // fixed slide of that row's notes along the grid, -16..16 steps.
  void updateShiftParams(int high, int mid, int low, int anchor);
  // The one control allowed to re-roll every chance decision at once.
  void setChanceSeed(int seed);

  ChordState& getChordState() { return chordState; }
  int getCurrentStep() const { return currentStep; }

  // songPosBeats is the host timeline in quarter notes.
  // loop / loopStart / loopEnd: the host's loop region, when it has one on.
  void setTransportInfo(double songPosBeats, bool isPlaying, bool valid,
                        bool loop = false, double loopStartBeats = 0.0,
                        double loopEndBeats = 0.0);

private:
  int driftOffset() const;
  long long nextSongStep(double posBeats, double beatsPerStep) const;
  void wrapAtHostLoop();
public:

private:
  double sampleRate;
  double tempo;
  double samplesPerStep;
  double sampleCounter;

  ChordState chordState;
  AnchorEngine anchor;
  MovementEngine movement;

  int anchorPattern;
  bool anchorEnabled = true;
  bool anchorReleasePending = false;   // switched off; close its notes out
  float anchorNoteLength;
  uint8_t anchorVelocity;   // absolute MIDI velocity, 1..127
  int8_t anchorOctave;

  int movementShape;
  bool movementEnabled = true;
  bool movementReleasePending = false;
  float movementDensity;
  float movementNoteLength;
  uint8_t movementVelocity;
  int8_t movementOctave;
  bool movementWithRoot = false;   // Wave Root: the root an octave up joins the pool

  float rate;
  int patternLength;
  float shuffle;
  bool retrig;
  bool syncToSongPos;

  float randLength = 0.0f, randVelocity = 0.0f, weylTiming = 0.0f;
  float randOctave = 0.0f;
  float movementMutes = 0.0f;   // Euclidean, not a chance -- see movement.cpp
  bool  rerollPerLoop = false; // every chance re-thrown each pass; off by default
  int   octaveRange = 0;
  bool  spreadBothWays = false;   // Spread Direction: false Up, true Up + Down
  int   mixAmount = 100;          // Amount, percent of the hits that play
  // Amount's dry half (Brian, 2026-12-18: "0% plays your notes"). A step whose
  // hits Amount thinned, and none kept, hands the gap to the held chord; the
  // next step that plays a hit takes it back. dryCue is what the step just
  // decided: +1 chord in, -1 chord out, 0 no change.
  std::array<bool, 128> dryKey{};
  std::array<int32_t, 128> dryId{};
  bool dryOn = false;
  int  dryCue = 0;
  std::vector<uint8_t> scratchDry;
  int   waveDrift = 0, waveCycle = 3;
  int   rowShift[3] = {0, 0, 0};     // Shift per Waves row, by slot: low, mid, high
  int   anchorShift = 0;             // Shift for the Anchor row
  int   chanceSeed = 0;
  static const double DRIFT_CYCLES[5];

  int currentStep;
  int32_t nextNoteId;
  bool wasPlaying;
  double songPosBeats = 0.0;
  bool songPosValid = false;
  bool loopActive = false;
  double loopStart = 0.0, loopEnd = 0.0;
  // The song step the pattern was armed to, when there was a transport to arm
  // against. Rotate counts from here so its turns belong to the song.
  long long songStepAtStart = 0;
  bool songStepKnown = false;
  bool hadNotes = false;
  int lastFired = -1;
  int lastFiredLoop = 0;
  int lastFiredDrift = 0;
  int loopCount = 0;
  // Steps since this chord began, never folded by the pattern length. Rotate
  // counts these, so where the loop happens to end cannot move the wave.
  long long stepsElapsed = 0;

  // Chord-settle: hold the first step until the chord has stopped growing, so
  // a rolled chord is complete before the Anchor picks the root.
  bool settling = false;
  int  settleChordSize = 0;
  double settleSpent = 0.0;

  std::vector<ActiveNote> activeNotes;

  // Step scratch, reused. These were locals, so every step allocated and freed
  // four vectors on the audio thread.
  std::vector<uint8_t> scratchChord, scratchAnchorNotes, scratchPool;
  std::vector<Note>    scratchAnchorEvents, scratchMovementEvents;
  int waveRanks[3] = {0, 0, 0}, waveSlots[3] = {0, 0, 0};   // per Waves note this step
  double waveNextStart[3] = {0, 0, 0};   // where the note's own line plays next; see stepSequencer
  double waveNextGrid[3]  = {0, 0, 0};   // the same, on the grid: no swing, no Humanise
  std::vector<Note> scratchProbe;        // reserved; the look-ahead's answer

  // Notes the sequencer has decided on but that are not due yet. A step is one
  // event, but the notes it produces are spread across the whole step -- ratchet
  // slots, swing, humanise. A host buffer is typically 128..512 samples while a
  // step at 1/8 and 120bpm is 12000, so nearly every one of those notes falls in
  // a LATER buffer than the step that scheduled it. Emitting them immediately
  // gave them an event time past frames_count, which is out of range: the host
  // is free to drop them or clamp them to the end of the buffer, and a ratchet
  // came out as one note, or as a cluster jammed against the block edge.
  struct PendingNote {
    uint8_t key;
    uint8_t velocity;
    double samplesUntil;      // counts down to zero, then it sounds
    double lengthSamples;
    Voice voice;
    uint8_t lane = 0;         // the Waves row it came from; see ActiveNote
  };
  std::vector<PendingNote> pendingNotes;

  void stepSequencer();
  void computeSamplesPerStep();
  double settleWindow() const;
  // Put the step boundary back on the beat after the step length changes.
  void rephaseToBeat(double oldSamplesPerStep);
  // Where the first step of a new chord lands, given the chord needs `wait`
  // samples to gather first.
  void armFirstStep(double wait);
  void startNote(std::vector<Note>& out, uint8_t key, uint8_t velocity,
                 double lengthSamples, int32_t sampleOffset, double delay, Voice voice,
                 uint8_t lane = 0);
  void scheduleNote(uint8_t key, uint8_t velocity, double lengthSamples,
                    double delay, Voice voice, uint8_t lane = 0);
  // Ends whatever that voice is already holding, so it never stacks on itself.
  // lane -1 ends every lane of the voice.
  void stealVoice(std::vector<Note>& out, Voice voice, int32_t sampleOffset,
                  int lane = -1, int key = -1);
  void advanceActiveNotes(std::vector<Note>& out, double samples, int32_t blockOffset);
  void advancePendingNotes(std::vector<Note>& out, double samples, int32_t blockOffset);
  void releaseAllNotes(std::vector<Note>& out, int32_t sampleOffset);
  // The dry chord: brought in (or matched to the chord held now), or let go.
  void driveDry(std::vector<Note>& out, int32_t sampleOffset);
  void releaseDry(std::vector<Note>& out, int32_t sampleOffset);
  // Close out one voice and drop anything of its still queued.
  void releaseVoice(std::vector<Note>& out, Voice voice, int32_t sampleOffset);
public:
  // Drop every note without emitting. For deactivate(), where there is no
  // output stream left to emit into.
  void panic();
private:
};

} // namespace Arpeggio

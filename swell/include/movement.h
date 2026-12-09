#pragma once

#include "types.h"
#include <array>
#include <vector>

namespace Arpeggio {

struct MovementShape {
  static constexpr int MAX_STEPS = 32;
  int length;
  std::array<uint8_t, MAX_STEPS> noteSequence;
  std::array<int8_t, MAX_STEPS> octaveOffsets;
};

class MovementEngine {
public:
  MovementEngine();

  std::vector<Note> generateMovement(
    int shapeIdx,
    int currentStep,
    int patternLength,
    float density,
    int rotate,
    const std::vector<uint8_t>& availableNotes,
    float mutes,
    int octaveShift,
    uint8_t velocityBase,
    int32_t noteId
  ) const;

  // The same decision, written into a buffer the caller owns. generateMovement
  // is a wrapper around this; the audio thread uses this form so a step does not
  // allocate a vector to carry at most one note.
  void collectMovement(
    int shapeIdx, int currentStep, int patternLength, float density,
    int rotate, const std::vector<uint8_t>& availableNotes,
    float mutes, int octaveShift, uint8_t velocityBase, int32_t noteId,
    std::vector<Note>& out, int* hitRank = nullptr, int* hitCount = nullptr,
    int* slotOut = nullptr
  ) const;

  // Per-row Shift. Each of the three rows (slot 0 low, 1 mid, 2 high) slides
  // its own notes along the grid by rowShift[slot] on top of rotate. The rows
  // are independent lanes, as in Shoal: each plays whatever of its own notes
  // lands on this step, so moving one row never touches another. Up to three
  // notes, highest row first; ranks[i] and slots[i] describe out[i].
  // With all three shifts equal this is exactly collectMovement.
  void collectRows(
    int shapeIdx, int currentStep, int patternLength, float density,
    int rotate, const int rowShift[3], const std::vector<uint8_t>& availableNotes,
    float mutes, int octaveShift, uint8_t velocityBase, int32_t noteId,
    std::vector<Note>& out, int ranks[3], int slots[3], int* hitCount
  ) const;

  // Shift moves a row's notes round the LOOP, not the 32-step grid: the
  // step whose note plays at `step` when the row is shifted by `shift`. A note
  // sliding off the end of the loop comes back at its start, so Shift only
  // ever rearranges the notes you can see (Brian, 2026-12-09). Wrapping at 32
  // pushed notes past a 16-step loop to vanish, and pulled in notes from the
  // hidden half -- which then changed whenever Hits did.
  static int shiftInLoop(int step, int shift, int loopLength) {
    if (loopLength <= 0) return step;
    int s = (step - shift) % loopLength;
    return s < 0 ? s + loopLength : s;
  }

  const MovementShape& getShape(int idx) const;

  // Movement dances around the Anchor, so it gets every chord tone except the
  // root. A single held note has nothing to dance with, so it borrows the
  // octave above.
  // withRoot (Wave Root) adds the root an octave up, so C E G gives E G C.
  static std::vector<uint8_t> danceNotes(const std::vector<uint8_t>& chordNotes,
                                         bool withRoot = false);
  // Allocation-free form for the audio thread.
  static void collectDanceNotes(const std::vector<uint8_t>& chordNotes,
                                std::vector<uint8_t>& out, bool withRoot = false);

private:
  std::array<MovementShape, MOVEMENT_SHAPES> shapes;
  mutable std::vector<Note> rowScratch;   // collectRows' per-row answer; reserved


  void createShape(int idx, const std::vector<uint8_t>& sequence);
};

} // namespace Arpeggio

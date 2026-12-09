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
    std::vector<Note>& out, int* hitRank = nullptr, int* hitCount = nullptr
  ) const;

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


  void createShape(int idx, const std::vector<uint8_t>& sequence);
};

} // namespace Arpeggio

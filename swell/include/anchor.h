#pragma once

#include "types.h"
#include <array>
#include <vector>

namespace Arpeggio {

struct AnchorPattern {
  static constexpr int STEPS = 16;
  std::array<int8_t, STEPS> noteIndices;  // -1 = rest, 0-2 = chord note index
};

class AnchorEngine {
public:
  AnchorEngine();

  int8_t getStepNoteIndex(int patternIdx, int step) const;

  std::vector<uint8_t> evaluateStep(
    int patternIdx,
    int step,
    const std::vector<uint8_t>& chordNotes,
    int octaveShift
  ) const;

  // Same decision, written into a buffer the caller reuses, so the audio thread
  // does not allocate a vector per step just to carry at most one note.
  void collectStep(
    int patternIdx,
    int step,
    const std::vector<uint8_t>& chordNotes,
    int octaveShift,
    std::vector<uint8_t>& out
  ) const;

  const AnchorPattern& getPattern(int idx) const;

private:
  std::array<AnchorPattern, ANCHOR_PATTERNS> patterns;


  void createPattern(int idx, const std::array<int8_t, 16>& noteIndices);
};

} // namespace Arpeggio

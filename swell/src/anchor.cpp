#include "anchor.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Arpeggio {
namespace {

// The bank, as data.
//
// These used to be COMPUTED at construction: a list of hand-written rhythms,
// then a brute-force search over every 16-step mask for the most evenly spaced
// ones, then a prune down to 48. That produced the table below, and the code
// that produced it now lives in tools/gen-banks.cpp.
//
// It is baked in here because a bank has to be the same 48 patterns for every
// user, in every session, forever. Pattern 37 is a name for a rhythm, and a
// saved project means it. Generating it left two ways for that to quietly stop
// being true: the fill was ranked by comparing doubles, so a different compiler
// or architecture could order near-ties differently; and any later edit to the
// generator would silently renumber the whole bank.
//
// To change the bank: edit tools/gen-banks.cpp, run it, paste the result here,
// and understand that you have renumbered every pattern above the change.
const char* const ANCHOR_TABLE[ANCHOR_PATTERNS] = {
"x...x...x...x...",  "x.......x.......",
  "x...............",  "x.x.x.x.x.x.x.x.",
  "xxxxxxxxxxxxxxxx",  "x..x..x..x..x...",
  "x..x..x...x.x...",  "x...x...x...x.x.",
  "x.xx....x.xx....",  "x..x.x..x..x.x..",
  "xx..xx..xx..xx..",  "x.......x...x...",
  "x.x..x.x.x..x.x.",  "xxx.xxx.xxx.xxx.",
  "x.....x.....x...",  "x...xx..x...xx..",
  "x..xx..xx..xx...",  "x.xx.x..x.xx.x..",
  "x......xx......x",  "x..x..x..x..x..x",
  "x.x...x.x.x...x.",  "xx.xx.x.xx.xx.x.",
  "x...xxx.x...xxx.",  "x.xxx...x.xxx...",
  "x..x...x..x.x...",  "x..x.x.x........",
  "x......x........",  "x.....x.........",
  "x....x..........",  "x...x...........",
  "x..x............",  "x.x.............",
  "x....x....x.....",  "x...x...x..x....",
  "x.x.x.x.x.x.x...",  "x.x.x.x.x.x..x..",
  "x.x.x.x.x..x.x..",  "x.x..x..x...x...",
  "x..x..x.x...x...",  "x.x.x.x..x..x...",
  "x..x.x..x...x...",  "x.x.x..x..x..x..",
  "x.x.x..x.x..x...",  "x...x..x...x....",
  "x...x....x......",  "x.x..x...x..x...",
  "x.x..x.x..x..x..",  "x..x....x..x....",
};

}  // namespace

AnchorEngine::AnchorEngine() {
  for (int i = 0; i < ANCHOR_PATTERNS; i++) {
    auto& steps = patterns[static_cast<size_t>(i)].noteIndices;
    for (int s = 0; s < AnchorPattern::STEPS; s++)
      steps[static_cast<size_t>(s)] = (ANCHOR_TABLE[i][s] == 'x') ? 0 : -1;
  }
}

int8_t AnchorEngine::getStepNoteIndex(int patternIdx, int step) const {
  if (patternIdx < 0 || patternIdx >= ANCHOR_PATTERNS) return -1;
  if (step < 0) return -1;
  return patterns[static_cast<size_t>(patternIdx)]
           .noteIndices[static_cast<size_t>(step % AnchorPattern::STEPS)];
}

std::vector<uint8_t> AnchorEngine::evaluateStep(
  int patternIdx,
  int step,
  const std::vector<uint8_t>& chordNotes,
  int octaveShift
) const {
  std::vector<uint8_t> result;
  if (chordNotes.empty()) return result;
  if (getStepNoteIndex(patternIdx, step) < 0) return result;

  // Always the root: the lowest note currently held.
  const int midiNote = static_cast<int>(chordNotes.front()) + (octaveShift * 12);
  if (midiNote >= 0 && midiNote <= 127) {
    result.push_back(static_cast<uint8_t>(midiNote));
  }
  return result;
}

void AnchorEngine::collectStep(
  int patternIdx,
  int step,
  const std::vector<uint8_t>& chordNotes,
  int octaveShift,
  std::vector<uint8_t>& out
) const {
  out.clear();
  if (chordNotes.empty()) return;
  if (getStepNoteIndex(patternIdx, step) < 0) return;

  const int midiNote = static_cast<int>(chordNotes.front()) + (octaveShift * 12);
  if (midiNote >= 0 && midiNote <= 127) {
    out.push_back(static_cast<uint8_t>(midiNote));
  }
}

const AnchorPattern& AnchorEngine::getPattern(int idx) const {
  static AnchorPattern emptyPattern = {};
  if (idx < 0 || idx >= ANCHOR_PATTERNS) return emptyPattern;
  return patterns[static_cast<size_t>(idx)];
}

} // namespace Arpeggio

#include "modifiers.h"
#include <algorithm>
#include <cstdint>
#include "seabed/weyl.h"

namespace Arpeggio {

// Spread over the wave's HITS: step is the note's rank among them and span is
// how many there are, so Spread is a share of the notes you hear at any Hits
// and a thrown note stays thrown, the same way, as Hits moves.
int ModifierEngine::octaveJump(float amount, int range, int step, int phase,
                               int span) {
  if (range <= 0 || amount <= 0.0f) return 0;
  if (range > 2) range = 2;
  if (span <= 0) return 0;
  const int SPAN = std::min(span, PATTERN_LENGTH_MAX);

  // How many of the hits are thrown. Full Spread is an EVEN SHARE of every
  // band, home included -- half the notes at +/-1, two thirds at +/-2 -- so
  // the line keeps a register to be thrown away from.
  const int maxThrown = (SPAN * range) / (range + 1);
  const int m = std::clamp(
      static_cast<int>(std::lround(static_cast<double>(amount) * maxThrown)),
      0, maxThrown);
  if (m <= 0) return 0;

  // CUMULATIVE, so it can be read (Brian, 2026-12-09: "kind of crazy"). Every
  // note has a fixed place in a queue; Spread throws the first m of it. Turning
  // Spread up only adds throws -- a note thrown at 40% is still thrown, the
  // same way, at 45% -- where the old Euclidean pick re-chose every thrown note
  // and its direction on every notch.
  //
  // The queue is the van der Corput order: halves, then quarters, then
  // eighths of the hits (0, 16, 8, 24, 4, 20 ... of 32). Every prefix of it is
  // spread as evenly as nesting allows -- at most two gap lengths -- so the
  // first throws land spread through the phrase, not clumped. The Seed phase
  // rotates the whole queue, so each variant is the same figure, moved.
  int target = (step + phase) % SPAN;
  if (target < 0) target += SPAN;
  int place = -1;
  {
    uint64_t seen = 0;
    int count = 0;
    for (int j = 0; j < 64 && place < 0; j++) {
      int rev = 0;                                   // j's six bits, reversed
      for (int b = 0; b < 6; b++) rev |= ((j >> b) & 1) << (5 - b);
      const int pos = (rev * SPAN) / 64;
      if (seen & (1ULL << pos)) continue;
      seen |= 1ULL << pos;
      if (pos == target) place = count;
      count++;
    }
  }
  if (place < 0 || place >= m) return 0;

  // Which way and how far follow the place in the queue: up, down, up, down,
  // and at +/-2 the second pair of each four goes two octaves. Fixed per note,
  // so it never changes as Spread turns, and balanced at every amount.
  const int band = (range >= 2 && (place / 2) % 2 == 1) ? 2 : 1;
  return (place % 2 == 0) ? band : -band;
}

} // namespace Arpeggio

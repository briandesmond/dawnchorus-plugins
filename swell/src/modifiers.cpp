#include "modifiers.h"
#include <algorithm>
#include <cstdint>
#include "seabed/weyl.h"
#include "seabed/euclid.h"

namespace Arpeggio {

// Spread over the wave's HITS: step is the note's rank among them and span is
// how many there are, so Spread is a share of the notes you hear at any Hits
// and a thrown note stays thrown, the same way, as Hits moves.
int ModifierEngine::octaveJump(float amount, int range, int step, int phase,
                               int span, bool bothWays) {
  if (range <= 0 || amount <= 0.0f) return 0;
  if (range > 2) range = 2;
  if (span <= 0) return 0;
  const int SPAN = std::min(span, PATTERN_LENGTH_MAX);

  // How many of the hits are thrown. Full Spread throws HALF of them, at
  // either Octaves setting, and the knob reads 50% there (Brian, 2026-12-10:
  // reading 100% while half stayed home was a weird UX). It was half at +/-1
  // and two thirds at +/-2; half keeps the line in its own register.
  const int maxThrown = SPAN / 2;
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
  // The queue is seabed::nestedPlace, shared with every count control: halves, quarters,
  // eighths (0, 16, 8, 24, 4 ... of 32), each in the largest gap left. Every prefix of it is
  // spread as evenly as nesting allows -- no gap more than twice another -- so the
  // first throws land spread through the phrase, not clumped. The Seed phase
  // rotates the whole queue, so each variant is the same figure, moved.
  const int place = seabed::nestedPlace(step + phase, SPAN);
  if (place < 0 || place >= m) return 0;

  // Which way and how far follow the place in the queue: up, down, up, down,
  // and at +/-2 the second pair of each four goes two octaves. Fixed per note,
  // so it never changes as Spread turns, and balanced at every amount.
  // Spread Direction Up (2026-12-16) keeps the same queue and the same
  // distances and only drops the sign: every throw goes up, so the line lifts
  // off the chord instead of falling into the bass's register.
  const int band = (range >= 2 && (place / 2) % 2 == 1) ? 2 : 1;
  if (!bothWays) return band;
  return (place % 2 == 0) ? band : -band;
}

} // namespace Arpeggio

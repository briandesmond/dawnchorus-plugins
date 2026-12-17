#pragma once

#include "types.h"
#include <vector>

namespace Arpeggio {

// The chance family. Every one of these is a probability applied per step, and
// every one applies to both voices -- there is no per-voice targeting.
class ModifierEngine {
public:
  // Does this step sound? 1.0 = always. Fixed for a given seed -- re-rolling
  // every pass is handled by Re-roll Each Loop varying the seed itself, which
  // moves every chance in the plugin together rather than this one alone.

  // Octave jump, as a pair of controls that answer separate questions.
  //
  //   range  -- HOW FAR a step may be thrown: 0 (never), 1 (+/-1), 2 (+/-2).
  //   amount -- HOW MANY of the 32 steps get thrown.
  //   phase  -- which rotation of that arrangement, from the Seed control.
  //
  // Cumulative: every note has a fixed place in a queue (an even sequence
  // over the ranks), Spread throws the first m of it, and the direction and
  // distance follow the place (up, down, then at +/-2 two octaves for the
  // next pair). Turning Spread up only ever adds throws.
  //   span   -- how many notes the figure is spread over: the wave's hits, so
  //             "half" means half the notes you hear, at any Hits setting.
  //             32 (the grid) when every step sounds.
  static int octaveJump(float amount, int range, int step, int phase,
                        int span = PATTERN_LENGTH_MAX,
                        bool bothWays = true);
  //   bothWays -- Spread Direction: true throws alternate up and down, false
  //             throws only up (same queue, same distances).
};

} // namespace Arpeggio

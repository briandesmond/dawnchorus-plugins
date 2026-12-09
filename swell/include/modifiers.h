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
  // Euclidean, like Steps and Mutes, and for the same reason: this is the one
  // chance control whose result is DRAWN, as the +1 and -1 badges on the grid.
  // A hash scattered them, so two neighbouring Seeds gave two unrelated
  // scatterings and neither was reachable on purpose. Distributed evenly they
  // read as a figure -- and Seed rotates that figure instead of replacing it.
  //
  // Three layers, each maximally even over the one above:
  //   which steps jump   -- Euclid(k, 32), k = amount * 32
  //   which jump FAR     -- a nested Euclid over those k, at range 2
  //   which way          -- alternating up and down in order, the even 2-colouring
  //   span   -- how many notes the figure is spread over: the wave's hits, so
  //             "half" means half the notes you hear, at any Hits setting.
  //             32 (the grid) when every step sounds.
  static int octaveJump(float amount, int range, int step, int phase,
                        int span = PATTERN_LENGTH_MAX);
};

} // namespace Arpeggio

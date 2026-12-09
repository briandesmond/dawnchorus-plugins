#include "modifiers.h"
#include <algorithm>

namespace Arpeggio {

// Euclidean, over the same 32-step span the gate and the mutes use. The span is
// the pattern's, not the sequence's: Steps decides how much of the pattern you
// hear, and a spread that re-spaced itself as you shortened the loop would be a
// different figure at every length rather than the same one, cropped.
//
// The span is the wave's HITS, and step is the hit's rank among them. It used to
// be the 32-step grid and the raw step, which went wrong as soon as Hits came
// down: the thrown steps and the sounding steps were two separate Euclidean
// figures, so at 8 hits (every fourth step) a quarter of the grid thrown landed
// on every note or on none, depending on the Seed. Over the hits, Spread is a
// share of the notes you hear, and a thrown note stays thrown as Hits moves.
// At full Hits the span is 32 and the rank is the step: the same as before.
int ModifierEngine::octaveJump(float amount, int range, int step, int phase,
                               int span) {
  if (range <= 0 || amount <= 0.0f) return 0;
  if (range > 2) range = 2;
  if (span <= 0) return 0;

  const int SPAN = std::min(span, PATTERN_LENGTH_MAX);

  // How many of the hits are thrown.
  //
  // Full Spread is an EVEN SHARE of every band, home included -- a third each
  // at +/-2, half and half at +/-1 -- which is where the old weighting landed
  // and is the right endpoint. Read as a plain count instead, full threw all
  // 32 and nothing stayed home at all, so the line lost its register: with
  // every note displaced there is nothing left for them to be displaced FROM.
  //
  // So the ceiling is the share that leaves home: range/(range+1) of the span.
  const int maxThrown = (SPAN * range) / (range + 1);       // half the hits, or two thirds at +/-2
  const int k = std::clamp(
      static_cast<int>(std::lround(static_cast<double>(amount) * maxThrown)),
      0, maxThrown);
  if (k <= 0) return 0;

  // Rotation is the Seed. Negative phases wrap the same as movement's rotate.
  int i = (step + phase) % SPAN;
  if (i < 0) i += SPAN;

  // Bresenham: this step is thrown when the ramp i*k/SPAN crosses an integer.
  if ((i * k) % SPAN >= k) return 0;

  // Its rank among the thrown steps, which is what the layers below index. The
  // same quantity movement.cpp calls hitIndex.
  const int idx = (i * k) / SPAN;

  // How far, and which way. Euclid has already said WHICH steps move; these two
  // say what happens to them, and they are read off the same even sequences
  // Velocity and Length use, indexed by the rank.
  //
  // Not a counting pattern, and that is the whole point. Anything modular here
  // resonates with the wave's own ladder, because both periods are fixed and a
  // 32-step pattern never plays long enough to average the alignment out. A
  // straight 4-cycle (+1, -1, +2, -2 by rank) locked against a three-rung
  // ladder so hard that every +2 landed on one rung and every -2 on another,
  // and the two-octave setting came out NARROWER than the one-octave setting --
  // 72..108 against 60..108 -- which is the opposite of what the control says.
  // Folding the step index in made it worse: at 50% and +/-2 the thrown steps
  // fell three apart, the sum advanced by four every time, and all eleven
  // jumps came out +1.
  //
  // An irrational slope cannot resonate with an integer period at all. Checked
  // across ladders of two to eight rungs: +/-2 now spans wider than +/-1 in
  // every one of them, and both halves stay balanced at every amount.
  const int band = (range >= 2 && weyl01(WEYL_B, idx) < 0.5) ? 2 : 1;
  return (weyl01(WEYL_A, idx) < 0.5) ? band : -band;
}

} // namespace Arpeggio

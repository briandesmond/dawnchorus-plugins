#pragma once
// Seabed: what Swell and Shoal both stand on.
//
// This header is SHARED SOURCE, not a copy. It moved here out of Swell's
// types.h on 2026-09-02, when Shoal turned out to need the same two slopes for
// the same reason. A fix here reaches both products; there is no second copy to
// forget. The reasoning below is Swell's, kept verbatim because it is what the
// constants mean and it is equally binding on Shoal.
#include <cmath>

namespace seabed {

// The continuous cousin of a Euclidean rhythm.
//
// Euclid asks whether step i crosses an integer multiple of k/n -- a threshold
// on the fractional part of i*k/n. Give that sawtooth an IRRATIONAL slope and
// keep the value instead of thresholding it, and the same machine hands back a
// per-step amount rather than a yes or no. The three-gap theorem is what makes
// both work: it is why a Euclidean rhythm has only two inter-onset intervals,
// and why these values fill 0..1 about as evenly as a sequence can.
//
// That evenness is the point. A hash clumps -- three loud notes in a row, then
// nothing near the top of the range for a bar. This covers the range instead,
// and rotating i walks to a related arrangement rather than an unrelated one,
// which is what makes the Seed a musical control rather than a lottery ticket.
// Two slopes, because two controls sharing one slope at different offsets are
// rotations of a single walk and would rise and fall together audibly.
//
// Both measured over the 32 steps that actually matter here, rather than
// argued from theory. Largest hole left in 0..1: golden 5.6%, sqrt(2)-1 4.2%.
// Correlation between the two: 0.075. The plastic number's reciprocals -- the
// textbook pair for a 2D low-discrepancy sequence -- decorrelate no better
// (0.068) and are twice as lumpy on their own (12.8% and 10.6%), so the
// obvious pair is also the right one.
constexpr double WEYL_A = 0.6180339887498948;   // golden ratio conjugate
constexpr double WEYL_B = 0.4142135623730950;   // sqrt(2) - 1

// The index is 26 bits: 6 for the STREAM and 20 for the position within it.
// See weylIndex below, which is the only correct way to build one.
constexpr long long WEYL_POS_BITS  = 20;                       // 1,048,576
constexpr long long WEYL_POS_MASK  = (1LL << WEYL_POS_BITS) - 1;
constexpr long long WEYL_STREAM_MASK = 0x3F;                   // 64 streams
constexpr long long WEYL_INDEX_MASK  = (1LL << 26) - 1;

inline double weyl01(double alpha, long long i) {
  // Bounded so a long session cannot walk the index out to where a double
  // stops resolving the fractional part. A million positions per stream is
  // hours of music; 26 bits still leaves a double 27 bits of fraction.
  const double x = alpha * static_cast<double>(i & WEYL_INDEX_MASK);
  return x - std::floor(x);
}

// TWO CONTROLS MUST NOT SHARE A SLOPE. Sharing one at different offsets makes
// them rotations of a single walk, and they rise and fall together in a way you
// can hear -- see Swell's Random Velocity / Random Length pair, which is why
// there are two constants and not one.
//
// The index a caller passes is its own business, but it has to be INJECTIVE
// across everything sharing a slope. Swell composes it as
// `step + phase + voice * 13`, which is safe for two voices. Shoal has eight
// lanes on a 32-step grid, where `loop*32 + step + lane*13` collides -- lane 1
// step 13 lands on lane 0 step 26 -- so a lane needs its own range rather than
// a small additive offset. This helper reserves the high bits for the stream
// and leaves 16 bits (65536 positions) for position within it.
inline long long weylIndex(int stream, long long position) {
  // The constants above are the layout, and this is the only place that builds
  // it. It said `stream << 16` with `position & 0xFFFF` long after those
  // constants moved to 20 bits: the C++ and the JS mirror in ui/core.js then
  // built DIFFERENT indices from the same arguments, so every "how many of
  // them, and which" answer on screen came from a different Weyl position than
  // the one the engine played. Shoal drew a flam on the wrong hit.
  return ((static_cast<long long>(stream) & WEYL_STREAM_MASK) << WEYL_POS_BITS)
       | (position & WEYL_POS_MASK);
}

} // namespace seabed

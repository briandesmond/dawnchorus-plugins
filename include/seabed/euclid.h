#pragma once
// Seabed: the thresholded half of the same machine weyl.h describes.
//
// Euclid answers WHICH STEPS; Weyl answers HOW MUCH, or whether a thing that
// already exists happens this pass. Keep the boundary: using Weyl to place
// steps gives you approximately-even instead of the three-gap theorem's
// provably-even, which is strictly worse.
#include <cstdint>

namespace seabed {

// E(k, n) in the threshold form: step i is a hit when i*k/n crosses an integer.
// Seeded at n-k so the figure starts ON a hit, which is what every caller
// wants -- a rhythm whose first step is silent reads as the wrong rotation
// rather than as a phase choice.
//
// Returns a bitmask, so n is capped at 32. That is the same cap Swell's
// PATTERN_LENGTH_MAX carries and Shoal's grid is 32 wide, so it is the real
// limit of both products rather than an arbitrary one.
inline uint32_t euclid(int k, int n) {
  if (n <= 0 || k <= 0) return 0u;
  if (n > 32) n = 32;
  if (k >= n) return (n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1u);
  uint32_t out = 0u;
  int bucket = n - k;
  for (int i = 0; i < n; i++) {
    bucket += k;
    if (bucket >= n) { bucket -= n; out |= (1u << i); }
  }
  return out;
}

inline bool hit(uint32_t figure, int step) {
  return step >= 0 && step < 32 && (figure & (1u << step)) != 0u;
}

// Rotate a figure of length n left by r steps.
inline uint32_t rotate(uint32_t figure, int n, int r) {
  if (n <= 0 || n > 32) return figure;
  const uint32_t mask = (n == 32) ? 0xFFFFFFFFu : ((1u << n) - 1u);
  r = ((r % n) + n) % n;
  if (r == 0) return figure & mask;
  return ((figure >> r) | (figure << (n - r))) & mask;
}

// How many hits fall strictly before `step`. This is what indexes a NESTED
// Euclid: Mutes drops m of the k hits, spread Euclidean across the HITS
// themselves rather than across the steps -- which is what makes it a second
// distribution and not merely a second gate.
inline int hitsBefore(uint32_t figure, int step) {
  if (step <= 0) return 0;
  if (step > 32) step = 32;
  const uint32_t below = (step == 32) ? 0xFFFFFFFFu : ((1u << step) - 1u);
  uint32_t v = figure & below;
  int n = 0;
  while (v) { v &= (v - 1u); n++; }
  return n;
}

inline int popcount32(uint32_t v) {
  int n = 0;
  while (v) { v &= (v - 1u); n++; }
  return n;
}

} // namespace seabed

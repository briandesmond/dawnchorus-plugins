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

// A NESTED choice of n of k, for every "how many of them" control (Mutes,
// Accent, Ghosts, Flam, Spread). Each of the k items on the ring has a fixed
// place in a queue: item 0 first, then each next one in the middle of the
// largest gap left (the earliest, on a tie). Choosing n takes places 0..n-1,
// so turning a count up only ADDS items and never moves the ones already
// chosen (Brian, 2026-12-10).
//
// Euclid(n, k) re-spreads the whole set at every n: at k = 16, 12 of the 15
// one-click steps moved an item that was already chosen. The price is
// evenness: Euclid's gaps never differ by more than one; here no gap is more
// than twice another, give or take the one step a whole grid forces (gaps of
// 1, 2 and 3 at some counts). Van der Corput order was tried first and is
// worse off powers of two (gaps 1 to 4 at k = 31).
struct NestedTable {
  signed char place[33][32] = {};  // k up to 32, the grid of both products
  constexpr NestedTable() {
    for (int k = 1; k <= 32; k++) {
      for (int i = 0; i < 32; i++) place[k][i] = -1;
      place[k][0] = 0;
      for (int n = 1; n < k; n++) {
        // Walk the ring from 0: the chosen items in position order.
        int bestStart = 0, bestGap = -1, prev = -1, first = -1;
        for (int p = 0; p < k; p++) {
          if (place[k][p] < 0) continue;
          if (first < 0) first = p;
          if (prev >= 0 && p - prev > bestGap) { bestGap = p - prev; bestStart = prev; }
          prev = p;
        }
        const int wrapGap = first + k - prev;
        if (wrapGap > bestGap) { bestGap = wrapGap; bestStart = prev; }
        const int at = (bestStart + bestGap / 2) % k;
        place[k][at] = static_cast<signed char>(n);
      }
    }
  }
};
inline constexpr NestedTable kNested{};

inline int nestedPlace(int pos, int k) {
  if (k <= 0 || k > 32) return -1;
  pos %= k; if (pos < 0) pos += k;
  return kNested.place[k][pos];
}

inline bool nestedChosen(int n, int k, int pos) {
  if (k <= 0 || n <= 0) return false;
  if (n >= k) return true;
  const int place = nestedPlace(pos, k);
  return place >= 0 && place < n;
}

// Mutes: m of the k hits, nested, and never the FIRST hit. The queue runs
// over the whole ring of k hits starting at the LAST hit (rot 1 puts queue
// place 0 on hit k-1) and skips the downbeat, so the first rest is the last
// hit and m that divides k gives the even Euclidean rests: 4 of 16 rests every
// 4th hit, 8 of 16 every other. m is at most k-1: full Mutes leaves one.
// Both products use this, so Mutes acts the same in each (Brian, 2026-12-10).
template <class Allowed>
bool nestedTake(int n, int k, int ord, int rot, Allowed allowed);
inline bool nestedMuted(int m, int k, int ord) {
  return ord > 0 && ord < k && nestedTake(m, k, ord, 1, [](int o) { return o != 0; });
}

// Is hit `ord` among the first n of the k in the queue (rotated by rot),
// counting only the hits allowed() lets in? So Accent takes n of the hits that
// play, Ghosts n of those left after Accent: a count is a share of what is
// there to take, and turning one control up never moves another's choices,
// except the one hit it takes.
template <class Allowed>
bool nestedTake(int n, int k, int ord, int rot, Allowed allowed) {
  if (n <= 0 || k <= 0 || ord < 0 || ord >= k || !allowed(ord)) return false;
  const int mine = nestedPlace(ord + rot, k);
  int ahead = 0;
  for (int o = 0; o < k; o++)
    if (o != ord && allowed(o) && nestedPlace(o + rot, k) < mine && ++ahead >= n)
      return false;
  return true;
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

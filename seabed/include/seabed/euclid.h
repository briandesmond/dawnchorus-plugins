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
// largest gap left. Choosing n takes places 0..n-1, so turning a count up only
// ADDS items and never moves the ones already chosen (Brian, 2026-12-10).
//
// Ties: while the largest gap stays the same size (a "round"), take the gap
// whose middle is farthest from the items this round already took, then
// farthest from the last of them, then the lowest position; the first of a
// round takes the earliest gap from 0. That spreads each round the way van
// der Corput does, so the queue is even read from EITHER end: at k = 16 it is
// exactly 0 8 4 12 2 10 6 14 1 9 5 13 3 11 7 15. Plain earliest-gap ties
// filled each round left to right, so the last items bunched (heavy Mutes
// rested 12 of 16 as x.........x.x.x.; now x...x...x...x...).
//
// Euclid(n, k) re-spreads the whole set at every n: at k = 16, 12 of the 15
// one-click steps moved an item that was already chosen. The price is
// evenness at some counts, never more than nesting forces.
constexpr int ringDist(int a, int b, int k) {
  const int d = a > b ? a - b : b - a;
  return d < k - d ? d : k - d;
}
struct NestedTable {
  signed char place[33][32] = {};  // k up to 32, the grid of both products
  constexpr NestedTable() {
    for (int k = 1; k <= 32; k++) {
      for (int i = 0; i < 32; i++) place[k][i] = -1;
      place[k][0] = 0;
      int round[32] = {}, nr = 0, lastBest = -1;
      for (int n = 1; n < k; n++) {
        int pts[32] = {}, np = 0;
        for (int p = 0; p < k; p++) if (place[k][p] >= 0) pts[np++] = p;
        auto gapAt = [&](int i) { return (i + 1 < np ? pts[i + 1] : pts[0] + k) - pts[i]; };
        int best = 0;
        for (int i = 0; i < np; i++) if (gapAt(i) > best) best = gapAt(i);
        if (best != lastBest) { nr = 0; lastBest = best; }
        int at = -1, bestMin = -1, bestLast = -1;
        for (int i = 0; i < np; i++) {
          if (gapAt(i) != best) continue;
          const int c = (pts[i] + best / 2) % k;
          if (nr == 0) { at = c; break; }
          int m = k;
          for (int r = 0; r < nr; r++) { const int d = ringDist(c, round[r], k); if (d < m) m = d; }
          const int l = ringDist(c, round[nr - 1], k);
          if (m > bestMin || (m == bestMin && (l > bestLast || (l == bestLast && c < at)))) {
            at = c; bestMin = m; bestLast = l;
          }
        }
        place[k][at] = static_cast<signed char>(n);
        round[nr++] = at;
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

// Mutes: m of the k hits, nested, and never the FIRST hit. The queue is read
// BACKWARDS over the ring (hit k-1 takes place 0, hit 0 place k-1), so the
// first rest is the last hit, the downbeat is the very last in line and is
// skipped, and both light and heavy Mutes come out even: 4 of 16 rests
// xxx.xxx.xxx.xxx., 12 of 16 x...x...x...x.... m is at most k-1: full Mutes
// leaves the downbeat. Both products use this (Brian, 2026-12-10).
template <class Allowed>
bool nestedTakeBack(int n, int k, int ord, Allowed allowed);
inline bool nestedMuted(int m, int k, int ord) {
  return ord > 0 && ord < k && nestedTakeBack(m, k, ord, [](int o) { return o != 0; });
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

// nestedTake read backwards: hit k-1 first. Mutes and Ghosts use it, so a
// ghost falls on the hit before an accent, where a drummer puts one.
template <class Allowed>
bool nestedTakeBack(int n, int k, int ord, Allowed allowed) {
  if (n <= 0 || k <= 0 || ord < 0 || ord >= k || !allowed(ord)) return false;
  const int mine = nestedPlace(k - 1 - ord, k);
  int ahead = 0;
  for (int o = 0; o < k; o++)
    if (o != ord && allowed(o) && nestedPlace(k - 1 - o, k) < mine && ++ahead >= n)
      return false;
  return true;
}

// A share of n hits: pct (0..SHARE_MAX) percent, rounded to the nearest hit
// (half up), and at least one whenever pct is above 0, so the knob always does
// something. Integer arithmetic, so the engine and the graph agree exactly.
// Every "how many of the hits" knob in both products is one of these, and none
// goes past half (Brian, 2026-12-10): past half, Mutes is just fewer Hits, and
// accents, ghosts or flams on most hits stop sounding like accents.
inline constexpr int SHARE_MAX = 50;
constexpr int shareOf(int pct, int n) {
  if (n <= 0 || pct <= 0) return 0;
  if (pct > SHARE_MAX) pct = SHARE_MAX;
  const int c = (pct * n + 50) / 100;
  return c < 1 ? 1 : (c > n ? n : c);
}

// Amount, the mix control (experiment, Brian 2026-12-18): how many of k hits
// still play at pct percent (0..100). Unlike shareOf it reaches every hit at
// 100; at 0 it keeps one, the downbeat. Which ones: the first n places of the nested
// queue, so turning Amount up only ever adds hits, they come in evenly, and
// the downbeat (place 0) is the last to go. Both products use it.
constexpr int amountKeep(int pct, int k) {
  if (k <= 0) return 0;
  if (pct >= 100) return k;
  // Never below one: the downbeat always plays, so Amount thins a loop and
  // never empties it; Bypass is the way out (Brian, 2026-12-18: "I hear
  // nothing with amount set to 0").
  const int c = (pct * k + 50) / 100;
  return c > k ? k : (c < 1 ? 1 : c);
}
inline bool amountKept(int pct, int k, int ord) {
  const int n = amountKeep(pct, k);
  return n >= k || nestedChosen(n, k, ord);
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

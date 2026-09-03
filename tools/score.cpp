/* Score every pattern in both banks, so cutting 64 down to 48 is a judgement
 * about the patterns rather than about their position in the array.
 *
 * The criteria come from what each voice is FOR.
 *
 * The Anchor is the pulse -- the fixed thing the wave is heard against. So it
 * wants: a sane number of hits (a 1-hit anchor barely exists, a 16-hit one is a
 * machine gun), weight on the strong beats, gaps that are even enough to feel
 * like a pulse, and a shape that is not nearly the same as another one.
 *
 * The Wave is the melody. It wants: actual movement rather than a pedal, use of
 * more than one rung, a length that sits interestingly against 32, and again
 * distinctiveness.
 *
 * Every sub-score is 0..1 and they are weighted and summed. The weights are
 * stated in the code and are the arguable part -- the measurements are not.
 */
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

#include "anchor.h"
#include "movement.h"

using namespace Arpeggio;

// ---------------------------------------------------------------------------
namespace {

std::vector<int> hitsOf(const AnchorPattern& p) {
  std::vector<int> h;
  for (int i = 0; i < AnchorPattern::STEPS; i++)
    if (p.noteIndices[i] >= 0) h.push_back(i);
  return h;
}

// How much of the pattern lands on strong metric positions. Downbeats are worth
// 4, the half-beats 2, the rest 1.
double metricScore(const std::vector<int>& hits) {
  if (hits.empty()) return 0.0;
  double got = 0, best = 0;
  for (int s : hits) got += (s % 4 == 0) ? 4.0 : (s % 2 == 0 ? 2.0 : 1.0);
  for (size_t i = 0; i < hits.size(); i++) best += 4.0;   // all on downbeats
  return got / best;
}

// Even gaps feel like a pulse; wildly uneven ones feel like an accident. This
// is 1 for a perfectly even pattern and falls off with the spread of the gaps.
double evennessScore(const std::vector<int>& hits) {
  if (hits.size() < 2) return 0.0;
  std::vector<double> gaps;
  for (size_t i = 1; i < hits.size(); i++) gaps.push_back(hits[i] - hits[i-1]);
  gaps.push_back(16 - hits.back() + hits.front());        // wrap
  const double mean = std::accumulate(gaps.begin(), gaps.end(), 0.0) / gaps.size();
  double var = 0;
  for (double g : gaps) var += (g - mean) * (g - mean);
  var /= gaps.size();
  return 1.0 / (1.0 + std::sqrt(var));
}

// A pattern that is nearly another pattern earns its place less. Distance is
// the smallest Hamming distance to any OTHER pattern, over all rotations.
int minDistanceAnchor(const AnchorEngine& e, int idx) {
  int best = 99;
  for (int j = 0; j < ANCHOR_PATTERNS; j++) {
    if (j == idx) continue;
    for (int rot = 0; rot < 16; rot++) {
      int d = 0;
      for (int s = 0; s < 16; s++) {
        const bool a = e.getPattern(idx).noteIndices[s] >= 0;
        const bool b = e.getPattern(j).noteIndices[(s + rot) % 16] >= 0;
        if (a != b) d++;
      }
      best = std::min(best, d);
    }
  }
  return best;
}

double densityScore(size_t n) {
  // 4..8 hits of 16 is the band that reads as a pulse. Outside it, fall away.
  const double x = static_cast<double>(n);
  if (x < 1) return 0.0;
  if (x >= 4 && x <= 8) return 1.0;
  if (x < 4)  return std::max(0.0, 1.0 - (4.0 - x) * 0.28);
  return std::max(0.0, 1.0 - (x - 8.0) * 0.13);
}

// ---- waves ----------------------------------------------------------------

double movementScore(const MovementShape& s) {
  if (s.length < 2) return 0.0;
  double steps = 0;
  for (int i = 1; i < s.length; i++)
    steps += std::abs(static_cast<int>(s.noteSequence[i]) - static_cast<int>(s.noteSequence[i-1]));
  steps += std::abs(static_cast<int>(s.noteSequence[0])
                  - static_cast<int>(s.noteSequence[s.length-1]));   // wrap
  // 2 per step is the most a 3-slot contour can move; normalise against that.
  return std::min(1.0, (steps / s.length) / 1.34);
}

double rangeScore(const MovementShape& s) {
  bool seen[3] = {false, false, false};
  for (int i = 0; i < s.length; i++) seen[s.noteSequence[i] % 3] = true;
  const int n = (seen[0] ? 1 : 0) + (seen[1] ? 1 : 0) + (seen[2] ? 1 : 0);
  return n == 3 ? 1.0 : (n == 2 ? 0.5 : 0.0);     // a pedal scores nothing
}

double lengthScore(const MovementShape& s) {
  // Against a 32-step grid, a length that divides it repeats predictably; one
  // that does not walks around the bar, which is more interesting but harder to
  // hold onto. Both are wanted; only 1 is dull.
  if (s.length <= 1) return 0.0;
  if (s.length == 2) return 0.55;
  return 1.0;
}

int minDistanceWave(const MovementEngine& e, int idx) {
  const MovementShape& a = e.getShape(idx);
  int best = 99;
  for (int j = 0; j < MOVEMENT_SHAPES; j++) {
    if (j == idx) continue;
    const MovementShape& b = e.getShape(j);
    if (a.length != b.length) { best = std::min(best, a.length); continue; }
    for (int rot = 0; rot < a.length; rot++) {
      int d = 0;
      for (int i = 0; i < a.length; i++)
        if (a.noteSequence[i] != b.noteSequence[(i + rot) % a.length]) d++;
      best = std::min(best, d);
    }
  }
  return best;
}

struct Row { int idx; double score; std::string detail; };

} // namespace

int main(int argc, char** argv) {
  const bool listAll = (argc > 1 && std::string(argv[1]) == "--all");
  AnchorEngine anchors;
  MovementEngine waves;

  // ---- anchors ------------------------------------------------------------
  std::vector<Row> a;
  for (int i = 0; i < ANCHOR_PATTERNS; i++) {
    const auto hits = hitsOf(anchors.getPattern(i));
    const double dens = densityScore(hits.size());
    const double met  = metricScore(hits);
    const double even = evennessScore(hits);
    const double dist = std::min(1.0, minDistanceAnchor(anchors, i) / 4.0);
    // Density and metric weight matter most: an anchor that is not a pulse is
    // not an anchor. Distinctiveness breaks ties.
    const double score = 0.34*dens + 0.28*met + 0.20*even + 0.18*dist;
    char buf[160];
    snprintf(buf, sizeof buf, "%2zu hits  dens %.2f  metric %.2f  even %.2f  uniq %.2f",
             hits.size(), dens, met, even, dist);
    a.push_back({i, score, buf});
  }

  // ---- waves --------------------------------------------------------------
  std::vector<Row> w;
  for (int i = 0; i < MOVEMENT_SHAPES; i++) {
    const MovementShape& s = waves.getShape(i);
    const double mov = movementScore(s);
    const double rng = rangeScore(s);
    const double len = lengthScore(s);
    const double dist = std::min(1.0, minDistanceWave(waves, i) / 2.0);
    // A wave that does not move, or only uses one rung, is not a wave.
    const double score = 0.34*mov + 0.30*rng + 0.16*len + 0.20*dist;
    char buf[160];
    snprintf(buf, sizeof buf, "len %2d  move %.2f  range %.2f  len %.2f  uniq %.2f",
             s.length, mov, rng, len, dist);
    w.push_back({i, score, buf});
  }

  auto byScore = [](const Row& x, const Row& y){ return x.score > y.score; };
  std::sort(a.begin(), a.end(), byScore);
  std::sort(w.begin(), w.end(), byScore);

  auto report = [&](const char* title, std::vector<Row>& v){
    printf("\n===== %s =====\n", title);
    if (listAll) {
      for (size_t i = 0; i < v.size(); i++)
        printf("%3zu.  #%02d  %.3f   %s\n", i+1, v[i].idx + 1, v[i].score, v[i].detail.c_str());
    } else {
      printf("weakest 16 -- the ones to cut:\n");
      for (size_t i = v.size() - 16; i < v.size(); i++)
        printf("   #%02d  %.3f   %s\n", v[i].idx + 1, v[i].score, v[i].detail.c_str());
      printf("\nfor contrast, the strongest 5:\n");
      for (size_t i = 0; i < 5; i++)
        printf("   #%02d  %.3f   %s\n", v[i].idx + 1, v[i].score, v[i].detail.c_str());
    }
    // the cut list, in index order, ready to paste
    std::vector<int> cut;
    for (size_t i = v.size() - 16; i < v.size(); i++) cut.push_back(v[i].idx + 1);
    std::sort(cut.begin(), cut.end());
    printf("\ncut (1-based): ");
    for (size_t i = 0; i < cut.size(); i++) printf("%d%s", cut[i], i+1<cut.size() ? ", " : "\n");
  };

  report("ANCHORS", a);
  report("WAVES", w);

  /* ---------------------------------------------------------------------
     The ranking above cuts a CATEGORY, not the weakest patterns.
     Everything sparse scores low on density, so the naive list removes the
     whole 2-3 hit region in one contiguous run, plus the 16-hit constant
     pulse -- which is the single most distinctive pattern in the bank. A
     bank of 48 near-identical mid-density patterns is worse than 64 with
     range in it, however the arithmetic scores.

     So: band the anchors by hit count and cut the weakest quarter WITHIN
     each band. 64 to 48 is exactly a quarter, so every density of pattern
     survives in proportion -- the bank keeps its extremes and loses its
     also-rans.
     --------------------------------------------------------------------- */
  {
    AnchorEngine e;
    struct B { const char* name; int lo, hi; std::vector<Row> rows; };
    std::vector<B> bands = {
      {"very sparse (1-2)", 1, 2, {}},
      {"sparse (3-4)",      3, 4, {}},
      {"medium (5-6)",      5, 6, {}},
      {"busy (7-8)",        7, 8, {}},
      {"dense (9+)",        9, 99, {}},
    };
    for (const Row& r : a) {
      const auto hits = hitsOf(e.getPattern(r.idx));
      for (B& b : bands)
        if ((int)hits.size() >= b.lo && (int)hits.size() <= b.hi) { b.rows.push_back(r); break; }
    }
    printf("\n\n===== ANCHORS, cutting a quarter of EACH density band =====\n");
    std::vector<int> cut;
    for (B& b : bands) {
      std::sort(b.rows.begin(), b.rows.end(),
                [](const Row& x, const Row& y){ return x.score > y.score; });
      const int n = (int)b.rows.size();
      const int drop = (int)std::lround(n * 0.25);
      printf("  %-18s %2d patterns, drop %d\n", b.name, n, drop);
      for (int i = n - drop; i < n; i++) cut.push_back(b.rows[i].idx + 1);
    }
    std::sort(cut.begin(), cut.end());
    printf("  total dropped: %zu\n  cut (1-based): ", cut.size());
    for (size_t i = 0; i < cut.size(); i++)
      printf("%d%s", cut[i], i+1<cut.size() ? ", " : "\n");
  }
  return 0;
}

/* The shared queue every "how many of the hits" control uses (euclid.h):
 * nested, even, downbeat-safe, for every hit count the grid allows.
 *
 * Checked for k = 2..32 hits and every count up to half (no control goes past
 * 50%), both reading directions: forward (Accent, Flam, Spread) and backward
 * (Mutes, Ghosts).
 *
 *  - nested: count n+1 keeps every hit count n chose;
 *  - Mutes never takes the downbeat;
 *  - a power-of-two count that divides the hits is exactly even (4 of 16 is
 *    every fourth hit), from both ends;
 *  - unevenness, scored as how much longer the longest run of chosen and of
 *    unchosen hits is than an even spread would make it, never gets worse than
 *    it is today (2026-12-10: no single case past 5, 434 in all over both directions). Nesting makes
 *    some unevenness unavoidable (6 of 12 must keep 4 of 12's hits); this
 *    catches a change that makes it worse.
 *
 * Build: c++ -std=c++17 -I../include queue.cpp -o queue
 */
#include "seabed/euclid.h"
#include <algorithm>
#include <cstdio>

static int fails = 0, checks = 0;
static void check(bool ok, const char* what, const char* detail) {
  checks++; if (!ok) fails++;
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail);
}
static int maxRun(const bool* s, int k, bool v) {
  int best = 0, c = 0;
  for (int i = 0; i < 2 * k; i++) { c = (s[i % k] == v) ? c + 1 : 0; best = std::max(best, c); }
  return std::min(best, k);
}

int main() {
  printf("\n  QUEUE\n");
  int notNested = 0, downbeat = 0, unevenPow2 = 0, worst = 0, total = 0;
  char where[96] = "", pow2[96] = "";
  for (int k = 2; k <= 32; k++) {
    for (int n = 1; n <= (k + 1) / 2; n++) {
      bool f[32], m[32];
      for (int o = 0; o < k; o++) {
        f[o] = seabed::nestedChosen(n, k, o);
        m[o] = seabed::nestedMuted(n, k, o);
        if (n > 1 && seabed::nestedChosen(n - 1, k, o) && !f[o]) notNested++;
        if (n > 1 && seabed::nestedMuted(n - 1, k, o) && !m[o]) notNested++;
      }
      if (m[0]) downbeat++;
      const int idleIdeal = (k - 1) / n, takenIdeal = (n + (k - n) - 1) / (k - n);
      const int ef = maxRun(f, k, false) - idleIdeal + maxRun(f, k, true) - takenIdeal;
      const int em = maxRun(m, k, false) - idleIdeal + maxRun(m, k, true) - takenIdeal;
      total += ef + em;
      if (std::max(ef, em) > worst) {
        worst = std::max(ef, em);
        snprintf(where, sizeof where, "%d of %d", n, k);
      }
      if ((n & (n - 1)) == 0 && k % n == 0 && (ef || em)) {
        unevenPow2++;
        if (!pow2[0]) snprintf(pow2, sizeof pow2, "%d of %d", n, k);
      }
    }
  }
  char d[200];
  snprintf(d, sizeof d, "%d breaks", notNested);
  check(notNested == 0, "a count turned up only adds hits", d);
  snprintf(d, sizeof d, "%d counts take it", downbeat);
  check(downbeat == 0, "Mutes never takes the downbeat", d);
  snprintf(d, sizeof d, unevenPow2 ? "%d uneven, first %s" : "%d uneven", unevenPow2, pow2);
  check(unevenPow2 == 0, "2, 4, 8, 16 of a multiple of them is exactly even", d);
  snprintf(d, sizeof d, "worst %d (%s), total %d (limits 5, 434)", worst, where, total);
  check(worst <= 5 && total <= 434, "no count is less even than it was", d);
  printf("\n%s  %d checks, %d failed\n", fails ? "FAIL" : "OK", checks, fails);
  return fails ? 1 : 0;
}

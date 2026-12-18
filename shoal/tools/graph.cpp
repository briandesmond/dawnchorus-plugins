/* The grid draws what the engine plays.
 *
 * Shoal's grid is a second implementation of the engine's choices, in
 * JavaScript: which hits play, which are accented, ghosted or flammed, how
 * loud each attack is, and where a flam's second attack lands. When the two
 * drift apart the grid shows a pattern the plugin does not play. This plays
 * random settings of one lane through the engine, asks the real ui.html
 * (headless Chrome, seabed/tools/inpage) what it draws for the same settings,
 * and requires every step to agree.
 */
#include "engine.h"
#include "parameters.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include "../../seabed/tools/inpage.h"
using namespace Shoal;

static int fails = 0, checks = 0;
static void check(bool ok, const char* what, const char* detail) {
  checks++; if (!ok) fails++;
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail);
}

static unsigned lcg = 4242u;
static int pick(int lo, int hi) { lcg = lcg * 1103515245u + 12345u; return lo + (int)((lcg >> 8) % (unsigned)(hi - lo + 1)); }

/* One loop of lane 1 at 120 BPM, 1/16: per step, each attack's velocity and
   where a flam's second attack lands, in the form graph.js writes. */
static std::string engineRow(const int* c) {
  Engine e; e.setSampleRate(48000);
  std::vector<double> v(ParameterManager::TOTAL_PARAMS);
  for (int i = 0; i < ParameterManager::TOTAL_PARAMS; i++) v[i] = ParameterManager::getInfo(i).defaultValue;
  for (int L = 1; L < LANES; L++) v[laneParamId(L, LaneParam::HITS)] = 0;
  v[laneParamId(0, LaneParam::HITS)] = c[0];    v[laneParamId(0, LaneParam::MUTES)] = c[1];
  v[laneParamId(0, LaneParam::ACCENT)] = c[2];  v[laneParamId(0, LaneParam::GHOSTS)] = c[3];
  v[laneParamId(0, LaneParam::REPEATS)] = c[4]; v[laneParamId(0, LaneParam::RAND_VELOCITY)] = c[5];
  v[laneParamId(0, LaneParam::FLAM_TIME)] = c[6]; v[laneParamId(0, LaneParam::VELOCITY)] = c[7];
  v[globalId(Global::AMOUNT)] = c[8];   // Mix Amount
  const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0, step = 6000.0;
  const int blocks = (int)std::lround(8.0 / bpb);
  std::vector<std::pair<long, int>> at[32];
  std::vector<Note> out;
  std::vector<std::pair<long, int>> ons;
  for (int i = 0; i < blocks; i++) {
    e.readParams(v.data()); out.clear();
    e.process(128, tempo, i * bpb, true, out);
    for (const Note& n : out)
      if (n.on) ons.push_back({ (long)i * 128 + n.sampleOffset, n.velocity });
  }
  // Each attack to its step (no Rotate or Humanize here, so column = figure
  // step). A flam is two attacks under 3/4 of a step apart: its main hit is ON
  // its step and the grace just ahead, except the first flam after play,
  // whose grace is on the step and main Timing later. The next loop's
  // downbeat grace lands at step 32 and is left out.
  std::sort(ons.begin(), ons.end());
  const long S = (long)step;
  auto onGrid = [&](long t) { const long r = ((t % S) + S) % S; return r <= 2 || r >= S - 2; };
  auto stepOf = [&](long t) { return (t + 2) / S; };
  // An off-grid attack is a flam's grace, played just ahead of the on-grid
  // main hit it belongs to, at 70% of its velocity -- or, for a flam that had
  // no step before it, the main hit Timing after an on-grid grace.
  auto grace = [](int g, int m) { return g == std::max(1, (int)std::lround(m * 0.70)); };
  std::vector<int> owner(ons.size(), -1);   // index of the main hit an attack belongs to
  for (size_t j = 0; j < ons.size(); j++) {
    if (onGrid(ons[j].first)) continue;
    const size_t nx = j + 1, pv = j - 1;
    if (nx < ons.size() && onGrid(ons[nx].first) && ons[nx].first - ons[j].first <= 0.55 * step &&
        grace(ons[j].second, ons[nx].second))
      owner[j] = (int)nx;
    else if (j > 0 && onGrid(ons[pv].first) && ons[j].first - ons[pv].first <= 0.55 * step &&
             grace(ons[pv].second, ons[j].second))
      owner[pv] = (int)j, owner[j] = -2;   // fallback: the on-grid one is the grace
    else owner[j] = -3;                     // a grace whose main is past the window
  }
  for (size_t j = 0; j < ons.size(); j++) {
    if (owner[j] == -3 || owner[j] == -2) continue;
    if (owner[j] >= 0) {                    // a grace, with its main
      const size_t m = (size_t)owner[j];
      const long gs = onGrid(ons[m].first) ? stepOf(ons[m].first) : stepOf(ons[j].first);
      if (gs >= 0 && gs < 32) { at[gs].push_back(ons[std::min(j, m)]); at[gs].push_back(ons[std::max(j, m)]); }
      continue;
    }
    bool isMainOfGrace = false;
    for (size_t q = 0; q < ons.size(); q++) if (owner[q] == (int)j) isMainOfGrace = true;
    if (isMainOfGrace) continue;
    const long gs = stepOf(ons[j].first);
    if (gs >= 0 && gs < 32) at[gs].push_back(ons[j]);
  }
  std::string row;
  for (int p = 0; p < 32; p++) {
    if (p) row += ' ';
    if (at[p].empty()) { row += '.'; continue; }
    for (size_t j = 0; j < at[p].size(); j++) { if (j) row += '/'; row += std::to_string(at[p][j].second); }
    if (at[p].size() == 2) {
      char b[32]; snprintf(b, sizeof b, "@%.4f", (at[p][1].first - at[p][0].first) / step);
      row += b;
    }
  }
  return row;
}

/* Equal, letting a flam's split differ by 0.002 of a step (sample rounding). */
static bool same(const std::string& a, const std::string& b) {
  std::vector<std::string> ta, tb; char buf[64]; int off;
  for (const char* p = a.c_str(); sscanf(p, "%63s%n", buf, &off) == 1; p += off) ta.push_back(buf);
  for (const char* p = b.c_str(); sscanf(p, "%63s%n", buf, &off) == 1; p += off) tb.push_back(buf);
  if (ta.size() != tb.size()) return false;
  for (size_t i = 0; i < ta.size(); i++) {
    const size_t ka = ta[i].find('@'), kb = tb[i].find('@');
    if (ta[i].substr(0, ka) != tb[i].substr(0, kb)) return false;
    if ((ka == std::string::npos) != (kb == std::string::npos)) return false;
    if (ka != std::string::npos &&
        std::fabs(atof(ta[i].c_str() + ka + 1) - atof(tb[i].c_str() + kb + 1)) > 0.002) return false;
  }
  return true;
}

int main() {
  printf("\n  GRAPH\n");
  const int N = 80;
  std::vector<std::vector<int>> cfg(N);
  std::string input = "{\"cfgs\":[";
  for (int i = 0; i < N; i++) {
    cfg[i] = { pick(0, 32), pick(0, 60), pick(0, 60), pick(0, 60), pick(0, 60),
               pick(0, 100), pick(0, 100), pick(40, 127) };
    if (i < 4) cfg[i][7] = 120;   /* loud lanes: Accent pushes past 127 */
    cfg[i].push_back(i % 2 ? pick(0, 100) : 100);   /* Mix Amount on half of them */
    input += i ? ",[" : "[";
    for (int j = 0; j < 9; j++) { if (j) input += ','; input += std::to_string(cfg[i][j]); }
    input += ']';
  }
  input += "]}";
  int skipped = 0;
  char* page = inpage_run("../../seabed/tools/inpage", "../ui/ui.html", "graph.js",
                          input.c_str(), nullptr, &skipped);
  if (!page) {
    if (skipped) { printf("  SKIP the graph check: no Chrome on this machine\n"); return 0; }
    check(false, "the grid ran in the page", "");
    return 1;
  }
  int differ = 0, first = -1; std::string fe, fp;
  char* line = page;
  for (int i = 0; i < N; i++) {
    char* nl = line ? strchr(line, '\n') : nullptr;
    if (nl) *nl = 0;
    const std::string eng = engineRow(cfg[i].data());
    if (!line || !same(eng, line)) {
      if (first < 0) { first = i; fe = eng; fp = line ? line : "(none)"; }
      differ++;
    }
    line = nl ? nl + 1 : nullptr;
  }
  char d[96]; snprintf(d, sizeof d, "%d of %d settings differ", differ, N);
  check(differ == 0, "the grid draws what the engine plays", d);
  if (differ) {
    const auto& c = cfg[first];
    printf("       first: hits %d mutes %d accent %d ghosts %d flam %d random %d timing %d velocity %d\n"
           "       engine %s\n       grid   %s\n", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7],
           fe.c_str(), fp.c_str());
  }
  free(page);
  printf("\n%s  %d checks, %d failed\n", fails ? "FAIL" : "OK", checks, fails);
  return fails ? 1 : 0;
}

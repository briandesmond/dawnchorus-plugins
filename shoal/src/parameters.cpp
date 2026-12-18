#include "parameters.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>

namespace Shoal {
namespace {

std::array<ParamInfo, ParameterManager::TOTAL_PARAMS> INFOS{};
// The id and module strings are built once and owned here: ParamInfo holds
// const char* into these, so they have to outlive every host query. A local
// snprintf into a temporary would hand the host a dangling pointer that
// usually still reads correctly, which is the worst kind of bug to have.
std::array<char[24], ParameterManager::TOTAL_PARAMS> ID_TEXT{};
std::array<char[12], LANES> MODULE_TEXT{};
bool ready = false;

// The General MIDI percussion map, ASCENDING -- lane 0 is the lowest note and
// the interface draws it at the BOTTOM, so pitch rises up the screen the way it
// does in a piano roll and the way a drum rack lays a kit out.
//
// Not a rule: every lane's note is a parameter. But a first open should make a
// recognisable beat on any GM-mapped kit rather than eight copies of C1.
// NOTE_MAPS[0] (parameters.h). A new instance may start on another map (see
// ShoalPlugin::init); this stays the parameter's default either way.
constexpr const uint8_t (&DEFAULT_NOTE)[LANES] = NOTE_MAPS[0];
constexpr int     DEFAULT_HITS[LANES] = {  8,  5,  4,  2, 22,  5,  6,  1 };
// The ride starts silent, as it did when it started with 0 hits.
constexpr int     DEFAULT_MUTE[LANES] = {  0,  0,  0,  0,  0,  0,  0,  1 };
constexpr int     DEFAULT_ROT [LANES] = {  0,  2,  8, -8,  0,  0, 12,  0 };   // -8 was 24: the same place, said the short way

struct LaneSpec { const char* id; const char* name; double def, lo, hi; bool stepped; };

// One row per lane parameter, in LaneParam order. Defaults that vary per lane
// are patched in below; the rest are the same for every lane.
constexpr LaneSpec LANE_SPEC[] = {
  { "mute",     "Mute",      0,   0,   1,   true  },
  { "solo",     "Solo",      0,   0,   1,   true  },
  { "note",     "Note",     36,   0, 127,   true  },   // every MIDI note: a kit is not always General MIDI
  { "hits",     "Hits",      8,   1,  32,   true  },   // 1 up: an empty lane is a muted one (Brian, 2026-12-10)
  // Mutes, Flam Count, Accent and Ghosts are percent knobs, 0..50% of the
  // hits each can take (seabed::shareOf). They were counts 0..32 until 2026-12-10;
  // ParameterManager::sharesFromCounts converts an older state.
  { "mutes",    "Mutes",     0,   0,  50,   true  },
  // Shown as Shift: the figure's fixed offset. Motion's Rotate is the walk.
  // The id stays "rotate" so saved states and automation still find it.
  { "rotate",   "Shift",     0, -16,  16,   true  },   // signed: left or right of where the figure sits
  { "repeats",  "Flams",         0,   0,  50,   true  },
  { "accent",   "Accents",   0,   0,  50,   true  },
  { "speed",    "Speed",     1,   0,   2,   true  },   // index into SPEED_TIME: /2, x1, x2
  { "velocity", "Velocity",100,   1, 127,   true  },
  { "randvel",  "Velocity Random", 0, 0, 100, false },   // as Swell names it
  { "swing",    "Swing",     0,   0, 100,   false },
  { "humanize", "Humanize",  0,   0, 100,   false },
  { "drift",    "Rotate",    0,  -1,   1,   true  },   // the window and Swell say Rotate; the id stays "drift"
  { "cycle",    "Cycle",     2,   0,   4,   true  },
  { "flamtime", "Flam Timing", 29, 0, 100,   false },   // reads 25% (Brian, 2026-12-17; was 50 = 33%)
  { "ghosts",   "Ghosts",    0,   0,  50,   true  },
};
static_assert(sizeof(LANE_SPEC)/sizeof(LANE_SPEC[0]) == LANE_PARAMS,
              "LANE_SPEC must cover every LaneParam");

constexpr ParamInfo GLOBALS[] = {
  { "global.rate",     "Rate",      "Clock",  4, 0, 6, true  },
  { "global.division", "Division",  "Clock",  0, 0,  2, true  },
  { "global.length",   "Sequence Length", "Clock", 32, 2, 32, true  },   // two steps is the shortest sequence
  { "global.realign",  "Realign",   "Global", 0, 0,  4, true  },
  // Default 2 = Dark, matching Swell. It was 0 (System), so on a light Mac
  // Shoal opened light while Swell opened dark -- the same pair of plugins
  // disagreeing about what they look like out of the box.
  { "global.appearance","Appearance","Global", 2, 0,  2, true  },
  // Randomize's walk (parameters.h). Seed 0 = not picked yet: the page picks
  // one on the first press. Include is a bit per panel, all on by default.
  { "random.seed",     "Randomize Seed",    "Randomize", 0,  0, 16777215, true },
  { "random.count",    "Randomize Count",   "Randomize", 0,  0,  1048575, true },
  { "random.include",  "Randomize Include", "Randomize", 15, 0,       31, true },   // bit 4 Motion (2026-12-17), off by default
  // Mix (parameters.h). Same ids and names as Swell's.
  { "mix.bypass",      "Bypass",  "Mix",   0, 0,   1, true  },
  { "mix.blend",       "Blend",   "Mix",   0, 0,   1, true  },
};
static_assert(sizeof(GLOBALS)/sizeof(GLOBALS[0]) == GLOBAL_COUNT,
              "GLOBALS must cover every Global");

const char* RATE_TEXT[]     = { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" };
const char* DIVISION_TEXT[] = { "Straight", "Triplet", "Dotted" };
// Speed against the main Rate: x2 plays twice as fast, /2 half as fast. The
// ASCII spellings are what a host's text field will most often be typed with.
const char* SPEED_TEXT[]  = { "\xC3\xB7" "2", "\xC3\x97" "1", "\xC3\x97" "2" };   // ÷2 ×1 ×2
const char* SPEED_ASCII[] = { "/2", "x1", "x2" };
// How much of a pattern passes between one step of the walk and the next.
// Below 1 the walk advances INSIDE a loop, so the front of the pattern sits at
// one rotation and the back at the next -- the halves phase against each other
// instead of the whole moving as a body. Swell's ladder, verbatim.
const char* DRIFT_CYCLE_TEXT[] = { "1/4 loop", "1/2 loop", "1 loop", "2 loops", "4 loops" };
const char* DRIFT_CYCLE_BARE[] = { "1/4", "1/2", "1", "2", "4" };
const char* NOTE_NAME[]     = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };

} // namespace

void ParameterManager::initialize() {
  if (ready) return;
  for (uint32_t i = 0; i < GLOBAL_COUNT; i++) INFOS[i] = GLOBALS[i];

  for (int L = 0; L < LANES; L++) {
    // "Lane 1".."Lane 8", as the remote pages say (2026-12-16). The GM drum
    // names only held for the General MIDI preset: on Microtonic lane 1 is
    // channel 1, not a kick.
    snprintf(MODULE_TEXT[static_cast<size_t>(L)],
             sizeof MODULE_TEXT[0], "Lane %d", L + 1);
    for (uint32_t p = 0; p < LANE_PARAMS; p++) {
      const uint32_t idx = laneParamId(L, static_cast<LaneParam>(p));
      const LaneSpec& s = LANE_SPEC[p];
      snprintf(ID_TEXT[idx], sizeof ID_TEXT[0], "lane%d.%s", L + 1, s.id);
      double def = s.def;
      switch (static_cast<LaneParam>(p)) {
        case LaneParam::NOTE:   def = DEFAULT_NOTE[L]; break;
        case LaneParam::HITS:   def = DEFAULT_HITS[L]; break;
        case LaneParam::MUTE:   def = DEFAULT_MUTE[L]; break;
        case LaneParam::ROTATE: def = DEFAULT_ROT[L];  break;
        default: break;
      }
      INFOS[idx] = ParamInfo{ ID_TEXT[idx], s.name, MODULE_TEXT[static_cast<size_t>(L)],
                              def, s.lo, s.hi, s.stepped };
    }
  }
  ready = true;
}

const ParamInfo& ParameterManager::getInfo(uint32_t id) {
  initialize();
  static const ParamInfo none{ "", "", "", 0, 0, 1, false };
  if (id >= static_cast<uint32_t>(TOTAL_PARAMS)) return none;
  return INFOS[id];
}

void ParameterManager::valueToString(uint32_t id, double v, char* out, size_t n) {
  initialize();
  if (!out || !n) return;
  const int iv = static_cast<int>(std::lround(v));

  if (id == globalId(Global::RATE)) {
    snprintf(out, n, "%s", RATE_TEXT[iv < 0 ? 0 : (iv > 6 ? 6 : iv)]); return;
  }
  if (id == globalId(Global::DIVISION)) {
    snprintf(out, n, "%s", DIVISION_TEXT[iv < 0 ? 0 : (iv > 2 ? 2 : iv)]); return;
  }
  if (id == globalId(Global::APPEARANCE)) {
    static const char* NAMES[] = { "System", "Light", "Dark" };
    snprintf(out, n, "%s", NAMES[iv < 0 ? 0 : (iv > 2 ? 2 : iv)]);
    return;
  }
  if (id == globalId(Global::REALIGN)) {
    // Retired and hidden (see processor.cpp); still formatted so a host that
    // shows an old project's value shows something sensible.
    if (iv <= 0) { snprintf(out, n, "Free"); return; }
    snprintf(out, n, "%d bar%s", iv, iv == 1 ? "" : "s"); return;
  }
  if (id == globalId(Global::LENGTH)) { snprintf(out, n, "%d", iv); return; }
  if (id == globalId(Global::BYPASS)) { snprintf(out, n, "%s", iv ? "On" : "Off"); return; }
  if (id == globalId(Global::BLEND)) { snprintf(out, n, "%s", iv ? "On" : "Off"); return; }

  if (id >= GLOBAL_COUNT) {
    const auto p = static_cast<LaneParam>((id - GLOBAL_COUNT) % LANE_PARAMS);
    switch (p) {
      case LaneParam::MUTE: snprintf(out, n, iv ? "Muted" : "-"); return;
      case LaneParam::SOLO: snprintf(out, n, iv ? "Solo" : "-"); return;
      case LaneParam::NOTE:
        snprintf(out, n, "%d %s%d", iv, NOTE_NAME[((iv % 12) + 12) % 12],
                 iv / 12 - 2); return;
      case LaneParam::SPEED:
        snprintf(out, n, "%s", SPEED_TEXT[iv < 0 ? 0 : (iv >= SPEED_COUNT ? SPEED_COUNT - 1 : iv)]); return;
      // Flam Timing is stored 0..100 but reads as the share of the STEP the
      // second attack lands at: 15% to 50%, whatever the tempo (Brian,
      // 2026-12-10). engine.cpp FLAM_MIN.
      case LaneParam::FLAM_TIME:
        snprintf(out, n, "%ld%%", std::lround(15.0 + 0.35 * iv)); return;
      // A host formats one parameter knowing nothing of Hits, so it shows the
      // share; Shoal's own readout shows the count ("3 of 8"), as Swell's does.
      case LaneParam::MUTES: case LaneParam::REPEATS:
      case LaneParam::ACCENT: case LaneParam::GHOSTS:
      case LaneParam::RAND_VELOCITY:
      case LaneParam::SWING: case LaneParam::HUMANIZE:
        snprintf(out, n, "%d%%", iv); return;
      // Drift is a DIRECTION, as in Swell: the wave travels rather than being
      // thrown somewhere new each pass.
      case LaneParam::DRIFT:
        snprintf(out, n, "%s", iv < 0 ? "Back" : iv > 0 ? "Forward" : "Off"); return;
      case LaneParam::CYCLE:
        snprintf(out, n, "%s", DRIFT_CYCLE_TEXT[iv < 0 ? 0 : (iv > 4 ? 4 : iv)]); return;
      default: break;
    }
  }
  snprintf(out, n, "%d", iv);
}

bool ParameterManager::stringToValue(uint32_t id, const char* str, double& out) {
  initialize();
  if (!str) return false;
  const ParamInfo& info = getInfo(id);

  // Take the LONGEST entry the text starts with, not the first: "1/16" also
  // starts with "1/1", and a first-match scan read it back as the wrong rate.
  auto match = [&](const char* const* table, int count) -> bool {
    int best = -1;
    size_t bestLen = 0;
    for (int i = 0; i < count; i++) {
      const size_t len = strlen(table[i]);
      if (len > bestLen && strncasecmp(str, table[i], len) == 0) { best = i; bestLen = len; }
    }
    if (best < 0) return false;
    out = best;
    return true;
  };
  if (id == globalId(Global::RATE))     return match(RATE_TEXT, 7);
  if (id == globalId(Global::DIVISION)) return match(DIVISION_TEXT, 3);
  if (id == globalId(Global::REALIGN) && strncasecmp(str, "free", 4) == 0) {
    out = 0; return true;
  }
  if (id == globalId(Global::APPEARANCE)) {
    static const char* const A[] = { "System", "Light", "Dark" };
    return match(A, 3);
  }
  if (id == globalId(Global::BYPASS) || id == globalId(Global::BLEND)) {
    static const char* const B[] = { "Off", "On" };
    if (match(B, 2)) return true;
  }
  if (id >= GLOBAL_COUNT) {
    const auto p = static_cast<LaneParam>((id - GLOBAL_COUNT) % LANE_PARAMS);
    if (p == LaneParam::MUTE || p == LaneParam::SOLO) {
      if (strncasecmp(str, "m", 1) == 0 || strncasecmp(str, "s", 1) == 0) { out = 1; return true; }
      if (strncasecmp(str, "-", 1) == 0 || strncasecmp(str, "off", 3) == 0) { out = 0; return true; }
    }
    if (p == LaneParam::SPEED)
      return match(SPEED_TEXT, SPEED_COUNT) || match(SPEED_ASCII, SPEED_COUNT);
    // Everything the interface spells as a WORD has to read back as one. A
    // host lets you type into a parameter, and if the text it just showed you
    // does not parse, typing what is already there changes the value.
    if (p == LaneParam::DRIFT) {
      if (strncasecmp(str, "back", 4) == 0) { out = -1; return true; }
      if (strncasecmp(str, "fwd",  3) == 0 || strncasecmp(str, "forward", 7) == 0) { out =  1; return true; }
      if (strncasecmp(str, "off",  3) == 0) { out =  0; return true; }
    }
    if (p == LaneParam::CYCLE && (match(DRIFT_CYCLE_TEXT, 5) || match(DRIFT_CYCLE_BARE, 5))) return true;
    if (strncasecmp(str, "none", 4) == 0) { out = 0; return true; }
  }

  char* end = nullptr;
  double v = strtod(str, &end);
  if (end == str) return false;
  // Typed as the share of the step it shows ("25%"), 15..50, stored 0..100.
  if (id >= GLOBAL_COUNT &&
      static_cast<LaneParam>((id - GLOBAL_COUNT) % LANE_PARAMS) == LaneParam::FLAM_TIME)
    v = (v - 15.0) / 0.35;
  out = v < info.minValue ? info.minValue : (v > info.maxValue ? info.maxValue : v);
  return true;
}

// The old lane Rate ladder was a TIME multiplier: index 0..4 = x1/4, x1/2,
// x1, x2, x4 of the grid step. Speed is the inverse sense and three steps.
// x1/4 of the time is four times as fast and x4 is a quarter as fast; neither
// exists now, so they become x2 and /2, the nearest that do.
void ParameterManager::sharesFromCounts(double* v) {
  for (int L = 0; L < LANES; L++) {
    auto at = [&](LaneParam p) -> double& { return v[laneParamId(L, p)]; };
    const LaneShares s = Shoal::sharesFromCounts(at(LaneParam::HITS), at(LaneParam::MUTES),
        at(LaneParam::REPEATS), at(LaneParam::ACCENT), at(LaneParam::GHOSTS));
    at(LaneParam::MUTES) = s.mutes;  at(LaneParam::REPEATS) = s.flam;
    at(LaneParam::ACCENT) = s.accent; at(LaneParam::GHOSTS) = s.ghosts;
  }
}

// Hits starts at 1 (Brian, 2026-12-10). A lane saved with 0 hits was a lane
// switched off, so it loads as 1 hit, muted: it stays silent, and unmuting it
// gives the one hit the knob shows.
void ParameterManager::emptyLanesMuted(double* v) {
  for (int L = 0; L < LANES; L++) {
    double& hits = v[laneParamId(L, LaneParam::HITS)];
    if (hits < 0.5) { hits = 1.0; v[laneParamId(L, LaneParam::MUTE)] = 1.0; }
  }
}

int ParameterManager::legacyKey(const char* key, double& v) {
  if (!key) return -1;
  int lane = 0, used = 0;
  if (sscanf(key, "lane%d.rate%n", &lane, &used) != 1 || key[used] != 0) return -1;
  if (lane < 1 || lane > LANES) return -1;
  static constexpr int FROM_RATE[5] = { 2, 2, 1, 0, 0 };
  const int old = static_cast<int>(std::lround(v));
  v = FROM_RATE[old < 0 ? 0 : (old > 4 ? 4 : old)];
  return static_cast<int>(laneParamId(lane - 1, LaneParam::SPEED));
}

} // namespace Shoal

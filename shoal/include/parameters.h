#pragma once
#include "types.h"
#include <array>
#include <cstddef>

namespace Shoal {

// Six globals, then thirteen per lane. The layout is arithmetic rather than a
// giant enum: with eight lanes an enum would be 110 hand-written names, and
// every one of them a chance to put Lane 6's Rotate where Lane 7's should be.
enum class Global : uint32_t {
  RATE = 0,        // 1/8, 1/16, 1/32
  DIVISION,        // straight, triplet, dotted
  LENGTH,          // how many of the 32 steps the sequence runs
  // Retired. Kept so no later id moves and old projects still load, but the
  // engine ignores it and hosts are told it is hidden. See Engine::process.
  REALIGN,
  // Which theme. Not a musical parameter, but it belongs in state so the
  // window opens the way you left it, and Swell carries it the same way.
  APPEARANCE,      // 0 system, 1 light, 2 dark
  // Randomize (the header's dice, 2026-12-15): where this instance's Weyl
  // walk starts, how many presses it has taken, and which panels it touches.
  // The page does the walking (seabed/ui/core.js); these only save it with
  // the project. Hidden, not automatable, never in presets. Globals keep
  // id == index, and lane ids start at 1000, so no other id moves.
  RAND_SEED, RAND_COUNT, RAND_INCLUDE,
  COUNT
};

enum class LaneParam : uint32_t {
  // MUTE rather than ON, and SOLO beside it: a mixer's vocabulary, because
  // eight lanes IS a mixer. "On" reads as a power switch, which is what it
  // looked like and what it should not be.
  // No Chance. It asked a different question from everything beside it -- a
  // per-hit probability where Mutes, Repeats and Accent all ask "how many of
  // the hits, and which". Once those three became one mechanism, Chance was
  // the odd control that could not be reasoned about next to them, and Drift
  // already covers "make it change over time" without a dice roll.
  // Swing and Humanize are PER LANE. They were global, which is what Swell
  // does -- but Swell has two voices on one clock and Shoal has eight lanes on
  // their own, so feel is a property of a lane here, not of the window.
  //
  // No gate Length: a drum is a one-shot and the instrument owns its decay, so
  // the control did nothing you could hear on a normal kit.
  // ROTATE is shown as Shift and SPEED was Rate. Both keep their slot, so
  // their host ids do not move; see stableId below.
  MUTE = 0, SOLO, NOTE, HITS, MUTES, ROTATE, REPEATS, ACCENT, SPEED,
  VELOCITY, RAND_VELOCITY, SWING, HUMANIZE, DRIFT, CYCLE,
  // Where a flam's second attack lands. Appended rather than placed beside
  // REPEATS so no existing parameter id moves; state loads by name anyway.
  FLAM_TIME,
  GHOSTS,       // how many of the EMPTY steps play softly; Euclid over the empties
  COUNT
};

constexpr uint32_t GLOBAL_COUNT = static_cast<uint32_t>(Global::COUNT);
constexpr uint32_t LANE_PARAMS  = static_cast<uint32_t>(LaneParam::COUNT);

constexpr uint32_t laneParamId(int lane, LaneParam p) {
  return GLOBAL_COUNT + static_cast<uint32_t>(lane) * LANE_PARAMS
       + static_cast<uint32_t>(p);
}
constexpr uint32_t globalId(Global g) { return static_cast<uint32_t>(g); }
// Whether an index is one of the eight lane Note parameters.
constexpr bool isNoteParam(uint32_t index) {
  return index >= GLOBAL_COUNT &&
         (index - GLOBAL_COUNT) % LANE_PARAMS == static_cast<uint32_t>(LaneParam::NOTE);
}

// ---- The id the HOST sees is not the index -----------------------------
//
// A CLAP parameter id is what a host stores automation, modulation and its
// own cached values against. When the id was the index, appending one lane
// parameter moved every lane after the first by one id per lane -- and the
// host pushed its stored values onto whatever now sat at those ids, clamped
// to the ranges it remembered. Timing read 0 or 1, Count read 100, a note
// read 4. That is not a display bug; it is the host doing exactly what the
// format tells it to with ids we changed under it.
//
// So: globals keep id == index (0..4, they have never moved), and a lane
// parameter's id is 1000 + lane*100 + param. Sparse, stable, and a new lane
// parameter takes the next free slot without touching any other. Everything
// that crosses the host boundary translates with these two functions; the
// page <-> plugin bridge is ours and keeps using indexes.
constexpr uint32_t LANE_ID_BASE = 1000, LANE_ID_STRIDE = 100;
constexpr uint32_t stableId(uint32_t index) {
  if (index < static_cast<uint32_t>(Global::COUNT)) return index;
  const uint32_t i = index - static_cast<uint32_t>(Global::COUNT);
  return LANE_ID_BASE + (i / static_cast<uint32_t>(LaneParam::COUNT)) * LANE_ID_STRIDE
                      + (i % static_cast<uint32_t>(LaneParam::COUNT));
}
// The index for a host id, or TOTAL (one past the end) for an id we never issued.
constexpr uint32_t indexOf(uint32_t id) {
  constexpr uint32_t G = static_cast<uint32_t>(Global::COUNT);
  constexpr uint32_t P = static_cast<uint32_t>(LaneParam::COUNT);
  constexpr uint32_t TOTAL = G + LANES * P;
  if (id < G) return id;
  if (id < LANE_ID_BASE) return TOTAL;
  const uint32_t lane = (id - LANE_ID_BASE) / LANE_ID_STRIDE;
  const uint32_t prm  = (id - LANE_ID_BASE) % LANE_ID_STRIDE;
  if (lane >= static_cast<uint32_t>(LANES) || prm >= P) return TOTAL;
  return G + lane * P + prm;
}

// ---- Note maps -------------------------------------------------------------
// Which note each lane plays, laid out for a drum instrument: the "MIDI
// Preset" in the settings menu (Brian,
// 2026-12-10). Picking one in the settings menu sets the eight lane notes and
// nothing else; it is not a parameter and is not saved with a project. The
// last one picked is remembered (UserPrefs::noteMap) and a new Shoal starts
// on it. Lane order: Kick, Rim, Snare, Clap, Closed HH, Low Tom, Open HH, Ride.
//   0 General MIDI: the GM percussion notes for those eight sounds.
//   1 Microtonic: its eight channels, C1 up (36..43).
// Mirrored in ui-product.js (NOTE_MAPS); the order is the number remembered.
constexpr int NOTE_MAP_COUNT = 2;
constexpr uint8_t NOTE_MAPS[NOTE_MAP_COUNT][LANES] = {
  { 36, 37, 38, 39, 42, 45, 46, 51 },
  { 36, 37, 38, 39, 40, 41, 42, 43 },
};
// What each lane is for in every map above. A host that shows note names
// (CLAP note-name) shows these while a lane plays its map's note, and
// "Lane N" once it has been moved off it, since then we no longer know what
// sound it plays. Mirrored in ui-product.js (LANE_NAME, short forms).
constexpr const char* LANE_ROLE[LANES] = {
  "Kick", "Rim", "Snare", "Clap", "Closed Hat", "Low Tom", "Open Hat", "Ride",
};

struct ParamInfo {
  const char* id;          // stable machine id, e.g. "lane3.hits"
  const char* name;        // what a host shows, e.g. "Hits"
  const char* moduleName;  // e.g. "Lane 4"
  double defaultValue;
  double minValue;
  double maxValue;
  bool   isStepped;
};

// Mutes, Flam Count, Accent and Ghosts were COUNTS of hits until 2026-12-10;
// they are percent knobs now, 0..50% of the hits each can take
// (seabed::shareOf). This turns one lane's old counts into the percents that
// give the same counts, capped at 50%. constexpr so the factory preset table
// can stay written in counts.
struct LaneShares { double mutes, flam, accent, ghosts; };
constexpr int roundPct(double x) { return static_cast<int>(x + 0.5); }
constexpr double pctOf(double c, int of) {
  if (of <= 0) return 0.0;
  const int p = roundPct(100.0 * (c < 0 ? 0 : (c > of ? of : c)) / of);
  return p > 50 ? 50.0 : p;   // seabed::SHARE_MAX
}
constexpr LaneShares sharesFromCounts(double hits, double mutes, double flam,
                                      double accent, double ghosts) {
  const int k = static_cast<int>(hits + 0.5);
  const int nMute = k <= 1 ? 0 : static_cast<int>(mutes > k - 1 ? k - 1 : (mutes < 0 ? 0 : mutes));
  // Accent, Flam and Ghosts are shares of ALL the hits (not the playing
  // ones) since Mutes stopped re-ranking them (2026-12-10).
  const int nAcc = static_cast<int>(accent > k ? k : (accent < 0 ? 0 : accent));
  return { pctOf(nMute, k), pctOf(flam, k), pctOf(nAcc, k),
           pctOf(ghosts, k - nAcc) };
}

class ParameterManager {
public:
  static constexpr int TOTAL_PARAMS =
      static_cast<int>(GLOBAL_COUNT + LANES * LANE_PARAMS);

  static const ParamInfo& getInfo(uint32_t id);
  static uint32_t getCount() { return TOTAL_PARAMS; }
  static void valueToString(uint32_t id, double v, char* out, size_t outSize);
  static bool stringToValue(uint32_t id, const char* str, double& out);
  // A key written by an older version, translated: the parameter index it
  // now feeds, with v converted in place. -1 if the key is not a legacy one.
  // laneN.rate was a 5-step time ladder (x1/4 .. x4); it is laneN.speed now,
  // three steps, and the two ends fold onto the nearest that still exists.
  static int legacyKey(const char* key, double& v);
  // A whole state (indexed values) from before shares: every lane converted.
  static void sharesFromCounts(double* values);
  static void emptyLanesMuted(double* values);   // hits 0 -> 1 hit, muted

private:
  static void initialize();
};

} // namespace Shoal

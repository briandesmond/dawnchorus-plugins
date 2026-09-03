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
  REALIGN,         // bars before free-running lanes are pulled back; 0 = free
  // Which theme. Not a musical parameter, but it belongs in state so the
  // window opens the way you left it, and Swell carries it the same way.
  APPEARANCE,      // 0 system, 1 light, 2 dark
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
  MUTE = 0, SOLO, NOTE, HITS, MUTES, ROTATE, REPEATS, ACCENT, RATE,
  VELOCITY, RAND_VELOCITY, SWING, HUMANIZE, DRIFT, CYCLE,
  // Where a flam's second attack lands. Appended rather than placed beside
  // REPEATS so no existing parameter id moves; state loads by name anyway.
  FLAM_TIME,
  COUNT
};

constexpr uint32_t GLOBAL_COUNT = static_cast<uint32_t>(Global::COUNT);
constexpr uint32_t LANE_PARAMS  = static_cast<uint32_t>(LaneParam::COUNT);

constexpr uint32_t laneParamId(int lane, LaneParam p) {
  return GLOBAL_COUNT + static_cast<uint32_t>(lane) * LANE_PARAMS
       + static_cast<uint32_t>(p);
}
constexpr uint32_t globalId(Global g) { return static_cast<uint32_t>(g); }

struct ParamInfo {
  const char* id;          // stable machine id, e.g. "lane3.hits"
  const char* name;        // what a host shows, e.g. "Hits"
  const char* moduleName;  // e.g. "Lane 4"
  double defaultValue;
  double minValue;
  double maxValue;
  bool   isStepped;
};

class ParameterManager {
public:
  static constexpr int TOTAL_PARAMS =
      static_cast<int>(GLOBAL_COUNT + LANES * LANE_PARAMS);

  static const ParamInfo& getInfo(uint32_t id);
  static uint32_t getCount() { return TOTAL_PARAMS; }
  static void valueToString(uint32_t id, double v, char* out, size_t outSize);
  static bool stringToValue(uint32_t id, const char* str, double& out);

private:
  static void initialize();
};

} // namespace Shoal

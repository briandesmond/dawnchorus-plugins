#include "parameters.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Arpeggio {

std::array<ParamInfo, ParameterManager::TOTAL_PARAMS> ParameterManager::paramInfos;

static const char* DIVISION_NAMES[]    = {"Straight", "Triplet", "Dotted"};
// Hoisted so valueToString and stringToValue read from the SAME table. When
// they were separate lists, text a host round-tripped came back as something
// else -- see stringToValue.
static const char* RANGE_NAMES[]       = {"0", "1", "2"};   // octaves, bare (Brian, 2026-12-10)
// "loop" as Shoal says it: one pass of the 32-step grid (not of Length).
static const char* CYCLE_NAMES[]       = {"1/4 loop", "1/2 loop", "1 loop",
                                          "2 loops", "4 loops"};   // no 3 loops (Brian, 2026-12-17)
static const char* DRIFT_NAMES[]       = {"Back", "Off", "Forward"};   // value + 1
static const char* APPEARANCE_NAMES[]  = {"System", "Light", "Dark"};
static const char* SPREAD_DIR_NAMES[]  = {"Up", "Up + Down"};
// The seven rates the window offers. The parameter is continuous to a host
// (changing that would move what its saved automation means), so every value
// that reaches the engine or a readout snaps to the nearest of these, in
// octaves: automation and modulation can no longer play 1/3 or 1/11.
static const double RATE_STEPS[]       = {1.0, 0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625};

const ParamInfo& ParameterManager::getInfo(uint32_t id) {
  static bool initialized = false;
  if (!initialized) {
    initializeParams();
    initialized = true;
  }

  if (id >= TOTAL_PARAMS) {
    static ParamInfo empty = {"", "", "", 0.0, 0.0, 1.0, false};
    return empty;
  }
  return paramInfos[id];
}

void ParameterManager::initializeParams() {
  auto set = [](ParamID p, const char* id, const char* name, const char* mod,
                double def, double lo, double hi, bool stepped) {
    paramInfos[static_cast<int>(p)] = {id, name, mod, def, lo, hi, stepped};
  };

  set(ParamID::ANCHOR_PATTERN,        "anchor.pattern",       "Anchor",        "Anchor",    0.0,  0.0,  47.0, true);
  set(ParamID::ANCHOR_ON,             "anchor.on",            "Anchor On",     "Anchor",    1.0,  0.0,   1.0, true);

  set(ParamID::MOVEMENT_SHAPE,        "movement.shape",       "Wave",          "Waves",     0.0,  0.0,  47.0, true);
  set(ParamID::MOVEMENT_ON,           "movement.on",          "Waves On",      "Waves",     1.0,  0.0,   1.0, true);
  set(ParamID::MOVEMENT_STEPS,        "wave.hits",            "Hits",          "Steps",     1.0,  1.0 / 32, 1.0, false);   // 1 of 32 up (Brian, 2026-12-10; was 0.1, 3 hits)
  set(ParamID::WAVE_DRIFT,            "movement.drift",       "Rotate",        "Motion",    0.0, -1.0,   1.0, true);
  // Eight, not sixty-four. This stopped being a seed when the chance controls
  // stopped being scatterings: it is a ROTATION now, and 64 of those was both
  // more than anyone browses and partly duplicate -- Spread wraps at 32, so
  // half the old travel repeated for it. Eight variants, five steps apart, are
  // far enough from each other to tell apart and few enough to remember which
  // one you liked.
  set(ParamID::SEED,                  "global.seed",          "Seed",          "Probs",0.0, 0.0,   7.0, true);
  set(ParamID::WAVE_OCTAVE,           "movement.octave",      "Wave Octave",   "Waves",     0.0,  0.0,   1.0, true);
  set(ParamID::WAVE_ROOT,             "movement.root",        "Wave Root",     "Waves",     0.0,  0.0,   1.0, true);
  set(ParamID::SHIFT_HIGH,            "movement.shiftHigh",   "High Shift",    "Waves",     0.0, -16.0, 16.0, true);
  set(ParamID::SHIFT_MID,             "movement.shiftMid",    "Mid Shift",     "Waves",     0.0, -16.0, 16.0, true);
  set(ParamID::SHIFT_LOW,             "movement.shiftLow",    "Low Shift",     "Waves",     0.0, -16.0, 16.0, true);
  set(ParamID::SHIFT_ANCHOR,          "anchor.shift",         "Anchor Shift",  "Anchor",    0.0, -16.0, 16.0, true);
  set(ParamID::WAVE_CYCLE,            "movement.cycle",       "Cycle",         "Motion",    3.0,  0.0,   4.0, true);

  set(ParamID::NOTE_LENGTH,           "note.length",          "Note Length",   "Notes",    1.0,  0.25,  4.0, false);
  set(ParamID::RAND_LENGTH,           "note.lengthRandom",    "Length Random", "Notes",      0.0,  0.0,   1.0, false);
  set(ParamID::VELOCITY,              "note.velocity",        "Velocity",      "Notes",    100.0,   1.0, 127.0, true);
  set(ParamID::RAND_VELOCITY,         "note.velocityRandom",  "Velocity Random","Notes",     0.0,  0.0,   1.0, false);

  set(ParamID::SPREAD,                "var.range",            "Octaves",       "Range", 0.0,  0.0,   2.0, true);
  set(ParamID::RAND_OCTAVE,           "var.spread",           "Jumps",         "Range", 0.0,  0.0,   1.0, false);
  set(ParamID::SPREAD_DIR,            "var.spreadDir",        "Jump Direction", "Range", 0.0, 0.0,  1.0, true);

  set(ParamID::HUMANIZE,              "time.humanize",        "Humanize",      "Feel",      0.0,  0.0,   1.0, false);
  set(ParamID::MUTES,                 "wave.mutes",           "Mutes",         "Steps",     0.0,  0.0,   0.5, false);   // 0..50% of the hits (seabed::shareOf)

  set(ParamID::RATE,                  "global.rate",          "Rate",          "Clock",       0.125, 0.015625, 1.0, false);
  set(ParamID::DIVISION,              "global.division",      "Division",      "Clock",        0.0,  0.0,   2.0, true);
  set(ParamID::STEPS,                 "global.steps",         "Sequence Length","Clock",    16.0,  4.0,  32.0, true);
  // Swing, 0..100%, the same as Shoal's: full delays every second step by half
  // a step. Was "global.shuffle", 0.5..0.75 (a quarter step at most), shown as
  // 0.50..0.75; old states are converted on load (Brian, 2026-12-10).
  set(ParamID::SHUFFLE,               "global.swing",         "Swing",         "Feel",     0.0,  0.0,  1.0,  false);
  set(ParamID::RETRIG,                "global.retrig",        "Retrigger",     "Settings",  1.0,  0.0,   1.0, true);
  set(ParamID::SYNC_TO_SONG,          "global.syncSong",      "Sync to Song",  "Settings",  1.0,  0.0,   1.0, true);
  set(ParamID::MTS_ENABLE,            "global.mtsEsp",        "MTS-ESP",       "Settings",  1.0,  0.0,   1.0, true);
  // Nothing is rolled any more: each pass moves on to the next variant, so this
  // rotates. Named "Rotate Seed" rather than the interface's plain "Rotate"
  // because Motion already has a Rotate, and two of them in a host's automation
  // list is a coin toss over which one you are reaching for.
  // Shown as Randoms: Repeat or Evolve. Repeat plays the same arrangement of
  // every Random every loop; Evolve moves to the next one each loop. That is
  // the part of the old Seed pair you can hear, so it is the part on show.
  set(ParamID::REROLL_PER_LOOP,       "global.rerollPerLoop", "Randoms",       "Settings", 0.0, 0.0, 1.0, true);
  // Dark, not System. This is a plugin window sitting inside a dark host on a
  // dark timeline; following the machine meant a light interface arriving in
  // the middle of one because the Mac was set to light. System is still there
  // for anyone who wants it -- it is just not what a new instance opens as.
  set(ParamID::APPEARANCE,            "global.appearance",    "Appearance",    "Settings",  2.0,  0.0,   2.0, true);
  // Randomize's walk (see types.h). Seed 0 = not picked yet: the page picks
  // one on the first press. Include is a bit per panel, all on by default.
  set(ParamID::RAND_SEED,             "random.seed",          "Randomize Seed",    "Randomize", 0.0, 0.0, 16777215.0, true);
  set(ParamID::RAND_COUNT,            "random.count",         "Randomize Count",   "Randomize", 0.0, 0.0,  1048575.0, true);
  // Mix (types.h). Neutral defaults, so a project saved without them plays
  // as it did.
  set(ParamID::BYPASS,                "mix.bypass",           "Bypass",        "Mix",     0.0,   0.0,   1.0, true);
  set(ParamID::BLEND,                 "mix.blend",            "Blend",         "Mix",     0.0,   0.0,   1.0, true);
  set(ParamID::RAND_INCLUDE,          "random.include",       "Randomize Include", "Randomize", 63.0, 0.0,    127.0, true);   // bit 6 Motion (2026-12-17), off by default
}

double ParameterManager::snapRate(double value) {
  if (!(value > 0.0)) return RATE_STEPS[0];
  const double oct = std::clamp(std::round(-std::log2(value)), 0.0, 6.0);
  return RATE_STEPS[static_cast<int>(oct)];
}

double ParameterManager::normalize(uint32_t paramId, double value) {
  const ParamInfo& info = getInfo(paramId);
  if (info.maxValue == info.minValue) return 0.0;
  const double n = (value - info.minValue) / (info.maxValue - info.minValue);
  return std::clamp(n, 0.0, 1.0);
}

double ParameterManager::denormalize(uint32_t paramId, double normalized) {
  const ParamInfo& info = getInfo(paramId);
  const double n = std::clamp(normalized, 0.0, 1.0);
  return info.minValue + n * (info.maxValue - info.minValue);
}

void ParameterManager::valueToString(uint32_t paramId, double value, char* out, size_t outSize) {
  const auto id = static_cast<ParamID>(paramId);
  const ParamInfo& info = getInfo(paramId);

  switch (id) {
    case ParamID::DIVISION: {
      const int i = std::clamp(static_cast<int>(value + 0.5), 0, 2);
      snprintf(out, outSize, "%s", DIVISION_NAMES[i]);
      return;
    }
    case ParamID::VELOCITY: {
      // A plain MIDI velocity now, not a signed offset -- so no leading "+".
      // 1..127: 0 is a note-off in MIDI and 128 does not exist in a 7-bit value.
      snprintf(out, outSize, "%d", static_cast<int>(std::lround(value)));
      return;
    }
    case ParamID::SEED:
      // One-based, because "variant 0 of 8" is not how anyone counts takes.
      // The parser below subtracts the same 1: displaying 1-based and reading
      // back 0-based meant typing a value in gave you the next one along.
      snprintf(out, outSize, "%d", static_cast<int>(value + 0.5) + 1);
      return;
    case ParamID::MOVEMENT_STEPS:
      // k of n, because that is what Euclidean density is -- k hits placed as
      // evenly as n steps allow. A percentage hides the mechanism.
      snprintf(out, outSize, "%d of %d",
               static_cast<int>(value * PATTERN_LENGTH_MAX + 0.5), PATTERN_LENGTH_MAX);
      return;
    case ParamID::ANCHOR_PATTERN:
    case ParamID::MOVEMENT_SHAPE:
      snprintf(out, outSize, "%d", static_cast<int>(value + 1.5));
      return;
    case ParamID::SPREAD: {
      // Octave RANGE, not a transpose: this is how far Spread may throw a note.
      snprintf(out, outSize, "%s", RANGE_NAMES[std::clamp(static_cast<int>(value + 0.5), 0, 2)]);
      return;
    }
    case ParamID::WAVE_CYCLE: {
      snprintf(out, outSize, "%s",
               CYCLE_NAMES[std::clamp(static_cast<int>(std::lround(value)), 0, 4)]);
      return;
    }
    case ParamID::WAVE_DRIFT: {
      const int i = static_cast<int>(std::lround(value));
      snprintf(out, outSize, "%s", i > 0 ? "Forward" : (i < 0 ? "Back" : "Off"));
      return;
    }
    case ParamID::APPEARANCE:
      snprintf(out, outSize, "%s",
               APPEARANCE_NAMES[std::clamp(static_cast<int>(std::lround(value)), 0, 2)]);
      return;
    case ParamID::REROLL_PER_LOOP:
      snprintf(out, outSize, "%s", value > 0.5 ? "Evolve" : "Repeat");
      return;
    case ParamID::WAVE_OCTAVE:
      // Spelled out, because a bare "0" in a host's list reads as a number
      // with no unit, and this is a register, not an amount.
      snprintf(out, outSize, "%s", value > 0.5 ? "+1 oct" : "0 oct");
      return;
    case ParamID::SHIFT_HIGH: case ParamID::SHIFT_MID:
    case ParamID::SHIFT_LOW:  case ParamID::SHIFT_ANCHOR: {
      // Signed, with a unit: "+3 steps" says which way and how far, where a
      // bare 3 in a host's list could be anything.
      const int v = static_cast<int>(std::lround(value));
      snprintf(out, outSize, "%+d %s", v, (v == 1 || v == -1) ? "step" : "steps");
      if (v == 0) snprintf(out, outSize, "0 steps");
      return;
    }
    case ParamID::RETRIG:
    case ParamID::SYNC_TO_SONG:
    case ParamID::MTS_ENABLE:
    case ParamID::ANCHOR_ON:
    case ParamID::MOVEMENT_ON:
    case ParamID::WAVE_ROOT:
      snprintf(out, outSize, "%s", value > 0.5 ? "On" : "Off");
      return;
    // Spread reads as the share of the notes thrown: full is half of them.
    case ParamID::RAND_OCTAVE:
      snprintf(out, outSize, "%.0f%%", value * 50.0);
      return;
    case ParamID::RAND_LENGTH:  case ParamID::RAND_VELOCITY:
    case ParamID::HUMANIZE:     case ParamID::SHUFFLE:
    // Mutes: the percent of the hits, 0..50%, the same in the editor.
    case ParamID::MUTES:
      snprintf(out, outSize, "%.0f%%", value * 100.0);
      return;
    case ParamID::RATE:
      snprintf(out, outSize, "1/%.0f", 1.0 / snapRate(value));
      return;
    case ParamID::SPREAD_DIR:
      snprintf(out, outSize, "%s", SPREAD_DIR_NAMES[value > 0.5 ? 1 : 0]);
      return;
    case ParamID::BYPASS:
      snprintf(out, outSize, "%s", value > 0.5 ? "On" : "Off");
      return;
    case ParamID::BLEND:
      snprintf(out, outSize, "%s", value > 0.5 ? "On" : "Off");
      return;
    default:
      break;
  }

  if (info.isStepped) {
    snprintf(out, outSize, "%d", static_cast<int>(value + (value < 0 ? -0.5 : 0.5)));
  } else {
    snprintf(out, outSize, "%.2f", value);
  }
}

bool ParameterManager::stringToValue(uint32_t paramId, const char* str, double& outValue) {
  const ParamInfo& info = getInfo(paramId);
  const auto id = static_cast<ParamID>(paramId);
  if (!str) return false;
  while (*str == ' ') str++;

  // This has to undo valueToString, not merely call strtod on it. It used to do
  // the latter, so every readout that is not a bare number came back wrong when
  // a host let you TYPE a value: "50%" became 100% (strtod read 50, then the
  // clamp to 0..1 pinned it to the top), "1/8" became 1/1, "16 of 32" became
  // 32 of 32, and "Off" on Rotate became Back. Each case below mirrors the
  // matching case in valueToString above.
  auto matchList = [&](const char* const* names, int count, double bias) -> bool {
    for (int i = 0; i < count; i++)
      if (strcasecmp(str, names[i]) == 0) {
        outValue = static_cast<double>(i) + bias;
        return true;
      }
    return false;
  };
  auto number = [&](double scale, double bias, const char* after) -> bool {
    const char* p = str;
    if (after) {                       // read the number FOLLOWING a marker
      const char* f = strstr(str, after);
      if (!f) return false;
      p = f + strlen(after);
    }
    char* end = nullptr;
    const double v = strtod(p, &end);
    if (end == p) return false;
    outValue = std::clamp(v * scale + bias, info.minValue, info.maxValue);
    return true;
  };

  switch (id) {
    case ParamID::DIVISION:    if (matchList(DIVISION_NAMES, 3, 0.0)) return true; break;
    case ParamID::SPREAD:      if (matchList(RANGE_NAMES, 3, 0.0)) return true; break;
    case ParamID::WAVE_CYCLE:  if (matchList(CYCLE_NAMES, 5, 0.0)) return true; break;
    case ParamID::APPEARANCE:  if (matchList(APPEARANCE_NAMES, 3, 0.0)) return true; break;
    case ParamID::SPREAD_DIR:
      if (matchList(SPREAD_DIR_NAMES, 2, 0.0)) return true;
      if (strcasecmp(str, "up+down") == 0 || strcasecmp(str, "both") == 0) { outValue = 1.0; return true; }
      break;
    // Drift reads Back/Off/Forward across -1..1, so Off is 0 -- NOT the minimum
    // the generic on/off branch below would have given it.
    case ParamID::WAVE_DRIFT:  if (matchList(DRIFT_NAMES, 3, -1.0)) return true; break;
    // "1/8" is a rate of 0.125: the number after the slash is a divisor.
    case ParamID::RATE: {
      const char* slash = strchr(str, '/');
      if (slash) {
        char* end = nullptr;
        const double d = strtod(slash + 1, &end);
        if (end != slash + 1 && d > 0.0) {
          outValue = snapRate(std::clamp(1.0 / d, info.minValue, info.maxValue));
          return true;
        }
      }
      break;
    }
    // "16 of 32" -- the first number, as a fraction of the whole grid.
    case ParamID::MOVEMENT_STEPS:
      if (number(1.0 / PATTERN_LENGTH_MAX, 0.0, nullptr)) return true;
      break;
    // Displayed one-based, stored zero-based.
    case ParamID::ANCHOR_PATTERN:
    case ParamID::MOVEMENT_SHAPE:
    case ParamID::SEED:
      if (number(1.0, -1.0, nullptr)) return true;
      break;
    case ParamID::RAND_OCTAVE:
      if (number(0.02, 0.0, nullptr)) return true;
      break;
    case ParamID::RAND_LENGTH:  case ParamID::RAND_VELOCITY:
    case ParamID::HUMANIZE:     case ParamID::SHUFFLE:
    case ParamID::MUTES:
      if (number(0.01, 0.0, nullptr)) return true;
      break;
    default: break;
  }

  if (id == ParamID::REROLL_PER_LOOP) {
    if (strcasecmp(str, "evolve") == 0) { outValue = 1.0; return true; }
    if (strcasecmp(str, "repeat") == 0) { outValue = 0.0; return true; }
  }
  if (strcasecmp(str, "on") == 0)  { outValue = info.maxValue; return true; }
  if (strcasecmp(str, "off") == 0) { outValue = info.minValue; return true; }

  return number(1.0, 0.0, nullptr);
}

} // namespace Arpeggio

#include "seabed/numtext.h"
#include "presets.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace Shoal {
namespace {

// One lane of a preset. Everything a preset may set on a lane, with the
// defaults a lane has anyway, so a row only spells out what it changes.
struct LaneSet {
  double hits, mutes, rot, flam, acc, vel, rvel, swing, hum, speed, drift, cycle, flamtime, ghosts;
};
// The table below is written in COUNTS of hits (mutes, flam, acc, ghosts),
// which read better than shares; L() turns them into the shares the
// parameters hold now, so a preset plays exactly the counts written.
constexpr LaneSet L(double hits, double mutes = 0, double rot = 0, double flam = 0,
                    double acc = 0, double vel = 100, double rvel = 0,
                    double swing = 0, double hum = 0, double speed = SPEED_DEFAULT,
                    double drift = 0, double cycle = 2, double flamtime = 50,
                    double ghosts = 0) {
  const LaneShares s = sharesFromCounts(hits, mutes, flam, acc, ghosts);
  return { hits, s.mutes, rot, s.flam, s.accent, vel, rvel, swing, hum, speed, drift, cycle,
           flamtime, s.ghosts };
}
constexpr LaneSet OFF = L(0);

// The lane fields in table order, paired with the parameter key each one
// writes. Adding a field means adding it here, once.
struct Field { const char* key; double LaneSet::*member; };
constexpr Field FIELDS[] = {
  { "hits", &LaneSet::hits }, { "mutes", &LaneSet::mutes }, { "rotate", &LaneSet::rot },
  { "repeats", &LaneSet::flam }, { "accent", &LaneSet::acc }, { "velocity", &LaneSet::vel },
  { "randvel", &LaneSet::rvel }, { "swing", &LaneSet::swing }, { "humanize", &LaneSet::hum },
  { "speed", &LaneSet::speed }, { "drift", &LaneSet::drift }, { "cycle", &LaneSet::cycle },
  { "flamtime", &LaneSet::flamtime }, { "ghosts", &LaneSet::ghosts },
};
constexpr int FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);

struct Row {
  const char* key;
  const char* name;
  const char* description;
  double rate, division, length;      // the globals a preset carries; rate 4 = 1/16
  LaneSet lane[8];                    // kick, rim, snare, clap, closed hat, low tom, open hat, ride
};

// Every figure is Euclidean over the 32-step row. E(8,32) is quarter notes,
// E(4,32) rotated 4 is beats two and four, E(12,32) is the tresillo family,
// E(11,32) sits next to a clave. Named for water moving over a shoal, and
// none of the names are Swell's.
//
//                                  hits mutes shift flam acc vel rvel swing hum speed drift cyc ftime
const Row ROWS[] = {
  { "slack", "Slack Water", "Barely moving. A pulse, a hat, a ride.",
    4, 0, 32, {
      L(4,  0, 0, 0, 0, 104),                       // kick
      OFF, OFF, OFF,
      L(8,  0, 0, 0, 0,  72),                       // closed hat
      OFF, OFF,
      L(16, 0, 0, 0, 4,  60, 15) } },               // ride

  { "ebb", "Ebb", "Half-time. The weight lands late and the hats keep it honest.",
    4, 0, 32, {
      L(4,  0, 0, 0, 0, 110),
      OFF,
      L(2,  0, 8, 0, 0, 112, 0, 0, 8),              // snare on three
      OFF,
      L(16, 0, 0, 0, 4,  78, 10, 12, 10),
      OFF,
      L(2,  0, 14, 0, 0, 84),                       // open hat before the snare
      OFF } },

  { "flood", "Flood", "Four to the floor. Claps on two and four, open hat off the beat.",
    4, 0, 32, {
      L(8,  0, 0, 0, 0, 118),
      OFF, OFF,
      L(4,  0, 4, 0, 0, 108),
      L(32, 8, 0, 0, 8,  74, 12, 22, 6),            // every step, Euclid thins eight
      OFF,
      L(8,  0, 2, 0, 0,  90, 8, 22),
      OFF } },

  { "breaker", "Breaker", "A break. Seven kicks against a straight backbeat, rim in the gaps.",
    4, 0, 32, {
      L(7,  0, 0, 0, 3, 116, 6),
      L(5,  0, 3, 0, 0,  70, 20, 0, 12),
      L(4,  0, 4, 0, 0, 114, 0, 0, 0, 1, 0, 2, 50, 1),   // one of the four snares is a ghost
      OFF,
      L(16, 0, 0, 0, 4,  80, 10, 8, 12),
      OFF, OFF, OFF } },

  { "backwash", "Backwash", "Tresillo under a clave. Everything pulls sideways.",
    4, 0, 32, {
      L(12, 0, 0, 0, 4, 108),
      L(11, 0, 0, 0, 0,  84, 10),
      OFF,
      L(4,  0, 4, 0, 0, 100),
      L(32, 11, 0, 0, 0, 70, 14, 10, 6),
      OFF, OFF,
      L(8,  0, 0, 0, 2,  66, 12) } },

  { "chop", "Chop", "Fast and thin. Five kicks, flams on the snare, hats pushed.",
    4, 0, 32, {
      L(5,  0, 0, 0, 0, 120),
      OFF,
      L(4,  0, 4, 2, 0, 110, 0, 0, 0, 1, 0, 2, 35),
      OFF,
      L(32, 4, 0, 0, 8,  76, 10, 15, 8),
      OFF, OFF,
      L(16, 0, 0, 0, 4,  62, 10) } },

  { "eddy", "Eddy", "Lanes at different speeds, one of them turning. It never quite repeats.",
    4, 0, 32, {
      L(8,  0, 0, 0, 0, 108),
      L(5,  0, 0, 0, 0,  80, 10, 0, 0, 0, 1, 3),    // half speed, walking forward
      OFF,
      L(3,  0, 0, 0, 0,  96, 0,  0, 0, 0),          // half speed (was quarter, which Speed no longer has)
      L(16, 0, 0, 0, 4,  72, 12, 10, 10),
      L(9,  0, 0, 0, 0,  88, 14, 0, 0, 1, -1, 4),   // walking back
      OFF, OFF } },

  { "spume", "Spume", "Sparse and loose. Flams, wide velocity, a lot of human.",
    4, 0, 32, {
      L(6,  0, 0, 0, 0, 104, 20, 0, 30),
      OFF,
      L(3,  0, 5, 2, 0, 106, 15, 0, 30, 1, 0, 2, 70),
      OFF,
      L(24, 6, 0, 0, 6,  70, 40, 14, 30, 1, 0, 2, 50, 6),   // six of the hats ghosted (half of what Accent left)
      OFF, OFF,
      L(10, 0, 0, 0, 3,  64, 30, 0, 30) } },
};
constexpr uint32_t ROW_COUNT = static_cast<uint32_t>(sizeof(ROWS) / sizeof(ROWS[0]));
static_assert(ROW_COUNT == 8, "Shoal ships eight presets, like Swell");

// Parameter INDEX for a string id, or -1. Presets address parameters by their
// string ids so the table survives the parameter list being reordered.
int indexOfKey(const char* key) {
  for (uint32_t k = 0; k < ParameterManager::TOTAL_PARAMS; k++)
    if (strcmp(ParameterManager::getInfo(k).id, key) == 0) return static_cast<int>(k);
  return -1;
}
double clampTo(int idx, double v) {
  const auto& info = ParameterManager::getInfo(static_cast<uint32_t>(idx));
  return v < info.minValue ? info.minValue : (v > info.maxValue ? info.maxValue : v);
}

// Walks every (key, value) a row carries. Returns false if any key does not
// name a parameter -- a table typo fails loudly, at generation time, not by
// silently leaving a lane on its defaults.
template <class F> bool eachValue(const Row& r, F&& f) {
  bool ok = f("global.rate", r.rate) && f("global.division", r.division) && f("global.length", r.length);
  char key[48];
  for (int L = 0; L < 8 && ok; L++)
    for (int i = 0; i < FIELD_COUNT && ok; i++) {
      snprintf(key, sizeof key, "lane%d.%s", L + 1, FIELDS[i].key);
      ok = f(key, r.lane[L].*FIELDS[i].member);
    }
  return ok;
}

}  // namespace

uint32_t Presets::count() { return ROW_COUNT; }
const char* Presets::key(uint32_t i)  { return i < ROW_COUNT ? ROWS[i].key  : nullptr; }
const char* Presets::name(uint32_t i) { return i < ROW_COUNT ? ROWS[i].name : nullptr; }
const char* Presets::description(uint32_t i) { return i < ROW_COUNT ? ROWS[i].description : nullptr; }

int Presets::indexOf(const char* loadKey) {
  if (!loadKey) return -1;
  for (uint32_t i = 0; i < ROW_COUNT; i++)
    if (strcmp(ROWS[i].key, loadKey) == 0) return static_cast<int>(i);
  return -1;
}

// A preset says which lanes play: Hits 0 in the table is a lane switched off,
// which is now 1 hit, muted (Brian, 2026-12-10). So a preset sets every lane's
// Mute -- on for its empty lanes, off for the rest -- or browsing presets would
// leave a lane muted by the last one.
static void muteEmptyLanes(double* values) { ParameterManager::emptyLanesMuted(values); }

bool Presets::apply(uint32_t index, double* values, size_t count) {
  if (index >= ROW_COUNT || !values || count < ParameterManager::TOTAL_PARAMS) return false;
  const bool ok = eachValue(ROWS[index], [&](const char* key, double v) {
    const int k = indexOfKey(key);
    if (k < 0) return false;
    values[k] = v;                      // clamped below, after the empty lanes
    return true;
  });
  if (!ok) return false;
  for (int L = 0; L < LANES; L++)       // a factory preset decides every Mute
    values[laneParamId(L, LaneParam::MUTE)] = 0.0;
  muteEmptyLanes(values);
  for (int k = 0; k < static_cast<int>(ParameterManager::TOTAL_PARAMS); k++)
    values[k] = clampTo(k, values[k]);
  return true;
}

const char* Presets::fileExtension() { return "shoal"; }

// The first line of every preset file: written by writeFile, checked by
// readFile. One constant, and its length comes FROM it (see Swell for the
// rename that taught us that).
static const char HEADER[] = "Shoal Preset";

bool Presets::writeFile(uint32_t index, const char* path) {
  if (index >= ROW_COUNT || !path) return false;
  // Resolve every key before touching the disk.
  if (!eachValue(ROWS[index], [](const char* key, double) { return indexOfKey(key) >= 0; }))
    return false;
  FILE* f = fopen(path, "w");
  if (!f) return false;
  const Row& r = ROWS[index];
  fprintf(f, "%s 2\n", HEADER);   // 2: shares, not counts (see L())
  fprintf(f, "Name: %s\n", r.name);
  fprintf(f, "Description: %s\n", r.description);
  fprintf(f, "Author: Shoal\n");
  fprintf(f, "--\n");
  eachValue(r, [&](const char* key, double v) {
    fprintf(f, "%s %s\n", key, seabed::formatNumber(v).c_str());
    return true;
  });
  fclose(f);
  return true;
}

std::string Presets::sequenceText(const double* values, size_t count) {
  // What a preset carries, plus each lane's Mute (a sequence is what you hear).
  // Not Note (the kit's mapping) and not Solo (a moment, not a patch).
  std::string out = std::string(HEADER) + " 2\nName: Copied Sequence\nAuthor: Shoal\n--\n";
  auto put = [&](const char* key) {
    const int k = indexOfKey(key);
    if (k < 0 || !values || static_cast<size_t>(k) >= count) return;
    out += key; out += ' '; out += seabed::formatNumber(values[k]); out += '\n';
  };
  put("global.rate"); put("global.division"); put("global.length");
  char key[48];
  for (int L = 0; L < 8; L++) {
    snprintf(key, sizeof key, "lane%d.mute", L + 1); put(key);
    for (int i = 0; i < FIELD_COUNT; i++) {
      snprintf(key, sizeof key, "lane%d.%s", L + 1, FIELDS[i].key); put(key);
    }
  }
  return out;
}

bool Presets::readFile(const char* path, char* name, size_t nameSize,
                       char* description, size_t descSize,
                       double* values, size_t count) {
  if (!path) return false;
  FILE* f = fopen(path, "r");
  if (!f) return false;
  char line[512];
  if (!fgets(line, sizeof line, f) || strncmp(line, HEADER, sizeof HEADER - 1) != 0) {
    fclose(f);
    return false;                       // not one of ours; say so and touch nothing
  }
  // Version 1 files hold counts of hits; converted below once Hits is known.
  const bool counts = strncmp(line + sizeof HEADER - 1, " 1", 2) == 0;
  if (name && nameSize) name[0] = 0;
  if (description && descSize) description[0] = 0;
  bool inBody = false;
  while (fgets(line, sizeof line, f)) {
    char* nl = strpbrk(line, "\r\n");
    if (nl) *nl = 0;
    if (!inBody) {
      if (strcmp(line, "--") == 0) { inBody = true; continue; }
      if (name && nameSize && strncmp(line, "Name: ", 6) == 0)
        snprintf(name, nameSize, "%s", line + 6);
      else if (description && descSize && strncmp(line, "Description: ", 13) == 0)
        snprintf(description, descSize, "%s", line + 13);
      continue;
    }
    if (!values || !line[0]) continue;
    char* sp = strrchr(line, ' ');
    if (!sp) continue;
    *sp = 0;
    double v = 0.0;
    if (!seabed::parseNumber(sp + 1, v)) continue;
    int k = ParameterManager::legacyKey(line, v);   // an older file's laneN.rate
    if (k < 0) k = indexOfKey(line);    // unknown ids are skipped, never misplaced
    if (k >= 0 && static_cast<size_t>(k) < count)
      values[k] = v;                    // clamped below, once every value is in
  }
  if (values && count >= static_cast<size_t>(ParameterManager::TOTAL_PARAMS)) {
    if (counts) ParameterManager::sharesFromCounts(values);
    muteEmptyLanes(values);
    for (size_t k = 0; k < static_cast<size_t>(ParameterManager::TOTAL_PARAMS); k++)
      values[k] = clampTo(static_cast<int>(k), values[k]);
  }
  fclose(f);
  return true;
}

}  // namespace Shoal

/* Factory presets, baked into the binary.
 *
 * CLAP indexes presets through a second factory, alongside the plugin factory:
 * the host asks for CLAP_PRESET_DISCOVERY_FACTORY_ID, gets a provider, and the
 * provider hands back metadata for every preset. The host then asks the plugin
 * to load one by load_key through clap.preset-load.
 *
 * The location is CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, which means the
 * presets live inside this binary and the plugin acts as its own container --
 * no files, no paths, nothing to install, and they cannot go missing. That is
 * the same reasoning that made the pattern banks static tables: fixed data,
 * identical for every user and every session.
 *
 * A preset carries the MUSICAL parameters and no others. Retrigger, Sync
 * to Song, MTS-ESP and Appearance are how you like the plugin set up, not what
 * it plays; a preset that turned the interface from Gold back to Classic would
 * be making a decision that is not its to make.
 */
#include "seabed/numtext.h"
#include "presets.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace Arpeggio {

namespace {

// Every parameter a preset is allowed to touch. Anything absent keeps whatever
// the user already had -- see the note above.
constexpr ParamID MUSICAL[] = {
  ParamID::ANCHOR_PATTERN, ParamID::ANCHOR_ON,
  ParamID::MOVEMENT_SHAPE, ParamID::MOVEMENT_ON, ParamID::MOVEMENT_STEPS,
  ParamID::NOTE_LENGTH,    ParamID::RAND_LENGTH,
  ParamID::VELOCITY,       ParamID::RAND_VELOCITY,
  ParamID::SPREAD,         ParamID::RAND_OCTAVE,
  ParamID::HUMANIZE,       ParamID::MUTES,
  ParamID::RATE,           ParamID::DIVISION, ParamID::STEPS, ParamID::SHUFFLE,
  ParamID::WAVE_DRIFT,     ParamID::WAVE_CYCLE,
  ParamID::SEED,           ParamID::REROLL_PER_LOOP,
  // Last, so the table's columns read in the order they were added. A preset
  // sets them like Rotate: loading one onto a shifted pattern should not keep
  // the old pattern's offsets.
  ParamID::SHIFT_HIGH, ParamID::SHIFT_MID, ParamID::SHIFT_LOW, ParamID::SHIFT_ANCHOR,
  // Spread Direction (2026-12-16): every factory preset throws Up.
  ParamID::SPREAD_DIR,
};
constexpr int MUSICAL_COUNT = sizeof(MUSICAL) / sizeof(MUSICAL[0]);

// Values in the same order as MUSICAL above.
struct PresetRow {
  const char* key;            // machine-friendly, what load_key carries
  const char* name;           // what the browser shows
  const char* description;
  double v[MUSICAL_COUNT];
};

// Named for what the sea does, because that is what these patterns do: the
// scale runs from the smallest ripple to the wave that arrives out of nowhere.
//
// Units are the parameters' own (state version 3): hits a count, rate an index
// (0 = 1/1 .. 6 = 1/64), the percent knobs 0..100, jumps 0..50.
//
//  anch on shape on hits  len rlen vel rvel oct jumps hum mute rate div steps swing rot cyc seed loop  shifts h m l a dir
const PresetRow ROWS[] = {
  { "capillary", "Capillary",
    "The smallest ripples. Fast, dense, and barely there.",
    {  0, 1,  0, 1, 32,  0.5,   0,  84,  15, 0,    0,   8,   0,    4, 0, 16,   0,  0, 3, 0, 0, 0, 0, 0, 0, 0 } },

  { "seiche", "Seiche",
    "A long rise and fall over a held root.",
    {  8, 1,  4, 1, 16,    2,   0,  96,  10, 1, 17.5,  12,   0,    2, 0, 16,   0,  0, 3, 1, 0, 0, 0, 0, 0, 0 } },

  { "rogue", "Rogue",
    "Out of nowhere: wide throws and a figure that will not sit still.",
    { 14, 1, 15, 1, 24, 0.75,  45, 104,  55, 2,   40,  30,  15,    3, 0, 16,   0,  1, 1, 2, 1, 0, 0, 0, 0, 0 } },

  { "undertow", "Undertow",
    "Descending, unhurried, and heavier than it looks.",
    {  4, 1,  1, 1, 12,    3,  10,  88,  12, 1,   10,  10,  20,    3, 0, 32,   0,  0, 3, 3, 0, 0, 0, 0, 0, 0 } },

  { "doldrums", "Doldrums",
    "Almost nothing happens, slowly.",
    { 17, 1, 19, 1,  8,    4,   0,  72,   8, 0,    0,  10,  50,    2, 0, 16,   0,  0, 3, 4, 0, 0, 0, 0, 0, 0 } },

  { "riptide", "Riptide",
    "Fast and pulling in one direction.",
    { 10, 1,  2, 1, 28,  0.5,  15, 100,  25, 1, 12.5,   6,   5,    4, 0, 16,  16,  1, 2, 5, 0, 0, 0, 0, 0, 0 } },

  { "gyre", "Gyre",
    "A slow turn that comes back round to where it started.",
    { 12, 1, 12, 1, 20,    1,   5,  92,  18, 1,   15,  10,  10,    3, 0, 32,   0,  1, 4, 6, 0, 0, 0, 0, 0, 0 } },

  { "spindrift", "Spindrift",
    "Spray off the top of the wave: light, high and scattered.",
    { 21, 1, 20, 1, 16, 0.25,  35,  70,  50, 2,   30,  50,  35,    5, 0, 16,   0,  0, 3, 7, 1, 0, 0, 0, 0, 0 } },
};

constexpr uint32_t ROW_COUNT = static_cast<uint32_t>(sizeof(ROWS) / sizeof(ROWS[0]));

}  // namespace

uint32_t Presets::count() { return ROW_COUNT; }

const char* Presets::key(uint32_t i)  { return i < ROW_COUNT ? ROWS[i].key  : nullptr; }
const char* Presets::name(uint32_t i) { return i < ROW_COUNT ? ROWS[i].name : nullptr; }
const char* Presets::description(uint32_t i) {
  return i < ROW_COUNT ? ROWS[i].description : nullptr;
}

int Presets::indexOf(const char* loadKey) {
  if (!loadKey) return -1;
  for (uint32_t i = 0; i < ROW_COUNT; i++)
    if (std::strcmp(ROWS[i].key, loadKey) == 0) return static_cast<int>(i);
  return -1;
}

bool Presets::apply(uint32_t index, double* values, size_t count) {
  if (index >= ROW_COUNT || !values || count < ParameterManager::TOTAL_PARAMS)
    return false;
  const PresetRow& r = ROWS[index];
  for (int i = 0; i < MUSICAL_COUNT; i++) {
    const auto id = static_cast<uint32_t>(MUSICAL[i]);
    const auto& info = ParameterManager::getInfo(id);
    double v = r.v[i];
    // Clamped against the parameter's own range rather than trusted: a table
    // typo should land on a legal value, not on an engine that has to cope.
    if (v < info.minValue) v = info.minValue;
    if (v > info.maxValue) v = info.maxValue;
    values[id] = v;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Preset files
// ---------------------------------------------------------------------------
//
// Plain text, and deliberately so. A preset that can be read in a text editor
// can be diffed, mailed, and understood in five years; a binary blob of
// doubles can only be loaded by the build that wrote it.
//
// Parameters are written by their string id rather than their index, so the
// file survives the parameter list being reordered -- which has already
// happened once in this plugin's life, when three retired controls were
// deleted and every id below them shifted.

const char* Presets::fileExtension() { return "swell"; }

// The first line of every preset file: written by writeFile, checked by
// readFile. One constant, so the two can never drift apart.
static const char HEADER[] = "Swell Preset";
// 2 (2026-12-18): the units of state version 3. A version 1 file's values go
// through ParameterManager::fromVersion2.
static const int FILE_VERSION = 2;

bool Presets::writeFile(uint32_t index, const char* path) {
  if (index >= ROW_COUNT || !path) return false;
  FILE* f = fopen(path, "w");
  if (!f) return false;
  const PresetRow& r = ROWS[index];
  fprintf(f, "%s %d\n", HEADER, FILE_VERSION);
  fprintf(f, "Name: %s\n", r.name);
  fprintf(f, "Description: %s\n", r.description);
  fprintf(f, "Author: Swell\n");
  fprintf(f, "--\n");
  for (int i = 0; i < MUSICAL_COUNT; i++) {
    const auto id = static_cast<uint32_t>(MUSICAL[i]);
    fprintf(f, "%s %s\n", ParameterManager::getInfo(id).id,
            seabed::formatNumber(r.v[i]).c_str());
  }
  fclose(f);
  return true;
}

std::string Presets::sequenceText(const double* values, size_t count) {
  std::string out = std::string(HEADER) + " " + std::to_string(FILE_VERSION) +
                    "\nName: Copied Sequence\nAuthor: Swell\n--\n";
  for (int i = 0; i < MUSICAL_COUNT; i++) {
    const auto id = static_cast<uint32_t>(MUSICAL[i]);
    if (!values || id >= count) continue;
    out += ParameterManager::getInfo(id).id;
    out += ' ';
    out += seabed::formatNumber(values[id]);
    out += '\n';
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
  // The length comes FROM the literal rather than being written beside it.
  // It was a hardcoded 14 -- exactly right for "Sea Lab Preset", and silently
  // wrong the moment the product was renamed: strncmp then read past the end
  // of a shorter literal, every factory preset stopped parsing, and the only
  // symptom was discovery reporting no presets three layers away. A length
  // that cannot disagree with its own string cannot fail that way again.
  if (!fgets(line, sizeof line, f) ||
      strncmp(line, HEADER, sizeof HEADER - 1) != 0) {
    fclose(f);
    return false;                       // not one of ours; say so and touch nothing
  }
  if (name && nameSize) name[0] = 0;
  if (description && descSize) description[0] = 0;
  const bool old = std::atoi(line + sizeof HEADER - 1) < FILE_VERSION;

  bool inBody = false;
  // A preset file written before Spread Direction existed threw up and down.
  bool sawSpreadDir = false;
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
    // Look the id up rather than trusting a position: an unknown id is skipped
    // instead of writing into whatever parameter happens to sit there now.
    for (uint32_t k = 0; k < ParameterManager::TOTAL_PARAMS && k < count; k++) {
      const auto& info = ParameterManager::getInfo(k);
      if (strcmp(info.id, line) != 0) continue;
      if (k == static_cast<uint32_t>(ParamID::SPREAD_DIR)) sawSpreadDir = true;
      if (old) v = ParameterManager::fromVersion2(k, v);
      values[k] = v < info.minValue ? info.minValue
                : (v > info.maxValue ? info.maxValue : v);
      break;
    }
  }
  fclose(f);
  if (values && inBody && !sawSpreadDir &&
      static_cast<size_t>(ParamID::SPREAD_DIR) < count)
    values[static_cast<size_t>(ParamID::SPREAD_DIR)] = 1.0;
  return true;
}

}  // namespace Arpeggio

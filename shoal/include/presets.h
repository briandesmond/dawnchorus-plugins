#pragma once
#include <string>
#include "parameters.h"
#include <cstddef>
#include <cstdint>

namespace Shoal {

// The factory presets, as fixed data -- kits, not sounds: which lanes hit
// where, with what feel. They carry the MUSICAL parameters only. Note numbers
// are your kit mapping, mute and solo are performance state, and appearance
// is yours; a preset leaves all of those alone.
struct Presets {
  static uint32_t count();
  static const char* key(uint32_t index);          // load_key, machine friendly
  static const char* name(uint32_t index);         // what a browser shows
  static const char* description(uint32_t index);
  static int indexOf(const char* loadKey);         // -1 when unknown

  // Writes the preset's musical parameters into `values` (by parameter INDEX,
  // the same order paramValue()/setParamValue() use). Returns false for an
  // unknown index or a short array.
  static bool apply(uint32_t index, double* values, size_t count);

  // Presets also ship as files, so a host can crawl them and a person can find
  // them in the Finder. Plain text, parameters by string id.
  static const char* fileExtension();          // "shoal", no dot
  static bool writeFile(uint32_t index, const char* path);
  // Copy Sequence (Brian, 2026-12-16): the current values as preset-file text,
  // to share in a message and paste back with readFile. Musical parameters
  // only, like a preset.
  static std::string sequenceText(const double* values, size_t count);
  static bool readFile(const char* path, char* name, size_t nameSize,
                       char* description, size_t descSize,
                       double* values, size_t count);
};

}  // namespace Shoal

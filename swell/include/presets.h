#pragma once
#include <string>

#include "parameters.h"
#include <cstddef>
#include <cstdint>

namespace Arpeggio {

// The factory presets, as fixed data. See presets.cpp for why they live in the
// binary rather than on disk, and why they carry only the musical parameters.
struct Presets {
  static uint32_t count();
  static const char* key(uint32_t index);          // load_key, machine friendly
  static const char* name(uint32_t index);         // what a browser shows
  static const char* description(uint32_t index);
  static int indexOf(const char* loadKey);         // -1 when unknown

  // Writes the preset's musical parameters into `values`, leaving every other
  // parameter untouched. Returns false for an unknown index or a short array.
  static bool apply(uint32_t index, double* values, size_t count);

  // ---- files -------------------------------------------------------------
  // Presets also ship as files, the way every other plugin does it, so a host
  // can crawl them and a person can find them in the Finder.
  static const char* fileExtension();          // "swell", no dot
  static bool writeFile(uint32_t index, const char* path);

  // Reads a preset file. `name`/`description` are filled from its header, and
  // `values` from its body -- either may be null if the caller wants only the
  // other. Returns false if the file is missing or not one of ours.
  // Copy Sequence (Brian, 2026-12-16): the current values as preset-file text,
  // to share in a message and paste back with readFile. Musical parameters
  // only, like a preset.
  static std::string sequenceText(const double* values, size_t count);
  static bool readFile(const char* path, char* name, size_t nameSize,
                       char* description, size_t descSize,
                       double* values, size_t count);
};

}  // namespace Arpeggio

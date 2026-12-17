// Copy Sequence / Paste Sequence (Brian, 2026-12-16; first called Copy Patch): a sequence shared as text.
//
// The text IS a preset file (the product's own header, Name, "--", then one
// "id value" line per musical parameter), so a pasted patch goes through the
// same reader as a preset from disk: unknown ids skipped, values clamped,
// older files upgraded, and nothing changed unless the whole text reads.
// The reader works on a path, so the text is written to a private temporary
// file first and removed straight after.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

namespace seabed {

template <class Load>
bool loadSequenceText(const char* text, Load&& load) {
  if (!text || !*text) return false;
  const char* tmp = getenv("TMPDIR");
  std::string path = std::string(tmp && *tmp ? tmp : "/tmp");
  if (path.back() != '/') path += '/';
  path += "sequence-XXXXXX";
  const int fd = mkstemp(&path[0]);
  if (fd < 0) return false;
  FILE* f = fdopen(fd, "w");
  if (!f) { close(fd); unlink(path.c_str()); return false; }
  const bool wrote = fputs(text, f) >= 0;
  fclose(f);
  const bool ok = wrote && load(path.c_str());
  unlink(path.c_str());
  return ok;
}

}  // namespace seabed

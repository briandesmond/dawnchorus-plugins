#include "userprefs.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>

namespace Shoal {
namespace UserPrefs {
namespace {

// ~/Library/Application Support/Shoal on a Mac. SHOAL_PREFS_DIR overrides it,
// so the tests never read or write the real file.
std::string dir() {
  if (const char* d = std::getenv("SHOAL_PREFS_DIR")) return d;
  const char* home = std::getenv("HOME");
  if (!home || !*home) return std::string();
  return std::string(home) + "/Library/Application Support/Shoal";
}

std::string file() {
  const std::string d = dir();
  return d.empty() ? d : d + "/appearance";
}

} // namespace

int appearance(int fallback) {
  const std::string path = file();
  if (path.empty()) return fallback;
  FILE* f = std::fopen(path.c_str(), "r");
  if (!f) return fallback;
  int v = -1;
  const int n = std::fscanf(f, "%d", &v);
  std::fclose(f);
  return (n == 1 && v >= 0 && v <= 2) ? v : fallback;
}

void setAppearance(int mode) {
  if (mode < 0 || mode > 2) return;
  const std::string d = dir();
  if (d.empty()) return;
  ::mkdir(d.c_str(), 0755);        // already there is fine; a failure shows below
  // Written beside and renamed over, so an instance reading at the same moment
  // sees the old choice or the new one, never half a file.
  const std::string path = file(), tmp = path + ".tmp";
  FILE* f = std::fopen(tmp.c_str(), "w");
  if (!f) return;
  std::fprintf(f, "%d\n", mode);
  if (std::fclose(f) != 0) { std::remove(tmp.c_str()); return; }
  std::rename(tmp.c_str(), path.c_str());
}

} // namespace UserPrefs
} // namespace Shoal

// mkdirs.h -- create a directory and any missing parents (like `mkdir -p`).
//
// Used for the user preset folder under ~/Library/Audio/Presets. The preset
// provider declares that folder to the host, and a host (or clap-validator)
// that crawls a declared location which does not exist reports an error. The
// folder is in the user's own Library, so creating it needs no admin rights.
#pragma once

#include <cerrno>
#include <cstring>
#include <sys/stat.h>

namespace seabed {

inline bool makeDirs(const char* path) {
  if (!path || !*path) return false;
  char buf[1024];
  const size_t n = strlen(path);
  if (n >= sizeof buf) return false;
  memcpy(buf, path, n + 1);
  for (size_t i = 1; i <= n; ++i) {
    if (buf[i] != '/' && buf[i] != '\0') continue;
    const char saved = buf[i];
    buf[i] = '\0';
    if (mkdir(buf, 0755) != 0 && errno != EEXIST) return false;
    buf[i] = saved;
  }
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

}  // namespace seabed

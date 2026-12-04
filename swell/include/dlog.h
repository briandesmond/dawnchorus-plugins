#pragma once

// Diagnostic logging, compiled in ONLY with -DSWELL_HOST_LOG. A normal build
// -- and therefore anything shipped -- cannot carry it. It exists because
// questions about what a HOST does cannot be answered from inside our own test
// suite, and guessing at them has been wrong repeatedly.
#ifdef SWELL_HOST_LOG
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <ctime>
#include <unistd.h>
inline void dlog(const char* fmt, ...) {
  const char* home = getenv("HOME");
  char path[1024];
  snprintf(path, sizeof path, "%s/Library/Logs/swell-host.log", home ? home : "/tmp");
  FILE* f = fopen(path, "a");
  if (!f) return;
  const time_t t = time(nullptr);
  char ts[32];
  strftime(ts, sizeof ts, "%H:%M:%S", localtime(&t));
  fprintf(f, "[%s pid %-6d] ", ts, static_cast<int>(getpid()));
  va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
  fputc('\n', f);
  fclose(f);
}
#else
inline void dlog(const char*, ...) {}
#endif

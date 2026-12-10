/* Calls seabed/tools/inpage from a C or C++ harness: runs `script` inside the
   product's staged ui.html in headless Chrome, feeding it `input` (JSON), and
   returns what the page's harness() returned, malloc'd (the caller frees it).
   NULL with *skipped = 1 when there is no Chrome and CI did not require one;
   NULL with *skipped = 0 when the page failed (the reason is on stderr). */
#ifndef SEABED_INPAGE_H
#define SEABED_INPAGE_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

static char* inpage_run(const char* tool, const char* page, const char* script,
                        const char* input, const char* size, int* skipped) {
  *skipped = 0;
  char in[] = "/tmp/inpage-in-XXXXXX";
  int fd = mkstemp(in);
  if (fd < 0) return NULL;
  FILE* f = fdopen(fd, "w");
  fputs(input, f);
  fclose(f);
  char cmd[4096];
  snprintf(cmd, sizeof cmd, "python3 '%s' '%s' '%s' %s%s < '%s'", tool, page, script,
           size ? "--size " : "", size ? size : "", in);
  FILE* p = popen(cmd, "r");
  if (!p) { unlink(in); return NULL; }
  size_t cap = 1 << 16, len = 0;
  char* out = (char*)malloc(cap);
  size_t got;
  while ((got = fread(out + len, 1, cap - len - 1, p)) > 0) {
    len += got;
    if (cap - len < 1024) { cap *= 2; out = (char*)realloc(out, cap); }
  }
  out[len] = 0;
  int st = pclose(p);
  unlink(in);
  int rc = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
  if (rc == 77) { *skipped = 1; free(out); return NULL; }
  if (rc != 0) { free(out); return NULL; }
  return out;
}
#endif

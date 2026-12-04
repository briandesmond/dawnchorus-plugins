/* Writes the factory presets out as files. Run by install.sh into the bundle,
   so the table the in-binary provider reports is the one on disk. */
#include <cstdio>
#include "presets.h"
using namespace Shoal;
int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: gen-presets <dir>\n"); return 2; }
  int written = 0;
  for (uint32_t i = 0; i < Presets::count(); i++){
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.%s", argv[1], Presets::name(i), Presets::fileExtension());
    if (Presets::writeFile(i, path)){ written++; printf("  %s.%s\n", Presets::name(i), Presets::fileExtension()); }
    else fprintf(stderr, "  FAILED %s (a key in the table names no parameter?)\n", path);
  }
  return written == (int)Presets::count() ? 0 : 1;
}

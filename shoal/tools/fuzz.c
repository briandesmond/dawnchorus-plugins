/* Every parameter moved at random while Shoal plays, for ten minutes of song.
   See ../../seabed/tools/fuzz.h for what fails it. */
#include "harness.h"
#include "../../seabed/tools/fuzz.h"
int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: fuzz <Shoal binary>\n"); return 2; }
  return fuzz_main(argv[1], NULL, NULL);
}

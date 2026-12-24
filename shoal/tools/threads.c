/* Adding or removing another Shoal never disturbs the one playing
   (seabed/tools/threads.h). */
#include "harness.h"
#include "../../seabed/tools/threads.h"

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: threads <plugin>\n"); return 2; }
  hz_boot(argv[1]);
  hz_threads(60);
  hz_shutdown();
  return hz_report();
}

/* The page's parameter table is the plugin's, and every control has a real
   name: see ../../seabed/tools/pagetable.h. */
#include "harness.h"
#include "../../seabed/tools/pagetable.h"

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: pagetable <plugin binary>\n"); return 2; }
  return hz_pagetable(argv[1]);
}

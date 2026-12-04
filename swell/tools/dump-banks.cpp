#include "anchor.h"
#include "movement.h"
#include <cstdio>
using namespace Arpeggio;
int main(){
  AnchorEngine A; MovementEngine M;
  printf("const ANCHOR = [\n ");
  for(int i=0;i<ANCHOR_PATTERNS;i++){
    printf("\"");
    for(int k=0;k<16;k++) putchar(A.getStepNoteIndex(i,k)>=0?'x':'.');
    printf("\"%s", i+1==ANCHOR_PATTERNS?"":",");
    if(i%4==3) printf("\n ");
  }
  printf("].map(t => { const r = [];\n"
         "  for (let s = 0; s < 16; s++) r.push(t[s] === \"x\" ? 0 : -1);\n"
         "  return r; });\n\n");
  printf("const SHAPES = [\n ");
  for(int i=0;i<MOVEMENT_SHAPES;i++){
    const MovementShape& sh=M.getShape(i);
    printf("[");
    for(int k=0;k<sh.length;k++) printf("%d%s", sh.noteSequence[k], k+1<sh.length?",":"");
    printf("]%s", i+1==ANCHOR_PATTERNS?"":",");
    if(i%8==7) printf("\n ");
  }
  printf("];\n");
  return 0;
}

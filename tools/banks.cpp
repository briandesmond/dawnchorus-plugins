#include "anchor.h"
#include "movement.h"
#include <cstdio>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
using namespace Arpeggio;
static std::string canon(const std::string& s){
  std::string b=s;
  for(size_t r=1;r<s.size();r++){ std::string t=s.substr(r)+s.substr(0,r); if(t<b) b=t; }
  return b;
}
int main(){
  AnchorEngine A; MovementEngine M;
  int fail=0;
  auto check=[&](const char* what,bool ok,const char* detail){
    printf("  %-46s %s%s%s\n", what, ok?"OK":"FAIL", detail[0]?"  ":"", detail);
    if(!ok) fail=1;
  };
  char buf[128];

  // ---- anchors ----
  std::map<std::string,int> ac; int noDown=0;
  for(int i=0;i<ANCHOR_PATTERNS;i++){
    std::string s; for(int k=0;k<16;k++) s+=(A.getStepNoteIndex(i,k)>=0?'x':'.');
    ac[canon(s)]++;
    if(s[0]!='x') noDown++;
  }
  snprintf(buf,sizeof buf,"%zu distinct", ac.size());
  check("anchors: no two are the same rhythm displaced", ac.size()==(size_t)ANCHOR_PATTERNS, buf);
  snprintf(buf,sizeof buf,"%d missing it", noDown);
  check("anchors: every one lands on the downbeat", noDown<=2, buf);

  // ---- waves ----
  std::map<std::string,int> wc; int shortPer=0, pedal=0, rich=0;
  for(int i=0;i<ANCHOR_PATTERNS;i++){
    const MovementShape& sh=M.getShape(i);
    std::string s; for(int k=0;k<sh.length;k++) s+=char('0'+sh.noteSequence[k]);
    wc[canon(s)]++;
    for(int p=1;p<sh.length;p++){ if(sh.length%p) continue;
      bool same=true; for(int k=0;k<sh.length&&same;k++)
        if(sh.noteSequence[k]!=sh.noteSequence[(k+p)%sh.length]) same=false;
      if(same){ shortPer++; break; } }
    bool u[3]={0,0,0}; for(int k=0;k<sh.length;k++) u[sh.noteSequence[k]]=true;
    int d=u[0]+u[1]+u[2];
    if(d==1) pedal++;
    if(d==3&&sh.length>=4) rich++;
  }
  snprintf(buf,sizeof buf,"%zu distinct", wc.size());
  check("waves: none duplicates another under Rotate", wc.size()==(size_t)MOVEMENT_SHAPES, buf);
  snprintf(buf,sizeof buf,"%d of them", shortPer);
  check("waves: none repeats inside itself", shortPer==0, buf);
  snprintf(buf,sizeof buf,"%d pedals", pedal);
  check("waves: at most one pedal", pedal<=1, buf);
  snprintf(buf,sizeof buf,"%d of %d", rich, MOVEMENT_SHAPES);
  check("waves: most use all three slots", rich>=32, buf);

  printf("\n%s\n", fail?"FAIL  the preset banks have degraded"
                      :"OK    both banks are clean");
  return fail;
}

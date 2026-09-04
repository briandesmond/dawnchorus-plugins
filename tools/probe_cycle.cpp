#include <cstdio>
#include <vector>
#include "engine.h"
#include "parameters.h"
using namespace Shoal;
int main(){
  for (int cyc = 0; cyc <= 5; cyc++) {
    Engine e; e.setSampleRate(48000);
    std::vector<double> v(ParameterManager::TOTAL_PARAMS);
    for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) v[i] = ParameterManager::getInfo(i).defaultValue;
    v[laneParamId(0, LaneParam::HITS)] = 4; v[laneParamId(0, LaneParam::SOLO)] = 1;
    v[laneParamId(0, LaneParam::DRIFT)] = 1; v[laneParamId(0, LaneParam::CYCLE)] = cyc;
    std::vector<Note> out; const double tempo = 120.0, bpb = tempo / 60.0 * 512 / 48000.0;
    /* 1/16 grid: a 32-step loop is 8 beats. Run 6 loops. */
    const int blocks = (int)(48.0 / bpb);
    double beats = -0.08; int loopFirst[8]; for (int i = 0; i < 8; i++) loopFirst[i] = -1;
    const double stepSamples = 48000.0 * 60.0 / tempo / 4.0;   /* a 1/16 step */
    for (int b = 0; b < blocks; b++) {
      e.readParams(v.data()); out.clear(); e.process(512, tempo, beats, true, out); beats += bpb;
      for (const Note& n : out) if (n.on && n.key == 36) {
        long at = (long)b * 512 + n.sampleOffset;
        int loop = (int)(at / (stepSamples * 32));
        if (loop < 8 && loopFirst[loop] < 0) loopFirst[loop] = (int)((at - loop * stepSamples * 32) / stepSamples + 0.5);
      }
    }
    printf("cycle=%d (%s loops): first hit per loop:", cyc, (const char*[]){"1/4","1/2","1","2","3","4"}[cyc]);
    for (int i = 0; i < 6; i++) printf(" %2d", loopFirst[i]);
    printf("\n");
  }
}

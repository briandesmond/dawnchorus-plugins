/* An engine-only replay with the flam decision traced at every fire.
   Build with the trace on:
     c++ -std=c++17 -O1 -DSHOAL_TRACE -o probe_engine probe_engine.cpp ../src/engine.cpp \
         ../src/parameters.cpp -I../include -I../../seabed/include -I../../seabed/vendor/clap/include
   This is how "Count 32" turned out to be a count of three: the clamp in
   readParams still wore the ratchet's ceiling. When a decision cannot be false
   and is, print its inputs. */
#include <cstdio>
#include <vector>
#include "engine.h"
#include "parameters.h"
using namespace Shoal;
int main(){
  Engine e; e.setSampleRate(48000);
  std::vector<double> v(ParameterManager::TOTAL_PARAMS);
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) v[i] = ParameterManager::getInfo(i).defaultValue;
  v[laneParamId(0, LaneParam::HITS)] = 4; v[laneParamId(0, LaneParam::REPEATS)] = 32; v[laneParamId(0, LaneParam::FLAM_TIME)] = 50;
  v[laneParamId(0, LaneParam::SOLO)] = 1;
  std::vector<Note> out; const double tempo = 120.0, bpb = tempo / 60.0 * 512 / 48000.0;
  double beats = -0.08;
  for (int b = 0; b < 120; b++) {
    e.readParams(v.data()); out.clear(); e.process(512, tempo, beats, true, out); beats += bpb;
    for (const Note& n : out) if (n.key == 36) printf("  %s id=%d at=%ld vel=%d\n", n.on ? "ON " : "off", n.noteId, (long)b * 512 + n.sampleOffset, n.velocity);
  }
}

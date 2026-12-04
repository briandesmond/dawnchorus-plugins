/* Brian's exact settings through the host: global Rate 1/2, Motion Fwd, Cycle 4 loops. */
#include <string.h>
#include "harness.h"
static const clap_plugin_params_t* pr;
static int find_id(clap_id id, clap_param_info_t* o){ uint32_t n=pr->count(hz_plugin); for(uint32_t i=0;i<n;i++){clap_param_info_t f; if(pr->get_info(hz_plugin,i,&f)&&f.id==id){*o=f;return 1;}} return 0; }
static void put(clap_id id,double v){ hz_param(id,v); hz_block(); }
int main(int argc,char**argv){
  hz_boot(argv[1]); pr=hz_plugin->get_extension(hz_plugin,CLAP_EXT_PARAMS);
  clap_param_info_t grate,solo,hits,drift,cycle;
  find_id(0,&grate); find_id(1001,&solo); find_id(1003,&hits); find_id(1013,&drift); find_id(1014,&cycle);
  printf("global Rate range %.0f..%.0f\n", grate.min_value, grate.max_value);
  for (int cyc = 0; cyc <= 5; cyc++) {
    put(solo.id,1); put(hits.id,4); put(drift.id,1); put(cycle.id,cyc);
    put(grate.id,1);                 /* 1/2 -- Brian's setting */
    char txt[32]; pr->value_to_text(hz_plugin,grate.id,1,txt,sizeof txt);
    hz_rewind(); hz_clear_events();
    /* a step at 1/2 = 2 beats = 1 sec at 120bpm; 32 steps = 32s a loop. 5 loops. */
    long step = (long)(hz_sr*1.0), loopLen = step*32;   /* 1/2 note = 2 beats = 1s at 120bpm */
    hz_run_samples(loopLen*5);
    printf("  cycle=%d (%s): first hit per loop:", cyc, (const char*[]){"1/4","1/2","1","2","3","4"}[cyc]);
    for (int lp2=0; lp2<5; lp2++){ long best=-1;
      for (int i=0;i<hz_nev;i++) if (hz_ev[i].on && hz_ev[i].key==36){ long a=hz_ev[i].at; if (a>=(long)lp2*loopLen && a<(long)(lp2+1)*loopLen && (best<0||a<best)) best=a; }
      printf(" %2ld", best<0?-1:(best-(long)lp2*loopLen)/step); }
    printf("   (rate text '%s')\n", txt);
  }
  hz_shutdown(); return 0;
}

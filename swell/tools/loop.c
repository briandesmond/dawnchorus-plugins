#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <clap/clap.h>
static union { clap_event_note_t n; clap_event_param_value_t p; } g_in[8];
static uint32_t g_inN=0;
static uint32_t inSize(const clap_input_events_t*l){(void)l;return g_inN;}
static const clap_event_header_t* inGet(const clap_input_events_t*l,uint32_t i){(void)l;return &g_in[i].n.header;}
static int hits=0;
static bool outPush(const clap_output_events_t*l,const clap_event_header_t*h){(void)l;
  if(h->type==CLAP_EVENT_NOTE_ON) hits++; return true;}
static void non(int s,int k){clap_event_note_t n;memset(&n,0,sizeof n);
  n.header.size=sizeof n;n.header.type=CLAP_EVENT_NOTE_ON;n.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  n.note_id=-1;n.port_index=0;n.channel=0;n.key=k;n.velocity=0.8;memcpy(&g_in[s],&n,sizeof n);}
static void setp(int s,uint32_t id,double v){clap_event_param_value_t e;memset(&e,0,sizeof e);
  e.header.size=sizeof e;e.header.type=CLAP_EVENT_PARAM_VALUE;e.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  e.param_id=id;e.port_index=-1;e.key=-1;e.channel=-1;e.note_id=-1;e.value=v;memcpy(&g_in[s],&e,sizeof e);}
int main(int c_,char**v){
  void*h=dlopen(v[1],RTLD_LOCAL|RTLD_NOW);
  const clap_plugin_entry_t*e=dlsym(h,"clap_entry");e->init(v[1]);
  const clap_plugin_factory_t*f=e->get_factory(CLAP_PLUGIN_FACTORY_ID);
  clap_host_t H={0};H.clap_version=(clap_version_t)CLAP_VERSION_INIT;
  H.name="t";H.vendor="t";H.url="t";H.version="1";
  const clap_plugin_t*P=f->create_plugin(f,&H,"llc.dawnchorus.swell");
  P->init(P);P->activate(P,48000,32,24000);P->start_processing(P);
  static clap_input_events_t in={NULL,inSize,inGet};
  static clap_output_events_t out={NULL,outPush};
  static clap_event_transport_t tr={0};tr.header.size=sizeof tr;tr.header.type=CLAP_EVENT_TRANSPORT;
  tr.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  tr.flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_IS_PLAYING;tr.tempo=120.0;
  static clap_process_t PR; PR.frames_count=24000;PR.transport=&tr;PR.in_events=&in;PR.out_events=&out;
  setp(0,15,0.5); setp(1,4,1.0); setp(2,16,0.25); setp(3,18,16); g_inN=4;
  P->process(P,&PR); g_inN=0;
  non(0,60);non(1,64);non(2,67); g_inN=3;
  int counts[8], varies=0;
  for(int L=0;L<8;L++){ hits=0;
    for(int s=0;s<16;s++){ P->process(P,&PR); g_inN=0; }
    counts[L]=hits; }
  printf("notes per 16-step loop at Skip 50%%:");
  for(int L=0;L<8;L++){ printf(" %d",counts[L]); if(counts[L]!=counts[0]) varies=1; }
  /* Skip used to be re-thrown every pass. It is now fixed for a given Seed:
     a pattern that quietly rearranges itself is not one you can build on, and
     change over time is Motion's job. */
  printf("\nthe pattern repeats exactly : %s\n", varies?"FAIL (it drifts)":"OK");
  P->destroy(P);e->deinit();return varies?1:0;}

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <clap/clap.h>
static union { clap_event_note_t n; clap_event_param_value_t p; } g_in[16];
static uint32_t g_inN=0;
static uint32_t inSize(const clap_input_events_t*l){(void)l;return g_inN;}
static const clap_event_header_t* inGet(const clap_input_events_t*l,uint32_t i){(void)l;return &g_in[i].n.header;}
#define FR 4096
static int blk=0, overrange=0;
static struct{int blk;uint32_t t;int key;int on;int id;} ev[9000]; static int nev=0;
static bool outPush(const clap_output_events_t*l,const clap_event_header_t*h){(void)l;
  if((h->type==CLAP_EVENT_NOTE_ON||h->type==CLAP_EVENT_NOTE_OFF)&&nev<9000){
    const clap_event_note_t*n=(const clap_event_note_t*)h;
    if(h->time>=FR) overrange++;
    ev[nev].blk=blk; ev[nev].t=h->time; ev[nev].key=n->key; ev[nev].id=n->note_id;
    ev[nev].on=(h->type==CLAP_EVENT_NOTE_ON); nev++;} return true;}
static void nv(int s,int k,int on){clap_event_note_t x;memset(&x,0,sizeof x);
  x.header.size=sizeof x;x.header.type=on?CLAP_EVENT_NOTE_ON:CLAP_EVENT_NOTE_OFF;
  x.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  x.note_id=-1;x.port_index=0;x.channel=0;x.key=k;x.velocity=0.8;memcpy(&g_in[s],&x,sizeof x);}
static void setp(int s,uint32_t id,double v){clap_event_param_value_t e;memset(&e,0,sizeof e);
  e.header.size=sizeof e;e.header.type=CLAP_EVENT_PARAM_VALUE;e.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  e.param_id=id;e.port_index=-1;e.key=-1;e.channel=-1;e.note_id=-1;e.value=v;memcpy(&g_in[s],&e,sizeof e);}
int main(int c,char**v){
  void*h=dlopen(v[1],RTLD_LOCAL|RTLD_NOW);
  const clap_plugin_entry_t*e=dlsym(h,"clap_entry");e->init(v[1]);
  const clap_plugin_factory_t*f=e->get_factory(CLAP_PLUGIN_FACTORY_ID);
  clap_host_t H={0};H.clap_version=(clap_version_t)CLAP_VERSION_INIT;
  H.name="t";H.vendor="t";H.url="t";H.version="1";
  const clap_plugin_t*P=f->create_plugin(f,&H,"llc.dawnchorus.swell");P->init(P);
  P->activate(P,48000,32,FR);P->start_processing(P);
  static clap_input_events_t in={NULL,inSize,inGet};
  static clap_output_events_t out={NULL,outPush};
  static clap_event_transport_t tr={0};tr.header.size=sizeof tr;tr.header.type=CLAP_EVENT_TRANSPORT;
  tr.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  tr.flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_IS_PLAYING;tr.tempo=120.0;
  static clap_process_t PR;PR.frames_count=FR;PR.transport=&tr;PR.in_events=&in;PR.out_events=&out;
  setp(0,1,0.0); setp(1,13,1.0); setp(2,4,1.0); setp(3,7,1.0); setp(4,18,16.0); g_inN=5;
  P->process(P,&PR); g_inN=0;
  nv(0,60,1);nv(1,64,1);nv(2,67,1);nv(3,71,1);g_inN=4;
  for(int b=0;b<80;b++){ blk=b; P->process(P,&PR); g_inN=0; }
  printf("events with time >= frames_count: %d\n", overrange);
  /* how many note-offs carry each note-on's id? */
  int dupOff=0, noOff=0, ons=0;
  for(int i=0;i<nev;i++){ if(!ev[i].on) continue; ons++;
    int offs=0; for(int j=0;j<nev;j++) if(!ev[j].on && ev[j].id==ev[i].id) offs++;
    if(offs==0) noOff++; if(offs>1) dupOff++; }
  printf("note-ons %d, ids with NO off %d, ids with MORE THAN ONE off %d\n", ons, noOff, dupOff);
  printf("\nfirst 14 events as the host receives them (block, time):\n");
  for(int i=0;i<nev && i<14;i++)
    printf("  blk %3d  t %5u  %s key %3d  id %d\n",
           ev[i].blk, ev[i].t, ev[i].on?"ON ":"off", ev[i].key, ev[i].id);
  P->destroy(P);e->deinit();return 0;}

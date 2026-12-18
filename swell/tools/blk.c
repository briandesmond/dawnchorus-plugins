#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <clap/clap.h>
static union { clap_event_note_t n; clap_event_param_value_t p; } g_in[8];
static uint32_t g_inN=0;
static uint32_t inSize(const clap_input_events_t*l){(void)l;return g_inN;}
static const clap_event_header_t* inGet(const clap_input_events_t*l,uint32_t i){(void)l;return &g_in[i].n.header;}
static uint32_t FRAMES=256;
static int over=0, total=0; static uint32_t worst=0;
static long base=0; static int onT[512],nOn=0;
/* note-OFFS as well as note-ons. Checking only the ons left a whole class of
   escape unguarded: an off past the end of its buffer is dropped by the host
   and the note simply never stops. */
static int overOff=0, totalOff=0;
static bool outPush(const clap_output_events_t*l,const clap_event_header_t*h){(void)l;
  if(h->type==CLAP_EVENT_NOTE_ON){
    total++;
    if(h->time>=FRAMES){ over++; if(h->time>worst) worst=h->time; }
    if(nOn<512) onT[nOn++]=base+h->time;
  } else if(h->type==CLAP_EVENT_NOTE_OFF){
    totalOff++;
    if(h->time>=FRAMES){ overOff++; if(h->time>worst) worst=h->time; }
  }
  return true;}
static void non(int s,int k){clap_event_note_t x;memset(&x,0,sizeof x);
  x.header.size=sizeof x;x.header.type=CLAP_EVENT_NOTE_ON;x.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  x.note_id=-1;x.port_index=0;x.channel=0;x.key=k;x.velocity=0.8;memcpy(&g_in[s],&x,sizeof x);}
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
  P->init(P);P->activate(P,48000,32,FRAMES);P->start_processing(P);
  static clap_input_events_t in={NULL,inSize,inGet};
  static clap_output_events_t out={NULL,outPush};
  static clap_event_transport_t tr={0};tr.header.size=sizeof tr;tr.header.type=CLAP_EVENT_TRANSPORT;
  tr.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  tr.flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_IS_PLAYING;tr.tempo=120.0;
  static clap_process_t PR;PR.frames_count=FRAMES;PR.transport=&tr;PR.in_events=&in;PR.out_events=&out;
  setp(0,1,0); setp(1,16,0.25); setp(2,13,0); setp(3,4,32); g_inN=4;  // Anchor off, Rate 1/1, all 32 hits
  P->process(P,&PR); g_inN=0; base+=FRAMES;
  non(0,60); g_inN=1;
  for(int b=0;b<400;b++){ P->process(P,&PR); g_inN=0; base+=FRAMES; }
  printf("host buffer = %u samples (a normal setting); one step = 24000\n\n", FRAMES);
  printf("note-on  events emitted : %d\n", total);
  printf("note-off events emitted : %d\n", totalOff);
  printf("ons  past the buffer end : %d\n", over);
  printf("offs past the buffer end : %d   worst time %u (limit %u)\n", overOff, worst, FRAMES-1);
  printf("\n%s\n", (over||overOff) ? "FAIL  events scheduled past the end of their buffer"
                        : "OK    every event lands inside its buffer");
  printf("\nfirst 8 note-on positions (samples):\n  ");
  for(int i=0;i<nOn&&i<8;i++) printf("%d ", onT[i]);
  printf("\ngaps: ");
  for(int i=1;i<nOn&&i<8;i++) printf("%d ", onT[i]-onT[i-1]);
  printf("\n");
  P->destroy(P);e->deinit();return (over||overOff)?1:0;}

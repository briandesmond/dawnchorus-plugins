/* Does every sounding note get a note-off when the plugin is switched off?
 *
 * Three ways a host takes the plugin out of service while keys are still held:
 *   reset()       -- "drop your state", plugin keeps processing afterwards
 *   deactivate()  -- the plugin is switched off; no process() call ever follows
 *   the voice power switches (Anchor On / Waves On) turned off mid-note
 *
 * In every case the notes we already sent note-ONs for are ringing in whatever
 * instrument is downstream. If the matching note-OFF never leaves the plugin,
 * that instrument holds the note forever.
 */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <clap/clap.h>

static union { clap_event_note_t n; clap_event_param_value_t p; } g_in[8];
static uint32_t g_inN = 0;
static uint32_t inSize(const clap_input_events_t* l){ (void)l; return g_inN; }
static const clap_event_header_t* inGet(const clap_input_events_t* l, uint32_t i){
  (void)l; return &g_in[i].n.header; }

static uint32_t FRAMES = 256;
/* Track which keys are sounding, so "still ringing" is a fact and not a count
   that could be balanced by an off for a different note than the on. */
static int ringing[128];
static int totalOn = 0, totalOff = 0;

static bool outPush(const clap_output_events_t* l, const clap_event_header_t* h){
  (void)l;
  if (h->type == CLAP_EVENT_NOTE_ON)  { ringing[((const clap_event_note_t*)h)->key]++; totalOn++; }
  if (h->type == CLAP_EVENT_NOTE_OFF) { ringing[((const clap_event_note_t*)h)->key]--; totalOff++; }
  return true;
}
static int stillRinging(void){
  int n = 0; for (int i = 0; i < 128; i++) if (ringing[i] > 0) n += ringing[i]; return n; }

static void non(int s, int k){ clap_event_note_t x; memset(&x,0,sizeof x);
  x.header.size=sizeof x; x.header.type=CLAP_EVENT_NOTE_ON;
  x.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  x.note_id=-1; x.port_index=0; x.channel=0; x.key=k; x.velocity=0.8;
  memcpy(&g_in[s],&x,sizeof x); }
static void setp(int s, uint32_t id, double v){ clap_event_param_value_t e; memset(&e,0,sizeof e);
  e.header.size=sizeof e; e.header.type=CLAP_EVENT_PARAM_VALUE;
  e.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  e.param_id=id; e.port_index=-1; e.key=-1; e.channel=-1; e.note_id=-1; e.value=v;
  memcpy(&g_in[s],&e,sizeof e); }

static const clap_plugin_t* boot(const char* path, const clap_plugin_factory_t** fout){
  void* h = dlopen(path, RTLD_LOCAL|RTLD_NOW);
  if (!h){ printf("dlopen failed: %s\n", dlerror()); return NULL; }
  const clap_plugin_entry_t* e = dlsym(h, "clap_entry");
  e->init(path);
  const clap_plugin_factory_t* f = e->get_factory(CLAP_PLUGIN_FACTORY_ID);
  static clap_host_t H; memset(&H,0,sizeof H);
  H.clap_version = (clap_version_t)CLAP_VERSION_INIT;
  H.name="t"; H.vendor="t"; H.url="t"; H.version="1";
  *fout = f;
  return f->create_plugin(f, &H, "llc.dawnchorus.swell");
}

static clap_input_events_t  in  = {NULL, inSize, inGet};
static clap_output_events_t out = {NULL, outPush};
static clap_event_transport_t tr;
static clap_process_t PR;

static void setupProcess(void){
  memset(&tr,0,sizeof tr);
  tr.header.size=sizeof tr; tr.header.type=CLAP_EVENT_TRANSPORT;
  tr.header.space_id=CLAP_CORE_EVENT_SPACE_ID;
  tr.flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_IS_PLAYING;
  tr.tempo=120.0;
  PR.frames_count=FRAMES; PR.transport=&tr; PR.in_events=&in; PR.out_events=&out;
}

/* Hold a chord and run until notes are actually sounding. */
static void soundNotes(const clap_plugin_t* P, int blocks){
  non(0,60); non(1,64); g_inN=2;
  P->process(P,&PR); g_inN=0;
  for (int b=0;b<blocks;b++){ P->process(P,&PR); }
}

int main(int argc, char** argv){
  (void)argc;
  int fails = 0;
  setupProcess();

  /* ---- 1. reset() while notes are sounding ---------------------------- */
  {
    memset(ringing,0,sizeof ringing); totalOn=totalOff=0;
    const clap_plugin_factory_t* f; const clap_plugin_t* P = boot(argv[1], &f);
    if (!P) return 2;
    P->init(P); P->activate(P,48000,32,FRAMES); P->start_processing(P);
    soundNotes(P, 40);
    int before = stillRinging();
    P->reset(P);
    /* The host keeps processing after a reset, so a flush on the next block
       is a legitimate way to close the notes out. Give it that chance. */
    P->process(P,&PR);
    int after = stillRinging();
    printf("1. reset() while %d note(s) sounding\n", before);
    printf("   still ringing after reset + one process block : %d  %s\n",
           after, after ? "FAIL" : "ok");
    if (after) fails++;
    P->stop_processing(P); P->deactivate(P); P->destroy(P);
  }

  /* ---- 2. deactivate() while notes are sounding ------------------------ */
  {
    memset(ringing,0,sizeof ringing); totalOn=totalOff=0;
    const clap_plugin_factory_t* f; const clap_plugin_t* P = boot(argv[1], &f);
    if (!P) return 2;
    P->init(P); P->activate(P,48000,32,FRAMES); P->start_processing(P);
    soundNotes(P, 40);
    int before = stillRinging();
    P->stop_processing(P);
    P->deactivate(P);
    printf("\n2. deactivate() while %d note(s) sounding\n", before);
    /* deactivate() is handed no output stream, so a plugin CANNOT emit
       note-offs from it -- stopping what is already sounding downstream is the
       host's job here, not ours. What is ours is leaving no stale state behind:
       re-activate with no keys held and the plugin must say nothing at all. A
       note-off for a note that is no longer sounding, or a held-over voice that
       blocks the next one, would both be our bug. */
    totalOn = totalOff = 0;
    P->activate(P,48000,32,FRAMES); P->start_processing(P);
    P->process(P,&PR);
    P->process(P,&PR);
    printf("   (notes still down after deactivate are the host's to clear)\n");
    printf("   phantom events after re-activate with no keys held : %d on, %d off  %s\n",
           totalOn, totalOff, (totalOn || totalOff) ? "FAIL" : "ok");
    if (totalOn || totalOff) fails++;
    P->stop_processing(P); P->deactivate(P); P->destroy(P);
  }

  /* ---- 3. both voices powered off mid-note ---------------------------- */
  {
    memset(ringing,0,sizeof ringing); totalOn=totalOff=0;
    const clap_plugin_factory_t* f; const clap_plugin_t* P = boot(argv[1], &f);
    if (!P) return 2;
    P->init(P); P->activate(P,48000,32,FRAMES); P->start_processing(P);
    /* Long notes, so a sounding note outlives the switch by a wide margin. */
    setp(0, 11, 4.0); g_inN=1; P->process(P,&PR); g_inN=0;   /* NOTE_LENGTH = 4 */
    soundNotes(P, 8);
    int before = stillRinging();
    setp(0, 1, 0.0); setp(1, 3, 0.0); g_inN=2;               /* ANCHOR_ON, MOVEMENT_ON off */
    P->process(P,&PR); g_inN=0;
    P->process(P,&PR);
    int after = stillRinging();
    /* Distinguish a hang from a long note simply playing out. One step is
       24000 samples here, and Note Length is 4, so run well past that: if the
       note is still up after five steps' worth of blocks it is never coming
       down on its own. */
    for (int b = 0; b < 600; b++) P->process(P,&PR);
    int eventually = stillRinging();
    printf("\n3. Anchor On + Waves On switched off while %d note(s) sounding\n", before);
    printf("   still ringing two blocks later     : %d  %s\n", after,
           after ? "(cut not immediate)" : "cut immediately");
    printf("   still ringing five steps later     : %d  %s\n", eventually,
           eventually ? "FAIL - hung" : "ok - released");
    if (eventually) fails++;
    P->stop_processing(P); P->deactivate(P); P->destroy(P);
  }

  printf("\n%s\n", fails ? "FAIL  a switched-off voice can leave notes hanging"
                         : "OK    every sounding note is closed out when a voice is switched off");
  return fails ? 1 : 0;
}

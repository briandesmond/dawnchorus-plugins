/* Does it load, declare its parameters, and actually play drums?
   Loads the installed bundle the way a host does, runs a few seconds of
   transport, and counts what comes out per lane. */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <clap/clap.h>

static int noteOns[128];
static int total_on, total_off;

static bool out_push(const struct clap_output_events* l, const clap_event_header_t* h) {
  (void)l;
  if (h->type == CLAP_EVENT_NOTE_ON)  { const clap_event_note_t* n = (const void*)h;
                                        if (n->key < 128) noteOns[n->key]++; total_on++; }
  if (h->type == CLAP_EVENT_NOTE_OFF) total_off++;
  return true;
}
static uint32_t in_size(const struct clap_input_events* l){ (void)l; return 0; }
static const clap_event_header_t* in_get(const struct clap_input_events* l, uint32_t i){
  (void)l; (void)i; return NULL; }

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : NULL;
  if (!path) { printf("usage: smoke <binary>\n"); return 2; }
  void* h = dlopen(path, RTLD_LOCAL | RTLD_NOW);
  if (!h) { printf("FAIL dlopen: %s\n", dlerror()); return 1; }
  const clap_plugin_entry_t* e = dlsym(h, "clap_entry");
  if (!e) { printf("FAIL no clap_entry\n"); return 1; }
  if (!e->init(path)) { printf("FAIL entry init\n"); return 1; }

  const clap_plugin_factory_t* f = e->get_factory(CLAP_PLUGIN_FACTORY_ID);
  if (!f || f->get_plugin_count(f) != 1) { printf("FAIL factory\n"); return 1; }
  const clap_plugin_descriptor_t* d = f->get_plugin_descriptor(f, 0);
  printf("  id            %s\n", d->id);
  printf("  name          %s\n", d->name);

  clap_host_t host = {0};
  host.clap_version = (clap_version_t)CLAP_VERSION_INIT;
  host.name = "smoke";  host.vendor = "";  host.url = "";  host.version = "1";
  const clap_plugin_t* p = f->create_plugin(f, &host, d->id);
  if (!p || !p->init(p)) { printf("FAIL create/init\n"); return 1; }

  const clap_plugin_params_t* pr = p->get_extension(p, CLAP_EXT_PARAMS);
  if (!pr) { printf("FAIL no params ext\n"); return 1; }
  const uint32_t n = pr->count(p);
  printf("  parameters    %u\n", n);

  const clap_plugin_note_ports_t* np = p->get_extension(p, CLAP_EXT_NOTE_PORTS);
  printf("  note ports    in %u / out %u\n",
         np ? np->count(p, true) : 0, np ? np->count(p, false) : 0);
  printf("  note names    %s\n",
         p->get_extension(p, CLAP_EXT_NOTE_NAME) ? "declared" : "MISSING");

  if (!p->activate(p, 48000.0, 32, 512)) { printf("FAIL activate\n"); return 1; }
  p->start_processing(p);

  clap_output_events_t out = { NULL, out_push };
  clap_input_events_t  in  = { NULL, in_size, in_get };
  clap_event_transport_t tr = {0};
  tr.header.size = sizeof tr; tr.header.type = CLAP_EVENT_TRANSPORT;
  tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_IS_PLAYING;
  tr.tempo = 120.0;

  clap_process_t proc = {0};
  proc.frames_count = 512; proc.transport = &tr;
  proc.in_events = &in; proc.out_events = &out;

  /* Eight seconds at 48k. */
  for (int i = 0; i < 750; i++) p->process(p, &proc);

  p->stop_processing(p); p->deactivate(p); p->destroy(p); e->deinit();

  printf("  note-ons      %d\n  note-offs     %d\n", total_on, total_off);
  printf("  keys sounded ");
  int keys = 0;
  for (int k = 0; k < 128; k++) if (noteOns[k]) { printf(" %d(%d)", k, noteOns[k]); keys++; }
  printf("\n");

  int bad = 0;
  /* 4 globals + 8 lanes x 15. Update this WITH parameters.h, never after. */
  /* 8 globals + 8 lanes x 17. Update WITH parameters.h, never after. */
  if (n != 146)      { printf("FAIL expected 146 parameters (10 + 8 x 17), got %u\n", n); bad++; }
  if (total_on == 0) { printf("FAIL it played nothing\n"); bad++; }
  if (total_off < total_on - 8) { printf("FAIL %d notes left hanging\n", total_on - total_off); bad++; }
  if (keys < 6)      { printf("FAIL only %d lanes sounded\n", keys); bad++; }
  printf(bad ? "\nFAIL %d check(s)\n" : "\nOK  every check passed\n", bad);
  return bad ? 1 : 0;
}

/* Seabed: shared scaffolding for a CLAP plugin test suite.
 *
 * Product-agnostic. A product defines HZ_PLUGIN_ID and HZ_HOST_NAME and
 * includes this; its own tools/harness.h is the shim that does so and adds
 * whatever else only it needs -- its parameter ids, its helpers.
 *
 * It lived in Swell, which meant Shoal had no harness at all and I wrote
 * check() and its printf formatting twice by hand.
 *
 * Every harness in this project used to carry its own copy of the dlopen /
 * event-queue / output-capture boilerplate, and roughly a third of the
 * "failures" it produced turned out to be bugs in that copy rather than in the
 * plugin: pairing note-offs by key instead of note id, forgetting to advance
 * the sample clock, omitting the beats timeline, writing to the wrong parameter
 * index. Writing it once and getting it right removes that whole class.
 *
 * Usage:
 *     #include "harness.h"
 *     int main(int c, char** v){
 *       hz_boot(v[1]);
 *       hz_param(HZ_STEPS, 16); hz_note_on(60);
 *       hz_run_steps(8);
 *       ... assertions over hz_ev[] ...
 *       return hz_report();
 *     }
 */
#ifndef SEABED_HARNESS_H
#define SEABED_HARNESS_H

#ifndef HZ_PLUGIN_ID
#error "define HZ_PLUGIN_ID before including seabed/tools/harness.h"
#endif
#ifndef HZ_HOST_NAME
#define HZ_HOST_NAME "seabed-tests"
#endif

#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <clap/clap.h>

/* ---- parameter ids, named. Guessing these by number is how a test ends up
   silently exercising the wrong control. ------------------------------------ */


/* ---- captured note output ------------------------------------------------- */
/* `beat` is the song position the event landed on. Recorded at emit time
   because it cannot be reconstructed afterwards once the tempo has changed. */
typedef struct { long at; double beat; int key; int vel; int id; int on; } HzEv;
#define HZ_MAX_EV 300000
static HzEv hz_ev[HZ_MAX_EV];
static int  hz_nev = 0;

/* ---- config --------------------------------------------------------------- */
static double   hz_sr    = 48000.0;
static double   hz_tempo = 120.0;
static uint32_t hz_frames = 512;
static int      hz_playing = 1;     /* transport rolling */
static int      hz_beats   = 1;     /* publish a beats timeline */
static long     hz_clock   = 0;     /* absolute samples handed to process() */
/* Song position ACCUMULATES; it is not derived from hz_clock. Recomputing it
   from the sample clock would make a tempo change teleport the timeline, which
   no host does and which would hide exactly the drift a tempo test looks for. */
static double   hz_beatpos = 0.0;
/* A host loop region, in beats. Off while hi <= lo. Wrapped at the END of a
   block, so the block that crosses the loop end runs on past it -- the way a
   host that does not split its buffer at the loop point delivers it. */
static double   hz_loop_lo = 0.0, hz_loop_hi = 0.0;

/* Samples per step for a given Rate parameter, at the harness tempo and rate.
   Rate is a fraction of a WHOLE note, so 0.125 is an eighth. */
static double hz_sps(double rate){ return (60.0 * hz_sr / hz_tempo) * 4.0 * rate; }
#define HZ_SPS_DEFAULT (hz_sps(0.125))     /* the plugin's default Rate */

/* ---- input queue ---------------------------------------------------------- */
#define HZ_MAX_IN 64
static union { clap_event_note_t n; clap_event_param_value_t p;
                clap_event_param_mod_t m; } hz_in[HZ_MAX_IN];
static uint32_t hz_nin = 0;

static uint32_t hz_in_size(const clap_input_events_t* l){ (void)l; return hz_nin; }
static const clap_event_header_t* hz_in_get(const clap_input_events_t* l, uint32_t i){
  (void)l; return &hz_in[i].n.header;
}

static bool hz_out_push(const clap_output_events_t* l, const clap_event_header_t* h){
  (void)l;
  if (h->type != CLAP_EVENT_NOTE_ON && h->type != CLAP_EVENT_NOTE_OFF) return true;
  if (hz_nev >= HZ_MAX_EV) return true;
  const clap_event_note_t* n = (const clap_event_note_t*)h;
  hz_ev[hz_nev].at  = hz_clock + (long)h->time;
  hz_ev[hz_nev].beat = hz_beatpos + (h->time / hz_sr) * (hz_tempo / 60.0);
  hz_ev[hz_nev].key = n->key;
  hz_ev[hz_nev].vel = (int)(n->velocity * 127.0 + 0.5);
  hz_ev[hz_nev].id  = n->note_id;
  hz_ev[hz_nev].on  = (h->type == CLAP_EVENT_NOTE_ON);
  hz_nev++;
  return true;
}

static const clap_plugin_t*    hz_plugin = NULL;
static clap_input_events_t     hz_inlist;
static clap_output_events_t    hz_outlist;
static clap_event_transport_t  hz_tr;
static clap_process_t          hz_pr;
static clap_host_t             hz_host;

/* ---- what the host offers back ---------------------------------------------
   Only what a check needs to watch: note-name changed() and request_callback.
   Every other extension answers NULL, so a plugin that does not check the
   answer is caught here rather than in a host. */
static int hz_note_names_changed = 0;   /* note_name.changed() calls */
static int hz_callback_wanted    = 0;   /* request_callback() since last hz_main() */
static void hz_host_note_names_changed(const clap_host_t* h){ (void)h; hz_note_names_changed++; }
static const clap_host_note_name_t hz_host_note_name = { hz_host_note_names_changed };
static const void* hz_host_get_extension(const clap_host_t* h, const char* id){
  (void)h;
  if (strcmp(id, CLAP_EXT_NOTE_NAME) == 0) return &hz_host_note_name;
  return NULL;
}
static void hz_host_request_callback(const clap_host_t* h){ (void)h; hz_callback_wanted++; }
/* The host's main-thread turn: answer a request_callback, as a host's event
   loop would. Returns whether one was waiting. */
static int hz_main(void){
  if (!hz_callback_wanted) return 0;
  hz_callback_wanted = 0;
  hz_plugin->on_main_thread(hz_plugin);
  return 1;
}

/* The sample time, within the next block, that queued events carry. 0 unless
   a check sets it; hz_block() puts it back to 0. Events must be queued in time
   order, as a host delivers them. */
static uint32_t hz_at = 0;

/* ---- assertions ----------------------------------------------------------- */
static int hz_fails = 0, hz_checks = 0;
static void hz_check(int ok, const char* what, const char* detail){
  hz_checks++;
  if (!ok) hz_fails++;
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail ? detail : "");
}
static void hz_checkf(int ok, const char* what, const char* fmt, ...){
  char buf[256];
  va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
  hz_check(ok, what, buf);
}
static int hz_report(void){
  printf("\n%s  %d checks, %d failed\n", hz_fails ? "FAIL" : "OK", hz_checks, hz_fails);
  return hz_fails ? 1 : 0;
}

/* ---- lifecycle ------------------------------------------------------------ */
static const clap_plugin_factory_t* hz_factory = NULL;

static const clap_plugin_t* hz_create(const char* path){
  void* h = dlopen(path, RTLD_LOCAL | RTLD_NOW);
  if (!h){ printf("dlopen failed: %s\n", dlerror()); exit(2); }
  const clap_plugin_entry_t* e = (const clap_plugin_entry_t*)dlsym(h, "clap_entry");
  if (!e){ printf("no clap_entry\n"); exit(2); }
  e->init(path);
  hz_factory = (const clap_plugin_factory_t*)e->get_factory(CLAP_PLUGIN_FACTORY_ID);
  memset(&hz_host, 0, sizeof hz_host);
  hz_host.clap_version = (clap_version_t)CLAP_VERSION_INIT;
  hz_host.name = HZ_HOST_NAME; hz_host.vendor = "t";
  hz_host.url = "t"; hz_host.version = "1";
  hz_host.get_extension = hz_host_get_extension;
  hz_host.request_callback = hz_host_request_callback;
  const clap_plugin_t* P = hz_factory->create_plugin(hz_factory, &hz_host, HZ_PLUGIN_ID);
  if (!P){ printf("create_plugin failed\n"); exit(2); }
  return P;
}

static void hz_wire(void){
  hz_inlist.ctx = NULL; hz_inlist.size = hz_in_size; hz_inlist.get = hz_in_get;
  hz_outlist.ctx = NULL; hz_outlist.try_push = hz_out_push;
  memset(&hz_tr, 0, sizeof hz_tr);
  hz_tr.header.size = sizeof hz_tr;
  hz_tr.header.type = CLAP_EVENT_TRANSPORT;
  hz_tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  hz_tr.tempo = hz_tempo;
  hz_pr.frames_count = hz_frames;
  hz_pr.transport = &hz_tr;
  hz_pr.in_events = &hz_inlist;
  hz_pr.out_events = &hz_outlist;
  hz_pr.audio_inputs = NULL; hz_pr.audio_outputs = NULL;
  hz_pr.audio_inputs_count = 0; hz_pr.audio_outputs_count = 0;
}

static void hz_boot(const char* path){
  hz_plugin = hz_create(path);
  hz_plugin->init(hz_plugin);
  hz_plugin->activate(hz_plugin, hz_sr, 32, hz_frames);
  hz_plugin->start_processing(hz_plugin);
  hz_wire();
  /* The transport starts a shade BEFORE the beat, so a chord pressed at once
     is pressed slightly ahead of it -- which is what a player does, and the
     one case the plugin has to get right.

     It used to start exactly ON a grid line. With Sync to Song on (the
     default) the sequencer joins at the next line, and standing exactly on one
     means the next is a whole step away, so every test measured a pattern
     shifted one column right. That is a degenerate position no host ever
     presents; leading the beat by more than the settle window lets the chord
     gather AND puts the first step exactly on beat 0, which is what every test
     here calls column 0.

     0.08 beats is 40ms at 120bpm: longer than the 35ms settle window, and far
     shorter than a step at any rate these tests use, so no note changes
     column. */
  hz_clock = 0; hz_beatpos = -0.08; hz_nev = 0; hz_nin = 0;
  hz_loop_lo = hz_loop_hi = 0.0;
}

/* Put the transport back where hz_boot left it, without restarting the plugin.
   Needed whenever two runs are compared to each other: with Sync to Song on the
   sequencer joins on a grid line, so a run that starts further along the
   timeline legitimately begins on a different phase, and the two are only
   comparable from the same position. */
static void hz_rewind(void){ hz_clock = 0; hz_beatpos = -0.08; hz_nev = 0; }

static void hz_shutdown(void){
  if (!hz_plugin) return;
  hz_plugin->stop_processing(hz_plugin);
  hz_plugin->deactivate(hz_plugin);
  hz_plugin->destroy(hz_plugin);
  hz_plugin = NULL;
}

/* ---- feeding the plugin --------------------------------------------------- */
/* A value in the host's own units, as a host sends it. */
static void hz_param_raw(uint32_t id, double value){
  if (hz_nin >= HZ_MAX_IN) return;
  clap_event_param_value_t e; memset(&e, 0, sizeof e);
  e.header.size = sizeof e; e.header.type = CLAP_EVENT_PARAM_VALUE;
  e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  e.param_id = id; e.port_index = -1; e.key = -1; e.channel = -1; e.note_id = -1;
  e.value = value;
  e.header.time = hz_at;
  memcpy(&hz_in[hz_nin++], &e, sizeof e);
}
/* A value in the product's check units (HZ_PARAM_UNITS, if it has any). */
static void hz_param(uint32_t id, double value){
#ifdef HZ_PARAM_UNITS
  value = HZ_PARAM_UNITS(id, value);
#endif
  hz_param_raw(id, value);
}
static void hz_note(int key, int on){
  if (hz_nin >= HZ_MAX_IN) return;
  clap_event_note_t x; memset(&x, 0, sizeof x);
  x.header.size = sizeof x;
  x.header.type = on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
  x.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  x.note_id = -1; x.port_index = 0; x.channel = 0; x.key = key;
  x.velocity = on ? 0.8 : 0.0;
  x.header.time = hz_at;
  memcpy(&hz_in[hz_nin++], &x, sizeof x);
}
static void hz_note_on(int key){ hz_note(key, 1); }
static void hz_note_off(int key){ hz_note(key, 0); }

/* One process block. Queued events go in at hz_at (0 unless set) and the
   queue is emptied, so a param set before hz_run applies from this block on. */
static void hz_block(void){
  if (hz_beats){
    hz_tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE
                | (hz_playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
    hz_tr.song_pos_beats = (clap_beattime)(hz_beatpos * CLAP_BEATTIME_FACTOR);
  } else {
    hz_tr.flags = CLAP_TRANSPORT_HAS_TEMPO | (hz_playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
    hz_tr.song_pos_beats = 0;
  }
  if (hz_loop_hi > hz_loop_lo){
    hz_tr.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;
    hz_tr.loop_start_beats = (clap_beattime)(hz_loop_lo * CLAP_BEATTIME_FACTOR);
    hz_tr.loop_end_beats   = (clap_beattime)(hz_loop_hi * CLAP_BEATTIME_FACTOR);
  } else {
    hz_tr.loop_start_beats = hz_tr.loop_end_beats = 0;
  }
  hz_tr.tempo = hz_tempo;
  hz_pr.frames_count = hz_frames;
  hz_plugin->process(hz_plugin, &hz_pr);
  hz_nin = 0; hz_at = 0;
  hz_clock   += (long)hz_frames;
  hz_beatpos += (hz_frames / hz_sr) * (hz_tempo / 60.0);
  if (hz_loop_hi > hz_loop_lo && hz_beatpos >= hz_loop_hi)
    hz_beatpos -= hz_loop_hi - hz_loop_lo;
}
static void hz_run_blocks(long n){ for (long i = 0; i < n; i++) hz_block(); }
/* Run for approximately n steps at the given Rate. */
static void hz_run_samples(long n){
  long target = hz_clock + n;
  while (hz_clock < target) hz_block();
}
static void hz_run_steps(double steps, double rate){
  hz_run_samples((long)(steps * hz_sps(rate) + 0.5));
}

/* ---- reading the output --------------------------------------------------- */
static void hz_clear_events(void){ hz_nev = 0; }

static int hz_count(int on){
  int n = 0; for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on == on) n++; return n;
}
/* Note-ons whose note id never receives a matching off. Pairing by id and not
   by key matters: two voices can hold the same key at once. */
static int hz_unmatched(void){
  int n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    int closed = 0;
    for (int j = i + 1; j < hz_nev; j++)
      if (!hz_ev[j].on && hz_ev[j].id == hz_ev[i].id){ closed = 1; break; }
    if (!closed) n++;
  }
  return n;
}
/* Greatest number of notes sounding at the same instant. */
static int hz_max_simultaneous(void){
  int best = 0, cur = 0;
  for (int i = 0; i < hz_nev; i++){
    /* events arrive in emission order, which is time order per block */
    cur += hz_ev[i].on ? 1 : -1;
    if (cur > best) best = cur;
  }
  return best;
}
/* Index of the step an event landed on, given the rate. */
static long hz_step_of(long at, double rate){ return (long)(at / hz_sps(rate)); }

/* Sorted, de-duplicated list of the distinct keys seen in note-ons. */
static int hz_distinct_keys(int* out, int cap){
  int n = 0;
  for (int i = 0; i < hz_nev; i++){
    if (!hz_ev[i].on) continue;
    int seen = 0;
    for (int j = 0; j < n; j++) if (out[j] == hz_ev[i].key){ seen = 1; break; }
    if (!seen && n < cap) out[n++] = hz_ev[i].key;
  }
  for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++)
    if (out[b] < out[a]){ int t = out[a]; out[a] = out[b]; out[b] = t; }
  return n;
}

/* A preset is filed under the plugin's own features (audit, 2026-12-18:
   Swell's presets said "arpeggiator" while the plugin said "utility", so a
   host's browser filed them apart). Every feature a preset reports is one the
   descriptor declares, and it reports them all. */
static char hz_pf[16][64]; static int hz_npf = 0;
static void hz_pf_add(const struct clap_preset_discovery_metadata_receiver* r, const char* f){
  (void)r; if (f && hz_npf < 16) snprintf(hz_pf[hz_npf++], 64, "%s", f);
}
static void hz_check_preset_features(const clap_plugin_entry_t* entry){
  const clap_plugin_factory_t* pf = (const clap_plugin_factory_t*)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
  const clap_plugin_descriptor_t* pd = pf ? pf->get_plugin_descriptor(pf, 0) : NULL;
  int nd = 0, missing = 0, extra = 0;
  if (pd && pd->features) for (const char* const* f = pd->features; *f; f++){
    nd++;
    int seen = 0; for (int i = 0; i < hz_npf; i++) if (!strcmp(hz_pf[i], *f)) seen = 1;
    if (!seen) missing++;
  }
  for (int i = 0; i < hz_npf; i++){
    int ok = 0;
    if (pd && pd->features) for (const char* const* f = pd->features; *f; f++) if (!strcmp(hz_pf[i], *f)) ok = 1;
    if (!ok) extra++;
  }
  hz_checkf(pd && nd > 0 && missing == 0 && extra == 0,
            "a preset is filed under the plugin's own features",
            "%d declared, preset reports %d (%d missing, %d not declared)", nd, hz_npf, missing, extra);
}

#endif /* SEABED_HARNESS_H */

/* Every parameter, through the host boundary.

   The bugs this exists for all had one shape: a knob that "only goes to 32",
   a velocity in "5 steps", a Motion with only Forward. Each was an id landing
   on the wrong slot somewhere between the interface and the engine -- an index
   shift when a parameter was appended, then a page and a binary from different
   builds. Nothing here asks whether a value is musically right; it asks whether
   the value that went in by id is the value that comes back by id, for every
   id the plugin reports, and whether the ranges are the ones the interface
   assumes. */
#include <math.h>
#include <string.h>
#include "harness.h"

static const clap_plugin_params_t* pr;

/* Lane parameters by stable id: 1000 + lane*100 + param. A lane's module is
   its kit name (Kick, Snare...), so text is the wrong handle. */
enum { P_MUTE = 0, P_SOLO = 1, P_NOTE = 2, P_HITS = 3, P_VELOCITY = 9, P_DRIFT = 13 };
static int find_id(clap_id id, clap_param_info_t* out){
  uint32_t n = pr->count(hz_plugin);
  for (uint32_t i = 0; i < n; i++){
    clap_param_info_t info; if (!pr->get_info(hz_plugin, i, &info)) continue;
    if (info.id == id){ *out = info; return 1; }
  }
  return 0;
}
static int find_lane(int lane, int which, clap_param_info_t* out){ return find_id((clap_id)(1000 + lane * 100 + which), out); }
static double get(clap_id id){ double v = -12345; pr->get_value(hz_plugin, id, &v); return v; }
static void put(clap_id id, double v){ hz_param(id, v); hz_block(); }
static void text(clap_id id, double v, char* buf, size_t n){ buf[0] = 0; pr->value_to_text(hz_plugin, id, v, buf, (uint32_t)n); }

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: params <plugin>\n"); return 2; }
  hz_boot(argv[1]);
  pr = hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  if (!pr){ fprintf(stderr, "no params extension\n"); return 1; }
  uint32_t n = pr->count(hz_plugin);
  hz_checkf(n == HZ_GLOBAL_COUNT + 8 * HZ_LANE_PARAMS, "parameter count", "%u", n);

  /* 1. Every id is unique, sane, and round-trips: set min and max BY ID
        through a process() event, read back by id. */
  static clap_id seen[512]; uint32_t nseen = 0; int dup = 0, bad = 0;
  for (uint32_t i = 0; i < n && i < 512; i++){
    clap_param_info_t info; if (!pr->get_info(hz_plugin, i, &info)){ bad++; continue; }
    for (uint32_t k = 0; k < nseen; k++) if (seen[k] == info.id) dup++;
    seen[nseen++] = info.id;
    if (!(info.min_value < info.max_value) || info.default_value < info.min_value ||
        info.default_value > info.max_value){ bad++; continue; }
    put(info.id, info.max_value);
    if (fabs(get(info.id) - info.max_value) > 1e-9){
      hz_checkf(0, "set to max by id", "%s / %s: got %g want %g", info.module, info.name, get(info.id), info.max_value); }
    put(info.id, info.min_value);
    if (fabs(get(info.id) - info.min_value) > 1e-9){
      hz_checkf(0, "set to min by id", "%s / %s: got %g want %g", info.module, info.name, get(info.id), info.min_value); }
    put(info.id, info.default_value);
  }
  hz_checkf(dup == 0, "ids unique", "%d duplicates", dup);
  hz_checkf(bad == 0, "ranges sane", "%d parameters with min>=max or default outside", bad);

  /* 2. The ranges the interface assumes -- one check per bug report. */
  clap_param_info_t p;
  hz_check(find_lane(7, P_NOTE, &p) && p.max_value >= 96, "note range reaches 96", "a note could not be dragged above 32");
  hz_check(find_lane(7, P_VELOCITY, &p) && p.min_value == 1 && p.max_value == 127, "velocity 1..127", "velocity showed as 5 steps");
  if (find_lane(7, P_DRIFT, &p)){
    char lo[32], hi[32]; text(p.id, p.min_value, lo, sizeof lo); text(p.id, p.max_value, hi, sizeof hi);
    hz_checkf(p.min_value < 0 && p.max_value > 0 && strcmp(lo, hi) != 0, "motion has both directions", "range %g..%g texts '%s' / '%s'", p.min_value, p.max_value, lo, hi);
  } else hz_check(0, "motion parameter", "Lane 8 / Drift (the Motion knob) not found");
  hz_check(find_lane(7, P_HITS, &p) && p.max_value == 32, "hits over 32", "the row is 32 steps");

  /* 3. Mute and solo release -- the LAST one too. */
  clap_param_info_t mute[8], solo[8];
  for (int L = 0; L < 8; L++){
    if (!find_lane(L, P_MUTE, &mute[L]) || !find_lane(L, P_SOLO, &solo[L])){ hz_checkf(0, "mute/solo present", "lane %d", L + 1); return hz_report(); }
  }
  /* Lane 8 is the Ride, whose default is zero hits: give it a figure first,
     so silence after release would mean the mute, not the row. */
  { clap_param_info_t hits; if (find_lane(7, P_HITS, &hits)) put(hits.id, 8); }
  for (int L = 0; L < 8; L++) put(mute[L].id, 1);
  hz_clear_events(); hz_run_samples((long)(hz_sr * 4));
  hz_checkf(hz_count(1) == 0, "all muted: silence", "%d notes", hz_count(1));
  put(mute[7].id, 0);                                   /* the last mute, released */
  hz_checkf(get(mute[7].id) == 0, "last mute reads 0 after release", "%g", get(mute[7].id));
  hz_clear_events(); hz_run_samples((long)(hz_sr * 4));
  int keys[16]; int nk = hz_distinct_keys(keys, 16);
  hz_checkf(hz_count(1) > 0 && nk == 1, "only the released lane plays", "%d notes on %d keys", hz_count(1), nk);
  for (int L = 0; L < 8; L++) put(mute[L].id, 0);

  put(solo[7].id, 1);
  hz_clear_events(); hz_run_samples((long)(hz_sr * 4));
  nk = hz_distinct_keys(keys, 16);
  hz_checkf(nk == 1, "solo isolates one lane", "%d keys", nk);
  put(solo[7].id, 0);                                   /* the last solo, released */
  hz_checkf(get(solo[7].id) == 0, "last solo reads 0 after release", "%g", get(solo[7].id));
  hz_clear_events(); hz_run_samples((long)(hz_sr * 4));
  nk = hz_distinct_keys(keys, 16);
  hz_checkf(nk > 1, "unsolo restores the kit", "%d keys", nk);

  hz_shutdown();
  return hz_report();
}

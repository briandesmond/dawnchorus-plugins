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
#include <stdlib.h>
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

  /* 2b. What hosts are offered (2026-12-16 automation audit). Everything a
     person plays is automatable AND modulatable, as in Swell; a lane's Note
     is neither (a kit mapping); hidden ones are neither. Names and modules
     match Swell and the remote pages. */
  {
    int wrongOn = 0, wrongOff = 0, badModule = 0; char first[96] = "";
    for (uint32_t i = 0; i < n; i++){
      clap_param_info_t inf; if (!pr->get_info(hz_plugin, i, &inf)) continue;
      const int autom = (inf.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0;
      const int modul = (inf.flags & CLAP_PARAM_IS_MODULATABLE) != 0;
      const int isNote = inf.id >= 1000 && (inf.id % 100) == P_NOTE;
      if (isNote || (inf.flags & (CLAP_PARAM_IS_HIDDEN | CLAP_PARAM_IS_READONLY))){
        if (autom || modul) wrongOff++;
      } else if (!autom || !modul){
        wrongOn++;
        if (!first[0]) snprintf(first, sizeof first, "%s / %s", inf.module, inf.name);
      }
      if (inf.id >= 1000){
        char want[16]; snprintf(want, sizeof want, "Lane %d", (int)((inf.id - 1000) / 100) + 1);
        if (strcmp(inf.module, want) != 0) badModule++;
      }
    }
    hz_checkf(wrongOn == 0, "every played parameter is automatable and modulatable",
              "%d not%s%s", wrongOn, first[0] ? ": " : "", first);
    hz_checkf(wrongOff == 0, "Note and the hidden parameters are not offered", "%d offered", wrongOff);
    hz_checkf(badModule == 0, "lane parameters are grouped as Lane 1..8", "%d otherwise", badModule);
    hz_check(find_lane(0, P_DRIFT, &p) && strcmp(p.name, "Rotate") == 0,
             "Motion's knob is called Rotate, as in Swell", p.name);
    hz_check(find_lane(0, 10, &p) && strcmp(p.name, "Velocity Random") == 0,
             "velocity's chance is called Velocity Random, as in Swell", p.name);
    hz_check(find_id(2, &p) && strcmp(p.name, "Sequence Length") == 0,
             "the loop length is called Sequence Length, as in Swell", p.name);
  }

  /* 2c. Remote pages (2026-12-16 layout): real, automatable ids, none twice
     on one page, and every automatable parameter on some page. A lane's
     Mute and Hits sit on two pages on purpose: the across-lane page and
     the lane's own. */
  {
    const clap_plugin_remote_controls_t* rc = (const clap_plugin_remote_controls_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_REMOTE_CONTROLS);
    const int pages = rc ? (int)rc->count(hz_plugin) : 0;
    static unsigned char on[2000]; memset(on, 0, sizeof on);
    int bad = 0, missing = 0; char first[96] = "";
    for (int i = 0; i < pages; i++){
      clap_remote_controls_page_t pg;
      if (!rc->get(hz_plugin, (uint32_t)i, &pg) || !pg.page_name[0]){ bad++; continue; }
      for (int j = 0; j < 8; j++){
        const clap_id id = pg.param_ids[j];
        if (id == CLAP_INVALID_ID) continue;
        clap_param_info_t inf;
        if (id >= sizeof on || !find_id(id, &inf) ||
            !(inf.flags & CLAP_PARAM_IS_AUTOMATABLE)){ bad++; continue; }
        for (int k = 0; k < j; k++) if (pg.param_ids[k] == id) bad++;
        on[id] = 1;
      }
    }
    for (uint32_t i = 0; i < n; i++){
      clap_param_info_t inf; if (!pr->get_info(hz_plugin, i, &inf)) continue;
      if ((inf.flags & CLAP_PARAM_IS_AUTOMATABLE) && !(inf.flags & CLAP_PARAM_IS_HIDDEN)
          && (inf.id >= sizeof on || !on[inf.id])){
        missing++; if (!first[0]) snprintf(first, sizeof first, ": %s / %s", inf.module, inf.name);
      }
    }
    hz_checkf(pages == 19 && bad == 0, "remote pages name real automatable parameters, none twice on a page",
              "%d pages, %d problems", pages, bad);
    hz_checkf(missing == 0, "every automatable parameter is on a remote page", "%d missing%s", missing, first);
  }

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


  /* 4. Through the host boundary, with the host's 512-sample blocks: the
        things Brian could not hear or see. Rotate must move the kick; Motion
        must walk it a step per loop; a flam's second attack must land in a
        LATER block, not be clamped to the end of the one that produced it. */
  {
    clap_param_info_t hits, rot, drift, cycle, count, timing;
    int ok = find_lane(0, P_HITS, &hits) && find_lane(0, 5, &rot) && find_lane(0, P_DRIFT, &drift) &&
             find_lane(0, 14, &cycle) && find_lane(0, 6, &count) && find_lane(0, 15, &timing);
    hz_check(ok, "lane 0 timing parameters found", "");
    if (ok){
      const long step = (long)(hz_sr * 60.0 / hz_tempo / 4.0 + 0.5);     /* 1/16 at the harness tempo */
      /* Kick alone: solo lane 1 so no other key confuses the timeline. */
      clap_param_info_t solo0; find_lane(0, P_SOLO, &solo0); put(solo0.id, 1);
      put(hits.id, 4);
      #define FIRST_ON() ({ long f = -1; for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on && hz_ev[i].key == 36 && (f < 0 || hz_ev[i].at < f)) f = hz_ev[i].at; f; })
      put(rot.id, 0); hz_rewind(); hz_clear_events(); hz_run_samples(step * 8);
      long a0 = FIRST_ON();
      put(rot.id, 3); hz_rewind(); hz_clear_events(); hz_run_samples(step * 8);
      long a3 = FIRST_ON();
      hz_checkf(a0 >= 0 && a3 >= 0 && labs((a3 - a0) - 3 * step) <= 2, "Rotate 3 moves the first kick three steps later", "first on @%ld vs @%ld (step %ld)", a0, a3, step);
      put(rot.id, 0);
      /* Motion: Fwd, one step every loop. Loop 2's first kick is one step later than loop 1's. */
      put(drift.id, 1); put(cycle.id, 2);
      hz_rewind(); hz_clear_events(); hz_run_samples(step * 64);
      long l1 = -1, l2 = -1;
      for (int i = 0; i < hz_nev; i++){ if (!hz_ev[i].on || hz_ev[i].key != 36) continue;
        if (hz_ev[i].at < step * 32){ if (l1 < 0 || hz_ev[i].at < l1) l1 = hz_ev[i].at; }
        else { if (l2 < 0 || hz_ev[i].at < l2) l2 = hz_ev[i].at; } }
      hz_checkf(l1 >= 0 && l2 >= 0 && labs(((l2 - step * 32) - l1) - step) <= 2, "Motion Fwd walks the kick one step per loop", "loop1 @%ld, loop2 @%ld (step %ld)", l1, l2 - step * 32, step);
      put(drift.id, 0);
      /* Flam across blocks: Count 50% (its top: every other hit), Timing 50%, one loop. The gap must exceed a block. */
      /* Two orders. Setting the parameters AFTER the rewind means no transport
         jump sits between the last parameter and the first hit; setting them
         before means the engine sees the timeline leap backwards right before
         it fires. A flam that survives one and not the other is a jump bug. */
      for (int order = 0; order < 2; order++){
        if (order == 0){ hz_rewind(); put(count.id, 50); put(timing.id, 50); hz_clear_events(); }
        else           { put(count.id, 50); put(timing.id, 50); hz_rewind(); hz_clear_events(); }
        hz_run_samples(step * 32);
        long ons[256]; int n = 0;
        for (int i = 0; i < hz_nev && n < 256; i++) if (hz_ev[i].on && hz_ev[i].key == 36) ons[n++] = hz_ev[i].at;
        for (int i = 1; i < n; i++) for (int j = i; j > 0 && ons[j] < ons[j-1]; j--){ long t = ons[j]; ons[j] = ons[j-1]; ons[j-1] = t; }
        long gmax = 0, gmin = 1L << 30; int flams = 0;
        for (int i = 1; i < n; i++){ long g = ons[i] - ons[i-1]; if (g < step / 2 + 1){ flams++; if (g > gmax) gmax = g; if (g < gmin) gmin = g; } }
        char times[256]; int tl = 0; for (int i = 0; i < n && tl < 200; i++) tl += snprintf(times + tl, sizeof times - tl, "%ld ", ons[i]);
        hz_checkf(flams >= 2 && gmax > (long)hz_frames,
                  order == 0 ? "a flam's second attack lands in a later block, not clamped to this one"
                             : "and a flam survives a transport jump right before its hit",
                  "%d flams of %d attacks [%s], gaps %ld..%ld, block %u", flams, n, times, gmin, gmax, hz_frames);
      }
      put(count.id, 0); put(solo0.id, 0);
    }
  }

  /* Note names. The host caches them, so a moved Note must tell it: nothing
     did until 2026-12-18, and the names a host showed were the ones it read
     at load. A lane on its MIDI Preset note is named for its drum; moved off
     it, it is named by number. */
  {
    const clap_plugin_note_name_t* nn = hz_plugin->get_extension(hz_plugin, CLAP_EXT_NOTE_NAME);
    hz_check(nn != NULL, "declares note names", NULL);
    if (nn){
      static const char* ROLE[8] = { "Kick","Rim","Snare","Clap","Closed Hat","Low Tom","Open Hat","Ride" };
      for (int L = 0; L < 8; L++) put(hz_lane(L, P_NOTE), (double)(36 + (int[]){0,1,2,3,6,9,10,15}[L]));
      hz_main();
      int roles = 0; clap_note_name_t name;
      for (uint32_t i = 0; i < nn->count(hz_plugin); i++)
        if (nn->get(hz_plugin, i, &name) && strcmp(name.name, ROLE[i]) == 0) roles++;
      hz_checkf(roles == 8, "on General MIDI, every lane is named for its drum", "%d of 8", roles);
      const int before = hz_note_names_changed;
      put(hz_lane(0, P_NOTE), 50);
      const int asked = hz_main();
      hz_checkf(asked && hz_note_names_changed == before + 1,
                "a Note moved by the host tells it the names changed",
                "callback %s, changed() %d time(s)", asked ? "asked" : "never asked", hz_note_names_changed - before);
      nn->get(hz_plugin, 0, &name);
      hz_checkf(strcmp(name.name, "Lane 1") == 0 && name.key == 50,
                "moved off its drum's note, a lane is named by number", "\"%s\" on %d", name.name, name.key);
      put(hz_lane(1, P_NOTE), 50);
      hz_main();
      hz_checkf(!nn->get(hz_plugin, 1, &name), "two lanes on one key name it once", "");
      put(hz_lane(0, P_NOTE), 36); put(hz_lane(1, P_NOTE), 37); hz_main();
      const int quiet = hz_note_names_changed;
      put(hz_lane(0, P_HITS), 5); hz_main();
      hz_checkf(hz_note_names_changed == quiet, "other parameters leave the names alone", "");
    }
  }

  hz_shutdown();
  return hz_report();
}

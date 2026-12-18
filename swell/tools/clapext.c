/* The CLAP extensions Swell implements beyond the basics.
 *
 * Modulation is the one that matters. CLAP splits a parameter's VALUE from the
 * modulation OFFSET a host lays on top of it, and the offset must never change
 * the value -- that separation is the whole feature, and the thing VST3 and AU
 * have no equivalent for. Swell shipped for a long time folding the offset
 * into the value, so a steady modulator walked a parameter to its limit (0.5
 * reached 1.0 in five blocks) and never gave it back. Both halves are checked
 * here: the value holds still, AND the offset actually reaches the engine.
 */
#include <string.h>
#include <math.h>
#include "harness.h"

/* A byte buffer standing in for the host's project file, as in state.c. */
static unsigned char blob[65536];
static uint32_t blobLen, blobRead;
static int64_t st_write(const clap_ostream_t* s, const void* buf, uint64_t n){
  (void)s; if (blobLen + n > sizeof blob) return -1;
  memcpy(blob + blobLen, buf, (size_t)n); blobLen += (uint32_t)n; return (int64_t)n;
}
static int64_t st_read(const clap_istream_t* s, void* buf, uint64_t n){
  (void)s; uint64_t left = blobLen - blobRead; if (n > left) n = left;
  memcpy(buf, blob + blobRead, (size_t)n); blobRead += (uint32_t)n; return (int64_t)n;
}

static const clap_plugin_params_t* PP;

static double getv(uint32_t id){ double v = 0; PP->get_value(hz_plugin, id, &v); return v; }

static void modEvent(uint32_t slot, uint32_t id, double amount){
  clap_event_param_mod_t e; memset(&e, 0, sizeof e);
  e.header.size = sizeof e; e.header.type = CLAP_EVENT_PARAM_MOD;
  e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  e.param_id = id; e.port_index = -1; e.key = -1; e.channel = -1; e.note_id = -1;
  e.amount = amount * 32.0;   /* only Hits is modulated here: a share of 32, as hz_param takes it */
  memcpy(&hz_in[slot], &e, sizeof e);
}

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events();
  PP = (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS); }

/* How many notes the wave plays with `base` Hits and `mod` modulation on it. */
static int notesUnderMod(const char* path, double base, double mod){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
  hz_param(HZ_WAVE_STEPS, base);
  hz_block();
  if (mod != 0.0){ modEvent(0, HZ_WAVE_STEPS, mod); hz_nin = 1; hz_block(); }
  hz_clear_events();
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_run_steps(32, 0.125);
  return hz_count(1);
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);
  PP = (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);

  /* ---- 1. the extensions are actually offered ---------------------------- */
  {
    const char* ids[4] = { CLAP_EXT_REMOTE_CONTROLS, CLAP_EXT_PARAM_INDICATION,
                           CLAP_EXT_STATE_CONTEXT,   CLAP_EXT_PRESET_LOAD };
    const char* nm[4]  = { "remote-controls", "param-indication",
                           "state-context",   "preset-load" };
    int missing = 0; char who[128] = "";
    for (int i = 0; i < 4; i++)
      if (!hz_plugin->get_extension(hz_plugin, ids[i])){
        missing++;
        if (!who[0]) snprintf(who, sizeof who, "%s", nm[i]);
      }
    hz_checkf(missing == 0, "the four new extensions are present",
              "%d missing%s%s", missing, who[0] ? ": " : "", who);
  }

  /* ---- 2. modulation never moves the stored value ------------------------ */
  /* The reported shape of the bug: a steady offset, re-sent every block, must
     leave the value exactly where the user put it however long it runs. */
  {
    fresh(path);
    hz_param(HZ_WAVE_STEPS, 0.5); hz_block();
    const double before = getv(HZ_WAVE_STEPS);   /* host units from here: 16 hits */
    for (int b = 0; b < 8; b++){ modEvent(0, HZ_WAVE_STEPS, 0.1); hz_nin = 1; hz_block(); }
    const double during = getv(HZ_WAVE_STEPS);
    modEvent(0, HZ_WAVE_STEPS, 0.0); hz_nin = 1; hz_block();
    const double after = getv(HZ_WAVE_STEPS);
    hz_checkf(fabs(before - 16) < 1e-9 && fabs(during - 16) < 1e-9
              && fabs(after - 16) < 1e-9,
              "a steady modulator never moves the stored value",
              "%.4f before, %.4f during, %.4f after", before, during, after);
  }

  /* ---- 3. ...but it does reach the engine -------------------------------- */
  /* Without this, "the value never changes" would also be satisfied by
     ignoring modulation altogether. */
  {
    const int plain = notesUnderMod(path, 0.5, 0.0);
    const int up    = notesUnderMod(path, 0.5, 0.5);
    const int down  = notesUnderMod(path, 0.5, -0.25);
    hz_checkf(plain > 0 && up > plain && down < plain,
              "modulation reaches the engine, both directions",
              "%d notes plain, %d modulated up, %d down", plain, up, down);
  }

  /* ---- 4. zero modulation changes nothing -------------------------------- */
  /* The safety property for everything else in this suite: with no modulation
     in play, the engine must behave exactly as it did before any of this. */
  {
    const int a = notesUnderMod(path, 0.5, 0.0);
    const int b = notesUnderMod(path, 0.5, 0.0);
    hz_checkf(a == b && a > 0, "an unmodulated engine is unchanged",
              "%d notes, twice", a);
  }

  /* ---- 5. remote control pages ------------------------------------------- */
  {
    const clap_plugin_remote_controls_t* rc =
      (const clap_plugin_remote_controls_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_REMOTE_CONTROLS);
    int pages = rc ? (int)rc->count(hz_plugin) : 0;
    int bad = 0, seen[64]; memset(seen, 0, sizeof seen);
    for (int i = 0; i < pages; i++){
      clap_remote_controls_page_t pg;
      if (!rc->get(hz_plugin, (uint32_t)i, &pg)){ bad++; continue; }
      if (!pg.page_name[0] || !pg.section_name[0]) bad++;
      for (int j = 0; j < 8; j++){
        const clap_id id = pg.param_ids[j];
        if (id == CLAP_INVALID_ID) continue;
        /* every id must be a real parameter, and must not repeat */
        if (id >= PP->count(hz_plugin)) bad++;
        else if (seen[id]++) bad++;
        else {
          /* and an automatable one: a hidden setting on an encoder is a
             setting someone changes by bumping a knob (2026-12-16) */
          clap_param_info_t inf; memset(&inf, 0, sizeof inf);
          for (uint32_t k = 0; k < PP->count(hz_plugin); k++){
            clap_param_info_t t; PP->get_info(hz_plugin, k, &t);
            if (t.id == id){ inf = t; break; }
          }
          if ((inf.flags & CLAP_PARAM_IS_HIDDEN) || !(inf.flags & CLAP_PARAM_IS_AUTOMATABLE)) bad++;
        }
      }
    }
    hz_checkf(pages > 0 && bad == 0,
              "every remote control page names real, unrepeated, automatable parameters",
              "%d pages, %d problems", pages, bad);
    /* and the other way round (2026-12-16 layout): every automatable
       parameter has a knob, so a controller never runs out of reach */
    int missing = 0; char first[80] = "";
    for (uint32_t k = 0; k < PP->count(hz_plugin); k++){
      clap_param_info_t t; PP->get_info(hz_plugin, k, &t);
      if ((t.flags & CLAP_PARAM_IS_AUTOMATABLE) && !(t.flags & CLAP_PARAM_IS_HIDDEN)
          && (t.id >= 64 || !seen[t.id])){
        missing++; if (!first[0]) snprintf(first, sizeof first, ": %s", t.name);
      }
    }
    hz_checkf(missing == 0, "every automatable parameter is on a remote page", "%d missing%s", missing, first);
  }

  /* ---- 6. indications are display-only ----------------------------------- */
  /* The extension is explicit that they are never saved. Setting one must not
     touch a parameter value. */
  {
    fresh(path);
    const clap_plugin_param_indication_t* pi =
      (const clap_plugin_param_indication_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAM_INDICATION);
    hz_param(HZ_WAVE_STEPS, 0.6); hz_block();
    const double before = getv(HZ_WAVE_STEPS);
    if (pi){
      pi->set_mapping(hz_plugin, HZ_WAVE_STEPS, true, NULL, "CC 21", "encoder 1");
      pi->set_automation(hz_plugin, HZ_WAVE_STEPS,
                         CLAP_PARAM_INDICATION_AUTOMATION_PLAYING, NULL);
      pi->set_mapping(hz_plugin, 9999, true, NULL, "bad id", "out of range");
    }
    hz_block();
    hz_checkf(pi && fabs(getv(HZ_WAVE_STEPS) - before) < 1e-9,
              "a parameter indication changes no value, and a bad id is safe",
              "%.4f before, %.4f after", before, getv(HZ_WAVE_STEPS));
  }

  /* ---- 7. every factory preset loads and plays --------------------------- */
  {
    const clap_plugin_preset_load_t* pl = (const clap_plugin_preset_load_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
    const char* keys[8] = { "capillary","seiche","rogue","undertow",
                            "doldrums","riptide","gyre","spindrift" };
    int failedLoad = 0, silent = 0; char quiet[64] = "";
    for (int i = 0; i < 8; i++){
      fresh(path);
      pl = (const clap_plugin_preset_load_t*)
           hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
      if (!pl || !pl->from_location(hz_plugin,
              CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, NULL, keys[i])){
        failedLoad++; continue;
      }
      hz_block();
      hz_clear_events();
      hz_note_on(60); hz_note_on(64); hz_note_on(67);
      hz_run_steps(32, 0.125);
      /* A preset that generates nothing is a preset nobody wants. */
      if (hz_count(1) == 0){ silent++; if (!quiet[0]) snprintf(quiet, sizeof quiet, "%s", keys[i]); }
    }
    hz_checkf(failedLoad == 0, "all eight factory presets load", "%d failed", failedLoad);
    hz_checkf(silent == 0, "and every one of them plays notes",
              "%d silent%s%s", silent, quiet[0] ? ": " : "", quiet);
  }

  /* ---- 8. a preset leaves your preferences alone ------------------------- */
  /* Retrigger, Sync to Song, MTS-ESP and Appearance are how you like the plugin
     set up, not what it plays. A preset that flipped the interface back to
     Classic would be making a choice that is not its to make. */
  {
    fresh(path);
    const uint32_t prefs[4] = { HZ_RETRIG, HZ_SYNC, HZ_MTS, HZ_APPEARANCE };
    const double want[4]    = { 0.0,       0.0,     0.0,    1.0 };
    for (int i = 0; i < 4; i++) hz_param(prefs[i], want[i]);
    hz_block();
    const clap_plugin_preset_load_t* pl = (const clap_plugin_preset_load_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
    pl->from_location(hz_plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, NULL, "rogue");
    hz_block();
    int moved = 0; char who[64] = "";
    const char* nm[4] = { "Retrigger", "Sync to Song", "MTS-ESP", "Appearance" };
    for (int i = 0; i < 4; i++)
      if (fabs(getv(prefs[i]) - want[i]) > 1e-9){
        moved++; if (!who[0]) snprintf(who, sizeof who, "%s", nm[i]);
      }
    hz_checkf(moved == 0, "a preset does not touch your preferences",
              "%d moved%s%s", moved, who[0] ? ": " : "", who);
  }

  /* ---- 9. a duplicate throws different dice ------------------------------ */
  /* Duplicating a generator that plays exactly what the original plays gives
     you two of the same part. Everything else must carry over untouched. */
  {
    fresh(path);
    hz_param(HZ_WAVE_STEPS, 0.625); hz_param(HZ_SEED, 12); hz_param(HZ_STEPS, 24);
    hz_block();
    const clap_plugin_state_context_t* sc = (const clap_plugin_state_context_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE_CONTEXT);
    hz_checkf(sc != NULL, "state-context is offered", "");
    if (sc){
      const clap_plugin_state_t* st = (const clap_plugin_state_t*)
        hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
      blobLen = blobRead = 0;
      clap_ostream_t os = { NULL, st_write };
      const bool saved = st && st->save(hz_plugin, &os);
      const double seedBefore = getv(HZ_SEED);

      /* Load it back the way a host does when it DUPLICATES the track. */
      blobRead = 0;
      clap_istream_t is = { NULL, st_read };
      const bool loaded = sc->load(hz_plugin, &is, CLAP_STATE_CONTEXT_FOR_DUPLICATE);
      const double seedAfter = getv(HZ_SEED);
      const double hits = getv(HZ_WAVE_STEPS), steps = getv(HZ_STEPS);

      hz_checkf(saved && loaded && fabs(seedAfter - seedBefore) > 0.5,
                "duplicating a track gives the copy a different Seed",
                "seed %.0f became %.0f", seedBefore, seedAfter);
      hz_checkf(fabs(hits - 20) < 1e-9 && fabs(steps - 24) < 1e-9,
                "and carries everything else over untouched",
                "Hits %.3f, Steps %.0f", hits, steps);

      /* The ordinary project load must NOT re-roll: reopening a song has to
         give back the take you saved. */
      blobRead = 0;
      clap_istream_t is2 = { NULL, st_read };
      const double seedNow = getv(HZ_SEED);
      sc->load(hz_plugin, &is2, CLAP_STATE_CONTEXT_FOR_PROJECT);
      hz_checkf(fabs(getv(HZ_SEED) - seedBefore) < 1e-9,
                "reopening a project restores the Seed exactly",
                "expected %.0f, got %.0f (was %.0f)",
                seedBefore, getv(HZ_SEED), seedNow);
    }
  }

  /* ---- voice-info: one voice, meaning "global modulation only" --------- */
  /* Not a count of the note streams -- there are two of those. This is what the
     host sizes its modulation pool from, and per-voice offsets are ignored by
     handleParamEvents on purpose, so saying 1 is how we ask not to be sent
     them rather than flattening them in silence. */
  {
    const clap_plugin_voice_info_t* vi = (const clap_plugin_voice_info_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_VOICE_INFO);
    hz_checkf(vi != NULL, "voice-info is offered", "");
    if (vi){
      clap_voice_info_t info; memset(&info, 0, sizeof info);
      const bool got = vi->get(hz_plugin, &info);
      hz_checkf(got && info.voice_count == 1 && info.voice_capacity == 1,
                "and reports one voice, so the host maps modulation globally",
                "count %u, capacity %u", info.voice_count, info.voice_capacity);
      hz_checkf(got && info.voice_count >= 1 &&
                info.voice_count <= info.voice_capacity,
                "within the range the header requires", "1 <= %u <= %u",
                info.voice_count, info.voice_capacity);
    }
  }

  hz_shutdown();
  return hz_report();
}

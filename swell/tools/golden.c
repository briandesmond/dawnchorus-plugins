/* Old files: what the factory presets play is pinned, and states saved before
 * a format change still load as what they meant.
 *
 * When a preset check fails, the change altered what a factory preset plays.
 * Standing rule (Brian, 2026-12-10): ask him before accepting that. To accept,
 * run  ./golden <bundle> --update  and commit golden.txt.
 * The comparison allows 2 samples and 1 velocity step, for other compilers.
 */
#include <math.h>
#include "harness.h"
#include "../../seabed/tools/golden.h"

static unsigned char blob[8192];
static uint32_t blobLen, blobRead;
static int64_t st_read(const clap_istream_t* s, void* buf, uint64_t n){
  (void)s;
  uint64_t left = blobLen - blobRead;
  if (n > left) n = left;
  memcpy(buf, blob + blobRead, (size_t)n);
  blobRead += (uint32_t)n;
  return (int64_t)n;
}
static double getp(uint32_t id){
  const clap_plugin_params_t* p = (const clap_plugin_params_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
  double v = 0; p->get_value(hz_plugin, id, &v); return v;
}
static int loadText(const char* text){
  const clap_plugin_state_t* st = (const clap_plugin_state_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
  blobLen = (uint32_t)strlen(text); memcpy(blob, text, blobLen); blobRead = 0;
  clap_istream_t is = { NULL, st_read };
  const int ok = st && st->load(hz_plugin, &is);
  hz_block();
  return ok;
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: golden <Swell binary> [--update]\n"); return 2; }
  const char* path = argv[1];
  const int update = argc > 2 && strcmp(argv[2], "--update") == 0;
  const char* file = "golden.txt";

  /* ---- 1. every factory preset plays what it played --------------------- */
  const char* keys[8] = { "capillary","seiche","rogue","undertow",
                          "doldrums","riptide","gyre","spindrift" };
  int changed = 0; char which[256] = "", why[160] = "", first[200] = "";
  golden_begin(file, update);
  for (int i = 0; i < 8; i++){
    hz_shutdown(); hz_boot(path); hz_clear_events();
    const clap_plugin_preset_load_t* pl = (const clap_plugin_preset_load_t*)
        hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
    if (!pl || !pl->from_location(hz_plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, NULL, keys[i])){
      hz_checkf(0, "factory preset loads", "%s", keys[i]); continue;
    }
    hz_block(); hz_clear_events();
    hz_note_on(60); hz_note_on(64); hz_note_on(67);
    hz_run_samples((long)(hz_sr * 16));             /* 8 bars at 120 */
    if (!golden_check(file, keys[i], update, why, sizeof why)){
      if (!changed) snprintf(first, sizeof first, "%s %s", keys[i], why);
      changed++;
      strncat(which, keys[i], sizeof which - strlen(which) - 2);
      strncat(which, " ", sizeof which - strlen(which) - 1);
    }
  }
  golden_end(file, update);
  hz_checkf(changed == 0, "every factory preset plays what golden.txt pins",
            changed ? "CHANGED: %s" : "8 of 8", which);
  if (changed)
    printf("       first difference: %s\n"
           "       A factory preset now plays differently. Ask before accepting;\n"
           "       then run ./golden <bundle> --update and commit golden.txt.\n", first);

  /* ---- 2. states saved before a format change -------------------------- */
  hz_shutdown(); hz_boot(path);
  /* Swing was "global.shuffle", 0.5..0.75, until 2026-12-10. Mutes went to
     0..50% the same day; a saved 80% is 50% now. */
  int ok = loadText("Swell State 2\nglobal.shuffle 0.58\nwave.mutes 0.8\n");
  hz_checkf(ok && fabs(getp(HZ_SWING) - 16) < 1e-6,
            "an old project's Swing (0.5..0.75) loads as 0..100%",
            "0.58 -> %.4f (want 16)", getp(HZ_SWING));
  hz_checkf(fabs(getp(HZ_MUTES) - 50) < 1e-6,
            "and Mutes past the 50% top loads as 50%", "0.8 -> %.4f", getp(HZ_MUTES));
  /* State 3 (2026-12-18): Rate an index, Hits a count, percents 0..100. */
  hz_shutdown(); hz_boot(path);
  ok = loadText("Swell State 2\nglobal.rate 0.0625\nwave.hits 0.375\ntime.humanize 0.25\nvar.spread 0.5\n");
  hz_checkf(ok && getp(HZ_RATE) == 4 && getp(HZ_WAVE_STEPS) == 12 &&
            fabs(getp(HZ_HUMANIZE) - 25) < 1e-6 && fabs(getp(HZ_SPREAD) - 25) < 1e-6,
            "a State 2 project's Rate, Hits and percents load in the new units",
            "rate %.0f hits %.0f humanize %.1f jumps %.1f", getp(HZ_RATE), getp(HZ_WAVE_STEPS),
            getp(HZ_HUMANIZE), getp(HZ_SPREAD));
  ok = loadText("Swell State 2\nglobal.steps 12\n");
  hz_checkf(ok && getp(HZ_CYCLE) == 3, "and one that never set Cycle keeps its old 2 loops", "cycle %.0f", getp(HZ_CYCLE));

  hz_shutdown();
  return hz_report();
}

/* Old files: what the factory presets play is pinned, and states and preset
 * files saved before a format change still load as what they meant.
 *
 * When a preset check fails, the change altered what a factory preset plays.
 * Standing rule (Brian, 2026-12-10): ask him before accepting that. To accept,
 * run  ./golden <bundle> --update  and commit golden.txt.
 * The comparison allows 2 samples and 1 velocity step, for other compilers.
 */
#include <math.h>
#include <unistd.h>
#include "harness.h"
#include "../../seabed/tools/golden.h"

static unsigned char blob[16384];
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
/* What lane 0's four share controls hold, as text. */
static void shares(char* out, size_t n){
  snprintf(out, n, "mutes %.0f accent %.0f ghosts %.0f flam %.0f",
           getp(hz_lane(0, HZ_L_MUTES)), getp(hz_lane(0, HZ_L_ACCENT)),
           getp(hz_lane(0, 16)), getp(hz_lane(0, HZ_L_REPEATS)));
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: golden <Shoal binary> [--update]\n"); return 2; }
  const char* path = argv[1];
  const int update = argc > 2 && strcmp(argv[2], "--update") == 0;
  const char* file = "golden.txt";

  /* ---- 1. every factory preset plays what it played --------------------- */
  const char* keys[8] = { "slack","ebb","flood","breaker","backwash","chop","eddy","spume" };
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
  /* State 1 held COUNTS of hits; they load as the percents that give the same
     counts, capped at 50% (2026-12-10). 8 hits: mutes 2, accent 3, ghosts 2,
     flam 3 -> 25% of 8, 38% of 8, 40% of 5, 38% of 8 (Accent and Flam
     are shares of all the hits, Ghosts of what Accent left). */
  char got[128];
  hz_shutdown(); hz_boot(path);
  int ok = loadText("Shoal State 1\nlane1.hits 8\nlane1.mutes 2\nlane1.accent 3\n"
                    "lane1.ghosts 2\nlane1.repeats 3\n");
  shares(got, sizeof got);
  hz_checkf(ok && strcmp(got, "mutes 25 accent 38 ghosts 40 flam 38") == 0,
            "a State 1 project's counts load as the same counts", "%s", got);
  ok = loadText("Shoal State 2\nlane1.hits 8\nlane1.mutes 80\nlane1.accent 100\n"
                "lane1.ghosts 60\nlane1.repeats 51\n");
  shares(got, sizeof got);
  hz_checkf(ok && strcmp(got, "mutes 50 accent 50 ghosts 50 flam 50") == 0,
            "a State 2 project past the 50% top loads as 50%", "%s", got);

  /* A version-1 preset FILE, counts too. */
  char tmpl[] = "/tmp/shoal-old-XXXXXX";
  int fd = mkstemp(tmpl);
  char pfile[64]; snprintf(pfile, sizeof pfile, "%s.shoal", tmpl);
  if (fd >= 0) close(fd);
  FILE* f = fopen(pfile, "w");
  if (f){
    fputs("Shoal Preset 1\nName: Old\nAuthor: test\n--\n"
          "lane1.hits 8\nlane1.mutes 2\nlane1.accent 3\nlane1.ghosts 2\nlane1.repeats 3\n", f);
    fclose(f);
  }
  hz_shutdown(); hz_boot(path);
  const clap_plugin_preset_load_t* pl = (const clap_plugin_preset_load_t*)
      hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
  ok = pl && pl->from_location(hz_plugin, CLAP_PRESET_DISCOVERY_LOCATION_FILE, pfile, NULL);
  hz_block();
  shares(got, sizeof got);
  hz_checkf(ok && strcmp(got, "mutes 25 accent 38 ghosts 40 flam 38") == 0,
            "a version-1 preset file's counts load as the same counts", "%s", got);
  unlink(pfile); unlink(tmpl);

  hz_shutdown();
  return hz_report();
}

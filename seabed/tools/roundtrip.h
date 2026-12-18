/* Every parameter survives a save and a reload, and projects saved by an
 * older release still load as they did.
 *
 *   roundtrip <bundle>                     the checks below
 *   roundtrip <bundle> --update            re-pin fixtures/<release>/expected.txt
 *   roundtrip <bundle> --make-fixtures DIR write states from THIS build into DIR
 *                                          (run once with the old release's build)
 *
 * 1. Twenty times: every parameter set to a random value in its range, saved,
 *    loaded into a fresh instance, read back. Nothing may move (states are
 *    text with ten significant digits, so 1e-9 of slack).
 * 2. Every fixtures/<release>/NAME.state (saved by that release's own build:
 *    defaults, each factory preset, random settings) must load, and must load
 *    to the values in fixtures/<release>/expected.txt. A difference is an old
 *    project that now opens differently: like a factory preset changing, ask
 *    before accepting (Brian, 2026-12-10), then run with --update.
 *
 * Include after the product's harness.h. The product passes its factory
 * preset keys, the releases it has fixtures for, and the names of parameters
 * a state deliberately does not carry (Shoal's Appearance is your preference,
 * not the project's), all NULL-terminated.
 */
#ifndef SEABED_ROUNDTRIP_H
#define SEABED_ROUNDTRIP_H
#include <dirent.h>
#include <math.h>
#include <stdlib.h>

static unsigned char rt_blob[65536];
static uint32_t rt_len, rt_pos;
static int64_t rt_write(const clap_ostream_t* s, const void* b, uint64_t n){
  (void)s; if (rt_len + n > sizeof rt_blob) return -1;
  memcpy(rt_blob + rt_len, b, (size_t)n); rt_len += (uint32_t)n; return (int64_t)n;
}
static int64_t rt_read(const clap_istream_t* s, void* b, uint64_t n){
  (void)s; uint64_t left = rt_len - rt_pos; if (n > left) n = left;
  memcpy(b, rt_blob + rt_pos, (size_t)n); rt_pos += (uint32_t)n; return (int64_t)n;
}
static const clap_plugin_params_t* rt_params(void){
  return (const clap_plugin_params_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);
}
static const clap_plugin_state_t* rt_state(void){
  return (const clap_plugin_state_t*)hz_plugin->get_extension(hz_plugin, CLAP_EXT_STATE);
}
static int rt_save(void){
  rt_len = 0; clap_ostream_t os = { NULL, rt_write };
  return rt_state() && rt_state()->save(hz_plugin, &os);
}
static int rt_load(void){
  rt_pos = 0; clap_istream_t is = { NULL, rt_read };
  const int ok = rt_state() && rt_state()->load(hz_plugin, &is);
  hz_block();
  return ok;
}

typedef struct { clap_id id; double v; char name[CLAP_NAME_SIZE]; } RtValue;
static const char* const* rt_skip = NULL;
static int rt_skipped(const char* name){
  for (int i = 0; rt_skip && rt_skip[i]; i++) if (strcmp(rt_skip[i], name) == 0) return 1;
  return 0;
}
static int rt_values(RtValue* out, int max){
  const clap_plugin_params_t* p = rt_params();
  const int n = (int)p->count(hz_plugin);
  int k = 0;
  for (int i = 0; i < n && k < max; i++){
    clap_param_info_t inf; memset(&inf, 0, sizeof inf);
    if (!p->get_info(hz_plugin, (uint32_t)i, &inf) || rt_skipped(inf.name)) continue;
    out[k].id = inf.id; snprintf(out[k].name, sizeof out[k].name, "%s", inf.name);
    p->get_value(hz_plugin, inf.id, &out[k].v); k++;
  }
  return k;
}
static int rt_same(double a, double b){ return fabs(a - b) <= 1e-9 * (1.0 + fabs(a)); }

static unsigned rt_lcg = 2026u;
static double rt_rand01(void){ rt_lcg = rt_lcg * 1103515245u + 12345u; return ((rt_lcg >> 8) & 0xFFFFFF) / 16777216.0; }

/* Every parameter to a random value in its range, as a host would set it. */
static void rt_randomize(void){
  const clap_plugin_params_t* p = rt_params();
  const int n = (int)p->count(hz_plugin);
  for (int i = 0; i < n; i++){
    clap_param_info_t inf; memset(&inf, 0, sizeof inf);
    if (!p->get_info(hz_plugin, (uint32_t)i, &inf)) continue;
    double v = inf.min_value + rt_rand01() * (inf.max_value - inf.min_value);
    if (inf.flags & CLAP_PARAM_IS_STEPPED) v = floor(v + 0.5);
    hz_param_raw(inf.id, v);   /* host units: the range came from get_info */
    if (hz_nin >= HZ_MAX_IN - 1) hz_block();
  }
  hz_block();
}

static int rt_write_file(const char* path){
  FILE* f = fopen(path, "wb"); if (!f) return 0;
  fwrite(rt_blob, 1, rt_len, f); fclose(f); return 1;
}
static int rt_read_file(const char* path){
  FILE* f = fopen(path, "rb"); if (!f) return 0;
  rt_len = (uint32_t)fread(rt_blob, 1, sizeof rt_blob, f); fclose(f); return 1;
}

static int rt_cmp_names(const void* a, const void* b){ return strcmp(*(char* const*)a, *(char* const*)b); }

/* A product whose host units changed after a release defines
   RT_EXPECTED_UNITS(release, id, v): the value pinned for that release, in
   today's units. An old project must load to exactly that, so this checks
   the conversion as well as the load. */
static int roundtrip_main(int argc, char** argv, const char* const* presetKeys,
                          const char* const* releases, const char* const* skip){
  rt_skip = skip;
  if (argc < 2){ fprintf(stderr, "usage: roundtrip <bundle> [--update | --make-fixtures DIR]\n"); return 2; }
  const char* path = argv[1];
  const int update = argc > 2 && strcmp(argv[2], "--update") == 0;

  if (argc > 3 && strcmp(argv[2], "--make-fixtures") == 0){
    const char* dir = argv[3]; char file[1024]; int made = 0;
    hz_boot(path);
    if (rt_save()){ snprintf(file, sizeof file, "%s/defaults.state", dir); made += rt_write_file(file); }
    for (int i = 0; presetKeys[i]; i++){
      hz_shutdown(); hz_boot(path);
      const clap_plugin_preset_load_t* pl = (const clap_plugin_preset_load_t*)
          hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
      if (!pl || !pl->from_location(hz_plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, NULL, presetKeys[i])) continue;
      hz_block();
      if (rt_save()){ snprintf(file, sizeof file, "%s/preset-%s.state", dir, presetKeys[i]); made += rt_write_file(file); }
    }
    for (int r = 0; r < 6; r++){
      hz_shutdown(); hz_boot(path); rt_randomize();
      if (rt_save()){ snprintf(file, sizeof file, "%s/random-%d.state", dir, r + 1); made += rt_write_file(file); }
    }
    hz_shutdown();
    printf("  wrote %d states into %s\n", made, dir);
    return made ? 0 : 1;
  }

  /* ---- 1. random values, saved and reloaded ---------------------------- */
  static RtValue before[512], after[512];
  int moved = 0, failedLoad = 0; char first[400] = "";
  for (int r = 0; r < 20; r++){
    hz_shutdown(); hz_boot(path); rt_randomize();
    const int n = rt_values(before, 512);
    if (!rt_save()){ failedLoad++; continue; }
    hz_shutdown(); hz_boot(path);
    if (!rt_load()){ failedLoad++; continue; }
    const int m = rt_values(after, 512);
    for (int i = 0; i < n && i < m; i++)
      if (!rt_same(before[i].v, after[i].v)){
        if (!moved) snprintf(first, sizeof first, "%s: %.10g saved, %.10g loaded", before[i].name, before[i].v, after[i].v);
        moved++;
      }
  }
  hz_checkf(failedLoad == 0 && moved == 0, "every parameter survives a save and reload",
            moved ? "%d moved, first %s" : "20 random patches, %d load failures", moved ? moved : failedLoad, first);

  /* ---- 2. projects saved by older releases ----------------------------- */
  for (int rel = 0; releases[rel]; rel++){
    char dir[512], exp[600];
    snprintf(dir, sizeof dir, "fixtures/%s", releases[rel]);
    snprintf(exp, sizeof exp, "%s/expected.txt", dir);
    DIR* d = opendir(dir);
    if (!d){ hz_checkf(0, "older release's projects are here", "%s missing", dir); continue; }
    char* names[256]; int nn = 0; struct dirent* e;
    while ((e = readdir(d)) && nn < 256){
      const size_t L = strlen(e->d_name);
      if (L > 6 && strcmp(e->d_name + L - 6, ".state") == 0) names[nn++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)nn, sizeof names[0], rt_cmp_names);
    FILE* out = update ? fopen(exp, "w") : NULL;
    FILE* in = update ? NULL : fopen(exp, "r");
    int loaded = 0, differ = 0; char firstDiff[400] = "";
    for (int i = 0; i < nn; i++){
      char file[900]; snprintf(file, sizeof file, "%s/%s", dir, names[i]);
      hz_shutdown(); hz_boot(path);
      if (!rt_read_file(file) || !rt_load()) continue;
      loaded++;
      const int n = rt_values(after, 512);
      if (out){
        for (int j = 0; j < n; j++) fprintf(out, "%s %u %.10g\n", names[i], (unsigned)after[j].id, after[j].v);
        continue;
      }
      /* expected.txt: "file id value" per line, in this order. */
      for (int j = 0; j < n; j++){
        char fn[256]; unsigned id; double v;
        const int got = in ? fscanf(in, "%255s %u %lf", fn, &id, &v) : 0;
#ifdef RT_EXPECTED_UNITS
        if (got == 3) v = RT_EXPECTED_UNITS(releases[rel], id, v);
#endif
        if (got != 3 || strcmp(fn, names[i]) != 0
            || id != (unsigned)after[j].id || !rt_same(v, after[j].v)){
          if (!differ) snprintf(firstDiff, sizeof firstDiff, "%s %s: now %.10g", names[i], after[j].name, after[j].v);
          differ++;
          break;
        }
      }
    }
    if (out){ fclose(out); printf("  wrote %s: commit it\n", exp); }
    if (in) fclose(in);
    char what[96]; snprintf(what, sizeof what, "%s projects load (%d of %d)", releases[rel], loaded, nn);
    hz_checkf(loaded == nn && nn > 0, what, "");
    snprintf(what, sizeof what, "and load as pinned in fixtures/%s", releases[rel]);
    hz_checkf(update || differ == 0, what, differ ? "%d differ, first %s" : "", differ, firstDiff);
    if (differ && !update)
      printf("       An old project now opens differently. Ask before accepting;\n"
             "       then run ./roundtrip <bundle> --update and commit expected.txt.\n");
    for (int i = 0; i < nn; i++) free(names[i]);
  }
  hz_shutdown();
  return hz_report();
}
#endif

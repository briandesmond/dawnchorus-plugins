/* The presets, the way a host meets them: through the discovery factory, then
   through preset-load. Eight files in the bundle, each reported with a name
   and a NULL load_key, each loadable, each changing something. */
#include <dlfcn.h>
#include <string.h>
#include <sys/stat.h>
#include "harness.h"

static char g_loc[8][1024]; static int g_nloc = 0;
static bool declare_location(const clap_preset_discovery_indexer_t* i, const clap_preset_discovery_location_t* l){
  (void)i; if (g_nloc < 8 && l && l->location) snprintf(g_loc[g_nloc++], 1024, "%s", l->location); return true;
}
static bool declare_filetype(const clap_preset_discovery_indexer_t* i, const clap_preset_discovery_filetype_t* f){ (void)i; (void)f; return true; }

static char g_name[128]; static int g_key_null = -1, g_begun = 0;
static bool begin_preset(const clap_preset_discovery_metadata_receiver_t* r, const char* name, const char* load_key){
  (void)r; g_begun++; snprintf(g_name, sizeof g_name, "%s", name ? name : "(null)"); g_key_null = (load_key == NULL); return true;
}

int main(int argc, char** argv){
  if (argc < 2){ fprintf(stderr, "usage: presets <plugin>\n"); return 2; }
  hz_boot(argv[1]);
  const clap_plugin_params_t* pr = hz_plugin->get_extension(hz_plugin, CLAP_EXT_PARAMS);

  /* 1. the factory */
  void* h = dlopen(argv[1], RTLD_NOW);
  const clap_plugin_entry_t* entry = h ? dlsym(h, "clap_entry") : NULL;
  hz_check(entry != NULL, "clap_entry", "dlsym");
  const clap_preset_discovery_factory_t* f = entry ? entry->get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID) : NULL;
  hz_check(f != NULL, "preset discovery factory", "get_factory returned NULL");
  if (!f){ hz_shutdown(); return hz_report(); }
  hz_checkf(f->count(f) == 1, "one provider", "%u", f->count(f));
  const clap_preset_discovery_provider_descriptor_t* d = f->get_descriptor(f, 0);
  hz_check(d && strcmp(d->id, "llc.dawnchorus.presets.shoal") == 0, "provider id", d ? d->id : "(null)");

  /* 2. the provider declares the bundle's Presets folder, and it holds eight files */
  clap_preset_discovery_indexer_t ix; memset(&ix, 0, sizeof ix);
  ix.clap_version = (clap_version_t)CLAP_VERSION_INIT; ix.name = "harness"; ix.vendor = "seabed"; ix.url = ""; ix.version = "1";
  ix.declare_filetype = declare_filetype; ix.declare_location = declare_location;
  const clap_preset_discovery_provider_t* prov = f->create(f, &ix, d->id);
  hz_check(prov != NULL, "provider created", "create returned NULL");
  if (!prov){ hz_shutdown(); return hz_report(); }
  hz_check(prov->init(prov), "provider init", "returned false");
  hz_checkf(g_nloc == 2, "two locations declared", "%d", g_nloc);
  char bundle[1024]; snprintf(bundle, sizeof bundle, "%s", argv[1]);
  char* p = strstr(bundle, "/MacOS/"); if (p) *p = 0;
  char dir[1024]; snprintf(dir, sizeof dir, "%s/Resources/Presets", bundle);
  hz_check(g_nloc > 0 && strcmp(g_loc[0], dir) == 0, "factory location is the bundle's", g_loc[0]);

  /* 3. every file reports a name and a NULL key, and loads */
  const clap_plugin_preset_load_t* pl = hz_plugin->get_extension(hz_plugin, CLAP_EXT_PRESET_LOAD);
  hz_check(pl != NULL, "preset-load extension", "missing");
  static const char* NAMES[] = { "Slack Water", "Ebb", "Flood", "Breaker", "Backwash", "Chop", "Eddy", "Spume" };
  clap_preset_discovery_metadata_receiver_t rc; memset(&rc, 0, sizeof rc); rc.begin_preset = begin_preset; rc.add_feature = hz_pf_add;
  int loaded = 0, changed = 0;
  for (int i = 0; i < 8; i++){
    char path[1200]; snprintf(path, sizeof path, "%s/%s.shoal", dir, NAMES[i]);
    struct stat st; if (stat(path, &st) != 0){ hz_check(0, "preset file exists", path); continue; }
    g_begun = 0; g_key_null = -1; hz_npf = 0;
    hz_check(prov->get_metadata(prov, CLAP_PRESET_DISCOVERY_LOCATION_FILE, path, &rc), "get_metadata(file)", NAMES[i]);
    hz_checkf(g_begun == 1 && strcmp(g_name, NAMES[i]) == 0, "reports its name", "%s -> '%s' (%d begun)", NAMES[i], g_name, g_begun);
    hz_check(g_key_null == 1, "load_key is NULL for a file", NAMES[i]);
    if (!pl) continue;
    /* snapshot, load, compare: a preset must move SOMETHING the user can hear */
    uint32_t n = pr->count(hz_plugin); double before[256]; clap_param_info_t info;
    for (uint32_t k = 0; k < n && k < 256; k++){ pr->get_info(hz_plugin, k, &info); pr->get_value(hz_plugin, info.id, &before[k]); }
    if (pl->from_location(hz_plugin, CLAP_PRESET_DISCOVERY_LOCATION_FILE, path, NULL)){
      loaded++; int diff = 0;
      for (uint32_t k = 0; k < n && k < 256; k++){ double v; pr->get_info(hz_plugin, k, &info); pr->get_value(hz_plugin, info.id, &v); if (v != before[k]) diff++; }
      if (diff) changed++;
    }
  }
  hz_checkf(loaded == 8, "all eight load", "%d", loaded);
  if (g_begun) hz_check_preset_features(entry);
  hz_checkf(changed >= 7, "presets differ from each other", "%d of 8 changed something", changed);
  /* the theme is the user's, never the preset's */
  if (pr){ clap_param_info_t a; uint32_t n = pr->count(hz_plugin); int found = 0;
    for (uint32_t k = 0; k < n; k++){ pr->get_info(hz_plugin, k, &a); if (strcmp(a.name, "Appearance") == 0){ found = 1; double v; pr->get_value(hz_plugin, a.id, &v);
      hz_checkf(v == a.default_value, "appearance untouched by presets", "%g vs default %g", v, a.default_value); } }
    hz_check(found, "appearance parameter present", ""); }
  prov->destroy(prov);
  hz_shutdown();
  return hz_report();
}

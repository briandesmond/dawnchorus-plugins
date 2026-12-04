/* What does a CLAP plugin declare to a preset indexer?
 *
 * Stands in for the host: loads any .clap, asks for the preset-discovery
 * factory, creates every provider it offers, and prints each declare_filetype,
 * declare_location and begin_preset call verbatim. Point it at a plugin that
 * works and at one that does not, and the difference is on the screen.
 *
 *   cc -o probe-presets probe-presets.c -I../vendor/clap/include
 *   ./probe-presets ~/Library/Audio/Plug-Ins/CLAP/swell-clap.clap
 *   ./probe-presets "/Library/Audio/Plug-Ins/CLAP/u-he/ColourCopy.clap"
 *
 * This is the tool that found the load_key bug. Swell's presets never showed
 * up in Bitwig, and every theory pointed outward -- the wrong folder, the wrong
 * flags, a host that did not call the factory. Asking u-he and FabFilter the
 * same question took a minute and answered it: they pass NULL and a real path
 * respectively, we passed "", and Bitwig accepts the first two.
 *
 * Not part of run-tests: it needs a path to someone else's plugin.
 */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <clap/clap.h>
#include <dirent.h>

/* ---- the metadata half: crawl a declared folder the way a host does ---- */
static char g_ext[64];
static char g_dir[1024];
static int  g_haveDir = 0;

static int nFiletype = 0, nLocation = 0;

static bool on_filetype(const clap_preset_discovery_indexer_t* ix,
                        const clap_preset_discovery_filetype_t* ft){
  (void)ix; nFiletype++;
  if (ft->file_extension) snprintf(g_ext, sizeof g_ext, "%s", ft->file_extension);
  printf("    filetype   name=\"%s\"  ext=\"%s\"  desc=\"%s\"\n",
         ft->name ? ft->name : "(null)",
         ft->file_extension ? ft->file_extension : "(null)",
         ft->description ? ft->description : "(null)");
  return true;
}
static const char* kindName(uint32_t k){
  switch (k){
    case CLAP_PRESET_DISCOVERY_LOCATION_FILE:   return "FILE";
    case CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN: return "PLUGIN";
    default: return "?";
  }
}
static bool on_location(const clap_preset_discovery_indexer_t* ix,
                        const clap_preset_discovery_location_t* loc){
  (void)ix; nLocation++;
  printf("    location   kind=%-6s  name=\"%s\"  flags=0x%X\n"
         "               path=%s\n",
         kindName(loc->kind), loc->name ? loc->name : "(null)",
         loc->flags, loc->location ? loc->location : "(null)");
  if (loc->kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE && loc->location && !g_haveDir){
    snprintf(g_dir, sizeof g_dir, "%s", loc->location);
    g_haveDir = 1;
  }
  return true;
}
static bool on_soundpack(const clap_preset_discovery_indexer_t* ix,
                         const clap_preset_discovery_soundpack_t* sp){
  (void)ix;
  printf("    soundpack  id=\"%s\" name=\"%s\"\n",
         sp->id ? sp->id : "", sp->name ? sp->name : "");
  return true;
}
static const void* on_ext(const clap_preset_discovery_indexer_t* ix, const char* id){
  (void)ix; printf("    [plugin asked the indexer for extension \"%s\"]\n", id);
  return NULL;
}

/* ---- receiver: report exactly what the plugin says about one file ---- */
static void rx_error(const struct clap_preset_discovery_metadata_receiver* r,
                     int32_t os_error, const char* msg){
  (void)r; printf("      on_error(%d, \"%s\")\n", os_error, msg ? msg : "");
}
static bool rx_begin(const struct clap_preset_discovery_metadata_receiver* r,
                     const char* name, const char* load_key){
  (void)r;
  printf("      begin_preset(name=\"%s\", load_key=%s%s%s)\n",
         name ? name : "(NULL)",
         load_key ? "\"" : "", load_key ? load_key : "NULL", load_key ? "\"" : "");
  if (load_key && load_key[0] == 0)
    printf("        ^^ EMPTY STRING, not NULL\n");
  return true;
}
static void rx_plugin_id(const struct clap_preset_discovery_metadata_receiver* r,
                         const clap_universal_plugin_id_t* id){
  (void)r; printf("      add_plugin_id(abi=\"%s\", id=\"%s\")\n",
                  id->abi ? id->abi : "", id->id ? id->id : "");
}
static void rx_soundpack(const struct clap_preset_discovery_metadata_receiver* r, const char* s){ (void)r; (void)s; }
static void rx_flags(const struct clap_preset_discovery_metadata_receiver* r, uint32_t f){
  (void)r; printf("      set_flags(0x%X)\n", f);
}
static void rx_creator(const struct clap_preset_discovery_metadata_receiver* r, const char* c){
  (void)r; printf("      add_creator(\"%s\")\n", c ? c : "");
}
static void rx_desc(const struct clap_preset_discovery_metadata_receiver* r, const char* d){
  (void)r; printf("      set_description(\"%.60s\")\n", d ? d : "");
}
static void rx_times(const struct clap_preset_discovery_metadata_receiver* r,
                     clap_timestamp a, clap_timestamp b){ (void)r; (void)a; (void)b; }
static void rx_feature(const struct clap_preset_discovery_metadata_receiver* r, const char* f){
  (void)r; printf("      add_feature(\"%s\")\n", f ? f : "");
}
static void rx_extra(const struct clap_preset_discovery_metadata_receiver* r,
                     const char* k, const char* v){ (void)r; (void)k; (void)v; }

int main(int argc, char** argv){
  if (argc < 2){ printf("usage: probe <path-to.clap>\n"); return 2; }
  const char* bundle = argv[1];

  char bin[2048];
  const char* slash = strrchr(bundle, '/');
  const char* leaf  = slash ? slash + 1 : bundle;
  char stem[512]; snprintf(stem, sizeof stem, "%s", leaf);
  char* dot = strrchr(stem, '.'); if (dot) *dot = 0;
  snprintf(bin, sizeof bin, "%s/Contents/MacOS/%s", bundle, stem);

  void* h = dlopen(bin, RTLD_NOW | RTLD_LOCAL);
  if (!h){ printf("  cannot load: %s\n", dlerror()); return 1; }
  const clap_plugin_entry_t* entry =
      (const clap_plugin_entry_t*)dlsym(h, "clap_entry");
  if (!entry){ printf("  no clap_entry symbol\n"); return 1; }
  if (entry->init && !entry->init(bundle)){ printf("  entry->init failed\n"); return 1; }

  const clap_preset_discovery_factory_t* f =
      (const clap_preset_discovery_factory_t*)
        entry->get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID);
  const char* which = "clap.preset-discovery-factory/2";
  if (!f){
    f = (const clap_preset_discovery_factory_t*)
          entry->get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT);
    which = "draft-2 (compat)";
  }
  if (!f){ printf("  NO preset-discovery factory offered\n"); return 0; }
  printf("  factory: %s\n", which);

  const uint32_t n = f->count ? f->count(f) : 0;
  printf("  providers: %u\n", n);

  clap_preset_discovery_indexer_t ix;
  memset(&ix, 0, sizeof ix);
  const clap_version_t v = CLAP_VERSION_INIT;
  ix.clap_version = v;
  ix.name = "probe"; ix.vendor = "probe"; ix.url = ""; ix.version = "1";
  ix.declare_filetype = on_filetype;
  ix.declare_location = on_location;
  ix.declare_soundpack = on_soundpack;
  ix.get_extension = on_ext;

  for (uint32_t i = 0; i < n; i++){
    const clap_preset_discovery_provider_descriptor_t* d = f->get_descriptor(f, i);
    if (!d){ printf("  provider %u: null descriptor\n", i); continue; }
    printf("\n  provider %u: id=\"%s\"  name=\"%s\"  vendor=\"%s\"\n",
           i, d->id ? d->id : "", d->name ? d->name : "", d->vendor ? d->vendor : "");
    const clap_preset_discovery_provider_t* p = f->create(f, &ix, d->id);
    if (!p){ printf("    create() returned NULL\n"); continue; }
    nFiletype = nLocation = 0;
    const bool ok = p->init ? p->init(p) : false;
    printf("    init() -> %s   (%d filetype(s), %d location(s))\n",
           ok ? "true" : "FALSE", nFiletype, nLocation);
    /* Crawl the first declared folder and ask about one file, as a host does. */
    if (ok && g_haveDir && g_ext[0]){
      DIR* d2 = opendir(g_dir);
      if (!d2) printf("    (cannot open %s)\n", g_dir);
      else {
        struct dirent* e; int shown = 0;
        const size_t el = strlen(g_ext);
        while ((e = readdir(d2)) && shown < 1){
          const size_t nl = strlen(e->d_name);
          if (nl < el + 2 || e->d_name[nl-el-1] != '.') continue;
          if (strcasecmp(e->d_name + nl - el, g_ext) != 0) continue;
          char full[2048]; snprintf(full, sizeof full, "%s/%s", g_dir, e->d_name);
          printf("\n    get_metadata on %s\n", e->d_name);
          clap_preset_discovery_metadata_receiver_t rx;
          memset(&rx, 0, sizeof rx);
          rx.on_error = rx_error; rx.begin_preset = rx_begin;
          rx.add_plugin_id = rx_plugin_id; rx.set_soundpack_id = rx_soundpack;
          rx.set_flags = rx_flags; rx.add_creator = rx_creator;
          rx.set_description = rx_desc; rx.set_timestamps = rx_times;
          rx.add_feature = rx_feature; rx.add_extra_info = rx_extra;
          const bool mok = p->get_metadata(p, CLAP_PRESET_DISCOVERY_LOCATION_FILE, full, &rx);
          printf("      get_metadata() -> %s\n", mok ? "true" : "FALSE");
          shown++;
        }
        closedir(d2);
      }
    }
    if (p->destroy) p->destroy(p);
  }
  return 0;
}

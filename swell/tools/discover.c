/* Preset discovery, walked end to end the way a host walks it.
 *
 * clap-validator says this path is correct and has said so all along, which is
 * why the presets not appearing in Bitwig looked like the host's problem. It
 * was not. Every preset was reported with an EMPTY load_key -- the same empty
 * key for all eight -- where the header asks for NULL on a file that holds a
 * single preset. Bitwig takes NULL (u-he) or a real key (FabFilter) and takes
 * nothing from "". The validator accepted it, so nothing failed anywhere.
 *
 * These checks are the shape of the handshake, not just its return codes:
 * WHAT is declared, and what each preset is reported AS.
 */
#include <dirent.h>
#include <dlfcn.h>
#include <string.h>
#include "harness.h"

/* ---- what the plugin declared to us ------------------------------------- */
static int   nFiletype, nLocation, sawFactoryFlag, sawUserFlag;
static char  gExt[64], gDir[1024];
static uint32_t gKind;

static bool on_filetype(const clap_preset_discovery_indexer_t* ix,
                        const clap_preset_discovery_filetype_t* ft){
  (void)ix; nFiletype++;
  if (ft->file_extension) snprintf(gExt, sizeof gExt, "%s", ft->file_extension);
  return true;
}
static bool on_location(const clap_preset_discovery_indexer_t* ix,
                        const clap_preset_discovery_location_t* loc){
  (void)ix; nLocation++;
  gKind = loc->kind;
  if (loc->flags & CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT) sawFactoryFlag++;
  if (loc->flags & CLAP_PRESET_DISCOVERY_IS_USER_CONTENT)    sawUserFlag++;
  /* Crawl whichever folder actually holds files -- the installer puts the
     eight in exactly one of them, and clears the other. */
  if (loc->location){
    DIR* probe = opendir(loc->location);
    if (probe){
      struct dirent* e; int found = 0;
      while ((e = readdir(probe))) if (e->d_name[0] != '.') { found = 1; break; }
      closedir(probe);
      if (found && !gDir[0]) snprintf(gDir, sizeof gDir, "%s", loc->location);
    }
  }
  return true;
}
static bool on_soundpack(const clap_preset_discovery_indexer_t* ix,
                         const clap_preset_discovery_soundpack_t* sp){
  (void)ix; (void)sp; return true;
}
static const void* on_ext(const clap_preset_discovery_indexer_t* ix, const char* id){
  (void)ix; (void)id; return NULL;
}

/* ---- what the plugin said about one preset file ------------------------- */
static int  nBegin, keyWasNull, keyWasEmpty, nPluginId, sawName;
static char gPluginId[128], gName[128];

static void rx_error(const struct clap_preset_discovery_metadata_receiver* r,
                     int32_t e, const char* m){ (void)r; (void)e; (void)m; }
static bool rx_begin(const struct clap_preset_discovery_metadata_receiver* r,
                     const char* name, const char* load_key){
  (void)r; nBegin++;
  if (!load_key) keyWasNull++;
  else if (load_key[0] == 0) keyWasEmpty++;
  if (name && name[0]){ sawName++; snprintf(gName, sizeof gName, "%s", name); }
  return true;
}
static void rx_plugin_id(const struct clap_preset_discovery_metadata_receiver* r,
                         const clap_universal_plugin_id_t* id){
  (void)r; nPluginId++;
  if (id && id->id) snprintf(gPluginId, sizeof gPluginId, "%s", id->id);
}
static void rx_soundpack(const struct clap_preset_discovery_metadata_receiver* r,
                         const char* s){ (void)r; (void)s; }
static void rx_flags(const struct clap_preset_discovery_metadata_receiver* r,
                     uint32_t f){ (void)r; (void)f; }
static void rx_creator(const struct clap_preset_discovery_metadata_receiver* r,
                       const char* c){ (void)r; (void)c; }
static void rx_desc(const struct clap_preset_discovery_metadata_receiver* r,
                    const char* d){ (void)r; (void)d; }
static void rx_times(const struct clap_preset_discovery_metadata_receiver* r,
                     clap_timestamp a, clap_timestamp b){ (void)r; (void)a; (void)b; }
static void rx_feature(const struct clap_preset_discovery_metadata_receiver* r,
                       const char* f){ (void)r; (void)f; }
static void rx_extra(const struct clap_preset_discovery_metadata_receiver* r,
                     const char* k, const char* v){ (void)r; (void)k; (void)v; }

int main(int argc, char** argv){
  (void)argc;
  const char* bin = argv[1];

  void* h = dlopen(bin, RTLD_NOW | RTLD_LOCAL);
  hz_checkf(h != NULL, "the bundle loads", "%s", h ? "" : dlerror());
  if (!h) return hz_report();

  const clap_plugin_entry_t* entry =
      (const clap_plugin_entry_t*)dlsym(h, "clap_entry");
  if (entry && entry->init) entry->init(bin);

  const clap_preset_discovery_factory_t* f = entry
    ? (const clap_preset_discovery_factory_t*)
        entry->get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID) : NULL;
  hz_checkf(f != NULL, "the preset-discovery factory is offered", "");
  if (!f) return hz_report();

  const uint32_t n = f->count(f);
  hz_checkf(n == 1, "exactly one provider", "%u", n);

  const clap_preset_discovery_provider_descriptor_t* d = f->get_descriptor(f, 0);
  hz_checkf(d && d->id && d->id[0], "the provider has an id",
            "%s", d && d->id ? d->id : "(none)");

  clap_preset_discovery_indexer_t ix;
  memset(&ix, 0, sizeof ix);
  const clap_version_t v = CLAP_VERSION_INIT;
  ix.clap_version = v;
  ix.name = "discover"; ix.vendor = "t"; ix.url = ""; ix.version = "1";
  ix.declare_filetype = on_filetype;
  ix.declare_location = on_location;
  ix.declare_soundpack = on_soundpack;
  ix.get_extension = on_ext;

  const clap_preset_discovery_provider_t* p = f->create(f, &ix, d->id);
  hz_checkf(p != NULL, "the provider is created", "");
  if (!p) return hz_report();

  const bool inited = p->init(p);
  hz_checkf(inited, "init() succeeds", "");
  hz_checkf(nFiletype >= 1 && gExt[0], "a filetype is declared", "\"%s\"", gExt);
  /* Two, unconditionally, the way u-he does it: a factory folder and the
     user's own. Declaring only the one we could see files in made the
     declaration depend on a filesystem check succeeding inside the host's scan
     process, and returned false -- a failed provider -- when it did not. */
  hz_checkf(nLocation == 2, "both folders are declared, seen or not",
            "%d location(s)", nLocation);
  hz_checkf(sawFactoryFlag && sawUserFlag,
            "one marked factory content, one marked user content",
            "factory %d, user %d", sawFactoryFlag, sawUserFlag);
  hz_checkf(gKind == CLAP_PRESET_DISCOVERY_LOCATION_FILE,
            "and it is a folder on disk, not the binary", "kind %u", gKind);

  /* Crawl it the way a host does, and ask about one real preset. */
  char file[2048]; file[0] = 0;
  DIR* dir = opendir(gDir);
  if (dir){
    struct dirent* e;
    const size_t el = strlen(gExt);
    while ((e = readdir(dir))){
      const size_t nl = strlen(e->d_name);
      if (nl < el + 2 || e->d_name[nl-el-1] != '.') continue;
      if (strcasecmp(e->d_name + nl - el, gExt) != 0) continue;
      snprintf(file, sizeof file, "%s/%s", gDir, e->d_name);
      break;
    }
    closedir(dir);
  }
  hz_checkf(file[0] != 0, "the declared folder holds presets to find",
            "%s", gDir);
  if (!file[0]) return hz_report();

  clap_preset_discovery_metadata_receiver_t rx;
  memset(&rx, 0, sizeof rx);
  rx.on_error = rx_error;             rx.begin_preset = rx_begin;
  rx.add_plugin_id = rx_plugin_id;    rx.set_soundpack_id = rx_soundpack;
  rx.set_flags = rx_flags;            rx.add_creator = rx_creator;
  rx.set_description = rx_desc;       rx.set_timestamps = rx_times;
  rx.add_feature = rx_feature;        rx.add_extra_info = rx_extra;

  const bool got = p->get_metadata(p, CLAP_PRESET_DISCOVERY_LOCATION_FILE, file, &rx);
  hz_checkf(got && nBegin == 1, "a preset file reports exactly one preset",
            "%d begin_preset call(s)", nBegin);
  hz_checkf(sawName == 1, "with a name", "\"%s\"", gName);

  /* The one that mattered. */
  hz_checkf(keyWasNull == 1 && keyWasEmpty == 0,
            "and a NULL load key, because the file IS the preset",
            keyWasEmpty ? "EMPTY STRING -- Bitwig will not index this"
                        : (keyWasNull ? "NULL" : "a non-empty key"));

  hz_checkf(nPluginId == 1 && strcmp(gPluginId, "llc.dawnchorus.swell") == 0,
            "and the plugin id the host will match against",
            "\"%s\"", gPluginId);

  /* A file that is not ours must be declined, not half-reported. */
  nBegin = 0;
  const bool bogus = p->get_metadata(p, CLAP_PRESET_DISCOVERY_LOCATION_FILE,
                                     "/nonexistent/nope.swell", &rx);
  hz_checkf(!bogus && nBegin == 0, "a file that is not there is declined quietly",
            "returned %s, %d preset(s)", bogus ? "true" : "false", nBegin);

  if (p->destroy) p->destroy(p);
  return hz_report();
}

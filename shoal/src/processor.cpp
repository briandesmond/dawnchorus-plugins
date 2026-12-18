#include "plugin.h"
#include "seabed/mkdirs.h"
#include "seabed/window.h"
#include "presets.h"
#include "entry.h"
#include <dlfcn.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <new>

using namespace Shoal;

namespace {

// A build stamp, so a loaded bundle can say when it was made.
const char* const BUILD_STAMP = __DATE__ " " __TIME__;

const char* const FEATURES[] = {
  // The same pair Swell declares, and deliberately not DRUM_MACHINE: that
  // feature reads as an instrument, and Shoal makes no audio. What it is, is a
  // note effect that happens to generate rather than transform.
  CLAP_PLUGIN_FEATURE_NOTE_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr
};

const clap_plugin_descriptor PLUGIN_DESCRIPTOR = {
  CLAP_VERSION_INIT,
  // Every saved project finds the plugin by this id, so it never moves. Moved
  // ONCE, before the first sale, from com.shoal.clap to a domain that is
  // actually ours (2026-12-04).
  "llc.dawnchorus.shoal",
  "Shoal",
  "Dawn Chorus",
  "https://dawnchorus.llc/shoal",
  "https://dawnchorus.llc/shoal/manual",
  "https://dawnchorus.llc/shoal/support",
  DC_VERSION,  // from VERSION, via CMakeLists.txt
  "Euclidean drum generator: eight lanes, one note each, on a shared clock.",
  FEATURES
};

ShoalPlugin* self(const clap_plugin* p) {
  return static_cast<ShoalPlugin*>(p->plugin_data);
}

// --- params ------------------------------------------------------------------
uint32_t params_count(const clap_plugin*) { return ParameterManager::getCount(); }

bool params_get_info(const clap_plugin*, uint32_t index, clap_param_info_t* info) {
  if (index >= ParameterManager::getCount()) return false;
  const ParamInfo& p = ParameterManager::getInfo(index);
  memset(info, 0, sizeof *info);
  info->id = stableId(index);
  // Appearance is a view setting. A host offering an automation lane for the
  // colour scheme is worse than not offering one, so it is the single
  // parameter here that is not automatable.
  //
  // It is also READ-ONLY to the host. It is your choice, kept outside any
  // project (see userprefs.h), so the window is the one place to change it. A
  // host that could set it would be setting something no saved state carries,
  // and clap-validator rightly fails a parameter that does not survive a save
  // and reload.
  const bool appearance = (index == globalId(Global::APPEARANCE));
  // Modulatable too (2026-12-16), as in Swell: the engine already takes the
  // host's modulation offsets, and without the flag Bitwig will not let a
  // modulator reach Shoal at all.
  info->flags = (appearance ? CLAP_PARAM_IS_READONLY
                            : (CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE))
              | (p.isStepped ? CLAP_PARAM_IS_STEPPED : 0);
  // A lane's Note is a kit mapping, set by hand or by the MIDI Preset menu, not
  // a performance move: a bumped encoder or a stray automation lane would
  // re-map a drum mid-song. Still a parameter, still saved; a host can still
  // show and set it, it just does not offer to automate it.
  if (index >= GLOBAL_COUNT &&
      (index - GLOBAL_COUNT) % LANE_PARAMS == static_cast<uint32_t>(LaneParam::NOTE))
    info->flags &= ~(CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE);
  // And hidden: the light theme was removed (2026-12-09), so the window is
  // always dark. The parameter stays so ids and saved preferences hold.
  if (appearance) info->flags |= CLAP_PARAM_IS_HIDDEN;
  // Realign is retired: still listed, so its id and every id after it stay
  // put and old projects load, but hidden, because it no longer does anything.
  if (index == globalId(Global::REALIGN))
    info->flags = CLAP_PARAM_IS_HIDDEN | CLAP_PARAM_IS_STEPPED;
  // Bypass is the host's bypass too: a host with its own bypass button drives
  // this one, so what you play passes through either way.
  if (index == globalId(Global::BYPASS)) info->flags |= CLAP_PARAM_IS_BYPASS;
  // Randomize's walk: saved with the project, written only by the page.
  if (index == globalId(Global::RAND_SEED) || index == globalId(Global::RAND_COUNT) ||
      index == globalId(Global::RAND_INCLUDE))
    info->flags = CLAP_PARAM_IS_HIDDEN | CLAP_PARAM_IS_STEPPED;
  info->min_value = p.minValue;
  info->max_value = p.maxValue;
  info->default_value = p.defaultValue;
  snprintf(info->name, sizeof info->name, "%s", p.name);
  snprintf(info->module, sizeof info->module, "%s", p.moduleName);
  return true;
}

bool params_get_value(const clap_plugin* plugin, clap_id id, double* out) {
  id = indexOf(id);
  if (id >= ParameterManager::getCount()) return false;
  *out = self(plugin)->paramValue(id);
  return true;
}

bool params_value_to_text(const clap_plugin*, clap_id id, double v,
                          char* out, uint32_t size) {
  id = indexOf(id);
  if (id >= ParameterManager::getCount()) return false;
  ParameterManager::valueToString(id, v, out, size);
  return true;
}

bool params_text_to_value(const clap_plugin*, clap_id id, const char* text, double* out) {
  id = indexOf(id);
  if (id >= ParameterManager::getCount()) return false;
  return ParameterManager::stringToValue(id, text, *out);
}

void params_flush(const clap_plugin* plugin, const clap_input_events_t* in,
                  const clap_output_events_t* out) {
  // The outgoing half matters as much as the incoming: an edit made in the
  // window while the transport is stopped reaches the host only through here.
  self(plugin)->flush(in, out);
}

const clap_plugin_params_t PARAMS_EXT = {
  params_count, params_get_info, params_get_value,
  params_value_to_text, params_text_to_value, params_flush
};

// --- state -------------------------------------------------------------------
bool state_save(const clap_plugin* p, const clap_ostream* s) { return self(p)->stateSave(s); }
bool state_load(const clap_plugin* p, const clap_istream* s) { return self(p)->stateLoad(s); }
const clap_plugin_state_t STATE_EXT = { state_save, state_load };

// --- ports -------------------------------------------------------------------
// ONE PORT IN EACH DIRECTION, and the input is the interesting half.
//
// Shoal generates: a lane's pitch is a parameter, not something you play in,
// so the first version declared zero note inputs -- which is honest and made
// the plugin INVISIBLE IN BITWIG. Bitwig placed it as neither a note effect
// (which must sit in a note chain, so it needs an input to receive from) nor
// an instrument (which must make audio, and this makes none), and quietly
// indexed the file with no metadata at all: the path appeared in
// clap-metadata-13 with no id and no name beside it.
//
// The input is declared and currently ignored. That is not a lie about what
// the plugin does -- it is a device in a note chain that passes nothing
// through -- and it is the shape Swell already proved works in this host.
uint32_t note_ports_count(const clap_plugin*, bool) { return 1; }

bool note_ports_get(const clap_plugin*, uint32_t index, bool is_input,
                    clap_note_port_info_t* info) {
  if (index != 0) return false;
  memset(info, 0, sizeof *info);
  info->id = 0;
  info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
  info->preferred_dialect  = CLAP_NOTE_DIALECT_CLAP;
  snprintf(info->name, sizeof info->name, "%s", is_input ? "In" : "Lanes");
  return true;
}
const clap_plugin_note_ports_t NOTE_PORTS_EXT = { note_ports_count, note_ports_get };

uint32_t audio_ports_count(const clap_plugin*, bool) { return 0; }
bool audio_ports_get(const clap_plugin*, uint32_t, bool, clap_audio_port_info_t*) { return false; }
const clap_plugin_audio_ports_t AUDIO_PORTS_EXT = { audio_ports_count, audio_ports_get };

// --- note names --------------------------------------------------------------
// The extension Swell declined for having "nothing fixed-pitch to name". Shoal
// is exactly the case it exists for: the host's editor shows "Kick" instead of
// C1, and the names follow the Note parameters as they are moved.
uint32_t note_name_count(const clap_plugin*) { return LANES; }

bool note_name_get(const clap_plugin* plugin, uint32_t index, clap_note_name_t* nn) {
  if (index >= LANES) return false;
  memset(nn, 0, sizeof *nn);
  const int lane = static_cast<int>(index);
  const auto key = static_cast<int16_t>(self(plugin)->paramValue(laneParamId(lane, LaneParam::NOTE)));
  // Two lanes on one note is legal; naming the same key twice is not (Bitwig:
  // "Plugin defined twice the same note name"). The lowest lane names it.
  for (int L = 0; L < lane; L++)
    if (static_cast<int16_t>(self(plugin)->paramValue(laneParamId(L, LaneParam::NOTE))) == key) return false;
  nn->port = 0;
  nn->channel = -1;
  nn->key = key;
  snprintf(nn->name, sizeof nn->name, "%s",
           ParameterManager::getInfo(laneParamId(lane, LaneParam::NOTE)).moduleName);
  return true;
}
const clap_plugin_note_name_t NOTE_NAME_EXT = { note_name_count, note_name_get };

// --- gui ---------------------------------------------------------------------
bool gui_is_api_supported(const clap_plugin*, const char* api, bool floating) {
  return !floating && strcmp(api, CLAP_WINDOW_API_COCOA) == 0;
}
bool gui_get_preferred_api(const clap_plugin*, const char** api, bool* floating) {
  *api = CLAP_WINDOW_API_COCOA; *floating = false; return true;
}
bool gui_create(const clap_plugin* p, const char* api, bool floating) {
  if (floating || strcmp(api, CLAP_WINDOW_API_COCOA) != 0) return false;
  return self(p)->guiCreate();
}
void gui_destroy(const clap_plugin* p) { self(p)->guiDestroy(); }
bool gui_set_scale(const clap_plugin*, double) { return false; }
bool gui_get_size(const clap_plugin* p, uint32_t* w, uint32_t* h) {
  self(p)->guiGetSize(w, h); return true;
}
bool gui_can_resize(const clap_plugin*) { return true; }
bool gui_get_resize_hints(const clap_plugin*, clap_gui_resize_hints_t* h) {
  h->can_resize_horizontally = true;
  h->can_resize_vertically = true;
  h->preserve_aspect_ratio = true;
  h->aspect_ratio_width = gui::WIDTH;
  h->aspect_ratio_height = gui::HEIGHT;
  return true;
}
bool gui_adjust_size(const clap_plugin*, uint32_t* w, uint32_t* h) {
  // The floor, the ceiling and the aspect lock are all seabed's, so both
  // products answer "how big can I be" the same way.
  seabed::adjustToDesign(gui::WIDTH, gui::HEIGHT, w, h);
  return true;
}
bool gui_set_size(const clap_plugin* p, uint32_t w, uint32_t h) {
  self(p)->guiSetSize(w, h); return true;
}
bool gui_set_parent(const clap_plugin* p, const clap_window_t* win) {
  return win && self(p)->guiSetParent(win->cocoa);
}
bool gui_set_transient(const clap_plugin*, const clap_window_t*) { return false; }
void gui_suggest_title(const clap_plugin*, const char*) {}
bool gui_show(const clap_plugin* p) { self(p)->guiShow(); return true; }
bool gui_hide(const clap_plugin* p) { self(p)->guiHide(); return true; }

const clap_plugin_gui_t GUI_EXT = {
  gui_is_api_supported, gui_get_preferred_api, gui_create, gui_destroy,
  gui_set_scale, gui_get_size, gui_can_resize, gui_get_resize_hints,
  gui_adjust_size, gui_set_size, gui_set_parent, gui_set_transient,
  gui_suggest_title, gui_show, gui_hide
};

// --- lifecycle ---------------------------------------------------------------
bool plugin_init(const clap_plugin* p) { return self(p)->init(); }
void plugin_destroy(const clap_plugin* p) { self(p)->guiRelease(); delete self(p); delete p; }
bool plugin_activate(const clap_plugin* p, double sr, uint32_t, uint32_t) {
  self(p)->activate(sr); return true;
}
void plugin_deactivate(const clap_plugin* p) { self(p)->deactivate(); }
bool plugin_start_processing(const clap_plugin*) { return true; }
void plugin_stop_processing(const clap_plugin*) {}
void plugin_reset(const clap_plugin* p) { self(p)->reset(); }
clap_process_status plugin_process(const clap_plugin* p, const clap_process* proc) {
  return self(p)->process(proc);
}
/* What the HOST is doing to a control -- automating it, or mapping it to
   hardware. The plugin is told so the interface can say so; nothing here
   changes what is played. */
void param_indication_mapping(const clap_plugin*, clap_id, bool,
                              const clap_color_t*, const char*, const char*) {}
void param_indication_automation(const clap_plugin* plugin, clap_id param_id,
                                 uint32_t automation_state, const clap_color_t*) {
  if (auto* p = self(plugin)) p->uiParamIndication(indexOf(param_id), automation_state);
}
const clap_plugin_param_indication_t PARAM_INDICATION_EXT = {
  param_indication_mapping, param_indication_automation
};

/* Zero, and said out loud. A host that is not told assumes nothing and cannot
   compensate; saying zero is information, not a formality. */
uint32_t latency_get(const clap_plugin*) { return 0; }
const clap_plugin_latency_t LATENCY_EXT = { latency_get };

/* Whether this is a live pass or an offline bounce. Shoal renders identically
   either way -- every decision is a pure function of song position -- so there
   is nothing to switch, and saying so is the point: the host stops guessing. */
bool render_has_hard_realtime(const clap_plugin*) { return false; }
bool render_set(const clap_plugin*, clap_plugin_render_mode) { return true; }
const clap_plugin_render_t RENDER_EXT = { render_has_hard_realtime, render_set };

// --- voice-info, remote-controls, state-context, context-menu ---------------

bool voice_info_get(const clap_plugin* plugin, clap_voice_info_t* info) {
  auto* p = self(plugin);
  return p && p->voiceInfoGet(info);
}
const clap_plugin_voice_info_t VOICE_INFO_EXT = { voice_info_get };

uint32_t remote_count(const clap_plugin* plugin) {
  auto* p = self(plugin);
  return p ? p->remoteControlsCount() : 0;
}
bool remote_get(const clap_plugin* plugin, uint32_t index,
                clap_remote_controls_page_t* page) {
  auto* p = self(plugin);
  return p && p->remoteControlsGet(index, page);
}
const clap_plugin_remote_controls_t REMOTE_CONTROLS_EXT = { remote_count, remote_get };

bool state_ctx_save(const clap_plugin* plugin, const clap_ostream* stream,
                    uint32_t context_type) {
  auto* p = self(plugin);
  return p && p->stateSaveContext(stream, context_type);
}
bool state_ctx_load(const clap_plugin* plugin, const clap_istream* stream,
                    uint32_t context_type) {
  auto* p = self(plugin);
  return p && p->stateLoadContext(stream, context_type);
}
const clap_plugin_state_context_t STATE_CONTEXT_EXT = { state_ctx_save, state_ctx_load };

bool context_menu_populate(const clap_plugin* plugin,
                           const clap_context_menu_target_t* target,
                           const clap_context_menu_builder_t* builder) {
  auto* p = self(plugin);
  return p && p->contextMenuPopulate(target, builder);
}
bool context_menu_perform(const clap_plugin* plugin,
                          const clap_context_menu_target_t* target,
                          clap_id action_id) {
  auto* p = self(plugin);
  return p && p->contextMenuPerform(target, action_id);
}
const clap_plugin_context_menu_t CONTEXT_MENU_EXT = {
  context_menu_populate, context_menu_perform
};

static bool preset_load_from_location(const clap_plugin* plugin, uint32_t location_kind,
                                      const char* location, const char* load_key) {
  auto* p = self(plugin);
  if (!p) return false;
  if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE)   return p->loadPresetFile(location);
  if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN) return p->loadPresetByKey(load_key);
  return false;
}
static const clap_plugin_preset_load_t PRESET_LOAD_EXT = { preset_load_from_location };

const void* plugin_get_extension(const clap_plugin*, const char* id) {
  if (strcmp(id, CLAP_EXT_VOICE_INFO) == 0)  return &VOICE_INFO_EXT;
  if (strcmp(id, CLAP_EXT_STATE_CONTEXT) == 0) return &STATE_CONTEXT_EXT;
  if (strcmp(id, CLAP_EXT_REMOTE_CONTROLS) == 0 ||
      strcmp(id, CLAP_EXT_REMOTE_CONTROLS_COMPAT) == 0) return &REMOTE_CONTROLS_EXT;
  if (strcmp(id, CLAP_EXT_CONTEXT_MENU) == 0 ||
      strcmp(id, CLAP_EXT_CONTEXT_MENU_COMPAT) == 0)     return &CONTEXT_MENU_EXT;
  // Both spellings for anything with a draft id: hosts still ask by the old
  // name, and answering only the new one looks like no support at all.
  if (strcmp(id, CLAP_EXT_PARAM_INDICATION) == 0 ||
      strcmp(id, CLAP_EXT_PARAM_INDICATION_COMPAT) == 0) return &PARAM_INDICATION_EXT;
  if (strcmp(id, CLAP_EXT_LATENCY) == 0)    return &LATENCY_EXT;
  if (strcmp(id, CLAP_EXT_RENDER) == 0)     return &RENDER_EXT;
  if (strcmp(id, CLAP_EXT_PARAMS) == 0)     return &PARAMS_EXT;
  if (strcmp(id, CLAP_EXT_STATE) == 0)      return &STATE_EXT;
  if (strcmp(id, CLAP_EXT_NOTE_PORTS) == 0) return &NOTE_PORTS_EXT;
  if (strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0)return &AUDIO_PORTS_EXT;
  if (strcmp(id, CLAP_EXT_NOTE_NAME) == 0)  return &NOTE_NAME_EXT;
  if (strcmp(id, CLAP_EXT_GUI) == 0)        return &GUI_EXT;
  if (strcmp(id, CLAP_EXT_PRESET_LOAD) == 0 ||
      strcmp(id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0)      return &PRESET_LOAD_EXT;
  return nullptr;
}
void plugin_on_main_thread(const clap_plugin*) {}

const clap_plugin* create_plugin(const clap_host* host) {
  auto* impl = new (std::nothrow) ShoalPlugin(host);
  if (!impl) return nullptr;
  auto* p = new (std::nothrow) clap_plugin{};
  if (!p) { delete impl; return nullptr; }
  p->desc = &PLUGIN_DESCRIPTOR;
  p->plugin_data = impl;
  p->init = plugin_init;
  p->destroy = plugin_destroy;
  p->activate = plugin_activate;
  p->deactivate = plugin_deactivate;
  p->start_processing = plugin_start_processing;
  p->stop_processing = plugin_stop_processing;
  p->reset = plugin_reset;
  p->process = plugin_process;
  p->get_extension = plugin_get_extension;
  p->on_main_thread = plugin_on_main_thread;
  return p;
}

uint32_t factory_count(const clap_plugin_factory*) { return 1; }
const clap_plugin_descriptor* factory_descriptor(const clap_plugin_factory*, uint32_t i) {
  return i == 0 ? &PLUGIN_DESCRIPTOR : nullptr;
}
const clap_plugin* factory_create(const clap_plugin_factory*, const clap_host* host,
                                  const char* id) {
  if (!host || !id || strcmp(id, PLUGIN_DESCRIPTOR.id) != 0) return nullptr;
  return create_plugin(host);
}
const clap_plugin_factory PLUGIN_FACTORY = {
  factory_count, factory_descriptor, factory_create
};

bool entry_init(const char*) { return BUILD_STAMP != nullptr; }
void entry_deinit() {}

// ---------------------------------------------------------------------------
// Preset discovery. Ported from Swell, lessons included: files are the
// mechanism, two fixed locations, and begin_preset gets a NULL load_key for a
// file that holds one preset -- "" is a key, and the same key for every file,
// and Bitwig indexes none of them.
// ---------------------------------------------------------------------------
static const clap_universal_plugin_id_t PRESET_PLUGIN_ID = { "clap", "llc.dawnchorus.shoal" };
static const clap_preset_discovery_provider_descriptor_t PRESET_PROVIDER_DESC = {
  CLAP_VERSION_INIT, "llc.dawnchorus.presets.shoal", "Shoal factory presets", "Shoal"
};

static const char* preset_dir_factory() {
  static char dir[1024];
  if (dir[0]) return dir;
  Dl_info info;
  if (dladdr(reinterpret_cast<const void*>(&preset_dir_factory), &info) == 0 || !info.dli_fname) return nullptr;
  char buf[1024];
  snprintf(buf, sizeof buf, "%s", info.dli_fname);
  char* macos = strrchr(buf, '/'); if (!macos) return nullptr; *macos = 0;      // strip the binary
  char* contents = strrchr(buf, '/'); if (!contents) return nullptr; *contents = 0;  // strip MacOS
  snprintf(dir, sizeof dir, "%s/Resources/Presets", buf);
  return dir;
}
static const char* preset_dir_user() {
  static char dir[1024];
  if (!dir[0]) {
    const char* home = getenv("HOME");
    if (!home) return nullptr;
    snprintf(dir, sizeof dir, "%s/Library/Audio/Presets/Shoal", home);
    seabed::makeDirs(dir);   // a declared location must exist, or a crawl fails
  }
  return dir;
}

static bool preset_provider_init(const clap_preset_discovery_provider* provider) {
  const auto* indexer = static_cast<const clap_preset_discovery_indexer_t*>(provider ? provider->provider_data : nullptr);
  if (!indexer || !indexer->declare_location) return false;
  if (indexer->declare_filetype) {
    clap_preset_discovery_filetype_t ft; memset(&ft, 0, sizeof ft);
    ft.name = "Shoal preset"; ft.description = "A Shoal sequence"; ft.file_extension = Presets::fileExtension();
    indexer->declare_filetype(indexer, &ft);
  }
  auto declare = [&](const char* path, uint32_t flags, const char* name) {
    if (!path) return false;
    clap_preset_discovery_location_t loc; memset(&loc, 0, sizeof loc);
    loc.flags = flags; loc.name = name; loc.kind = CLAP_PRESET_DISCOVERY_LOCATION_FILE; loc.location = path;
    return indexer->declare_location(indexer, &loc);
  };
  bool any = declare(preset_dir_factory(), CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Shoal Factory");
  any = declare(preset_dir_user(), CLAP_PRESET_DISCOVERY_IS_USER_CONTENT, "Shoal User") || any;
  return any;
}

static void describe(const clap_preset_discovery_metadata_receiver_t* r, const char* desc) {
  if (r->add_plugin_id)   r->add_plugin_id(r, &PRESET_PLUGIN_ID);
  if (r->set_flags)       r->set_flags(r, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
  if (r->set_description) r->set_description(r, desc);
  if (r->add_creator)     r->add_creator(r, "Shoal");
  if (r->add_feature) {   // the same features the plugin declares, so a preset shows in the same filters
    r->add_feature(r, CLAP_PLUGIN_FEATURE_NOTE_EFFECT);
    r->add_feature(r, CLAP_PLUGIN_FEATURE_UTILITY);
  }
}

static bool preset_provider_get_metadata(const clap_preset_discovery_provider*, uint32_t location_kind,
                                         const char* location,
                                         const clap_preset_discovery_metadata_receiver_t* receiver) {
  if (!receiver) return false;
  if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE) {
    if (!location) return false;
    char name[128], desc[256];
    if (!Presets::readFile(location, name, sizeof name, desc, sizeof desc, nullptr, 0)) return false;
    if (!receiver->begin_preset(receiver, name, nullptr)) return true;   // NULL: the location IS the preset
    describe(receiver, desc);
    return true;
  }
  if (location_kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN) return false;
  for (uint32_t i = 0; i < Presets::count(); i++) {
    if (!receiver->begin_preset(receiver, Presets::name(i), Presets::key(i))) return true;
    describe(receiver, Presets::description(i));
  }
  return true;
}
static const void* preset_provider_get_extension(const clap_preset_discovery_provider*, const char*) { return nullptr; }

static uint32_t preset_factory_count(const clap_preset_discovery_factory*) { return 1; }
static const clap_preset_discovery_provider_descriptor_t*
preset_factory_get_descriptor(const clap_preset_discovery_factory*, uint32_t index) {
  return index == 0 ? &PRESET_PROVIDER_DESC : nullptr;
}
static const clap_preset_discovery_provider_t*
preset_factory_create(const clap_preset_discovery_factory*, const clap_preset_discovery_indexer_t* indexer,
                      const char* provider_id) {
  if (!indexer || !provider_id || strcmp(provider_id, PRESET_PROVIDER_DESC.id) != 0) return nullptr;
  auto* p = new (std::nothrow) clap_preset_discovery_provider_t;
  if (!p) return nullptr;
  p->desc = &PRESET_PROVIDER_DESC;
  p->provider_data = const_cast<clap_preset_discovery_indexer_t*>(indexer);
  p->init = preset_provider_init;
  p->destroy = [](const clap_preset_discovery_provider* self) { delete self; };
  p->get_metadata = preset_provider_get_metadata;
  p->get_extension = preset_provider_get_extension;
  return p;
}
static const clap_preset_discovery_factory_t PRESET_DISCOVERY_FACTORY = {
  preset_factory_count, preset_factory_get_descriptor, preset_factory_create
};

const void* entry_get_factory(const char* id) {
  if (!id) return nullptr;
  if (strcmp(id, CLAP_PLUGIN_FACTORY_ID) == 0) return &PLUGIN_FACTORY;
  if (strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 ||
      strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0) return &PRESET_DISCOVERY_FACTORY;
  return nullptr;
}

} // namespace

// clap_entry itself is in entry.cpp: the clap-first build links this file into
// a static library shared by every format, and each bundle exports the entry.
namespace Shoal {
bool entryInit(const char* path) { return entry_init(path); }
void entryDeinit() { entry_deinit(); }
const void* entryGetFactory(const char* id) { return entry_get_factory(id); }
}

#include "plugin.h"
#include "entry.h"
#include "seabed/mkdirs.h"
#include "seabed/window.h"
#include "presets.h"
#include "dlog.h"
#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>
#include <dirent.h>
#include <dlfcn.h>
#include <clap/clap.h>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>

namespace Swell {

// Allocated once and never destroyed, on purpose. A host that tears down
// properly empties it through destroy() and entry_deinit(). One that exits
// with an instance still alive would otherwise run ~SwellPlugin from a static
// destructor, and the MTS-ESP client's own static may already have dlclose'd
// libMTS by then: deregistering jumps into an unmapped library and crashes
// the host on quit. Static destruction order across files is unspecified, so
// the only safe order is none.
//
// Main thread only: creating, destroying and tearing down. The audio thread
// finds its instance through plugin_data. It searched this map until
// 2026-12-24, and a search while the main thread added or removed another
// Swell could miss, which made process() fail for that block, or worse.
static auto& g_plugins =
    *new std::map<const clap_plugin*, std::unique_ptr<SwellPlugin>>();

static SwellPlugin* self(const clap_plugin* plugin) {
  return plugin ? static_cast<SwellPlugin*>(plugin->plugin_data) : nullptr;
}

static const char* const PLUGIN_FEATURES[] = {
  CLAP_PLUGIN_FEATURE_NOTE_EFFECT,
  CLAP_PLUGIN_FEATURE_UTILITY,
  nullptr
};

static const clap_plugin_descriptor PLUGIN_DESCRIPTOR = {
  CLAP_VERSION_INIT,
  // The id never changes, whatever the product is called: every saved project
  // finds the plugin by this string, and moving it breaks them silently. The
  // name above the id is the one people read; this one is plumbing.
  // Moved ONCE, before the first sale, from com.swell.clap to a domain that is
  // actually ours (2026-12-04). It does not move again.
  "llc.dawnchorus.swell",
  "Swell",
  "Dawn Chorus",
  "https://dawnchorus.llc/swell",
  "https://dawnchorus.llc/swell/manual",
  "https://dawnchorus.llc/swell/support",
  DC_VERSION,  // from VERSION, via CMakeLists.txt
  "Duophonic note generator: an Anchor voice on Euclidean and clave rhythms, "
  "a Waves voice on classical arpeggio figures, MTS-ESP tuning",
  PLUGIN_FEATURES
};

// --- params ---------------------------------------------------------------

static uint32_t params_count(const clap_plugin* plugin) {
  auto* p = self(plugin);
  return p ? p->getParamCount() : 0;
}

static bool params_get_info(const clap_plugin* plugin, uint32_t index, clap_param_info* info) {
  auto* p = self(plugin);
  return p && p->getParamInfo(index, info);
}

static bool params_get_value(const clap_plugin* plugin, clap_id id, double* value) {
  auto* p = self(plugin);
  return p && p->getParamValue(id, value);
}

static bool params_value_to_text(const clap_plugin* plugin, clap_id id, double value,
                                 char* display, uint32_t size) {
  auto* p = self(plugin);
  return p && p->getParamValueAsString(id, value, display, size);
}

static bool params_text_to_value(const clap_plugin* plugin, clap_id id,
                                 const char* display, double* value) {
  auto* p = self(plugin);
  return p && p->setParamValueFromString(id, display, value);
}

// Called when the plugin is not processing; apply the same param events here.
// Called when the host is NOT processing -- transport stopped, track disabled,
// engine idle. It is the only channel the plugin has at those moments, in both
// directions.
//
// The outgoing half used to be dropped on the floor: `out` was an unnamed
// argument and drainUiEvents ran only from process(). So a knob moved in Seq
// Lab's own window while the engine was quiet told the host nothing -- no value
// change and, more to the point, no gesture. A host that assigns a modulator to
// "the parameter you just touched" cannot see a touch that is never sent.
static void params_flush(const clap_plugin* plugin, const clap_input_events* in,
                         const clap_output_events* out) {
  auto* p = self(plugin);
  if (!p) return;
  if (in) p->handleParamEvents(in);
  p->drainUiEvents(out);
}

static const clap_plugin_params_t PARAMS_EXT = {
  params_count,
  params_get_info,
  params_get_value,
  params_value_to_text,
  params_text_to_value,
  params_flush
};

// --- state ----------------------------------------------------------------

static bool state_save(const clap_plugin* plugin, const clap_ostream* stream) {
  auto* p = self(plugin);
  return p && p->stateSave(stream);
}

static bool state_load(const clap_plugin* plugin, const clap_istream* stream) {
  auto* p = self(plugin);
  return p && p->stateLoad(stream);
}

static const clap_plugin_state_t STATE_EXT = { state_save, state_load };

// --- note ports -----------------------------------------------------------

static uint32_t note_ports_count(const clap_plugin*, bool) {
  return 1;
}

static bool note_ports_get(const clap_plugin*, uint32_t index, bool is_input,
                           clap_note_port_info* info) {
  if (index != 0) return false;

  memset(info, 0, sizeof(*info));
  info->id = 0;
  info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
  info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
  snprintf(info->name, sizeof(info->name), "%s", is_input ? "Note In" : "Note Out");
  return true;
}

static const clap_plugin_note_ports_t NOTE_PORTS_EXT = { note_ports_count, note_ports_get };

// --- audio ports ----------------------------------------------------------
// A note effect has no audio, but hosts scan for the extension; report zero.

static uint32_t audio_ports_count(const clap_plugin*, bool) {
  return 0;
}

static bool audio_ports_get(const clap_plugin*, uint32_t, bool, clap_audio_port_info*) {
  return false;
}

static const clap_plugin_audio_ports_t AUDIO_PORTS_EXT = { audio_ports_count, audio_ports_get };

// --- gui -------------------------------------------------------------------
// Embedded Cocoa only; no floating window.

static bool gui_is_api_supported(const clap_plugin*, const char* api, bool is_floating) {
  return !is_floating && strcmp(api, CLAP_WINDOW_API_COCOA) == 0;
}

static bool gui_get_preferred_api(const clap_plugin*, const char** api, bool* is_floating) {
  *api = CLAP_WINDOW_API_COCOA;
  *is_floating = false;
  return true;
}

static bool gui_create_(const clap_plugin* plugin, const char* api, bool is_floating) {
  if (is_floating || strcmp(api, CLAP_WINDOW_API_COCOA) != 0) return false;
  auto* p = self(plugin);
  return p && p->guiCreate();
}

static void gui_destroy_(const clap_plugin* plugin) {
  if (auto* p = self(plugin)) p->guiDestroy();
}

static bool gui_set_scale(const clap_plugin*, double) { return false; }

static bool gui_get_size(const clap_plugin* plugin, uint32_t* width, uint32_t* height) {
  // The size the window is MEANT to be, which is the one the user left it at
  // -- reporting the design constant redrew the window at 960x520 whenever a
  // host closed and reopened it.
  auto* p = self(plugin);
  *width  = gui::WIDTH;
  *height = p ? p->designHeight() : gui::HEIGHT;
  if (p) p->guiGetSize(width, height);
  return true;
}

static bool gui_can_resize(const clap_plugin*) { return true; }

static bool gui_get_resize_hints(const clap_plugin* plugin,
                                 clap_gui_resize_hints_t* hints) {
  auto* p = self(plugin);
  hints->can_resize_horizontally = true;
  hints->can_resize_vertically   = true;
  hints->preserve_aspect_ratio   = true;
  hints->aspect_ratio_width      = gui::WIDTH;
  // The ratio moves with the layout: a 4x2 picker makes a shorter chassis, and
  // a host holding the old ratio would letterbox it.
  hints->aspect_ratio_height     = p ? p->designHeight() : gui::HEIGHT;
  return true;
}

// Put any requested size onto the 960:520 diagonal, never below 1x.
//
// The scale used to be snapped to a sixteenth as well, so that every 8px gap
// came out a whole number of device pixels at 2x. It did that, but a sixteenth
// of 960 is 60 pixels: the window could only be 960 or 1020 or 1080 wide, so it
// sat still while the mouse moved and then lurched a whole step. Even spacing
// is worth having and a window that does not follow your hand is not, and the
// two are not actually in tension -- the page now rounds --gap and --pad to
// whole device pixels for whatever scale it is handed, which is the same
// guarantee made continuously instead of at sixteen fixed sizes.
//
// The scale comes from the request alone (seabed explains why): following
// whichever edge moved furthest from the current size made a corner drag
// alternate between two sizes on every mouse event.
static bool gui_adjust_size(const clap_plugin* plugin, uint32_t* w, uint32_t* h) {
  // The floor, the ceiling and the aspect lock are all seabed's, so both
  // products answer "how big can I be" the same way.
  uint32_t dh = gui::HEIGHT;
  if (auto* p = self(plugin)) dh = p->designHeight();
  seabed::adjustToDesign(gui::WIDTH, dh, w, h);
  return true;
}

// 960x520 is the size the interface is drawn for, and adjust_size still tells
// any host that asks not to go below it. But refusing a smaller size outright
// only worked on hosts that ask first: the ones that do not resized their
// window anyway and left the interface clipped against the edge. Taking the
// size and letting the page scale into it is the better failure.
static bool gui_set_size(const clap_plugin* plugin, uint32_t w, uint32_t h) {
  if (w == 0 || h == 0) return false;
  auto* p = self(plugin);
  if (!p) return false;
  p->guiSetSize(w, h);
  return true;
}

static bool gui_set_parent(const clap_plugin* plugin, const clap_window_t* window) {
  if (window == nullptr || strcmp(window->api, CLAP_WINDOW_API_COCOA) != 0) return false;
  auto* p = self(plugin);
  return p && p->guiSetParent(window->cocoa);
}

static bool gui_set_transient(const clap_plugin*, const clap_window_t*) { return false; }
static void gui_suggest_title(const clap_plugin*, const char*) {}

static bool gui_show(const clap_plugin* plugin) {
  auto* p = self(plugin);
  if (!p || !p->guiIsCreated()) return false;
  p->guiShow();
  return true;
}

static bool gui_hide(const clap_plugin* plugin) {
  auto* p = self(plugin);
  if (!p || !p->guiIsCreated()) return false;
  p->guiHide();
  return true;
}

static const clap_plugin_gui_t GUI_EXT = {
  gui_is_api_supported, gui_get_preferred_api, gui_create_, gui_destroy_,
  gui_set_scale, gui_get_size, gui_can_resize, gui_get_resize_hints,
  gui_adjust_size, gui_set_size, gui_set_parent, gui_set_transient,
  gui_suggest_title, gui_show, gui_hide
};

// --- plugin ---------------------------------------------------------------

static bool plugin_init(const clap_plugin* plugin) {
  auto* p = self(plugin);
  return p && p->init();
}

static void plugin_destroy(const clap_plugin* plugin) {
  g_plugins.erase(plugin);
}

static bool plugin_activate(const clap_plugin* plugin, double sample_rate,
                            uint32_t min_frames, uint32_t max_frames) {
  auto* p = self(plugin);
  return p && p->activate(sample_rate, min_frames, max_frames);
}

static void plugin_deactivate(const clap_plugin* plugin) {
  if (auto* p = self(plugin)) p->deactivate();
}

static bool plugin_start_processing(const clap_plugin*) { return true; }
static void plugin_stop_processing(const clap_plugin*) {}
static void plugin_reset(const clap_plugin* plugin) {
  if (auto* p = self(plugin)) p->getArpeggiatorChordState().allNotesOff();
}

static clap_process_status plugin_process(const clap_plugin* plugin, const clap_process* process) {
  auto* p = self(plugin);
  return p ? p->process(process) : CLAP_PROCESS_ERROR;
}

// --- voice info -------------------------------------------------------------

static bool voice_info_get(const clap_plugin* plugin, clap_voice_info_t* info) {
  auto* p = self(plugin);
  return p && p->voiceInfoGet(info);
}
static const clap_plugin_voice_info_t VOICE_INFO_EXT = { voice_info_get };

// --- remote controls, parameter indication, state context -------------------

static uint32_t remote_count(const clap_plugin* plugin) {
  auto* p = self(plugin);
  return p ? p->remoteControlsCount() : 0;
}
static bool remote_get(const clap_plugin* plugin, uint32_t index,
                       clap_remote_controls_page_t* page) {
  auto* p = self(plugin);
  return p && p->remoteControlsGet(index, page);
}
static const clap_plugin_remote_controls_t REMOTE_CONTROLS_EXT = {
  remote_count, remote_get
};

static void indication_set_mapping(const clap_plugin* plugin, clap_id id,
                                   bool has_mapping, const clap_color_t*,
                                   const char*, const char*) {
  auto* p = self(plugin);
  if (p) p->setParamMapping(id, has_mapping);
}
static void indication_set_automation(const clap_plugin* plugin, clap_id id,
                                      uint32_t state, const clap_color_t*) {
  auto* p = self(plugin);
  if (p) p->setParamAutomation(id, state);
}
static const clap_plugin_param_indication_t PARAM_INDICATION_EXT = {
  indication_set_mapping, indication_set_automation
};

static bool state_ctx_save(const clap_plugin* plugin, const clap_ostream* stream,
                           uint32_t context_type) {
  auto* p = self(plugin);
  return p && p->stateSaveContext(stream, context_type);
}
static bool state_ctx_load(const clap_plugin* plugin, const clap_istream* stream,
                           uint32_t context_type) {
  auto* p = self(plugin);
  return p && p->stateLoadContext(stream, context_type);
}
static const clap_plugin_state_context_t STATE_CONTEXT_EXT = {
  state_ctx_save, state_ctx_load
};

static bool preset_load_from_location(const clap_plugin* plugin,
                                      uint32_t location_kind,
                                      const char* location,
                                      const char* load_key) {
  auto* p = self(plugin);
  if (!p) return false;
  if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE)
    return p->loadPresetFile(location);
  if (location_kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN) return false;
  return p->loadPresetByKey(load_key);
}
static const clap_plugin_preset_load_t PRESET_LOAD_EXT = { preset_load_from_location };

// --- context menu -----------------------------------------------------------

static bool context_menu_populate(const clap_plugin* plugin,
                                  const clap_context_menu_target_t* target,
                                  const clap_context_menu_builder_t* builder) {
  auto* p = self(plugin);
  return p && p->contextMenuPopulate(target, builder);
}

static bool context_menu_perform(const clap_plugin* plugin,
                                 const clap_context_menu_target_t* target,
                                 clap_id action_id) {
  auto* p = self(plugin);
  return p && p->contextMenuPerform(target, action_id);
}

static const clap_plugin_context_menu_t CONTEXT_MENU_EXT = {
  context_menu_populate,
  context_menu_perform
};

/* Zero, and said out loud. A host that is not told assumes nothing and cannot
   compensate; saying zero is information, not a formality. */
static uint32_t latency_get(const clap_plugin*) { return 0; }
static const clap_plugin_latency_t LATENCY_EXT = { latency_get };

/* Whether this is a live pass or an offline bounce. Swell renders the same
   either way, so there is nothing to switch -- and saying so is the point: the
   host stops guessing. */
static bool render_has_hard_realtime(const clap_plugin*) { return false; }
static bool render_set(const clap_plugin*, clap_plugin_render_mode) { return true; }
static const clap_plugin_render_t RENDER_EXT = { render_has_hard_realtime, render_set };

static const void* plugin_get_extension(const clap_plugin*, const char* id) {
  if (strcmp(id, CLAP_EXT_LATENCY) == 0)     return &LATENCY_EXT;
  if (strcmp(id, CLAP_EXT_RENDER) == 0)      return &RENDER_EXT;
  if (strcmp(id, CLAP_EXT_PARAMS) == 0)      return &PARAMS_EXT;
  if (strcmp(id, CLAP_EXT_STATE) == 0)       return &STATE_EXT;
  if (strcmp(id, CLAP_EXT_NOTE_PORTS) == 0)  return &NOTE_PORTS_EXT;
  if (strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) return &AUDIO_PORTS_EXT;
  if (strcmp(id, CLAP_EXT_GUI) == 0)         return &GUI_EXT;
  if (strcmp(id, CLAP_EXT_VOICE_INFO) == 0)  return &VOICE_INFO_EXT;
  // The stable id AND the draft spelling, for both: hosts still ask by the
  // name they shipped with, and answering only the new one made Swell look
  // like it had none of this.
  if (strcmp(id, CLAP_EXT_CONTEXT_MENU) == 0 ||
      strcmp(id, CLAP_EXT_CONTEXT_MENU_COMPAT) == 0)     return &CONTEXT_MENU_EXT;
  if (strcmp(id, CLAP_EXT_REMOTE_CONTROLS) == 0 ||
      strcmp(id, CLAP_EXT_REMOTE_CONTROLS_COMPAT) == 0)  return &REMOTE_CONTROLS_EXT;
  if (strcmp(id, CLAP_EXT_PARAM_INDICATION) == 0 ||
      strcmp(id, CLAP_EXT_PARAM_INDICATION_COMPAT) == 0) return &PARAM_INDICATION_EXT;
  if (strcmp(id, CLAP_EXT_STATE_CONTEXT) == 0)           return &STATE_CONTEXT_EXT;
  if (strcmp(id, CLAP_EXT_PRESET_LOAD) == 0 ||
      strcmp(id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0)      return &PRESET_LOAD_EXT;
  return nullptr;
}

static void plugin_on_main_thread(const clap_plugin*) {}

// --- factory --------------------------------------------------------------

static const clap_plugin* create_plugin(const clap_host* host) {
  auto obj = std::make_unique<SwellPlugin>(host);
  auto* info = const_cast<clap_plugin*>(obj->plugin());

  info->desc             = &PLUGIN_DESCRIPTOR;
  info->plugin_data      = obj.get();
  info->init             = plugin_init;
  info->destroy          = plugin_destroy;
  info->activate         = plugin_activate;
  info->deactivate       = plugin_deactivate;
  info->start_processing = plugin_start_processing;
  info->stop_processing  = plugin_stop_processing;
  info->reset            = plugin_reset;
  info->process          = plugin_process;
  info->get_extension    = plugin_get_extension;
  info->on_main_thread   = plugin_on_main_thread;

  g_plugins[info] = std::move(obj);
  return info;
}

static uint32_t factory_get_plugin_count(const clap_plugin_factory*) {
  return 1;
}

static const clap_plugin_descriptor* factory_get_plugin_descriptor(
    const clap_plugin_factory*, uint32_t index) {
  return index == 0 ? &PLUGIN_DESCRIPTOR : nullptr;
}

static const clap_plugin* factory_create_plugin(const clap_plugin_factory*,
                                                const clap_host* host,
                                                const char* plugin_id) {
  if (plugin_id == nullptr || strcmp(plugin_id, PLUGIN_DESCRIPTOR.id) != 0) return nullptr;
  return create_plugin(host);
}

static const clap_plugin_factory PLUGIN_FACTORY = {
  factory_get_plugin_count,
  factory_get_plugin_descriptor,
  factory_create_plugin
};

bool entry_init(const char* path) {
  dlog("entry_init(\"%s\")", path ? path : "(null)");
  return true;
}
void entry_deinit() { g_plugins.clear(); }

// --- preset discovery -------------------------------------------------------
//
// A second factory, alongside the plugin factory. The host asks this for a
// provider, the provider declares where the presets are, and the host then asks
// it for metadata about each one. Nothing here touches the filesystem: the
// location is CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, so this binary IS the
// preset container and the load_key identifies a row in the table.

// Which plugin these presets belong to. The ABI is spelled out because the same
// preset could in principle be offered for several wrappers of one plugin.
static const clap_universal_plugin_id_t PLUGIN_ID = { "clap", "llc.dawnchorus.swell" };

// Deliberately not a prefix extension of the plugin id: "llc.dawnchorus.swell.presets"
// starts with the plugin's own "llc.dawnchorus.swell", and a host matching provider
// ids against plugin ids with a prefix test would find them overlapping.
static const clap_preset_discovery_provider_descriptor_t PRESET_PROVIDER_DESC = {
  CLAP_VERSION_INIT,
  "llc.dawnchorus.presets.swell",
  "Swell factory presets",
  "Swell"
};

namespace {
const clap_preset_discovery_indexer_t* g_indexer = nullptr;
}

// Where the preset files live.
//
// ~/Library/Audio/Presets/<vendor> is the convention -- it is where u-he and
// everyone else put theirs -- but that directory is owned by root, so creating
// a vendor folder inside it needs an installer running as admin. Swell is
// installed by copying a bundle, so it cannot rely on that ever having
// happened. Application Support is the user's own and always writable.
//
// Both are declared. The Audio/Presets one is used when it exists, which is
// what a proper installer would create; Application Support always works.
// The factory presets ship INSIDE the bundle, next to ui.html. That is what
// makes them arrive with the plugin: the .clap is a directory, it is copied as
// one thing, and anyone who installs it has the presets without a second step.
// Found the same way the UI is -- from this binary's own path.
//   .../Swell.clap/Contents/MacOS/<binary> -> .../Contents/Resources/Presets
static const char* preset_dir_factory() {
  static char dir[1024];
  if (dir[0]) return dir;
  Dl_info info;
  if (dladdr(reinterpret_cast<const void*>(&preset_dir_factory), &info) == 0) return nullptr;
  if (!info.dli_fname) return nullptr;
  char buf[1024];
  snprintf(buf, sizeof buf, "%s", info.dli_fname);
  char* macos = strrchr(buf, '/');            // strip the binary
  if (!macos) return nullptr;
  *macos = 0;
  char* contents = strrchr(buf, '/');         // strip MacOS
  if (!contents) return nullptr;
  *contents = 0;
  snprintf(dir, sizeof dir, "%s/Resources/Presets", buf);
  return dir;
}
static const char* preset_dir_audio() {
  static char dir[1024];
  if (!dir[0]) {
    const char* home = getenv("HOME");
    if (!home) return nullptr;
    snprintf(dir, sizeof dir, "%s/Library/Audio/Presets/Swell", home);
    seabed::makeDirs(dir);   // a declared location must exist, or a crawl fails
  }
  return dir;
}


static bool preset_provider_init(const clap_preset_discovery_provider* provider) {
  const auto* indexer = static_cast<const clap_preset_discovery_indexer_t*>(
      provider ? provider->provider_data : nullptr);
  dlog("  provider.init()  indexer=%s", indexer ? "present" : "NULL");
  if (!indexer || !indexer->declare_location) {
    dlog("  provider.init -> FALSE (no indexer or no declare_location)");
    return false;
  }

  // Declare the file type first. A host that crawls directories needs to know
  // which files in them are ours.
  if (indexer->declare_filetype) {
    clap_preset_discovery_filetype_t ft;
    memset(&ft, 0, sizeof(ft));
    ft.name           = "Swell preset";
    ft.description    = "A Swell sequence";
    ft.file_extension = Presets::fileExtension();
    indexer->declare_filetype(indexer, &ft);
  }

  // Two locations, both unconditional, and neither of them in
  // /Library/Audio/Presets.
  //
  // The factory presets live INSIDE the bundle, which is where they already
  // arrive: the .clap is a directory, it is copied as one thing, and anyone who
  // installs the plugin has the presets by that act alone. No admin rights, no
  // installer, no second step, and nothing to go stale -- a plugin update
  // replaces its own factory content, which is exactly what factory content
  // should do.
  //
  // A comment here used to claim no host crawls inside a .clap package. Bitwig
  // plainly does: it indexed these copies the moment they were declared. That
  // assumption was the only argument for the /Library/Audio/Presets dance, and
  // it was wrong.
  //
  // What the dance cost was real. The system folder needs admin rights to
  // create, so the declaration had to be conditional on files being visible --
  // which made it depend on a filesystem check running correctly inside
  // whatever process the host scans in, and returned false, reading as a failed
  // provider, when it did not. Worse, a THIRD fallback location appeared
  // whenever the real folders were momentarily empty, and a host that indexed
  // it kept that index after the fallback stopped: every preset listed twice,
  // in a database we do not own and cannot clean up.
  //
  // Two fixed paths that always exist, or always do not, remove the entire
  // class of problem. The count never changes, so a host never sees the same
  // preset in two places.
  auto declare = [&](const char* path, uint32_t flags, const char* name) {
    if (!path) { dlog("  declare_location SKIPPED: null path (%s)", name); return false; }
    clap_preset_discovery_location_t loc;
    memset(&loc, 0, sizeof(loc));
    loc.flags    = flags;
    loc.name     = name;
    loc.kind     = CLAP_PRESET_DISCOVERY_LOCATION_FILE;
    loc.location = path;
    const bool ok = indexer->declare_location(indexer, &loc);
    dlog("  declare_location(\"%s\", flags=0x%X) -> %s", path, flags,
         ok ? "true" : "FALSE");
    return ok;
  };

  bool any = declare(preset_dir_factory(),
                     CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Swell Factory");
  any = declare(preset_dir_audio(),
                CLAP_PRESET_DISCOVERY_IS_USER_CONTENT, "Swell User") || any;

  // The in-binary LOCATION_PLUGIN was declared here too, and is not any more.
  //
  // It never delivered a preset in any host we could test -- and the reason was
  // not the location kind at all, it was an empty load_key in get_metadata
  // below, which no host would index. It duplicated the files without ever
  // being the thing that worked. And reporting a container's presets through it
  // deadlocks clap-validator 0.4.1 on the SECOND begin_preset: the first is
  // reported in full, the second never returns. That is the validator's bug
  // rather than ours, since reporting many presets from one get_metadata is
  // precisely what a container is for -- but a code path that no host uses and
  // one tool hangs on is surface with nothing on the other side of it.
  //
  // The files are the mechanism. get_metadata still answers the PLUGIN kind if
  // some host asks unprompted; it simply is not advertised.
  return any;
}

static void preset_provider_destroy(const clap_preset_discovery_provider*) {}

static bool preset_provider_get_metadata(
    const clap_preset_discovery_provider* /*provider*/,
    uint32_t location_kind, const char* location,
    const clap_preset_discovery_metadata_receiver_t* receiver) {
  dlog("  get_metadata(kind=%u, \"%s\")", location_kind,
       location ? location : "(null)");
  if (!receiver) return false;

  // A file: report the one preset it contains.
  if (location_kind == CLAP_PRESET_DISCOVERY_LOCATION_FILE) {
    if (!location) return false;
    char name[128], desc[256];
    if (!Presets::readFile(location, name, sizeof name, desc, sizeof desc,
                           nullptr, 0)) {
      return false;
    }
    // NULL, not "". This one argument is why no preset ever appeared in
    // Bitwig, through weeks of moving files between folders looking for the
    // problem somewhere else.
    //
    // The header says name and load_key are mandatory only for a preset
    // CONTAINER, and optional otherwise -- so for a file holding one preset,
    // NULL is how you say "there is nothing to key on, the location IS the
    // preset". An empty string is not that. It is a key, and it is the same
    // key for every preset we report.
    //
    // Checked against two plugins that do work in Bitwig: u-he passes NULL,
    // FabFilter passes the file's own path. Bitwig handles either. It does not
    // handle "". clap-validator accepted it, which is why this survived so
    // long -- tools/probe-presets.c is what found it, by asking a working
    // plugin the same question and printing both answers side by side.
    if (!receiver->begin_preset(receiver, name, nullptr)) return true;
    if (receiver->add_plugin_id)   receiver->add_plugin_id(receiver, &PLUGIN_ID);
    if (receiver->set_flags)       receiver->set_flags(receiver,
                                       CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
    if (receiver->set_description) receiver->set_description(receiver, desc);
    if (receiver->add_creator)     receiver->add_creator(receiver, "Swell");
    // The descriptor's own list, read rather than retyped: the retyped pair
    // said "arpeggiator" where the plugin says "utility".
    if (receiver->add_feature)
      for (const char* const* f = PLUGIN_FEATURES; *f; f++) receiver->add_feature(receiver, *f);
    return true;
  }

  if (location_kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN) {
    return false;
  }
  for (uint32_t i = 0; i < Presets::count(); i++) {
    // begin_preset opens a preset; everything after it describes THAT one, so
    // a false return means the host has had enough and we must stop.
    if (!receiver->begin_preset(receiver, Presets::name(i), Presets::key(i))) {
      return true;
    }
    if (receiver->add_plugin_id)
        receiver->add_plugin_id(receiver, &PLUGIN_ID);
    if (receiver->set_flags)
        receiver->set_flags(receiver, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
    if (receiver->set_description)
        receiver->set_description(receiver, Presets::description(i));
    if (receiver->add_creator)
        receiver->add_creator(receiver, "Swell");
    // The same features the plugin declares, so a preset turns up in the same
    // filters the plugin does.
    // The descriptor's own list, read rather than retyped: the retyped pair
    // said "arpeggiator" where the plugin says "utility".
    if (receiver->add_feature)
      for (const char* const* f = PLUGIN_FEATURES; *f; f++) receiver->add_feature(receiver, *f);
  }
  return true;
}

static const clap_preset_discovery_provider_t PRESET_PROVIDER = {
  &PRESET_PROVIDER_DESC,
  nullptr,                       // provider_data, filled in on create
  preset_provider_init,
  preset_provider_destroy,
  preset_provider_get_metadata,
  nullptr                        // get_extension
};

static uint32_t preset_factory_count(const clap_preset_discovery_factory*) {
  dlog("  factory.count() -> 1");
  return 1;
}

static const clap_preset_discovery_provider_descriptor_t* preset_factory_get_descriptor(
    const clap_preset_discovery_factory*, uint32_t index) {
  dlog("  factory.get_descriptor(%u) -> %s", index,
       index == 0 ? PRESET_PROVIDER_DESC.id : "(null)");
  return index == 0 ? &PRESET_PROVIDER_DESC : nullptr;
}

static const clap_preset_discovery_provider_t* preset_factory_create(
    const clap_preset_discovery_factory*,
    const clap_preset_discovery_indexer_t* indexer,
    const char* provider_id) {
  dlog("  factory.create(indexer=%s, id=\"%s\")",
       indexer ? (indexer->name ? indexer->name : "(unnamed)") : "NULL",
       provider_id ? provider_id : "(null)");
  if (!indexer || !provider_id) return nullptr;
  if (strcmp(provider_id, PRESET_PROVIDER_DESC.id) != 0) {
    dlog("  factory.create REFUSED: id does not match \"%s\"",
         PRESET_PROVIDER_DESC.id);
    return nullptr;
  }
  g_indexer = indexer;
  // The provider is a singleton and the struct is const, so the indexer is
  // carried in provider_data the way the header intends.
  static clap_preset_discovery_provider_t provider = PRESET_PROVIDER;
  provider.provider_data = const_cast<clap_preset_discovery_indexer_t*>(indexer);
  return &provider;
}

static const clap_preset_discovery_factory_t PRESET_DISCOVERY_FACTORY = {
  preset_factory_count, preset_factory_get_descriptor, preset_factory_create
};

const void* entry_get_factory(const char* factory_id) {
  dlog("get_factory(\"%s\")", factory_id ? factory_id : "(null)");
  if (factory_id == nullptr) return nullptr;
  if (strcmp(factory_id, CLAP_PLUGIN_FACTORY_ID) == 0) return &PLUGIN_FACTORY;
  if (strcmp(factory_id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 ||
      strcmp(factory_id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
    return &PRESET_DISCOVERY_FACTORY;
  return nullptr;
}

} // namespace Swell

// clap_entry itself is in entry.cpp: the clap-first build links this file into
// a static library shared by every format, and each bundle exports the entry.

#include <algorithm>
#include <cstdlib>
#include <random>
#include "plugin.h"
#include "seabed/window.h"
#include "presets.h"
#include "dlog.h"
#include "seabed/numtext.h"
#include "seabed/sequencetext.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace Swell {

SwellPlugin::SwellPlugin(const clap_host* h)
  : host(h), arpeggiator(44100.0), sampleRate(44100.0), maxFrameCount(0) {
  memset(&plugin_info, 0, sizeof(plugin_info));
  // process() fills this every block; growing it there would allocate on the
  // audio thread. Far more than a block of a duophonic generator ever holds.
  scratchNotes.reserve(256);

  for (int i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    const auto& info = ParameterManager::getInfo(static_cast<uint32_t>(i));
    paramValues[static_cast<size_t>(i)] = info.defaultValue;
  }
  // Each new Swell throws its own dice (Brian, 2026-12-10): one of eight seed
  // offsets, picked here and saved with the project (see `dice` in plugin.h),
  // so two instances on two tracks vary differently and a reopened song plays
  // what it played. Evolve is off the interface for the same reason -- a new
  // variation every loop is not the spirit of the plugin. SWELL_TEST_SEED pins
  // it for the test harnesses, which were all written against seed 0.
  {
    const char* pinned = std::getenv("SWELL_TEST_SEED");
    int d;
    if (pinned && *pinned) d = std::atoi(pinned);
    else { std::random_device rd; d = static_cast<int>(rd() % SEEDS); }
    dice.store(((d % SEEDS) + SEEDS) % SEEDS, std::memory_order_relaxed);
  }
}

SwellPlugin::~SwellPlugin() {
  // The host closed the window (or will not now): this is where the web view
  // actually goes, parked or not.
  if (guiHandle) { gui::destroy(guiHandle); guiHandle = nullptr; }
  if (parkedGui) { gui::destroy(parkedGui); parkedGui = nullptr; }
  mtsClient.deinitialize();
}

const clap_plugin* SwellPlugin::plugin() {
  return &plugin_info;
}

bool SwellPlugin::init() {
  mtsClient.initialize();
  syncAllParameters();
  publishMirror();
  // Tell the host every value just moved. Without this a host opening a project
  // shows the parameter values it had before the load -- clap-validator catches
  // it as "these changed without a rescan request", and it is the same call the
  // preset and duplicate paths already make. Those were added first and this,
  // the one a host uses every time it opens a song, was missed.
  notifyHostParamValues();
  // Before the host trusts anything it remembers about us. This sat after the
  // return, so it never ran.
  notifyHostParamInfo();
  return true;
}

// ---------------------------------------------------------------------------
// GUI plumbing
// ---------------------------------------------------------------------------

bool SwellPlugin::guiCreate() {
  if (guiHandle) return true;
  if (parkedGui) {
    guiHandle = parkedGui;
    parkedGui = nullptr;
    gui::resume(guiHandle);
    return true;
  }
  guiHandle = gui::create(this);
  return guiHandle != nullptr;
}

// Parks rather than destroys: see gui::park. The destructor frees it.
void SwellPlugin::guiDestroy() {
  if (!guiHandle) return;
  gui::park(guiHandle);
  parkedGui = guiHandle;
  guiHandle = nullptr;
}

bool SwellPlugin::guiSetParent(void* nsView) {
  return guiHandle && gui::setParent(guiHandle, nsView);
}

void SwellPlugin::guiSetSize(uint32_t w, uint32_t h) {
  if (w == 0 || h == 0) return;
  guiW = w; guiH = h;
  if (guiHandle) gui::setSize(guiHandle, w, h);
}

// Answer with the size the window is meant to be, not the design constant.
// Reporting the constant meant a host that closed and reopened the window drew
// it at 960x520 however the user had left it.
void SwellPlugin::guiGetSize(uint32_t* w, uint32_t* h) const {
  *w = guiW;
  *h = guiH;
}

void SwellPlugin::guiShow() { if (guiHandle) gui::show(guiHandle); }
void SwellPlugin::guiHide() { if (guiHandle) gui::hide(guiHandle); }

// --- main thread: the web view moved a control -------------------------------
void SwellPlugin::uiParam(uint32_t id, double value) {
  if (id >= ParameterManager::TOTAL_PARAMS) return;
  const auto& info = ParameterManager::getInfo(id);
  if (value < info.minValue) value = info.minValue;
  if (value > info.maxValue) value = info.maxValue;
  // Reflect immediately so the mirror does not fight the user mid-drag.
  mirror[id].store(value, std::memory_order_relaxed);
  pushUiEvent(id, value, 0);
}

void SwellPlugin::uiSetMany(const std::vector<std::pair<uint32_t, double>>& edits) {
  Values next = currentValues();
  bool any = false;
  for (const auto& [id, v] : edits) {
    if (id >= ParameterManager::TOTAL_PARAMS) continue;
    const auto& info = ParameterManager::getInfo(id);
    next[id] = std::clamp(v, info.minValue, info.maxValue);
    any = true;
  }
  if (!any) return;
  // Inactive, the next flush or process takes it.
  handOver(next, false);
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
    mirror[i].store(next[i], std::memory_order_relaxed);
  notifyHostParamValues();
  requestHostFlush();
}

void SwellPlugin::uiGesture(uint32_t id, bool begin) {
  if (id >= ParameterManager::TOTAL_PARAMS) return;
  // A gesture is a pair. If its begin could not be queued, its end must not
  // go either: a host handed an end with no begin is left confused.
  if (begin) {
    gestureDropped[id] = !pushUiEvent(id, 0.0, 1);
  } else {
    if (gestureDropped[id]) { gestureDropped[id] = false; return; }
    // The begin went out, so the end must too. If the queue is full, the
    // audio thread sends it after the queue, with the final value first.
    if (!pushUiEvent(id, 0.0, 2)) {
      pendingEnd[id].store(true, std::memory_order_relaxed);
      anyPendingEnd.store(true, std::memory_order_release);
      requestHostFlush();
    }
  }
}

bool SwellPlugin::pushUiEvent(uint32_t id, double value, uint8_t kind) {
  const uint32_t head = uiHead.load(std::memory_order_relaxed);
  const uint32_t next = (head + 1) % UI_QUEUE;
  if (next == uiTail.load(std::memory_order_acquire)) {
    // Full. A value still has to reach the engine: the window and the host
    // already show it. Dropping it, as this did, left them showing a value the
    // engine never played. It waits beside the queue and is applied once the
    // queue has drained, so nothing older lands on top of it.
    if (kind == 0) {
      overflowValue[id].store(value, std::memory_order_relaxed);
      overflowSet[id].store(true, std::memory_order_release);
      notifyHostParamValues();
      requestHostFlush();
    }
    return false;
  }
  uiQueue[head] = UiEvent{id, value, kind};
  uiHead.store(next, std::memory_order_release);
  // Queued is not sent. Ask the host to schedule a process() or a flush() so
  // the edit -- and the gesture around it -- actually leaves the plugin.
  requestHostFlush();
  return true;
}

void SwellPlugin::hostLog(clap_log_severity severity, const char* msg) const {
  if (!host || !host->get_extension) return;
  const auto* hl = static_cast<const clap_host_log_t*>(
      host->get_extension(host, CLAP_EXT_LOG));
  if (hl && hl->log) hl->log(host, severity, msg);
}

// The other half of CLAP's resize protocol. A drag comes in through
// adjust_size/set_size; this goes out. The host is free to refuse -- it owns
// the window, and on a small screen 200% simply does not fit -- and it is also
// free to accept without ever calling set_size, which is why the view follows
// its container rather than waiting to be told.
void SwellPlugin::uiSetDesignHeight(uint32_t h) {
  if (h < 200 || h > 2000 || h == designH) return;
  // Hold the scale the window is at, so switching layout changes the SHAPE of
  // the window and not how big everything in it is.
  const double scale = static_cast<double>(guiW) / gui::WIDTH;
  designH = h;
  guiH = static_cast<uint32_t>(designH * scale + 0.5);
  if (!host || !host->get_extension) return;
  const auto* hg = static_cast<const clap_host_gui_t*>(
      host->get_extension(host, CLAP_EXT_GUI));
  if (hg && hg->request_resize) hg->request_resize(host, guiW, guiH);
}

bool SwellPlugin::uiRequestScale(double scale) {
  if (!(scale >= 1.0) || scale > 4.0) return false;
  if (!host || !host->get_extension) return false;

  const auto* hg = static_cast<const clap_host_gui_t*>(
      host->get_extension(host, CLAP_EXT_GUI));
  if (!hg || !hg->request_resize) {
    hostLog(CLAP_LOG_INFO, "Swell: host does not take resize requests");
    return false;
  }

  const uint32_t w = static_cast<uint32_t>(gui::WIDTH  * scale + 0.5);
  const uint32_t h = static_cast<uint32_t>(designH * scale + 0.5);
  const bool accepted = hg->request_resize(host, w, h);
  if (!accepted) {
    hostLog(CLAP_LOG_INFO, "Swell: host declined the requested window size");
    return false;
  }
  // A host that accepts need not call set_size, so record it here: get_size has
  // to keep answering with the size the window is meant to be.
  guiSetSize(w, h);
  return true;
}

// One voice, and the count is the point rather than the capacity.
//
// Swell has two note streams, Anchor and Waves, so "duophonic" is on the
// masthead. But this extension is not asking how many streams come out -- the
// header is explicit that it exists so a host can size its own voice pool for
// POLYPHONIC MODULATION, and that "if the voice_count is 1, then the host can
// decide to only use global modulation mapping."
//
// Global is the only mapping we honour. handleParamEvents takes the offset off
// a PARAM_MOD event and ignores its note_id, key and channel, deliberately: Seq
// Lab decides which notes exist, so a per-voice offset has nothing to act on.
// Until now that was a silent policy -- a host was free to offer per-voice
// modulation, send several offsets for one parameter, and watch us keep
// whichever arrived last. Saying 1 here is how the format lets us say "send me
// one offset per parameter", instead of quietly flattening what arrives.
bool SwellPlugin::voiceInfoGet(clap_voice_info_t* info) const {
  if (!info) return false;
  info->voice_count    = 1;
  info->voice_capacity = 1;
  info->flags          = 0;
  return true;
}

void SwellPlugin::uiGround(int r, int g, int b) {
  if (guiHandle) gui::setGround(guiHandle, r, g, b);
}

bool SwellPlugin::onMainThread() const {
  if (!host || !host->get_extension) return true;      // no opinion available
  const auto* tc = static_cast<const clap_host_thread_check_t*>(
      host->get_extension(host, CLAP_EXT_THREAD_CHECK));
  return !tc || !tc->is_main_thread || tc->is_main_thread(host);
}

// The two extensions above are only worth having together.
//
// paramValues belongs to the audio thread. State loads and preset loads are
// [main-thread] in CLAP, but that does NOT keep them apart from process(): a
// host may load state into an active plugin while its audio thread runs. So
// they never write paramValues while active -- see applyFromMain -- and this
// check is what catches a host calling them from the wrong thread entirely.
//
// CLAP_LOG_HOST_MISBEHAVING exists for exactly this. A host that breaks the
// contract corrupts a parameter array in a way that would surface later as an
// impossible value or a torn preset, with nothing pointing back at the cause.
// Saying so at the moment it happens costs one comparison.
bool SwellPlugin::requireMainThread(const char* what) const {
  if (onMainThread()) return true;
  char msg[160];
  snprintf(msg, sizeof msg,
           "Swell: %s was called off the main thread, which CLAP does not "
           "allow -- parameter state may be corrupted", what);
  hostLog(CLAP_LOG_HOST_MISBEHAVING, msg);
  return false;
}

// ---------------------------------------------------------------------------
// Context menu
// ---------------------------------------------------------------------------
//
// Two directions, and the useful one is inbound. Our own items go into whatever
// menu the host builds (populate/perform below). But the host also exposes
// popup(), which shows ITS parameter menu -- assign to a modulator, map to a
// controller, add automation -- over our window, for a parameter we name.
//
// That is the piece that lets a right-click on a knob here do what a right
// click on one of the host's own knobs does. Without it the only route to a
// modulator assignment is the host's separate parameter list.

bool SwellPlugin::contextMenuPopulate(const clap_context_menu_target_t* target,
                                       const clap_context_menu_builder_t* builder) {
  // Nothing of our own. Items a plugin adds here never showed in Bitwig
  // (tried 2026-12-16: Randomize This, Vary This); our own choices live in
  // our own menus (the dice). Not "Reset to default" either: the host has
  // it, and a second copy would disagree with it the day a default changes.
  //
  // The extension is still implemented, because it is the plugin half of the
  // handshake that lets us call the host's popup() from uiContextMenu below.
  if (!builder) return false;
  (void)target;
  return true;
}

bool SwellPlugin::contextMenuPerform(const clap_context_menu_target_t* target,
                                      clap_id actionId) {
  (void)target;
  (void)actionId;
  return false;              // we add nothing, so there is nothing to perform
}

void SwellPlugin::uiContextMenu(uint32_t paramId, int32_t x, int32_t y) {
  if (paramId >= ParameterManager::TOTAL_PARAMS) return;
  if (!host || !host->get_extension) return;
  const auto* hcm = static_cast<const clap_host_context_menu_t*>(
      host->get_extension(host, CLAP_EXT_CONTEXT_MENU));
  if (!hcm || !hcm->popup) return;
  if (hcm->can_popup && !hcm->can_popup(host)) {
    hostLog(CLAP_LOG_INFO, "Swell: host cannot show a popup menu here");
    return;
  }
  clap_context_menu_target_t target{};
  target.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
  target.id   = paramId;
  // x and y are relative to our own window, which is what the web view gives us.
  hcm->popup(host, &target, -1, x, y);
}

// [thread-safe, !audio-thread] -- called from the UI thread only, which is
// where every caller of pushUiEvent lives.
void SwellPlugin::requestHostFlush() {
  if (!host || !host->get_extension) return;
  const auto* hp = static_cast<const clap_host_params_t*>(
      host->get_extension(host, CLAP_EXT_PARAMS));
  if (hp && hp->request_flush) hp->request_flush(host);
}

// --- audio thread: apply UI edits and tell the host about them ---------------
void SwellPlugin::drainUiEvents(const clap_output_events* out) {
  uint32_t tail = uiTail.load(std::memory_order_relaxed);
  const uint32_t head = uiHead.load(std::memory_order_acquire);
  bool dirty = false;
  while (tail != head) {
    const UiEvent ev = uiQueue[tail];
    tail = (tail + 1) % UI_QUEUE;

    if (ev.kind == 3) {
      // A whole sequence, in its place: after the edits made before it, under
      // the ones made after. Only the last one waiting is taken: each holds
      // every value set before it, so the last includes the rest.
      handOversQueued.fetch_sub(1, std::memory_order_acq_rel);
      // The mirror already shows it; takePending syncs the engine.
      if (takePending()) dirty = false;
      continue;
    }
    if (ev.kind == 0) {
      paramValues[ev.id] = ev.value;
      dirty = true;
      if (out) {
        clap_event_param_value pv;
        memset(&pv, 0, sizeof(pv));
        pv.header.size = sizeof(pv);
        pv.header.type = CLAP_EVENT_PARAM_VALUE;
        pv.header.time = 0;
        pv.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        pv.param_id = ev.id;
        pv.port_index = -1; pv.key = -1; pv.channel = -1; pv.note_id = -1;
        pv.value = ev.value;
        out->try_push(out, &pv.header);
      }
    } else if (out) {
      // Gesture brackets let the host record a drag as a curve, not a jump.
      clap_event_param_gesture g;
      memset(&g, 0, sizeof(g));
      g.header.size = sizeof(g);
      g.header.type = ev.kind == 1 ? CLAP_EVENT_PARAM_GESTURE_BEGIN
                                   : CLAP_EVENT_PARAM_GESTURE_END;
      g.header.time = 0;
      g.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      g.param_id = ev.id;
      out->try_push(out, &g.header);
    }
  }

  uiTail.store(tail, std::memory_order_release);
  // A hand-over that found the queue full, after everything older than it.
  if (takePending()) dirty = false;
  // Edits that found the queue full, last of all (see pushUiEvent).
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
    if (overflowSet[i].exchange(false, std::memory_order_acq_rel)) {
      paramValues[i] = overflowValue[i].load(std::memory_order_relaxed);
      dirty = true;
    }
  // Gesture ends that found the queue full. Hold them while there is nowhere
  // to send them, so the host still sees every gesture closed.
  if (out && anyPendingEnd.exchange(false, std::memory_order_acquire))
    for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
      if (!pendingEnd[i].exchange(false, std::memory_order_relaxed)) continue;
      clap_event_param_value pv;
      memset(&pv, 0, sizeof(pv));
      pv.header.size = sizeof(pv);
      pv.header.type = CLAP_EVENT_PARAM_VALUE;
      pv.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      pv.param_id = i;
      pv.port_index = -1; pv.key = -1; pv.channel = -1; pv.note_id = -1;
      pv.value = paramValues[i];
      out->try_push(out, &pv.header);
      clap_event_param_gesture g;
      memset(&g, 0, sizeof(g));
      g.header.size = sizeof(g);
      g.header.type = CLAP_EVENT_PARAM_GESTURE_END;
      g.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      g.param_id = i;
      out->try_push(out, &g.header);
    }
  if (dirty) syncAllParameters();
}

void SwellPlugin::publishMirror() {
  const uint64_t step = static_cast<uint32_t>(arpeggiator.playStep() + 1);
  const uint64_t loop = static_cast<uint32_t>(arpeggiator.playLoop());
  playPos.store((loop << 32) | step, std::memory_order_relaxed);
  driftMirror.store(arpeggiator.playDrift(), std::memory_order_relaxed);
  // The main thread has already put a handed-over patch in the mirror. Writing
  // the old values back over it would show the previous patch for a block.
  if (pendingReady.load(std::memory_order_acquire)) return;
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    mirror[i].store(paramValues[i], std::memory_order_relaxed);
    modMirror[i].store(paramMod[i], std::memory_order_relaxed);
  }
}

bool SwellPlugin::activate(double sr, uint32_t, uint32_t maxFrames) {
  sampleRate = sr;
  maxFrameCount = maxFrames;
  arpeggiator.setSampleRate(sr);
  takePending();          // nothing is running yet, so this cannot be busy
  syncAllParameters();
  active = true;
  return true;
}

void SwellPlugin::deactivate() {
  active = false;
  // A patch handed over in the last moments before deactivation is still
  // ours to apply; nothing else will take it now.
  takePending();
  // Nothing can be emitted from here, so this only clears our own state --
  // see Arpeggiator::panic().
  arpeggiator.panic();
  soundingCount = 0;
}

// ---------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------

uint32_t SwellPlugin::getParamCount() const {
  return ParameterManager::TOTAL_PARAMS;
}

bool SwellPlugin::getParamInfo(uint32_t paramIndex, clap_param_info* info) const {
  if (paramIndex >= ParameterManager::TOTAL_PARAMS) return false;

  const auto& pinfo = ParameterManager::getInfo(paramIndex);
  memset(info, 0, sizeof(*info));

  info->id = paramIndex;
  info->cookie = nullptr;
  snprintf(info->name, sizeof(info->name), "%s", pinfo.name);
  snprintf(info->module, sizeof(info->module), "%s", pinfo.moduleName);
  info->min_value = pinfo.minValue;
  info->max_value = pinfo.maxValue;
  info->default_value = pinfo.defaultValue;

  info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE;
  if (pinfo.isStepped) {
    info->flags |= CLAP_PARAM_IS_STEPPED;
  }
  // Choices, not amounts: a host shows these as a menu of their names rather
  // than a knob (CLAP_PARAM_IS_ENUM; every value has its own text).
  if (ParameterManager::isEnum(paramIndex)) info->flags |= CLAP_PARAM_IS_ENUM;

  // Appearance is neither automatable nor modulatable. It is still a parameter,
  // because it has to be saved with the project and restored with it -- but
  // automating a colour scheme is not a thing anyone means to do, and offering
  // it in a host's automation list is offering a mistake. Read-only too, as in
  // Shoal: the window is always dark, so a host has nothing to set.
  if (static_cast<ParamID>(paramIndex) == ParamID::APPEARANCE) {
    info->flags &= ~(CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE);
    info->flags |= CLAP_PARAM_IS_READONLY;
  }
  // Seed is off the interface: it only picks where one even figure starts, so
  // it never changes how random anything sounds. It still works -- saved
  // projects and presets keep their value, and a duplicated instance still
  // moves to the next one so the copy is not a clone -- but a host has no
  // reason to offer it.
  // Wave Octave and Wave Root are off the interface for the same reason: the
  // product plays the Waves in the octave held, without the root. The engine
  // still honours them, and a saved value still loads.
  // Randoms (Repeat/Evolve) too, since 2026-12-10: each new Swell picks its own
  // seed instead; a saved Evolve still plays.
  // Appearance too, since the light theme was removed (2026-12-09): the window
  // is always dark, so the value does nothing, but a saved one still loads.
  // Retrigger, Sync to Song and MTS-ESP too, since 2026-12-16 (Brian): they
  // live in the settings menu. Retrigger and Sync are edited together as
  // Start, and automating one alone reaches the combination the menu leaves
  // out (Sync on, Retrigger off) and jumps the pattern's phase mid-bar.
  // MTS-ESP is a setup choice for the synth after Swell. All three still save
  // with the project and still work.
  if (static_cast<ParamID>(paramIndex) == ParamID::SEED ||
      static_cast<ParamID>(paramIndex) == ParamID::RETRIG ||
      static_cast<ParamID>(paramIndex) == ParamID::SYNC_TO_SONG ||
      static_cast<ParamID>(paramIndex) == ParamID::MTS_ENABLE ||
      static_cast<ParamID>(paramIndex) == ParamID::REROLL_PER_LOOP ||
      static_cast<ParamID>(paramIndex) == ParamID::WAVE_OCTAVE ||
      static_cast<ParamID>(paramIndex) == ParamID::WAVE_ROOT ||
      static_cast<ParamID>(paramIndex) == ParamID::APPEARANCE ||
      static_cast<ParamID>(paramIndex) == ParamID::RAND_SEED ||
      static_cast<ParamID>(paramIndex) == ParamID::RAND_COUNT ||
      static_cast<ParamID>(paramIndex) == ParamID::RAND_INCLUDE) {
    info->flags &= ~(CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE);
    info->flags |= CLAP_PARAM_IS_HIDDEN;
  }

  return true;
}

// [main-thread]. Read from the mirror, never paramValues: the mirror is what
// the audio thread has published plus anything handed over and not yet taken.
bool SwellPlugin::getParamValue(clap_id paramId, double* value) const {
  if (paramId >= ParameterManager::TOTAL_PARAMS) return false;
  *value = mirror[paramId].load(std::memory_order_relaxed);
  return true;
}

bool SwellPlugin::setParamValue(clap_id paramId, double value) {
  if (paramId >= ParameterManager::TOTAL_PARAMS) return false;

  const auto& info = ParameterManager::getInfo(paramId);
  if (value < info.minValue) value = info.minValue;
  if (value > info.maxValue) value = info.maxValue;

  Values next = currentValues();
  next[paramId] = value;
  applyFromMain(next, false);
  return true;
}

// ---------------------------------------------------------------------------
// Whole-patch changes from the main thread
// ---------------------------------------------------------------------------

SwellPlugin::Values SwellPlugin::currentValues() const {
  Values v;
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
    v[i] = mirror[i].load(std::memory_order_relaxed);
  return v;
}

// A whole sequence for the audio thread, with a marker in the UI queue so it
// lands after every edit made before it: a knob moved just before a preset
// loads must not end up on top of the preset. Counted under the lock, so an
// earlier marker never takes these values ahead of their turn.
void SwellPlugin::handOver(const Values& next, bool clearMod) {
  {
    std::lock_guard<std::mutex> g(pendingLock);
    handOversQueued.fetch_add(1, std::memory_order_acq_rel);
    pendingValues = next;
    pendingClearMod = pendingClearMod || clearMod;
    pendingReady.store(true, std::memory_order_release);
  }
  // Edits that found the queue full came before this and are part of it.
  for (auto& set : overflowSet) set.store(false, std::memory_order_release);
  // Queue full: no marker, and the drain takes it once the queue is empty.
  if (!pushUiEvent(0, 0.0, 3)) handOversQueued.fetch_sub(1, std::memory_order_acq_rel);
}

void SwellPlugin::applyFromMain(const Values& next, bool clearMod) {
  if (!active && uiHead.load(std::memory_order_relaxed) ==
                     uiTail.load(std::memory_order_acquire)) {
    // No process() can be running, so the engine is ours to set directly.
    // (With edits still queued it waits its turn behind them instead.)
    {
      std::lock_guard<std::mutex> g(pendingLock);
      pendingReady.store(false, std::memory_order_release);
      pendingClearMod = false;
    }
    paramValues = next;
    if (clearMod) paramMod.fill(0.0);
    syncAllParameters();
    publishMirror();
    return;
  }
  handOver(next, clearMod);
  // The host and the UI see the new patch at once; the engine takes it at the
  // start of its next block.
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
    mirror[i].store(next[i], std::memory_order_relaxed);
  if (clearMod)
    for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
      modMirror[i].store(0.0, std::memory_order_relaxed);
  // Ask for a process() or flush() so the hand-over happens even when the
  // transport is stopped.
  requestHostFlush();
}

bool SwellPlugin::takePending() {
  if (!pendingReady.load(std::memory_order_acquire)) return false;
  std::unique_lock<std::mutex> g(pendingLock, std::try_to_lock);
  if (!g.owns_lock()) return false;          // main thread mid-write: next block
  // Its marker is still in the queue, behind edits made before it.
  if (handOversQueued.load(std::memory_order_acquire) > 0) return false;
  paramValues = pendingValues;
  if (pendingClearMod) paramMod.fill(0.0);
  pendingClearMod = false;
  pendingReady.store(false, std::memory_order_release);
  g.unlock();
  syncAllParameters();
  return true;
}

bool SwellPlugin::getParamValueAsString(clap_id paramId, double value,
                                         char* out, uint32_t outSize) const {
  if (paramId >= ParameterManager::TOTAL_PARAMS) return false;
  ParameterManager::valueToString(paramId, value, out, outSize);
  return true;
}

bool SwellPlugin::setParamValueFromString(clap_id paramId, const char* valueStr,
                                           double* outValue) {
  if (paramId >= ParameterManager::TOTAL_PARAMS) return false;
  return ParameterManager::stringToValue(paramId, valueStr, *outValue);
}

// Parameter values are stored in plain (denormalized) units, so the engine
// update is a direct read of the array.
void SwellPlugin::syncAllParameters() {
  // Modulation is applied HERE and only here, on the way into the engine. The
  // stored value never moves, so a modulator that stops leaves the control
  // exactly where the user left it.
  auto p = [this](ParamID id) { return effective(static_cast<size_t>(id)); };

  // Note Length, Velocity and Velocity Mode are shared; Anchor is the octave
  // reference and Spread places Movement relative to it.
  // Quantised to quarter-step increments, 0.25 .. 4.00. The parameter stays
  // continuous for the host so automation still ramps, but every value that
  // reaches the engine lands on a step you could have dialled by hand.
  const auto noteLength = static_cast<float>(
      std::round(p(ParamID::NOTE_LENGTH) / 0.25) * 0.25);
  const auto velocity   = static_cast<uint8_t>(std::clamp<long>(
      std::lround(p(ParamID::VELOCITY)), 1, 127));
  // Movement's base register. This used to be the Spread knob; that knob now
  // sets the octave RANGE, so the base became its own control, Wave Octave.
  // It defaults to 0: the Waves play in the octave you hold. Until 2026-12-09
  // the base was pinned at +1, so a project saved before then that has no
  // movement.octave line plays its Waves an octave lower than it did.
  const auto movementBaseOctave = static_cast<int8_t>(
      std::lround(p(ParamID::WAVE_OCTAVE)));

  arpeggiator.updateAnchorParams(
    static_cast<int>(p(ParamID::ANCHOR_PATTERN) + 0.5),
    p(ParamID::ANCHOR_ON) > 0.5,
    noteLength, velocity, 0);

  arpeggiator.updateMovementParams(
    static_cast<int>(p(ParamID::MOVEMENT_SHAPE) + 0.5),
    p(ParamID::MOVEMENT_ON) > 0.5,
    // The engine works in shares: Hits of 32, Mutes of 1 (0..0.5).
    static_cast<float>(p(ParamID::MOVEMENT_STEPS) / PATTERN_LENGTH_MAX),
    static_cast<float>(p(ParamID::MUTES) / 100.0),
    noteLength, velocity, movementBaseOctave,
    p(ParamID::WAVE_ROOT) > 0.5);

  arpeggiator.updateRandomParams(
    // Percent knobs are 0..100 to the host and 0..1 to the engine; Jumps'
    // 0..50% is the engine's 0..1.
    static_cast<float>(p(ParamID::RAND_LENGTH) / 100.0),
    static_cast<float>(p(ParamID::RAND_VELOCITY) / 100.0),
    static_cast<float>(p(ParamID::HUMANIZE) / 100.0),
    static_cast<float>(p(ParamID::RAND_OCTAVE) / 50.0),
    static_cast<int>(std::lround(p(ParamID::SPREAD))),
    p(ParamID::REROLL_PER_LOOP) > 0.5,
    p(ParamID::SPREAD_DIR) > 0.5);

  arpeggiator.setChanceSeed(playingSeed(p(ParamID::SEED)));

  arpeggiator.updateDriftParams(
    static_cast<int>(std::lround(p(ParamID::WAVE_DRIFT))),
    static_cast<int>(std::lround(p(ParamID::WAVE_CYCLE))));

  arpeggiator.updateShiftParams(
    static_cast<int>(std::lround(p(ParamID::SHIFT_HIGH))),
    static_cast<int>(std::lround(p(ParamID::SHIFT_MID))),
    static_cast<int>(std::lround(p(ParamID::SHIFT_LOW))),
    static_cast<int>(std::lround(p(ParamID::SHIFT_ANCHOR))));

  // Division scales the base rate: triplets shorten the step, dotted lengthen it.
  const auto division = static_cast<Division>(
      static_cast<int>(p(ParamID::DIVISION) + 0.5));
  const auto effectiveRate =
      static_cast<float>(ParameterManager::rateBeats(p(ParamID::RATE)) * divisionFactor(division));

  arpeggiator.updateGlobalParams(
    effectiveRate,
    static_cast<int>(p(ParamID::STEPS) + 0.5),
    static_cast<float>(p(ParamID::SHUFFLE) / 100.0),
    p(ParamID::RETRIG) > 0.5,
    p(ParamID::SYNC_TO_SONG) > 0.5);
}

// ---------------------------------------------------------------------------
// Processing
// ---------------------------------------------------------------------------

clap_process_status SwellPlugin::process(const clap_process* proc) {
  if (proc == nullptr) return CLAP_PROCESS_ERROR;

  // The transport at the start of the block. A block run in pieces moves the
  // song position along with each piece (see runSpan).
  spanTransport = proc->transport;
  if (proc->transport != nullptr) {
    // The position first: a new tempo puts the running step back on the beat,
    // and with last block's position the beat it found was a block stale.
    passTransport(0);
    if (proc->transport->flags & CLAP_TRANSPORT_HAS_TEMPO) {
      arpeggiator.setTempo(proc->transport->tempo);
    }
  }

  drainUiEvents(proc->out_events);

  // SAMPLE-ACCURATE: the block is run in pieces, split at every input event's
  // time, and each event applies where the host put it. Applying them all at
  // the start of the block made the output depend on the buffer size: a chord
  // changed 3 ms after a step played the old chord at 32 samples a block and
  // the new one, early, at 512 -- so a bounce could differ from playback.
  std::vector<Note>& out = scratchNotes;
  out.clear();
  uint32_t pos = 0;
  const uint32_t frames = proc->frames_count;
  if (proc->in_events != nullptr) {
    const uint32_t n = proc->in_events->size(proc->in_events);
    uint32_t i = 0;
    while (i < n) {
      const clap_event_header* first = proc->in_events->get(proc->in_events, i);
      const uint32_t at = first ? std::min(first->time, frames) : pos;
      if (at > pos) {
        runSpan(out, pos, at - pos);
        pos = at;
        // A new Rate finds the beat from the song position, so it has to be
        // the position here, not where the last piece began.
        if (at < frames) passTransport(at);
      }
      // Every event at this sample, then one parameter sync for all of them.
      bool dirty = false;
      for (; i < n; i++) {
        const clap_event_header* hdr = proc->in_events->get(proc->in_events, i);
        if (!hdr) continue;
        if (std::min(hdr->time, frames) != at) break;
        handleInputEvent(hdr, dirty);
      }
      if (dirty) syncAllParameters();
    }
  }
  if (frames > pos) runSpan(out, pos, frames - pos);

  if (proc->out_events != nullptr) {
    emitNotes(proc->out_events, out);
  }

  // AFTER the sequencer has run, not before. The run is what advances the
  // arpeggiator, so publishing first sent the interface the step from the
  // PREVIOUS block -- a whole buffer of lag baked in before the 30Hz poll even
  // added its own, which is why a note sounded before its column lit up.
  publishMirror();

  return CLAP_PROCESS_CONTINUE;
}

// The host's transport, `offset` samples into the block.
void SwellPlugin::passTransport(uint32_t offset) {
  const clap_event_transport* t = spanTransport;
  if (t == nullptr) return;
  const bool hasBeats = (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0;
  const bool playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
  double beats = hasBeats
      ? static_cast<double>(t->song_pos_beats) / CLAP_BEATTIME_FACTOR
      : 0.0;
  if (hasBeats && playing && offset > 0 && sampleRate > 0.0 &&
      (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && t->tempo > 0.0)
    beats += offset / sampleRate * (t->tempo / 60.0);
  const bool looping = (t->flags & CLAP_TRANSPORT_IS_LOOP_ACTIVE) != 0;
  const double lo = static_cast<double>(t->loop_start_beats) / CLAP_BEATTIME_FACTOR;
  const double hi = static_cast<double>(t->loop_end_beats) / CLAP_BEATTIME_FACTOR;
  // Inside a host loop the moved position wraps, as the host's own will.
  if (looping && hi > lo && beats >= hi) beats = lo + std::fmod(beats - lo, hi - lo);
  arpeggiator.setTransportInfo(beats, playing, hasBeats, looping, lo, hi);
}

void SwellPlugin::runSpan(std::vector<Note>& out, uint32_t offset, uint32_t count) {
  // Cut where the host's loop turns over, so the rest of the block starts from
  // the loop start as the host's own next block will.
  while (count > 0) {
    if (offset > 0) passTransport(offset);
    const uint32_t toWrap = std::min(count, arpeggiator.samplesToLoopEnd());
    arpeggiator.processSpan(out, toWrap, offset);
    offset += toWrap;
    count -= toWrap;
  }
}

void SwellPlugin::handleInputEvent(const clap_event_header* hdr, bool& dirty) {
  if (hdr->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
  ChordState& chord = arpeggiator.getChordState();
  switch (hdr->type) {
    case CLAP_EVENT_NOTE_ON: {
      const auto* note = reinterpret_cast<const clap_event_note*>(hdr);
      if (note->key < 0 || note->key > 127) break;
      const auto vel = static_cast<uint8_t>(std::clamp(note->velocity, 0.0, 1.0) * 127.0);
      chord.noteOn(static_cast<uint8_t>(note->key), vel);
      break;
    }
    case CLAP_EVENT_NOTE_OFF:
    case CLAP_EVENT_NOTE_CHOKE: {
      // Key -1 is a wildcard: every key. Cast to 255 and ignored, it left the
      // chord playing after the host had let go of it.
      const auto* note = reinterpret_cast<const clap_event_note*>(hdr);
      if (note->key < 0) chord.allNotesOff();
      else if (note->key <= 127) chord.noteOff(static_cast<uint8_t>(note->key));
      break;
    }
    case CLAP_EVENT_MIDI: {
      const auto* midi = reinterpret_cast<const clap_event_midi*>(hdr);
      const uint8_t status = midi->data[0] & 0xF0u;
      const uint8_t d1 = midi->data[1] & 0x7Fu;
      const uint8_t d2 = midi->data[2] & 0x7Fu;
      if (status == 0x90 && d2 > 0) {
        chord.noteOn(d1, d2);
      } else if (status == 0x80 || (status == 0x90 && d2 == 0)) {
        chord.noteOff(d1);
      } else if (status == 0xB0) {
        // Sustain pedal holds the chord (see ChordState). All Sound Off and
        // All Notes Off let go of everything.
        if (d1 == 64) chord.setSustain(d2 >= 64);
        else if (d1 == 120 || d1 == 123) chord.allNotesOff();
      }
      break;
    }
    case CLAP_EVENT_PARAM_VALUE: {
      const auto* ev = reinterpret_cast<const clap_event_param_value*>(hdr);
      if (ev->param_id < ParameterManager::TOTAL_PARAMS) {
        const auto& info = ParameterManager::getInfo(ev->param_id);
        paramValues[ev->param_id] = std::clamp(ev->value, info.minValue, info.maxValue);
        dirty = true;
      }
      break;
    }
    case CLAP_EVENT_PARAM_MOD: {
      const auto* ev = reinterpret_cast<const clap_event_param_mod*>(hdr);
      // `amount` is the offset to apply RIGHT NOW, not a delta to accumulate:
      // the host re-sends it whenever it changes and sends 0 when modulation
      // stops. Adding it into the stored value instead ratcheted a parameter
      // to its limit under a steady modulator and never gave the value back.
      //
      // Per-note modulation is deliberately not handled: Swell decides which
      // notes exist, so a per-voice offset has nothing to act on.
      if (ev->param_id < ParameterManager::TOTAL_PARAMS &&
          ev->note_id < 0 && ev->key < 0 && ev->channel < 0) {
        paramMod[ev->param_id] = ev->amount;
        dirty = true;
      }
      break;
    }
    default:
      break;
  }
}

// Automation and modulation from params.flush, when no process() is running.
void SwellPlugin::handleParamEvents(const clap_input_events* events) {
  if (events == nullptr) return;
  bool dirty = false;
  const uint32_t size = events->size(events);
  for (uint32_t i = 0; i < size; i++) {
    const clap_event_header* hdr = events->get(events, i);
    if (hdr && (hdr->type == CLAP_EVENT_PARAM_VALUE || hdr->type == CLAP_EVENT_PARAM_MOD))
      handleInputEvent(hdr, dirty);
  }
  if (dirty) {
    syncAllParameters();
    publishMirror();
  }
}


// ---------------------------------------------------------------------------
// Remote controls: pages of eight, for a hardware controller
// ---------------------------------------------------------------------------
//
// Grouped the way the panels are, so a controller's eight encoders line up with
// something you can name. Appearance is deliberately absent -- it is a
// preference about how the plugin looks, not a control worth an encoder.

namespace {
struct RemotePage { const char* section; const char* name; clap_id ids[8]; };
constexpr clap_id NONE = CLAP_INVALID_ID;
// Laid out 2026-12-16 (Brian took the proposal as written). Rules: page 1 is
// Main in both plugins, top row for the mix controls (empty until those are
// built), bottom row for the clock; two rows of four, because controllers
// and Bitwig show eight as 2 x 4; pages follow the editor; every automatable
// control is on a page (clapext checks it); empty slots stay empty.
const RemotePage REMOTE_PAGES[] = {
  { "Swell", "Main",
    { NONE, NONE, NONE, NONE,
      (clap_id)ParamID::RATE,       (clap_id)ParamID::DIVISION,
      (clap_id)ParamID::STEPS,      (clap_id)ParamID::SPREAD_DIR } },
  // The two voices in columns: power, pattern, then each voice's Shift below.
  { "Swell", "Voices",
    { (clap_id)ParamID::ANCHOR_ON,      (clap_id)ParamID::MOVEMENT_ON,
      (clap_id)ParamID::ANCHOR_PATTERN, (clap_id)ParamID::MOVEMENT_SHAPE,
      (clap_id)ParamID::SHIFT_ANCHOR,   (clap_id)ParamID::SHIFT_HIGH,
      (clap_id)ParamID::SHIFT_MID,      (clap_id)ParamID::SHIFT_LOW } },
  // Steps and Range on top, the Notes panel below.
  { "Swell", "Notes",
    { (clap_id)ParamID::MOVEMENT_STEPS, (clap_id)ParamID::MUTES,
      (clap_id)ParamID::SPREAD,         (clap_id)ParamID::RAND_OCTAVE,
      (clap_id)ParamID::VELOCITY,       (clap_id)ParamID::RAND_VELOCITY,
      (clap_id)ParamID::NOTE_LENGTH,    (clap_id)ParamID::RAND_LENGTH } },
  // Timing: Motion and Feel (Brian, 2026-12-17: not a panel name).
  { "Swell", "Timing",
    { (clap_id)ParamID::WAVE_DRIFT, (clap_id)ParamID::WAVE_CYCLE,
      (clap_id)ParamID::SHUFFLE,    (clap_id)ParamID::HUMANIZE,
      NONE, NONE, NONE, NONE } },
};
constexpr uint32_t REMOTE_PAGE_COUNT =
    static_cast<uint32_t>(sizeof(REMOTE_PAGES) / sizeof(REMOTE_PAGES[0]));
}  // namespace

uint32_t SwellPlugin::remoteControlsCount() const { return REMOTE_PAGE_COUNT; }

bool SwellPlugin::remoteControlsGet(uint32_t index,
                                     clap_remote_controls_page_t* page) const {
  if (index >= REMOTE_PAGE_COUNT || !page) return false;
  const RemotePage& src = REMOTE_PAGES[index];
  memset(page, 0, sizeof(*page));
  snprintf(page->section_name, sizeof(page->section_name), "%s", src.section);
  snprintf(page->page_name, sizeof(page->page_name), "%s", src.name);
  page->page_id = index;
  page->is_for_preset = false;
  for (int i = 0; i < CLAP_REMOTE_CONTROLS_COUNT; i++)
    page->param_ids[i] = (i < 8) ? src.ids[i] : CLAP_INVALID_ID;
  return true;
}

// ---------------------------------------------------------------------------
// Parameter indication: what the host has done to a control
// ---------------------------------------------------------------------------
//
// Never saved -- the extension is explicit that these are display state and
// default to off. Stored as a bit each so the UI can mark a knob the host has
// mapped or is automating.

void SwellPlugin::setParamMapping(clap_id id, bool hasMapping) {
  if (id >= ParameterManager::TOTAL_PARAMS) return;
  if (hasMapping) paramIndication[id] |= 1u;
  else            paramIndication[id] &= ~1u;
  // No push: the GUI timer diffs this the same way it diffs parameter values.
}

void SwellPlugin::setParamAutomation(clap_id id, uint32_t state) {
  if (id >= ParameterManager::TOTAL_PARAMS) return;
  const bool live = state == CLAP_PARAM_INDICATION_AUTOMATION_PLAYING
                 || state == CLAP_PARAM_INDICATION_AUTOMATION_RECORDING
                 || state == CLAP_PARAM_INDICATION_AUTOMATION_OVERRIDING;
  if (live) paramIndication[id] |= 2u;
  else      paramIndication[id] &= ~2u;
}

// ---------------------------------------------------------------------------
// State context: a duplicate should not play the same thing
// ---------------------------------------------------------------------------

void SwellPlugin::notifyHostParamValues() {
  // Every hop is checked, including host->get_extension itself. A host is
  // supposed to provide it, but "supposed to" is not a thing to dereference:
  // the test harness is a deliberately minimal host with none, and it crashed
  // the plugin outright the first time a preset was loaded.
  if (!host || !host->get_extension) return;
  const auto* hp = static_cast<const clap_host_params_t*>(
      host->get_extension(host, CLAP_EXT_PARAMS));
  if (hp && hp->rescan) hp->rescan(host, CLAP_PARAM_RESCAN_VALUES);
}

void SwellPlugin::notifyHostParamInfo() {
  if (!host || !host->get_extension) return;
  const auto* hp = static_cast<const clap_host_params_t*>(host->get_extension(host, CLAP_EXT_PARAMS));
  if (hp && hp->rescan)
    hp->rescan(host, CLAP_PARAM_RESCAN_INFO | CLAP_PARAM_RESCAN_TEXT | CLAP_PARAM_RESCAN_VALUES);
}

bool SwellPlugin::loadPresetByKey(const char* loadKey) {
  requireMainThread("preset_load.from_location");
  const int idx = Presets::indexOf(loadKey);
  if (idx < 0) return false;
  Values next = currentValues();
  if (!Presets::apply(static_cast<uint32_t>(idx), next.data(), next.size()))
    return false;
  // A preset sets values; it does not carry anyone's modulation with it.
  dice.store(0, std::memory_order_relaxed);   // a preset plays as it was made
  applyFromMain(next, true);
  notifyHostParamValues();
  return true;
}

std::string SwellPlugin::sequenceText() const {
  const Values v = currentValues();
  return Presets::sequenceText(v.data(), v.size());
}

bool SwellPlugin::pasteSequenceText(const char* text) {
  requireMainThread("paste sequence");
  return seabed::loadSequenceText(text, [this](const char* path) { return loadPresetFile(path); });
}

bool SwellPlugin::loadPresetFile(const char* path) {
  requireMainThread("preset_load.from_location");
  // Read into a copy first: a half-parsed file must not leave the engine
  // holding half a preset.
  Values next = currentValues();
  if (!Presets::readFile(path, nullptr, 0, nullptr, 0,
                         next.data(), next.size())) {
    char msg[512];
    snprintf(msg, sizeof msg,
             "Swell: could not read the preset file \"%s\" -- nothing was "
             "changed", path ? path : "(none)");
    hostLog(CLAP_LOG_WARNING, msg);
    return false;
  }
  dice.store(0, std::memory_order_relaxed);   // a preset plays as it was made
  applyFromMain(next, true);
  notifyHostParamValues();
  return true;
}

bool SwellPlugin::stateSaveContext(const clap_ostream* stream, uint32_t) {
  // The same bytes whatever the context: what differs is how they are READ.
  return stateSave(stream);
}

bool SwellPlugin::stateLoadContext(const clap_istream* stream, uint32_t contextType) {
  if (!stateLoad(stream)) return false;
  if (contextType == CLAP_STATE_CONTEXT_FOR_DUPLICATE) {
    // Duplicating a generator that plays exactly what the original plays gives
    // you two of the same part. Everything else is carried over; only the Seed
    // moves, so the copy is the same patch throwing different dice.
    const size_t seed = static_cast<size_t>(ParamID::SEED);
    const auto& info = ParameterManager::getInfo(static_cast<uint32_t>(seed));
    const double span = info.maxValue - info.minValue + 1.0;
    Values next = currentValues();
    next[seed] = info.minValue + std::fmod(next[seed] - info.minValue + 1.0, span);
    // And the copy's Randomize walks its own path: a new seed is picked on
    // its first press.
    next[static_cast<size_t>(ParamID::RAND_SEED)]  = 0.0;
    next[static_cast<size_t>(ParamID::RAND_COUNT)] = 0.0;
    applyFromMain(next, false);
  } else if (contextType == CLAP_STATE_CONTEXT_FOR_PRESET) {
    // A preset saved from another Swell would otherwise walk the same
    // Randomize path as the one it came from.
    Values next = currentValues();
    next[static_cast<size_t>(ParamID::RAND_SEED)]  = 0.0;
    next[static_cast<size_t>(ParamID::RAND_COUNT)] = 0.0;
    applyFromMain(next, false);
  }
  notifyHostParamValues();
  return true;
}

// Semitones away from the host's 12-TET reading of the key, as the master
// tunes it right now. 0 when the master leaves the key alone.
double SwellPlugin::mtsOffset(uint8_t key) {
  const double target = mtsClient.getNoteFrequency(key);
  const double standard = midiNoteToFrequency(key);
  if (target <= 0.0 || standard <= 0.0) return 0.0;
  const double semis = 12.0 * std::log2(target / standard);
  return std::fabs(semis) > 0.0001 ? semis : 0.0;
}

void SwellPlugin::pushTuning(const clap_output_events* events, uint32_t time,
                             int32_t noteId, int16_t channel, uint8_t key,
                             double semitones) {
  clap_event_note_expression exp;
  memset(&exp, 0, sizeof(exp));
  exp.header.size = sizeof(exp);
  exp.header.type = CLAP_EVENT_NOTE_EXPRESSION;
  exp.header.time = time;
  exp.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  exp.header.flags = 0;
  exp.expression_id = CLAP_NOTE_EXPRESSION_TUNING;
  exp.note_id = noteId;
  exp.port_index = 0;
  exp.channel = channel;
  exp.key = key;
  exp.value = semitones;  // the tuning expression is in semitones
  events->try_push(events, &exp.header);
}

// Notes already sounding follow the master too: a new scale, or MTS-ESP
// switched off or the master gone, moves them at the start of this block.
// Sent before any of this block's notes, so the events stay in time order.
void SwellPlugin::retuneSounding(const clap_output_events* events, bool tuned) {
  for (size_t i = 0; i < soundingCount; i++) {
    Sounding& s = sounding[i];
    const double want = tuned ? mtsOffset(s.key) : 0.0;
    if (std::fabs(want - s.semitones) < 0.0001) continue;  // a 1/100 cent
    pushTuning(events, 0, s.noteId, s.channel, s.key, want);
    s.semitones = want;
  }
}

void SwellPlugin::emitNotes(const clap_output_events* events,
                            const std::vector<Note>& outputNotes) {
  const bool tuned = paramValues[static_cast<size_t>(ParamID::MTS_ENABLE)] > 0.5
                  && mtsClient.isConnected();
  mtsMirror.store(tuned ? 1 : 0, std::memory_order_relaxed);

  retuneSounding(events, tuned);

  for (const auto& note : outputNotes) {
    if (note.on && tuned && mtsClient.shouldFilterNote(note.key)) {
      continue;
    }

    clap_event_note noteEvent;
    memset(&noteEvent, 0, sizeof(noteEvent));
    noteEvent.header.size = sizeof(clap_event_note);
    noteEvent.header.type = note.on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
    noteEvent.header.time = static_cast<uint32_t>(note.sampleOffset);
    noteEvent.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    noteEvent.header.flags = 0;
    noteEvent.note_id = note.noteId;
    noteEvent.port_index = 0;
    noteEvent.channel = note.channel;
    noteEvent.key = note.key;
    noteEvent.velocity = note.on ? (note.velocity / 127.0) : 0.0;

    if (!events->try_push(events, &noteEvent.header)) {
      continue;
    }

    if (!note.on) {
      // Matched the way a host matches a note-off: by id when both have one,
      // otherwise by key and channel.
      for (size_t i = 0; i < soundingCount; i++) {
        const Sounding& s = sounding[i];
        const bool same = (note.noteId >= 0 && s.noteId >= 0)
            ? s.noteId == note.noteId
            : (s.key == note.key && s.channel == note.channel);
        if (same) {
          sounding[i] = sounding[--soundingCount];
          break;
        }
      }
      continue;
    }

    // MTS-ESP retuning rides along as a per-note tuning expression, in
    // semitones away from the host's 12-TET interpretation of the key.
    const double semis = tuned ? mtsOffset(note.key) : 0.0;
    if (semis != 0.0) {
      pushTuning(events, static_cast<uint32_t>(note.sampleOffset), note.noteId,
                 note.channel, note.key, semis);
    }
    if (soundingCount == sounding.size()) {
      // Cannot happen with two voices; if it ever does, forget the oldest.
      for (size_t i = 1; i < soundingCount; i++) sounding[i - 1] = sounding[i];
      --soundingCount;
    }
    sounding[soundingCount++] = { note.noteId, note.channel, note.key, semis };
  }
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

namespace {
// The state is text: a header line, then one "id value" line per parameter.
//
//   Swell State 2
//   anchor_pattern 3
//   rate 0.25
//   ...
//
// Keyed by the parameter's id, never its position. The binary "SQL4" format
// before it stored values by index, so inserting or reordering a parameter
// moved every saved value into the wrong control -- which is how the last
// format change cost every existing project its settings. An id that this
// build does not know is skipped; a parameter the state does not mention keeps
// its default. Adding, removing or reordering parameters no longer breaks
// anything that was saved.
//
// What must NOT come back is the failure path the old migrations guarded:
// state that cannot be read is reset to defaults and reported as loaded,
// because a host reads a false from stateLoad as the plugin itself being
// broken, and refuses to instantiate it at all.
constexpr char STATE_HEADER[] = "Swell State";
// The dice (plugin.h) ride along in the state under their own key.
constexpr char DICE_KEY[] = "instance.dice";
// 3 (2026-12-18): Rate is an index, Hits a count, percent knobs 0..100. A
// version 2 or older state (and SQL4) is converted by fromVersion2.
constexpr int STATE_VERSION = 3;

// The previous format, read so projects saved before the change keep their
// settings: the magic, a uint32 count, then `count` doubles by parameter index.
// Never written. The index order it relies on is frozen in LEGACY_SQL4_IDS.
constexpr uint32_t LEGACY_SQL4_MAGIC = 0x53514C34;  // "SQL4"
// Index order as of the format's retirement, 2026-12-04. Frozen: do not edit
// when parameters change -- that is the whole reason it is written out here.
constexpr const char* LEGACY_SQL4_IDS[] = {
  "anchor.pattern",
  "anchor.on",
  "movement.shape",
  "movement.on",
  "wave.hits",
  "note.length",
  "note.lengthRandom",
  "note.velocity",
  "note.velocityRandom",
  "var.range",
  "var.spread",
  "time.humanize",
  "wave.mutes",
  "global.rate",
  "global.division",
  "global.steps",
  "global.shuffle",
  "global.retrig",
  "global.syncSong",
  "global.mtsEsp",
  "movement.drift",
  "movement.cycle",
  "global.seed",
  "global.rerollPerLoop",
  "global.appearance",
};
constexpr uint32_t LEGACY_SQL4_COUNT =
    static_cast<uint32_t>(sizeof LEGACY_SQL4_IDS / sizeof LEGACY_SQL4_IDS[0]);
}

bool SwellPlugin::stateSave(const clap_ostream* stream) {
  if (stream == nullptr) return false;

  const Values values = currentValues();
  dlog("STATE.SAVE: Hits=%.4f Rate=%.4f Seed=%.0f Steps=%.0f",
       values[(size_t)ParamID::MOVEMENT_STEPS],
       values[(size_t)ParamID::RATE],
       values[(size_t)ParamID::SEED],
       values[(size_t)ParamID::STEPS]);

  std::string text = std::string(STATE_HEADER) + " " + std::to_string(STATE_VERSION) + "\n";
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    text += ParameterManager::getInfo(i).id;
    text += ' ';
    text += seabed::formatNumber(values[i]);
    text += '\n';
  }
  // Not a parameter (see `dice`), so not in the loop. Older builds skip a key
  // they do not know.
  text += DICE_KEY;
  text += ' ';
  text += std::to_string(dice.load(std::memory_order_relaxed));
  text += '\n';

  const char* p = text.data();
  uint64_t left = text.size();
  while (left > 0) {
    const int64_t n = stream->write(stream, p, left);
    if (n <= 0) return false;
    p += n;
    left -= static_cast<uint64_t>(n);
  }
  return true;
}

// A value saved under a key that has since changed meaning, rewritten to the
// key and scale it has now. "global.shuffle" was Swing as 0.5..0.75 (a delay
// of value - 0.5 steps); "global.swing" is 0..1 for up to half a step.
static const char* currentKey(const char* key, double& v) {
  if (strcmp(key, "global.shuffle") == 0) { v = (v - 0.5) * 2.0; return "global.swing"; }
  return key;
}

bool SwellPlugin::stateLoad(const clap_istream* stream) {
  requireMainThread("state.load");
  if (stream == nullptr) return false;

  // Falling back to defaults is deliberate -- see above -- but it used to
  // happen in total silence, and silence is the wrong half of that decision. A
  // project that opens on the defaults has lost its settings, and the person it
  // happened to should be able to find out why without a debugger.
  auto resetToDefaults = [this](const char* why) {
    char msg[200];
    snprintf(msg, sizeof msg,
             "Swell: could not read the saved state (%s) -- every parameter "
             "has gone back to its default", why);
    hostLog(CLAP_LOG_WARNING, msg);
    Values next;
    for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
      next[i] = ParameterManager::getInfo(i).defaultValue;
    applyFromMain(next, false);
    notifyHostParamValues();
    return true;
  };
  auto clampTo = [](uint32_t i, double v) {
    const auto& info = ParameterManager::getInfo(i);
    return v < info.minValue ? info.minValue : (v > info.maxValue ? info.maxValue : v);
  };

  // The whole stream, then parse. It is a few hundred bytes.
  std::string data;
  char chunk[1024];
  for (;;) {
    const int64_t n = stream->read(stream, chunk, sizeof chunk);
    if (n <= 0) break;
    data.append(chunk, static_cast<size_t>(n));
  }
  dlog("STATE.LOAD begin: %zu bytes", data.size());

  // An EMPTY state is a real failure and is reported as one. Nothing was lost,
  // nothing was misread -- the host handed over no state at all, and saying so
  // is what the spec asks for. This is distinct from the cases below.
  if (data.empty()) {
    hostLog(CLAP_LOG_WARNING, "Swell: the host handed over an empty state to load");
    return false;
  }

  Values next;
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
    next[i] = ParameterManager::getInfo(i).defaultValue;
  // A state saved before Spread Direction existed threw up and down, so it
  // loads as Up + Down and plays as it did. A new instance (the default) is Up.
  next[static_cast<size_t>(ParamID::SPREAD_DIR)] = 1.0;
  // A project saved before the dice existed carries its seed in Seed alone:
  // dice 0 plays it exactly as saved.
  int loadedDice = 0;

  uint32_t magic = 0;
  if (data.size() >= sizeof magic) memcpy(&magic, data.data(), sizeof magic);

  if (magic == LEGACY_SQL4_MAGIC) {
    // The old binary format. Its values sit in the order parameters had when
    // it was retired, and that order is now ALSO keyed by id, so this keeps
    // working whatever happens to ParamID from here on.
    uint32_t count = 0;
    if (data.size() < 8) return resetToDefaults("it ended before the parameter count");
    memcpy(&count, data.data() + 4, sizeof count);
    if (data.size() < 8 + static_cast<size_t>(count) * sizeof(double))
      return resetToDefaults("it ended part way through the parameters");
    const uint32_t known = count < LEGACY_SQL4_COUNT ? count : LEGACY_SQL4_COUNT;
    for (uint32_t k = 0; k < known; k++) {
      double v = 0.0;
      memcpy(&v, data.data() + 8 + k * sizeof(double), sizeof v);
      const char* key = currentKey(LEGACY_SQL4_IDS[k], v);
      for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
        if (strcmp(ParameterManager::getInfo(i).id, key) == 0) {
          next[i] = clampTo(i, ParameterManager::fromVersion2(i, v));
          break;
        }
    }
    dlog("  STATE.LOAD: legacy SQL4, %u values", count);
  } else {
    if (data.compare(0, sizeof STATE_HEADER - 1, STATE_HEADER) != 0)
      return resetToDefaults("it was written by a different version");
    // "Swell State 2": the number after the header. Missing reads as 1.
    const int version = std::atoi(data.c_str() + sizeof STATE_HEADER - 1);
    const bool old = version < 3;
    // Cycle's default was 2 loops until then; a state that never mentions it
    // keeps playing that.
    if (old) next[static_cast<size_t>(ParamID::WAVE_CYCLE)] = 3.0;
    size_t pos = data.find('\n');
    while (pos != std::string::npos) {
      const size_t start = pos + 1;
      pos = data.find('\n', start);
      std::string line = data.substr(start, pos == std::string::npos
                                                ? std::string::npos : pos - start);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const size_t sp = line.rfind(' ');
      if (sp == std::string::npos) continue;
      line[sp] = 0;
      double v = 0.0;
      if (!seabed::parseNumber(line.c_str() + sp + 1, v)) continue;
      if (strcmp(line.c_str(), DICE_KEY) == 0) {
        loadedDice = ((static_cast<int>(std::lround(v)) % SEEDS) + SEEDS) % SEEDS;
        continue;
      }
      const char* key = currentKey(line.c_str(), v);
      for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++)
        if (strcmp(ParameterManager::getInfo(i).id, key) == 0) {
          next[i] = clampTo(i, old ? ParameterManager::fromVersion2(i, v) : v);
          break;
        }
    }
  }

  dlog("  STATE.LOAD ok: Hits=%.4f Rate=%.4f Seed=%.0f Steps=%.0f",
       next[(size_t)ParamID::MOVEMENT_STEPS],
       next[(size_t)ParamID::RATE],
       next[(size_t)ParamID::SEED],
       next[(size_t)ParamID::STEPS]);
  dice.store(loadedDice, std::memory_order_relaxed);
  applyFromMain(next, false);
  // Tell the host every value just moved. Without this a host opening a project
  // keeps showing the values it had before the load -- clap-validator reports it
  // as "these changed without a rescan request".
  notifyHostParamValues();
  return true;
}

} // namespace Swell

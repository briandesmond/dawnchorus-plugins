#pragma once
#include "types.h"
#include "parameters.h"
#include "engine.h"
#include "gui.h"
#include <atomic>
#include <array>
#include <mutex>
#include <vector>
#include <string>
#include <clap/clap.h>

namespace Shoal {

// Deliberately a COPY of Swell's shape, not a shared base class. The plumbing
// is the same in kind -- a mirror the interface reads, a queue the interface
// writes, state save/load -- but Swell's was shaped by having chord input and
// two voices, and extracting a base class from one implementation would give
// Shoal an abstraction shaped like Swell. Once this exists and both are
// running, the genuinely common surface is evidence rather than a guess, and
// that is when it moves to seabed. See seabed/weyl.h for what already did.
class ShoalPlugin {
public:
  explicit ShoalPlugin(const clap_host* h) : host(h) {}

  bool init();
  void activate(double sampleRate);
  // params.flush: [active ? audio-thread : main-thread]. Takes a pending patch,
  // applies the host's events, and sends the UI's queued edits out.
  void flush(const clap_input_events_t* in, const clap_output_events_t* out);
  void deactivate();
  void reset();
  clap_process_status process(const clap_process* p);

  // --- parameters ---
  double paramValue(uint32_t id) const;
  // Main thread. One value; the engine takes it at its next block if active.
  void   setParamValue(uint32_t id, double v);
  bool   stateSave(const clap_ostream* s) const { return stateSave(s, false); }
  // forPreset: Appearance is written as its default, because it belongs to the
  // person, not the patch. Nothing is changed to do it.
  bool   stateSave(const clap_ostream* s, bool forPreset) const;
  bool   stateLoad(const clap_istream* s);
  // Presets. Both set every carried parameter through setParamValue, then tell
  // the host its values moved. Main thread, like state loads.
  bool loadPresetByKey(const char* loadKey);
  bool loadPresetFile(const char* path);
  // Copy Sequence / Paste Sequence in the dice menu (seabed/sequencetext.h).
  std::string sequenceText() const;
  bool pasteSequenceText(const char* text);
  void notifyHostParamValues();
  // Tell the host to re-read what the parameters ARE, not just their values.
  // A host caches name, range and flags; when a range changes between builds
  // it keeps the old one and clamps to it -- which is a control that silently
  // stops working, with nothing wrong on this side of the boundary.
  void notifyHostParamInfo();
  // Note names (CLAP note-name). noteNameGet answers the host; checkNoteNames
  // tells it the names moved when any lane's note has changed since it last
  // asked. Main thread. onMainThread is the host's request_callback answer.
  bool noteNameGet(uint32_t index, clap_note_name_t* nn) const;
  void checkNoteNames();
  void mainThreadCallback();
  // Host log and thread check: the two are only worth having together. A
  // main-thread call arriving on the wrong thread is reported to the host's
  // log as HOST_MISBEHAVING rather than silently corrupting parameter state.
  void hostLog(clap_log_severity severity, const char* msg) const;
  bool onMainThread() const;                 // true when the host has no opinion
  bool requireMainThread(const char* what) const;

  // --- called from the web view, main thread ---
  void uiParam(uint32_t id, double value);
  // Many parameters at once (Randomize, Undo, the lane menu): one hand-over,
  // like a preset load, not hundreds of separate edits.
  void uiSetMany(const std::vector<std::pair<uint32_t, double>>& edits);
  // The engine's value, for the tests. Audio thread (or inactive) only.
  double engineValue(uint32_t id) const {
    return id < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS) ? engineValues[id] : 0.0;
  }
  void uiGesture(uint32_t id, bool begin);
  void uiGround(int r, int g, int b);
  void uiNoteMap(int map);               // remember the map just picked
  int  rememberedNoteMap() const;        // what a new instance starts on
  bool uiRequestScale(double scale);
  // The host telling us it is automating or has mapped a control. Stored for
  // the interface; it changes nothing about what is played.
  // --- the four the audit kept listing -------------------------------------
  bool voiceInfoGet(clap_voice_info_t* info) const;
  uint32_t remoteControlsCount() const;
  bool remoteControlsGet(uint32_t index, clap_remote_controls_page_t* page) const;
  bool stateSaveContext(const clap_ostream* stream, uint32_t contextType);
  bool stateLoadContext(const clap_istream* stream, uint32_t contextType);
  bool contextMenuPopulate(const clap_context_menu_target_t* target,
                           const clap_context_menu_builder_t* builder) const;
  bool contextMenuPerform(const clap_context_menu_target_t* target, clap_id action);
  // A control was right-clicked in the editor: ask the HOST for its own menu
  // on that parameter (automation, modulation, controller mapping).
  void uiContextMenu(uint32_t paramId, int32_t x, int32_t y);

  void uiParamIndication(uint32_t id, uint32_t automationState) {
    if (id < ParameterManager::TOTAL_PARAMS)
      paramInd[id].store(static_cast<uint8_t>(automationState),
                         std::memory_order_relaxed);
  }
  uint8_t paramIndication(uint32_t id) const {
    return id < ParameterManager::TOTAL_PARAMS
         ? paramInd[id].load(std::memory_order_relaxed) : 0;
  }
  double modMirrorValue(uint32_t id) const {
    return id < ParameterManager::TOTAL_PARAMS
         ? paramMod[id].load(std::memory_order_relaxed) : 0.0;
  }
  double mirrorValue(uint32_t id) const;
  int playStep() const { return uiStep.load(std::memory_order_relaxed); }
  int playLoop() const { return uiLoop.load(std::memory_order_relaxed); }
  int laneColumn(int lane) const { return laneCol[lane].load(std::memory_order_relaxed); }
  uint32_t fireSeq(int lane) const { return laneSeq[lane].load(std::memory_order_relaxed); }
  int      firePos(int lane) const { return lanePos[lane].load(std::memory_order_relaxed); }

  // --- gui ---
  bool guiCreate();
  void guiDestroy();
  // Frees the editor for good, parked or open. Called as the instance goes.
  void guiRelease();
  bool guiSetParent(void* parent);
  void guiSetSize(uint32_t w, uint32_t h);
  void guiGetSize(uint32_t* w, uint32_t* h) const;
  void guiShow();
  void guiHide();
  bool guiIsCreated() const { return guiHandle != nullptr; }

  const clap_host* host = nullptr;

private:
  // ---- whole-patch changes made on the main thread ------------------------
  // State and preset loads replace many values at once on the main thread,
  // while process() may be running. Writing engineValues from there let one
  // block read half the old patch and half the new. When active, the new
  // values wait here and the audio thread takes them at its next block or
  // flush; it only ever try_locks, so it never waits on the main thread.
  using Values = std::array<double, ParameterManager::TOTAL_PARAMS>;
  bool active = false;                       // main thread only
  std::mutex pendingLock;
  Values pendingValues{};
  std::atomic<bool> pendingReady{false};
  Values currentValues() const;              // main thread: what the host sees
  void applyFromMain(const Values& next);    // main thread
  void handOver(const Values& next);         // main thread: pending, in queue order
  bool takePending();                        // audio thread, or flush
  // Clamped and rounded the way every stored value is.
  static double conform(uint32_t id, double v);
  // Parses a saved state into `next`. False when it is not one of ours.
  bool parseState(const clap_istream* s, Values& next, bool& empty) const;

  // What process() hands the engine: stored value plus modulation. A member,
  // not a thread_local: a thread_local vector allocated on the first block of
  // every audio thread the host used, and its destructor lives in this bundle,
  // which may already be unloaded when the host's thread exits.
  Values modulated{};

  void drainUiQueue(const clap_output_events_t* out, uint32_t frames);
  void handleParamEvents(const clap_input_events_t* in);
  // One automation or modulation event. True when it changed a value.
  bool handleParamEvent(const clap_event_header_t* h);
  // Modulation over the set values, into the engine.
  void applyParams();

  struct UiEvent { uint32_t id; double value; uint8_t kind; };  // 0 set,1 begin,2 end,3 hand-over
  // A whole Randomize is a few hundred events; this is room for several at
  // once. A full queue still never drops an edit (see uiParam).
  static constexpr uint32_t UI_QUEUE = 4096;

  std::array<std::atomic<double>, ParameterManager::TOTAL_PARAMS> mirror{};
  std::array<double, ParameterManager::TOTAL_PARAMS> engineValues{};
  std::array<UiEvent, UI_QUEUE> uiQueue{};
  std::atomic<uint32_t> uiHead{0}, uiTail{0};
  // The queue was full: once it is drained, take every value from the mirror.
  std::atomic<bool> uiOverflow{false};
  // Note names (CLAP note-name). The keys the host was last told about, main
  // thread only; the audio thread sets noteNamesStale when a Note parameter
  // arrives from the host and asks for a main-thread callback.
  std::array<int, LANES> namedKeys{};
  std::atomic<bool> noteNamesStale{false};
  // A gesture begin that did not fit, so its end is not sent alone. Main thread.
  std::array<bool, ParameterManager::TOTAL_PARAMS> gestureDropped{};
  std::array<std::atomic<bool>, ParameterManager::TOTAL_PARAMS> pendingEnd{};
  std::atomic<bool> anyPendingEnd{false};
  // Hand-overs waiting in the queue. While one waits, it is taken at its place
  // in the queue, so an edit queued before it cannot land on top of it.
  std::atomic<int> handOversQueued{0};
  bool pushUiEvent(const UiEvent& e);
  void requestHostFlush();
  std::atomic<int> uiStep{0}, uiLoop{0};
  // How far the host has pushed each control, as an OFFSET applied on the way
  // into the engine and never folded into the stored value. Modulation is
  // non-destructive: grabbing a knob that had drifted must start the drag from
  // the value you set, not from where a modulator happened to leave it.
  std::atomic<double> paramMod[ParameterManager::TOTAL_PARAMS]{};
  std::atomic<uint8_t> paramInd[ParameterManager::TOTAL_PARAMS]{};
  std::atomic<uint32_t> laneSeq[LANES]{};
  std::atomic<int> lanePos[LANES]{};
  std::atomic<int> laneCol[LANES]{};

  Engine engine;
  std::vector<Note> notes;
  std::vector<Note> piece;                  // what one engine.process() call made
  std::atomic<bool> resetWanted{false};     // reset(): the next process() closes what sounds
  Gui* guiHandle = nullptr;
  // The editor from the last time the window was open, kept so reopening it
  // does not build a new web view. See gui::park.
  Gui* parkedGui = nullptr;
  uint32_t guiW = gui::OPEN_WIDTH, guiH = gui::OPEN_HEIGHT;
  double sampleRate = 48000.0;
  // Only to notice the transport stopping, so sounding notes get closed. The
  // pattern's position comes from the timeline, never from this.
  bool wasPlaying = false;
};

} // namespace Shoal

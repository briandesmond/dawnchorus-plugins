#pragma once
#include <cmath>

#include <clap/clap.h>
#include "types.h"
#include "arpeggiator.h"
#include "parameters.h"
#include "mts_esp_client.h"
#include "gui.h"
#include <array>
#include <atomic>
#include <mutex>
#include <vector>
#include <string>

namespace Swell {

class SwellPlugin {
public:
  explicit SwellPlugin(const clap_host* host);
  ~SwellPlugin();

  const clap_plugin* plugin();

  bool init();
  bool activate(double sampleRate, uint32_t minFrameCount, uint32_t maxFrameCount);
  void deactivate();

  clap_process_status process(const clap_process* process);

  uint32_t getParamCount() const;
  bool getParamInfo(uint32_t paramIndex, clap_param_info* info) const;
  bool getParamValue(clap_id paramId, double* value) const;
  bool setParamValue(clap_id paramId, double value);
  bool getParamValueAsString(clap_id paramId, double value, char* out, uint32_t outSize) const;
  bool setParamValueFromString(clap_id paramId, const char* valueStr, double* outValue);

  bool stateSave(const clap_ostream* stream);
  bool stateLoad(const clap_istream* stream);

  void handleParamEvents(const clap_input_events* events);
  // Push whatever the UI has changed out to the host. Called from process() and
  // from params.flush(), so a control moved while the engine is idle is still
  // reported -- including the gesture brackets a host needs to know which
  // parameter you just touched.
  void drainUiEvents(const clap_output_events* out);

  // ---- CLAP extensions ----------------------------------------------------
  uint32_t remoteControlsCount() const;
  bool remoteControlsGet(uint32_t index, clap_remote_controls_page_t* page) const;
  void setParamMapping(clap_id id, bool hasMapping);
  void setParamAutomation(clap_id id, uint32_t state);
  bool stateSaveContext(const clap_ostream* stream, uint32_t contextType);
  bool stateLoadContext(const clap_istream* stream, uint32_t contextType);
  // Tell the host our values moved under it -- after a preset or a state load.
  void notifyHostParamValues();
  // Tell the host to re-read what the parameters ARE, not just their values.
  // A host caches name, range and flags; when a range changes between builds
  // it keeps the old one and clamps to it -- which is a control that silently
  // stops working, with nothing wrong on this side of the boundary.
  void notifyHostParamInfo();
  // Ask the host to come and collect what the UI just changed. CLAP's own
  // parameter documentation names this as step three of "turning a knob on the
  // plugin interface", and without it a queued edit waits for the host to
  // happen past rather than being fetched.
  void requestHostFlush();
  // The host's own log. Anything that fails quietly should say so here: a user
  // reporting a problem can read it in the DAW's log window, which beats a file
  // in /tmp that nobody knows to look for.
  void hostLog(clap_log_severity severity, const char* msg) const;
  // Ask the host whether we are on the thread we think we are. Costs nothing
  // when the host does not offer it, and turns a class of bug that shows up as
  // a rare glitch into something that says so out loud.
  bool onMainThread() const;
  // onMainThread, but it says so when the answer is no. Used on the entry
  // points that write paramValues, which is the state the audio thread reads.
  bool requireMainThread(const char* what) const;

  // ---- context menu -------------------------------------------------------
  // Our own items, which the host inserts into whatever menu it is building.
  bool contextMenuPopulate(const clap_context_menu_target_t* target,
                           const clap_context_menu_builder_t* builder);
  bool contextMenuPerform(const clap_context_menu_target_t* target, clap_id actionId);
  // Called from the web view when a control is right-clicked: asks the HOST to
  // show its own menu for that parameter, which is where "assign to modulator"
  // and "map to controller" live. Without this the only route to those is the
  // host's separate parameter list.
  void uiContextMenu(uint32_t paramId, int32_t x, int32_t y);
  // Loads a factory preset by its load_key. Musical parameters only.
  bool loadPresetByKey(const char* loadKey);
  // Loads a preset file from disk, by path.
  bool loadPresetFile(const char* path);
  // Copy Sequence / Paste Sequence in the dice menu (seabed/sequencetext.h).
  std::string sequenceText() const;
  bool pasteSequenceText(const char* text);

  ChordState& getArpeggiatorChordState() { return arpeggiator.getChordState(); }

  // ---- GUI ----------------------------------------------------------------
  bool guiCreate();
  void guiDestroy();
  bool guiSetParent(void* nsView);
  void guiSetSize(uint32_t w, uint32_t h);
  void guiGetSize(uint32_t* w, uint32_t* h) const;
  // The interface asking the host for a window size. CLAP's resize protocol
  // runs both ways: the host drives a drag through adjust_size/set_size, and
  // the plugin asks for a size of its own through clap_host_gui. This is that
  // second direction, and it is the whole of what the Size menu does -- the
  // host may say no, and the window is the host's either way.
  bool uiRequestScale(double scale);
  // The interface choosing a different chassis height, and asking the host for
  // a window to match.
  void uiSetDesignHeight(uint32_t h);
  uint32_t designHeight() const { return designH; }
  // The page reporting its own ground colour, so the view can be painted the
  // same underneath it. Sent on load and whenever the theme changes.
  void uiGround(int r, int g, int b);
  void guiShow();
  void guiHide();
  bool guiIsCreated() const { return guiHandle != nullptr; }

  // What the host should assume about our voices, for modulation purposes.
  bool voiceInfoGet(clap_voice_info_t* info) const;

  // Called from the web view on the main thread.
  void uiParam(uint32_t id, double value);
  // Many parameters at once (Randomize, Undo, the graph menu): one hand-over,
  // like a preset load, not hundreds of separate edits.
  void uiSetMany(const std::vector<std::pair<uint32_t, double>>& edits);
  // The engine's base value, for the tests. Audio thread (or inactive) only.
  double engineValue(uint32_t id) const {
    return id < ParameterManager::TOTAL_PARAMS ? paramValues[id] : 0.0;
  }
  void uiGesture(uint32_t id, bool begin);

  // Read by the GUI timer on the main thread; written by the audio thread.
  // Sequencer position for the UI playhead; -1 when nothing is sounding.
  // Step and loop come out of ONE atomic. As two, the interface could read a
  // fresh step beside a stale loop at the moment the pattern turned over, and
  // compute a position that never existed -- which showed up as Rotate taking
  // an extra step at the loop boundary that the engine never took.
  int playStep() const { return static_cast<int>(playPos.load(std::memory_order_relaxed) & 0xFFFFFFFF) - 1; }
  int playLoop() const { return static_cast<int>(playPos.load(std::memory_order_relaxed) >> 32); }
  int playDrift() const { return driftMirror.load(std::memory_order_relaxed); }
  // 1 when an MTS-ESP master is answering, 0 when not, for the UI badge.
  int mtsConnected() const { return mtsMirror.load(std::memory_order_relaxed); }

  // Main thread only, both written and read there -- the host sets it and the
  // GUI timer reads it, so no atomic is needed.
  uint8_t indicationValue(uint32_t id) const {
    return id < ParameterManager::TOTAL_PARAMS ? paramIndication[id] : 0;
  }
  double modMirrorValue(uint32_t id) const {
    return id < ParameterManager::TOTAL_PARAMS
         ? modMirror[id].load(std::memory_order_relaxed) : 0.0;
  }
  double mirrorValue(uint32_t id) const {
    return id < ParameterManager::TOTAL_PARAMS
             ? mirror[id].load(std::memory_order_relaxed) : 0.0;
  }
  // What the page is told. The same as mirrorValue except Seed, which the page
  // reads as the seed actually PLAYING: the parameter plus this instance's
  // dice (see dice below), so the graph draws what sounds.
  double pageValue(uint32_t id) const {
    const double v = mirrorValue(id);
    return id == static_cast<uint32_t>(ParamID::SEED) ? playingSeed(v) : v;
  }
  static constexpr int SEEDS = 8;
  int playingSeed(double seedParam) const {
    return (static_cast<int>(std::lround(seedParam)) + dice.load(std::memory_order_relaxed)) % SEEDS;
  }

private:
  // Each new Swell throws its own dice (Brian, 2026-12-10): an offset 0..7
  // added to Seed, picked in the constructor and saved with the project. It
  // is NOT the Seed parameter itself, because a parameter must start at its
  // declared default and two fresh instances must hold the same values (the
  // CLAP contract; clap-validator checks both). Old projects and presets
  // load with dice 0, so they play exactly as they did.
  std::atomic<int> dice{0};

  [[maybe_unused]] const clap_host* host;
  clap_plugin plugin_info;

  Arpeggiator arpeggiator;
  MTSESPClient mtsClient;

  // Owned by the audio thread once activated. paramValues is the BASE value --
  // what the user set and what automation writes. paramMod is the modulation
  // offset the host is currently applying on top of it, and is deliberately
  // never folded into the base: that separation is the whole point of CLAP
  // modulation, and it is what the host, the state and get_value all read back.
  std::array<double, ParameterManager::TOTAL_PARAMS> paramValues;
  std::array<double, ParameterManager::TOTAL_PARAMS> paramMod{};

  // What the host says about each control: mapped to hardware, or carrying
  // automation. Purely for display -- never saved, per the extension's rules.
  std::array<uint8_t, ParameterManager::TOTAL_PARAMS> paramIndication{};

  // What the engine actually plays: base plus modulation, clamped once.
  double effective(size_t id) const {
    const auto& info = ParameterManager::getInfo(static_cast<uint32_t>(id));
    const double v = paramValues[id] + paramMod[id];
    return v < info.minValue ? info.minValue : (v > info.maxValue ? info.maxValue : v);
  }

  // Audio thread publishes here; the GUI timer reads it. Atomic so the main
  // thread can never observe a torn double.
  std::array<std::atomic<double>, ParameterManager::TOTAL_PARAMS> mirror;
  // The modulation offset, mirrored the same way. The UI draws it as a second
  // arc rather than moving the knob: the value has not changed, and a knob that
  // drifted would start its next drag from the wrong place.
  std::array<std::atomic<double>, ParameterManager::TOTAL_PARAMS> modMirror;

  // ---- whole-patch changes made on the main thread ------------------------
  // State loads and preset loads replace every value at once, on the main
  // thread, while process() may be running on the audio thread. Writing
  // paramValues directly from there let the audio thread read half the old
  // patch and half the new one in a single block, and pushed values into the
  // engine while it was mid-step -- a lost "release pending" flag is a stuck
  // note. So when active, the new values are left here and the audio thread
  // takes them at the start of its next block (or the next flush).
  //
  // The audio thread only ever try_locks, so it can never wait on the main
  // thread; if the lock is busy it takes the values one block later.
  using Values = std::array<double, ParameterManager::TOTAL_PARAMS>;
  bool active = false;                       // main thread only
  std::mutex pendingLock;
  Values pendingValues{};
  bool pendingClearMod = false;              // guarded by pendingLock
  std::atomic<bool> pendingReady{false};
  // Main thread. Applies `next` now when inactive, or hands it to the audio
  // thread when active. Clearing modulation is what a preset or state load
  // wants: a new patch does not carry anyone's modulator offsets with it.
  void applyFromMain(const Values& next, bool clearMod);
  // Pending, in queue order: after every edit already made in the window.
  void handOver(const Values& next, bool clearMod);
  // Audio thread (or flush). True when a pending patch was taken.
  bool takePending();
  // Main thread: the values as the host and the UI should see them, including
  // a patch that has been handed over but not yet taken.
  Values currentValues() const;

  // Single-producer (main/GUI) single-consumer (audio) queue. The audio thread
  // drains it in process() and forwards each entry to the host so that moving a
  // control in the UI records automation.
  struct UiEvent { uint32_t id; double value; uint8_t kind; };  // 0=value 1=begin 2=end 3=hand-over
  // Room for several whole Randomize presses at once. A full queue still never
  // drops a value (see pushUiEvent).
  static constexpr uint32_t UI_QUEUE = 4096;
  std::array<UiEvent, UI_QUEUE> uiQueue;
  std::atomic<uint32_t> uiHead{0};   // written by main
  std::atomic<uint32_t> uiTail{0};   // written by audio
  // A value that found the queue full, applied after the queue drains.
  std::array<std::atomic<double>, ParameterManager::TOTAL_PARAMS> overflowValue{};
  std::array<std::atomic<bool>, ParameterManager::TOTAL_PARAMS> overflowSet{};
  // A gesture begin that did not fit, so its end is not sent alone. Main thread.
  std::array<bool, ParameterManager::TOTAL_PARAMS> gestureDropped{};
  std::array<std::atomic<bool>, ParameterManager::TOTAL_PARAMS> pendingEnd{};
  std::atomic<bool> anyPendingEnd{false};
  // Hand-overs from uiSetMany waiting in the queue (see drainUiEvents).
  std::atomic<int> handOversQueued{0};

  // low 32 bits: step + 1 (so -1 is representable). high 32: loop.
  std::atomic<uint64_t> playPos{0};
  std::atomic<int> driftMirror{0};
  std::atomic<int> mtsMirror{0};
  Gui* guiHandle = nullptr;
  // The editor from the last time the window was open, kept so reopening it
  // does not build a new web view. See gui::park.
  Gui* parkedGui = nullptr;
  // The window size, kept here rather than in the view: it has to survive the
  // window being closed and reopened, and it is what get_size answers with.
  uint32_t guiW = gui::OPEN_WIDTH;
  uint32_t guiH = gui::OPEN_HEIGHT;
  // The DESIGN height, which the picker layout can change: 4x3 banks need
  // 520, 4x2 need one 33px cell and its 8px gap less. Runtime rather than the
  // compile-time constant because it is now a setting, and every rule that
  // depends on the design size -- the aspect lock, the scale ladder, the size
  // the host is told -- has to move with it.
  uint32_t designH = gui::HEIGHT;

  double sampleRate;
  uint32_t maxFrameCount;

  bool pushUiEvent(uint32_t id, double value, uint8_t kind);
  void publishMirror();

  // One input event, applied now: a note, the pedal, automation, modulation.
  // `dirty` is set when a parameter changed and the engine needs a sync.
  void handleInputEvent(const clap_event_header* hdr, bool& dirty);
  // Run the sequencer over part of the block, `offset` samples in.
  void runSpan(std::vector<Note>& out, uint32_t offset, uint32_t count);
  // Hand the arpeggiator the block's transport, moved `offset` samples on.
  void passTransport(uint32_t offset);
  const clap_event_transport* spanTransport = nullptr;
  void emitNotes(const clap_output_events* events, const std::vector<Note>& notes);
  // Reused across blocks. A fresh vector here allocated on the audio thread
  // every single callback -- cheap on an idle machine, and exactly the kind of
  // thing that turns into an occasional dropout under load.
  std::vector<Note> scratchNotes;

  // The notes Swell has sent and not yet released, with the tuning it last
  // gave each. An MTS-ESP master can change scale while notes are held, and
  // its other clients retune those notes at once. Swell only set a note's
  // tuning as the note started, so a held note (the Anchor most of all) kept
  // the old scale. emitNotes() checks these every block and sends a fresh
  // tuning expression to any that moved. Audio thread only; Swell is
  // duophonic, so this is far more room than it needs.
  struct Sounding {
    int32_t noteId;
    int16_t channel;
    uint8_t key;
    double semitones;  // the tuning expression last sent for it
  };
  std::array<Sounding, 32> sounding{};
  size_t soundingCount = 0;
  void retuneSounding(const clap_output_events* events, bool tuned);
  double mtsOffset(uint8_t key);
  void pushTuning(const clap_output_events* events, uint32_t time, int32_t noteId,
                  int16_t channel, uint8_t key, double semitones);

  // Pushes every current parameter value into the engine.
  void syncAllParameters();
};

} // namespace Swell

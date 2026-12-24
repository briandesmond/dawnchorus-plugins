#include "seabed/rtsort.h"
#include "plugin.h"
#include "presets.h"
#include "userprefs.h"
#include "seabed/window.h"
#include "seabed/numtext.h"
#include "seabed/sequencetext.h"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <string>
#include <cstdio>
#include <cstdlib>

namespace Shoal {

bool ShoalPlugin::init() {
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++) {
    const double d = ParameterManager::getInfo(i).defaultValue;
    mirror[i].store(d, std::memory_order_relaxed);
    engineValues[i] = d;
  }
  // Appearance is yours, not the project's: start from what you last chose.
  {
    const uint32_t a = globalId(Global::APPEARANCE);
    const double v = UserPrefs::appearance(
        static_cast<int>(ParameterManager::getInfo(a).defaultValue));
    mirror[a].store(v, std::memory_order_relaxed);
    engineValues[a] = v;
  }
  // So are the lane notes, for a NEW instance: the note map you last picked.
  // A project or preset loaded after this brings its own notes as before.
  {
    const int m = UserPrefs::noteMap(0, NOTE_MAP_COUNT);
    for (int L = 0; L < LANES; L++) {
      const uint32_t id = laneParamId(L, LaneParam::NOTE);
      mirror[id].store(NOTE_MAPS[m][L], std::memory_order_relaxed);
      engineValues[id] = NOTE_MAPS[m][L];
    }
  }
  for (int L = 0; L < LANES; L++)
    namedKeys[L] = static_cast<int>(engineValues[laneParamId(L, LaneParam::NOTE)]);
  notes.reserve(1024);          // the audio thread must never allocate
  piece.reserve(1024);
  // Before the host trusts anything it remembers about us. This sat after the
  // return, so it never ran.
  notifyHostParamInfo();
  return true;
}

void ShoalPlugin::activate(double sr) {
  sampleRate = sr;
  engine.setSampleRate(sr);
  resetWanted = false;    // the engine starts clean, with nothing sounding
  takePending();          // unless it waits behind queued edits: see handOver
  active = true;
}
void ShoalPlugin::deactivate() {
  active = false;
  takePending();          // handed over just before deactivation: still ours
  // Nothing can be emitted from here, so this only forgets what was sounding:
  // the host ends those notes itself. Without it, the next activation sent
  // note-offs for notes from the last one, and a lane mid-flam carried on as
  // if no time had passed (Swell does the same, Arpeggiator::panic()).
  engine.reset();
  resetWanted = false;
  wasPlaying = false;
}

void ShoalPlugin::flush(const clap_input_events_t* in, const clap_output_events_t* out) {
  handleParamEvents(in);
  drainUiQueue(out, 0);
}
// [audio thread] There is no output here to close notes into, so the next
// process() does it before it plays anything. Forgetting them at once, as this
// did, left whatever was sounding without a note-off.
void ShoalPlugin::reset() { resetWanted = true; }

double ShoalPlugin::paramValue(uint32_t id) const {
  if (id >= static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) return 0.0;
  return mirror[id].load(std::memory_order_relaxed);
}
double ShoalPlugin::mirrorValue(uint32_t id) const { return paramValue(id); }

double ShoalPlugin::conform(uint32_t id, double v) {
  const auto& info = ParameterManager::getInfo(id);
  v = std::clamp(v, info.minValue, info.maxValue);
  return info.isStepped ? std::round(v) : v;
}

void ShoalPlugin::setParamValue(uint32_t id, double v) {
  if (id >= static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) return;
  Values next = currentValues();
  next[id] = v;
  applyFromMain(next);
}

ShoalPlugin::Values ShoalPlugin::currentValues() const {
  Values v;
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
    v[i] = mirror[i].load(std::memory_order_relaxed);
  return v;
}

void ShoalPlugin::applyFromMain(const Values& in) {
  Values next;
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
    next[i] = conform(i, in[i]);
  if (!active && uiHead.load(std::memory_order_relaxed) ==
                     uiTail.load(std::memory_order_acquire)) {
    // No process() can be running, so the engine's values are ours to set.
    // (With edits still queued it waits its turn behind them instead.)
    std::lock_guard<std::mutex> g(pendingLock);
    pendingReady.store(false, std::memory_order_release);
    engineValues = next;
  } else {
    handOver(next);
  }
  // The host and the UI see the new values at once either way.
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
    mirror[i].store(next[i], std::memory_order_relaxed);
  requestHostFlush();
  checkNoteNames();
}

// A whole sequence for the audio thread, with a marker in the UI queue so it
// lands after every edit made before it: a knob moved just before a preset
// loads must not end up on top of the preset. Counted under the lock, so an
// earlier marker never takes these values ahead of their turn.
void ShoalPlugin::handOver(const Values& next) {
  {
    std::lock_guard<std::mutex> g(pendingLock);
    handOversQueued.fetch_add(1, std::memory_order_acq_rel);
    pendingValues = next;
    pendingReady.store(true, std::memory_order_release);
  }
  // Queue full: no marker, and the drain takes it once the queue is empty.
  if (!pushUiEvent(UiEvent{ 0, 0.0, 3 })) handOversQueued.fetch_sub(1, std::memory_order_acq_rel);
}

// Ask the host for a process() or a params.flush(), whichever it can give.
// request_process was used here, and it does nothing for an inactive plugin,
// so an edit made then waited for the next activation. request_flush is the
// call the spec gives for exactly this, and the one Swell uses.
void ShoalPlugin::requestHostFlush() {
  if (!host || !host->get_extension) return;
  const auto* hp = static_cast<const clap_host_params_t*>(
      host->get_extension(host, CLAP_EXT_PARAMS));
  if (hp && hp->request_flush) hp->request_flush(host);
  else if (active && host->request_process) host->request_process(host);
}

bool ShoalPlugin::takePending() {
  if (!pendingReady.load(std::memory_order_acquire)) return false;
  std::unique_lock<std::mutex> g(pendingLock, std::try_to_lock);
  if (!g.owns_lock()) return false;          // main thread mid-write: next block
  // Its marker is still in the queue, behind edits made before it.
  if (handOversQueued.load(std::memory_order_acquire) > 0) return false;
  engineValues = pendingValues;
  pendingReady.store(false, std::memory_order_release);
  return true;
}

// --- from the web view -------------------------------------------------------
void ShoalPlugin::uiParam(uint32_t id, double value) {
  if (id >= static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) return;
  const auto& info = ParameterManager::getInfo(id);
  value = std::clamp(value, info.minValue, info.maxValue);
  if (info.isStepped) value = std::round(value);
  // Reflect immediately so the mirror does not fight the user mid-drag.
  mirror[id].store(value, std::memory_order_relaxed);
  // Choosing a theme in the window is choosing it for every Shoal you open.
  if (id == globalId(Global::APPEARANCE)) UserPrefs::setAppearance(static_cast<int>(value));

  if (!pushUiEvent(UiEvent{ id, value, 0 })) {
    // Full. The window and the host already show the new value (the mirror),
    // so the engine must get it too. Dropping it, as this did, left the window
    // showing a value the engine never played. The audio thread copies the
    // whole mirror in once it has drained what is queued, so nothing older
    // lands on top of it.
    uiOverflow.store(true, std::memory_order_release);
    notifyHostParamValues();
  }
  requestHostFlush();
  checkNoteNames();
}

void ShoalPlugin::uiSetMany(const std::vector<std::pair<uint32_t, double>>& edits) {
  Values next = currentValues();
  bool any = false;
  for (const auto& [id, v] : edits) {
    if (id >= static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) continue;
    if (id == globalId(Global::APPEARANCE)) continue;   // a preference, never a sequence
    next[id] = conform(id, v);
    any = true;
  }
  if (!any) return;
  handOver(next);
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
    mirror[i].store(next[i], std::memory_order_relaxed);
  notifyHostParamValues();
  requestHostFlush();
  checkNoteNames();
}

bool ShoalPlugin::pushUiEvent(const UiEvent& e) {
  const uint32_t head = uiHead.load(std::memory_order_relaxed);
  const uint32_t next = (head + 1) % UI_QUEUE;
  if (next == uiTail.load(std::memory_order_acquire)) return false;
  uiQueue[head] = e;
  uiHead.store(next, std::memory_order_release);
  return true;
}

void ShoalPlugin::uiGesture(uint32_t id, bool begin) {
  if (id >= static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) return;
  // Appearance is read-only to the host, so there is no edit for it to record.
  if (id == globalId(Global::APPEARANCE)) return;
  // A gesture is a pair. If its begin could not be queued, its end must not
  // go either: a host handed an end with no begin is left confused.
  if (begin) {
    gestureDropped[id] = !pushUiEvent(UiEvent{ id, 0.0, 1 });
  } else {
    if (gestureDropped[id]) { gestureDropped[id] = false; return; }
    // The begin went out, so the end must too. If the queue is full, the
    // audio thread sends it after the queue, with the final value first.
    if (!pushUiEvent(UiEvent{ id, 0.0, 2 })) {
      pendingEnd[id].store(true, std::memory_order_relaxed);
      anyPendingEnd.store(true, std::memory_order_release);
    }
  }
  requestHostFlush();
}

// The page has just set the eight notes to a map; remember it for the next
// Shoal. The notes themselves came through uiParam like any other edit.
void ShoalPlugin::uiNoteMap(int map) { UserPrefs::setNoteMap(map, NOTE_MAP_COUNT); }
int  ShoalPlugin::rememberedNoteMap() const { return UserPrefs::noteMap(0, NOTE_MAP_COUNT); }

void ShoalPlugin::uiGround(int r, int g, int b) {
  if (guiHandle) gui::setGround(guiHandle, r, g, b);
}

bool ShoalPlugin::uiRequestScale(double scale) {
  if (!seabed::scaleAllowed(scale) || !host || !host->get_extension) return false;
  const auto* hg = static_cast<const clap_host_gui_t*>(
      host->get_extension(host, CLAP_EXT_GUI));
  if (!hg || !hg->request_resize) return false;
  const uint32_t w = static_cast<uint32_t>(gui::WIDTH  * scale + 0.5);
  const uint32_t h = static_cast<uint32_t>(gui::HEIGHT * scale + 0.5);
  if (!hg->request_resize(host, w, h)) return false;
  guiW = w; guiH = h;
  return true;
}

// --- audio thread ------------------------------------------------------------
void ShoalPlugin::drainUiQueue(const clap_output_events_t* out, uint32_t) {
  uint32_t tail = uiTail.load(std::memory_order_relaxed);
  const uint32_t head = uiHead.load(std::memory_order_acquire);
  while (tail != head) {
    const UiEvent e = uiQueue[tail];
    tail = (tail + 1) % UI_QUEUE;
    // The value reaches the engine whether or not there is anywhere to report
    // it. Skipping both when `out` was null dropped the edit entirely.
    if (e.kind == 3) {
      // Only the last one waiting: each holds every value set before it, so
      // the last includes the rest and the edits between them.
      handOversQueued.fetch_sub(1, std::memory_order_acq_rel);
      takePending();
      continue;
    }
    if (e.kind == 0) engineValues[e.id] = e.value;
    if (!out) continue;
    if (e.kind == 0) {
      clap_event_param_value ev{};
      ev.header.size = sizeof ev; ev.header.time = 0;
      ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      ev.header.type = CLAP_EVENT_PARAM_VALUE; ev.header.flags = 0;
      ev.param_id = stableId(e.id); ev.value = e.value;
      ev.note_id = -1; ev.port_index = -1; ev.channel = -1; ev.key = -1;
      out->try_push(out, &ev.header);
    } else {
      clap_event_param_gesture ev{};
      ev.header.size = sizeof ev; ev.header.time = 0;
      ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      ev.header.type = (e.kind == 1) ? CLAP_EVENT_PARAM_GESTURE_BEGIN
                                     : CLAP_EVENT_PARAM_GESTURE_END;
      ev.header.flags = 0; ev.param_id = stableId(e.id);
      out->try_push(out, &ev.header);
    }
  }
  uiTail.store(tail, std::memory_order_release);
  // A hand-over that found the queue full, after everything older than it.
  takePending();
  // An edit that found the queue full is in the mirror only; take it from there.
  if (uiOverflow.exchange(false, std::memory_order_acq_rel))
    for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
      engineValues[i] = mirror[i].load(std::memory_order_relaxed);
  // Gesture ends that found the queue full. Hold them while there is nowhere
  // to send them, so the host still sees every gesture closed.
  if (out && anyPendingEnd.exchange(false, std::memory_order_acquire))
    for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++) {
      if (!pendingEnd[i].exchange(false, std::memory_order_relaxed)) continue;
      clap_event_param_value v{};
      v.header.size = sizeof v; v.header.time = 0;
      v.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      v.header.type = CLAP_EVENT_PARAM_VALUE; v.header.flags = 0;
      v.param_id = stableId(i); v.value = mirror[i].load(std::memory_order_relaxed);
      v.note_id = -1; v.port_index = -1; v.channel = -1; v.key = -1;
      out->try_push(out, &v.header);
      clap_event_param_gesture g{};
      g.header.size = sizeof g; g.header.time = 0;
      g.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      g.header.type = CLAP_EVENT_PARAM_GESTURE_END; g.header.flags = 0;
      g.param_id = stableId(i);
      out->try_push(out, &g.header);
    }
}

bool ShoalPlugin::handleParamEvent(const clap_event_header_t* h) {
  if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID) return false;
  if (h->type == CLAP_EVENT_PARAM_VALUE) {
    const auto* e = reinterpret_cast<const clap_event_param_value*>(h);
    const uint32_t ix = indexOf(e->param_id);
    if (ix < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) {
      if (isNoteParam(ix) && std::lround(e->value) != std::lround(engineValues[ix]) &&
          !noteNamesStale.exchange(true, std::memory_order_acq_rel) &&
          host && host->request_callback)
        host->request_callback(host);   // the names are told on the main thread
      mirror[ix].store(e->value, std::memory_order_relaxed);
      engineValues[ix] = e->value;
      return true;
    }
  } else if (h->type == CLAP_EVENT_PARAM_MOD) {
    const auto* e = reinterpret_cast<const clap_event_param_mod*>(h);
    const uint32_t ix = indexOf(e->param_id);
    // `amount` is the offset to apply RIGHT NOW, not a delta to
    // accumulate: the host re-sends it whenever it changes and sends 0
    // when modulation stops. Adding it into the stored value instead
    // ratchets a parameter to its limit under a steady modulator.
    //
    // Note-scoped offsets are ignored on purpose: Shoal decides which
    // notes exist, so a per-voice offset has nothing to act on.
    if (ix < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS) &&
        e->note_id < 0 && e->key < 0 && e->channel < 0) {
      paramMod[ix].store(e->amount, std::memory_order_relaxed);
      return true;
    }
  }
  return false;
}

void ShoalPlugin::handleParamEvents(const clap_input_events_t* in) {
  if (!in) return;
  const uint32_t n = in->size(in);
  for (uint32_t i = 0; i < n; i++) handleParamEvent(in->get(in, i));
}

// Modulation is applied HERE, on the way in, and never stored: the value the
// user set is what state saves and what a knob drags from. Folding it into
// the stored value is what makes a modulated knob drift and never come back.
void ShoalPlugin::applyParams() {
  modulated = engineValues;
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    const auto& info = ParameterManager::getInfo(i);
    modulated[i] = std::clamp(modulated[i]
                   + paramMod[i].load(std::memory_order_relaxed),
                   info.minValue, info.maxValue);
  }
  engine.readParams(modulated.data());
}

clap_process_status ShoalPlugin::process(const clap_process* p) {
  if (!p) return CLAP_PROCESS_CONTINUE;
  drainUiQueue(p->out_events, p->frames_count);   // and any hand-over, in its place

  double tempo = 120.0;
  bool playing = true, haveBeats = false;
  double beats = 0.0;
  bool looping = false;
  double loopStart = 0.0, loopEnd = 0.0;
  if (p->transport) {
    looping = (p->transport->flags & CLAP_TRANSPORT_IS_LOOP_ACTIVE) != 0;
    loopStart = static_cast<double>(p->transport->loop_start_beats)
              / static_cast<double>(CLAP_BEATTIME_FACTOR);
    loopEnd   = static_cast<double>(p->transport->loop_end_beats)
              / static_cast<double>(CLAP_BEATTIME_FACTOR);
    if (p->transport->flags & CLAP_TRANSPORT_HAS_TEMPO) tempo = p->transport->tempo;
    playing = (p->transport->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
    if (p->transport->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) {
      haveBeats = true;
      beats = static_cast<double>(p->transport->song_pos_beats)
            / static_cast<double>(CLAP_BEATTIME_FACTOR);
    }
  }

  notes.clear();
  if (resetWanted) {
    resetWanted = false;
    engine.allNotesOff(notes);
    engine.reset();
  }
  // The sequence belongs to the HOST'S TIMELINE, not to the transport button.
  //
  // Every step index is a pure function of the song position, so: pausing and
  // playing again picks up exactly where the music is, rather than starting
  // the pattern over; returning to zero and playing DOES start it over,
  // because bar one is where step one lives; dropping the playhead anywhere
  // gives what that bar always gives; and an offline bounce renders
  // identically to playback, with no random state to carry across.
  //
  // Capturing an origin on the transport's rising edge -- which is what this
  // did briefly -- buys "play always starts the beat" and costs every one of
  // those. The timeline is the better master.
  //
  // SAMPLE-ACCURATE: the block runs in pieces, split at each automation or
  // modulation event, so a change lands on the sample the host put it on.
  // Applied at the start of the block, a change moved by up to a buffer, and
  // the same song bounced at another buffer size could play differently.
  const uint32_t frames = p->frames_count;
  const double bps = tempo / 60.0 / sampleRate;
  uint32_t pos = 0;
  auto run = [&](uint32_t to) {
    if (to <= pos) return;
    if (playing) {
      // Into its own list: the engine postpones, drops and moves notes by their
      // offset in the piece, and notes from an earlier piece, already placed in
      // the block, were postponed by mistake -- hits up to a block late
      // whenever anything was automated.
      piece.clear();
      double at = beats + pos * bps;
      if (looping && loopEnd > loopStart && at >= loopEnd)
        at = loopStart + std::fmod(at - loopStart, loopEnd - loopStart);
      engine.process(to - pos, tempo, at, haveBeats, piece, looping, loopStart, loopEnd);
      for (Note n : piece) {
        n.sampleOffset += static_cast<int32_t>(pos);
        notes.push_back(n);
      }
    }
    pos = to;
  };
  bool dirty = true;   // the first piece reads what the UI and flush just set
  if (p->in_events) {
    const uint32_t n = p->in_events->size(p->in_events);
    for (uint32_t i = 0; i < n;) {
      const clap_event_header_t* h = p->in_events->get(p->in_events, i);
      const uint32_t at = h ? std::min(h->time, frames) : pos;
      if (at > pos) { if (dirty) { applyParams(); dirty = false; } run(at); }
      for (; i < n; i++) {   // every event on this sample, then one read
        const clap_event_header_t* e = p->in_events->get(p->in_events, i);
        if (e && std::min(e->time, frames) != at) break;
        if (handleParamEvent(e)) dirty = true;
      }
    }
  }
  if (dirty) applyParams();
  run(frames);
  if (playing) {
    wasPlaying = true;
  } else {
    // Stopped: close anything still sounding rather than leaving it hanging.
    // A drum lane holding a note across a transport stop is the one thing a
    // host cannot clean up for you.
    // Close what is sounding; do not rewind. Where the pattern resumes is the
    // timeline's business, and it will have moved or not on its own.
    engine.allNotesOff(notes);
    wasPlaying = false;
  }

  // The engine fills `notes` lane by lane, so a later lane's early note lands
  // after an earlier lane's late one. CLAP requires the output list sorted by
  // time (Bitwig: "output events which are not sorted: 220 came after 511").
  // Stable, so on-before-off at one sample stays as the engine produced it.
  seabed::insertionSortStable(  // never allocates; see rtsort.h
      notes.begin(), notes.end(),
                   [](const Note& a, const Note& b) { return a.sampleOffset < b.sampleOffset; });
  if (p->out_events) {
    for (const Note& n : notes) {
      clap_event_note ev{};
      ev.header.size = sizeof ev;
      ev.header.time = static_cast<uint32_t>(
          std::min<int32_t>(std::max<int32_t>(n.sampleOffset, 0),
                            static_cast<int32_t>(p->frames_count ? p->frames_count - 1 : 0)));
      ev.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
      ev.header.type = n.on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
      ev.header.flags = 0;
      ev.note_id = n.noteId; ev.port_index = 0;
      ev.channel = n.channel; ev.key = n.key;
      ev.velocity = n.on ? (n.velocity / 127.0) : 0.0;
      p->out_events->try_push(p->out_events, &ev.header);
    }
  }

  uiStep.store(engine.currentStep(), std::memory_order_relaxed);
  uiLoop.store(engine.currentLoop(), std::memory_order_relaxed);
  for (int L = 0; L < LANES; L++) {
    laneSeq[L].store(engine.fireSeq(L), std::memory_order_relaxed);
    lanePos[L].store(engine.firePos(L), std::memory_order_relaxed);
    laneCol[L].store(engine.laneColumn(L), std::memory_order_relaxed);
  }
  return CLAP_PROCESS_CONTINUE;
}

// --- state -------------------------------------------------------------------
// A plain "id value" text list, like the presets: a state you can read is a
// state you can debug, and the whole thing is under 4KB. Numbers are written
// and read with a '.' whatever the host's locale -- see seabed/numtext.h.
bool ShoalPlugin::stateSave(const clap_ostream* s, bool forPreset) const {
  if (!s) return false;
  const uint32_t appearance = globalId(Global::APPEARANCE);
  // 2: Mutes, Flam Count, Accent, Ghosts are shares (0..100%), not counts.
  std::string text = "Shoal State 2\n";
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++) {
    const auto& info = ParameterManager::getInfo(i);
    const double v = (forPreset && i == appearance) ? info.defaultValue : paramValue(i);
    text += info.id;
    text += ' ';
    text += seabed::formatNumber(v);
    text += '\n';
  }
  const char* p = text.c_str();
  int64_t left = static_cast<int64_t>(text.size());
  while (left > 0) {
    const int64_t w = s->write(s, p, static_cast<uint64_t>(left));
    if (w <= 0) return false;
    p += w; left -= w;
  }
  return true;
}

bool ShoalPlugin::parseState(const clap_istream* s, Values& next, bool& empty) const {
  std::string text;
  char chunk[1024];
  int64_t r;
  while ((r = s->read(s, chunk, sizeof chunk)) > 0)
    text.append(chunk, static_cast<size_t>(r));
  empty = text.empty();
  if (empty) return false;
  if (text.compare(0, 11, "Shoal State") != 0) return false;
  const bool counts = text.compare(0, 13, "Shoal State 1") == 0;

  size_t pos = text.find('\n');
  while (pos != std::string::npos) {
    const size_t start = pos + 1;
    pos = text.find('\n', start);
    std::string line = text.substr(start, pos == std::string::npos
                                          ? std::string::npos : pos - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t sp = line.rfind(' ');
    if (sp == std::string::npos) continue;
    double v = 0.0;
    if (!seabed::parseNumber(line.c_str() + sp + 1, v)) continue;
    const std::string id = line.substr(0, sp);
    const int legacy = ParameterManager::legacyKey(id.c_str(), v);
    if (legacy >= 0) { next[static_cast<size_t>(legacy)] = v; continue; }
    for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
      if (id == ParameterManager::getInfo(i).id) { next[i] = v; break; }
  }
  if (counts) ParameterManager::sharesFromCounts(next.data());
  ParameterManager::emptyLanesMuted(next.data());
  return true;
}

bool ShoalPlugin::stateLoad(const clap_istream* s) {
  requireMainThread("state.load");
  if (!s) return false;
  // Parameters the state does not mention go back to their defaults, so a
  // state always gives the same result whatever was loaded before it.
  Values next;
  for (uint32_t i = 0; i < static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS); i++)
    next[i] = ParameterManager::getInfo(i).defaultValue;

  bool empty = false;
  if (!parseState(s, next, empty)) {
    // An empty state is a real failure: the host handed over nothing.
    if (empty) {
      hostLog(CLAP_LOG_WARNING, "Shoal: the host handed over an empty state to load");
      return false;
    }
    // One we cannot read is NOT. A false here makes Bitwig show the plugin as
    // broken and refuse to instantiate it -- Swell learned this the hard way.
    // Losing the settings is the lesser harm, and the log says why.
    hostLog(CLAP_LOG_WARNING,
            "Shoal: could not read the saved state (it was written by a "
            "different version) -- every parameter has gone back to its default");
  }
  // Whatever the state says about Appearance, the window keeps yours. A
  // project saved while the default was System carries a 0 here, and taking it
  // is what kept those projects opening light.
  next[globalId(Global::APPEARANCE)] = paramValue(globalId(Global::APPEARANCE));
  applyFromMain(next);
  notifyHostParamValues();
  return true;
}

// --- gui ---------------------------------------------------------------------
bool ShoalPlugin::guiCreate() {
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
// Parks rather than destroys: see gui::park. guiRelease frees it.
void ShoalPlugin::guiDestroy() {
  if (!guiHandle) return;
  gui::park(guiHandle);
  parkedGui = guiHandle;
  guiHandle = nullptr;
}
void ShoalPlugin::guiRelease() {
  if (guiHandle) { gui::destroy(guiHandle); guiHandle = nullptr; }
  if (parkedGui) { gui::destroy(parkedGui); parkedGui = nullptr; }
}
bool ShoalPlugin::guiSetParent(void* parent) { return guiHandle && gui::setParent(guiHandle, parent); }
void ShoalPlugin::guiSetSize(uint32_t w, uint32_t h) {
  if (!w || !h) return;
  guiW = w; guiH = h;
  if (guiHandle) gui::setSize(guiHandle, w, h);
}
void ShoalPlugin::guiGetSize(uint32_t* w, uint32_t* h) const { *w = guiW; *h = guiH; }
void ShoalPlugin::guiShow() { if (guiHandle) gui::show(guiHandle); }
void ShoalPlugin::guiHide() { if (guiHandle) gui::hide(guiHandle); }

// --- the four extensions the audit kept listing -------------------------------

// One voice, meaning "global modulation only".
//
// Shoal plays up to eight notes at once, but they are eight LANES on one
// clock, not eight voices of one instrument -- and note-scoped parameter
// modulation is ignored here for the same reason Swell ignores it: the plugin
// decides which notes exist, so a per-voice offset has nothing to act on.
// Saying 1 is how the format lets us say "send one offset per parameter"
// rather than quietly keeping whichever of several arrived last.
bool ShoalPlugin::voiceInfoGet(clap_voice_info_t* info) const {
  if (!info) return false;
  info->voice_count = 1;
  info->voice_capacity = 1;
  info->flags = 0;
  return true;
}

// Nine pages of eight: one for the window, then one per lane.
//
// Eight is the format's unit and it is also a hardware row, so a page has to
// be a set someone would actually want under their fingers at once. A lane's
// page is the lane -- what it plays, how dense, where it sits, how hard --
// rather than eight controls that merely happen to be adjacent in the list.
// Laid out 2026-12-16 (Brian took the proposal as written), same rules as
// Swell: page 1 is Main (mix row on top, empty until built; clock below);
// two rows of four; every automatable control is on a page. Then two pages
// across the lanes, one knob per lane (eight lanes, eight knobs): Mutes, to
// drop drums in and out, and Hits, the kit's density. Then two pages a lane:
// the controls that change the pattern most, then the rest.
// Order: Main, Mutes, Hits, Lane 1, Lane 1 More, Lane 2, ...
namespace {
constexpr uint32_t SHOAL_FIXED_PAGES = 3;
const LaneParam LANE_PAGE[2][CLAP_REMOTE_CONTROLS_COUNT] = {
  { LaneParam::HITS, LaneParam::MUTES, LaneParam::ROTATE, LaneParam::SPEED,
    LaneParam::VELOCITY, LaneParam::ACCENT, LaneParam::GHOSTS, LaneParam::REPEATS },
  { LaneParam::MUTE, LaneParam::SOLO, LaneParam::DRIFT, LaneParam::CYCLE,
    LaneParam::RAND_VELOCITY, LaneParam::FLAM_TIME, LaneParam::SWING, LaneParam::HUMANIZE },
};
}  // namespace

uint32_t ShoalPlugin::remoteControlsCount() const { return SHOAL_FIXED_PAGES + 2 * LANES; }

bool ShoalPlugin::remoteControlsGet(uint32_t index,
                                    clap_remote_controls_page_t* page) const {
  if (!page || index >= remoteControlsCount()) return false;
  memset(page, 0, sizeof *page);
  page->page_id = index;
  for (uint32_t i = 0; i < CLAP_REMOTE_CONTROLS_COUNT; i++)
    page->param_ids[i] = CLAP_INVALID_ID;

  if (index == 0) {
    snprintf(page->section_name, sizeof page->section_name, "%s", "Shoal");
    snprintf(page->page_name, sizeof page->page_name, "%s", "Main");
    page->param_ids[4] = stableId(globalId(Global::RATE));
    page->param_ids[5] = stableId(globalId(Global::DIVISION));
    page->param_ids[6] = stableId(globalId(Global::LENGTH));
    return true;
  }
  if (index < SHOAL_FIXED_PAGES) {
    // Hits before Mutes (Brian, 2026-12-17), as on every lane page.
    const LaneParam lp = index == 1 ? LaneParam::HITS : LaneParam::MUTE;
    snprintf(page->section_name, sizeof page->section_name, "%s", "Shoal");
    snprintf(page->page_name, sizeof page->page_name, "%s", index == 1 ? "Hits" : "Mutes");
    for (int lane = 0; lane < LANES && lane < (int)CLAP_REMOTE_CONTROLS_COUNT; lane++)
      page->param_ids[lane] = stableId(laneParamId(lane, lp));
    return true;
  }

  const uint32_t k = index - SHOAL_FIXED_PAGES;
  const int lane = static_cast<int>(k / 2), more = static_cast<int>(k % 2);
  snprintf(page->section_name, sizeof page->section_name, "%s", "Lanes");
  snprintf(page->page_name, sizeof page->page_name, more ? "Lane %d More" : "Lane %d", lane + 1);
  for (uint32_t i = 0; i < CLAP_REMOTE_CONTROLS_COUNT; i++)
    page->param_ids[i] = stableId(laneParamId(lane, LANE_PAGE[more][i]));
  return true;
}

// A preset is not a project.
//
// Everything is saved either way except Appearance, which is a property of the
// person rather than of the patch: loading someone else's preset should not
// repaint your window, and duplicating a track should keep the theme you are
// looking at. That distinction is the whole reason the extension exists, and
// implementing it without honouring one is just a second copy of save().
bool ShoalPlugin::stateSaveContext(const clap_ostream* stream, uint32_t contextType) {
  // Written as the default without touching the live value: changing it and
  // changing it back raced the audio thread and flickered the window's theme.
  return stateSave(stream, contextType == CLAP_STATE_CONTEXT_FOR_PRESET);
}

bool ShoalPlugin::stateLoadContext(const clap_istream* stream, uint32_t contextType) {
  // stateLoad already keeps your Appearance, for a project and a preset alike.
  if (!stateLoad(stream)) return false;
  // A copy, or a preset saved from another Shoal, would otherwise walk the
  // same Randomize path as the one it came from. Clearing the seed makes the
  // next press pick a new one; Include is a preference and stays.
  if (contextType == CLAP_STATE_CONTEXT_FOR_DUPLICATE ||
      contextType == CLAP_STATE_CONTEXT_FOR_PRESET) {
    Values next = currentValues();
    next[globalId(Global::RAND_SEED)]  = 0.0;
    next[globalId(Global::RAND_COUNT)] = 0.0;
    applyFromMain(next);
    notifyHostParamValues();
  }
  return true;
}

// Nothing of our own: items a plugin adds to the host's menu never showed in
// Bitwig (tried 2026-12-16). Our own choices for a lane are on the lane's
// right-click menu, which is ours (Brian, 2026-12-17). The extension is
// implemented because it is the plugin half of the handshake that lets the
// interface ask the host to show ITS menu on a control.
bool ShoalPlugin::contextMenuPopulate(const clap_context_menu_target_t* target,
                                      const clap_context_menu_builder_t* builder) const {
  (void)target;
  return builder != nullptr;
}

bool ShoalPlugin::contextMenuPerform(const clap_context_menu_target_t* target,
                                     clap_id action) {
  (void)target; (void)action;
  return false;            // we added nothing, so there is nothing to perform
}

// The host's own menu for a control right-clicked in the editor -- automation,
// modulation, controller mapping -- as Swell does (2026-12-16).
void ShoalPlugin::uiContextMenu(uint32_t paramId, int32_t x, int32_t y) {
  if (paramId >= static_cast<uint32_t>(ParameterManager::TOTAL_PARAMS)) return;
  if (!host || !host->get_extension) return;
  const auto* hcm = static_cast<const clap_host_context_menu_t*>(
      host->get_extension(host, CLAP_EXT_CONTEXT_MENU));
  if (!hcm || !hcm->popup) return;
  if (hcm->can_popup && !hcm->can_popup(host)) {
    hostLog(CLAP_LOG_INFO, "Shoal: host cannot show a popup menu here");
    return;
  }
  clap_context_menu_target_t target{};
  target.kind = CLAP_CONTEXT_MENU_TARGET_KIND_PARAM;
  // The page names parameters by index; the host by stable id (a lane's
  // 1000 + 100 * lane + slot). Sent as the index, the host found no such
  // parameter and showed nothing (Brian, 2026-12-17).
  target.id   = stableId(paramId);
  // x and y are relative to our own window, which is what the web view gives us.
  hcm->popup(host, &target, -1, x, y);
}

} // namespace Shoal

namespace Shoal {

// ---------------------------------------------------------------------------
// Presets
// ---------------------------------------------------------------------------
void ShoalPlugin::hostLog(clap_log_severity severity, const char* msg) const {
  if (!host || !host->get_extension) return;
  const auto* hl = static_cast<const clap_host_log_t*>(host->get_extension(host, CLAP_EXT_LOG));
  if (hl && hl->log) hl->log(host, severity, msg);
}
bool ShoalPlugin::onMainThread() const {
  if (!host || !host->get_extension) return true;
  const auto* tc = static_cast<const clap_host_thread_check_t*>(host->get_extension(host, CLAP_EXT_THREAD_CHECK));
  return !tc || !tc->is_main_thread || tc->is_main_thread(host);
}
bool ShoalPlugin::requireMainThread(const char* what) const {
  if (onMainThread()) return true;
  char msg[160];
  snprintf(msg, sizeof msg, "Shoal: %s was called off the main thread, which CLAP does not allow -- parameter state may be corrupted", what);
  hostLog(CLAP_LOG_HOST_MISBEHAVING, msg);
  return false;
}

void ShoalPlugin::notifyHostParamValues() {
  // Every hop checked: the test harness is a deliberately minimal host with
  // no params extension, and Swell crashed on exactly this the first time.
  if (!host || !host->get_extension) return;
  const auto* hp = static_cast<const clap_host_params_t*>(host->get_extension(host, CLAP_EXT_PARAMS));
  if (hp && hp->rescan) hp->rescan(host, CLAP_PARAM_RESCAN_VALUES);
}

bool ShoalPlugin::noteNameGet(uint32_t index, clap_note_name_t* nn) const {
  if (index >= static_cast<uint32_t>(LANES)) return false;
  memset(nn, 0, sizeof *nn);
  const int lane = static_cast<int>(index);
  const auto key = [this](int L) {
    return static_cast<int16_t>(std::lround(paramValue(laneParamId(L, LaneParam::NOTE))));
  };
  // Two lanes on one note is legal; naming the same key twice is not (Bitwig:
  // "Plugin defined twice the same note name"). The lowest lane names it.
  for (int L = 0; L < lane; L++)
    if (key(L) == key(lane)) return false;
  nn->port = 0;
  nn->channel = -1;
  nn->key = key(lane);
  // The drum it is for while it plays that drum's note in a MIDI Preset;
  // its lane number once it has been moved to a note we can't vouch for.
  bool onMap = false;
  for (int m = 0; m < NOTE_MAP_COUNT; m++) onMap = onMap || NOTE_MAPS[m][lane] == nn->key;
  if (onMap) snprintf(nn->name, sizeof nn->name, "%s", LANE_ROLE[lane]);
  else       snprintf(nn->name, sizeof nn->name, "Lane %d", lane + 1);
  return true;
}

// The host caches note names, so it must be told when they move. Nothing told
// it before: the names it showed were the ones it read at load.
void ShoalPlugin::checkNoteNames() {
  noteNamesStale.store(false, std::memory_order_release);
  bool moved = false;
  for (int L = 0; L < LANES; L++) {
    const int k = static_cast<int>(std::lround(paramValue(laneParamId(L, LaneParam::NOTE))));
    if (k != namedKeys[L]) { namedKeys[L] = k; moved = true; }
  }
  if (!moved || !host || !host->get_extension) return;
  const auto* hn = static_cast<const clap_host_note_name_t*>(
      host->get_extension(host, CLAP_EXT_NOTE_NAME));
  if (hn && hn->changed) hn->changed(host);
}

void ShoalPlugin::mainThreadCallback() {
  if (noteNamesStale.load(std::memory_order_acquire)) checkNoteNames();
}

void ShoalPlugin::notifyHostParamInfo() {
  if (!host || !host->get_extension) return;
  const auto* hp = static_cast<const clap_host_params_t*>(host->get_extension(host, CLAP_EXT_PARAMS));
  if (hp && hp->rescan)
    hp->rescan(host, CLAP_PARAM_RESCAN_INFO | CLAP_PARAM_RESCAN_TEXT | CLAP_PARAM_RESCAN_VALUES);
}


bool ShoalPlugin::loadPresetByKey(const char* loadKey) {
  requireMainThread("preset_load.from_location");
  const int idx = Presets::indexOf(loadKey);
  if (idx < 0) return false;
  Values next = currentValues();
  if (!Presets::apply(static_cast<uint32_t>(idx), next.data(), next.size())) return false;
  applyFromMain(next);
  notifyHostParamValues();
  return true;
}

std::string ShoalPlugin::sequenceText() const {
  const Values v = currentValues();
  return Presets::sequenceText(v.data(), v.size());
}

bool ShoalPlugin::pasteSequenceText(const char* text) {
  requireMainThread("paste sequence");
  return seabed::loadSequenceText(text, [this](const char* path) { return loadPresetFile(path); });
}

bool ShoalPlugin::loadPresetFile(const char* path) {
  requireMainThread("preset_load.from_location");
  // Read into a copy first: a half-parsed file must not leave the engine
  // holding half a preset.
  Values next = currentValues();
  if (!Presets::readFile(path, nullptr, 0, nullptr, 0, next.data(), next.size())) {
    char msg[512];
    snprintf(msg, sizeof msg, "Shoal: could not read the preset file \"%s\" -- nothing was changed", path ? path : "(none)");
    hostLog(CLAP_LOG_WARNING, msg);
    return false;
  }
  applyFromMain(next);
  notifyHostParamValues();
  return true;
}

}  // namespace Shoal

// Bypass pass-through, shared by every product (mix experiment, Brian
// 2026-12-18).
//
// A bypassed MIDI effect should sound like it isn't there: the notes you play
// reach the instrument as you played them. NoteThru keeps what is held at the
// input whether or not the plugin is bypassed, so switching Bypass on mid-chord
// sends the keys already down, and switching it off releases every key it
// passed on before the plugin's own notes take over.
//
// Audio-thread safe: fixed arrays plus one vector reserved up front, filled
// only up to its capacity.
#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include <clap/clap.h>

namespace seabed {

class NoteThru {
public:
  void reserve(size_t n) { evs.reserve(n); }

  // One key at the input, at `time` in this block.
  void heard(uint8_t key, uint8_t vel, bool on, uint32_t time) {
    key &= 0x7Fu;
    held[key] = on;
    if (on) vel_[key] = vel < 1 ? 1 : vel;
    if (evs.size() < evs.capacity())
      evs.push_back(Ev{ key, static_cast<uint8_t>(on ? vel_[key] : 0), on,
                        static_cast<int32_t>(time) });
  }
  // Choke: every held key let go.
  void releaseAll(uint32_t time) {
    for (int k = 0; k < 128; k++)
      if (held[k]) heard(static_cast<uint8_t>(k), 0, false, time);
  }
  // A note event from the host's input list. True when it was one.
  bool take(const clap_event_header_t* h) {
    if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID) return false;
    switch (h->type) {
      case CLAP_EVENT_NOTE_ON: case CLAP_EVENT_NOTE_OFF: {
        const auto* n = reinterpret_cast<const clap_event_note_t*>(h);
        if (n->key < 0 || n->key > 127) return true;
        const bool on = h->type == CLAP_EVENT_NOTE_ON;
        heard(static_cast<uint8_t>(n->key),
              static_cast<uint8_t>(n->velocity * 127.0), on, h->time);
        return true;
      }
      case CLAP_EVENT_NOTE_CHOKE: releaseAll(h->time); return true;
      case CLAP_EVENT_MIDI: {
        const auto* m = reinterpret_cast<const clap_event_midi_t*>(h);
        const uint8_t status = m->data[0] & 0xF0u, key = m->data[1] & 0x7Fu,
                      vel = m->data[2] & 0x7Fu;
        if (status == 0x90 && vel > 0) heard(key, vel, true, h->time);
        else if (status == 0x80 || status == 0x90) heard(key, 0, false, h->time);
        return true;
      }
      default: return false;
    }
  }

  // Once per block, after the plugin's own notes: hands emit(key, vel, on,
  // time) what passes on, and forgets this block's input. Returns true when it
  // emitted anything (the caller re-sorts its list by time).
  template <class Emit>
  bool flush(bool bypassed, Emit&& emit) {
    bool any = false;
    if (bypassed && !active) {
      active = true;
      for (int k = 0; k < 128; k++)
        if (held[k] && !sent[k]) {
          sent[k] = true; emit(static_cast<uint8_t>(k), vel_[k], true, 0); any = true;
        }
    } else if (!bypassed && active) {
      active = false;
      for (int k = 0; k < 128; k++)
        if (sent[k]) {
          sent[k] = false; emit(static_cast<uint8_t>(k), uint8_t{0}, false, 0); any = true;
        }
    }
    if (active)
      for (const Ev& e : evs) {
        if (e.on == sent[e.key]) continue;   // already passed on, or never was
        sent[e.key] = e.on;
        emit(e.key, e.vel, e.on, e.time); any = true;
      }
    evs.clear();
    return any;
  }

  bool engaged() const { return active; }

private:
  struct Ev { uint8_t key, vel; bool on; int32_t time; };
  std::array<bool, 128> held{}, sent{};
  std::array<uint8_t, 128> vel_{};
  std::vector<Ev> evs;
  bool active = false;
};

}  // namespace seabed

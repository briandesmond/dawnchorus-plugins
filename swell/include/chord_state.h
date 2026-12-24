#pragma once

#include "types.h"
#include <array>
#include <vector>

namespace Swell {

// The keys Swell plays from: the ones held down, plus the ones the sustain
// pedal is holding.
//
// The pedal works the way it does on a piano. A key pressed or still held while
// the pedal is down keeps sounding after it is let go, until the pedal comes up.
// So a chord can be played, caught with the pedal, and the hands freed.
//
// (This used to carry four Hold modes -- Hold All, Latch, Chord, Toggle -- of
// which only Chord could ever be selected. The pedal is the hold that people
// actually reach for, so the modes went and the pedal came in, 2026-12-18.)
class ChordState {
public:
  ChordState();

  void noteOn(uint8_t key, uint8_t velocity);
  void noteOff(uint8_t key);
  // Every key and the pedal: a host's all-notes-off, a choke, a transport reset.
  void allNotesOff();
  // MIDI CC 64. Lifting it lets go of every key that is not still held down.
  void setSustain(bool down);
  bool sustain() const { return pedal; }

  // The active keys, low to high, into a buffer the caller owns and reuses:
  // the audio thread must not allocate.
  void collectActiveNotes(std::vector<uint8_t>& out) const;

  // Velocity the key was actually played at, for the Velocity offset.
  uint8_t velocityFor(uint8_t key) const {
    return key < 128 ? playedVelocity[key] : 100;
  }
  bool hasNotes() const;
  int getNoteCount() const;
  // True once after the last key was let go, even if new keys are down again
  // already: a clip's back-to-back chords let go and press on one sample.
  bool takeReleased() { const bool r = released; released = false; return r; }

private:
  std::array<bool, 128> heldKeys;
  std::array<bool, 128> sustainedKeys;
  bool pedal = false;
  bool released = false;
  std::vector<uint8_t> activeNotes;
  std::array<uint8_t, 128> playedVelocity;

  void updateActiveNotes();
};

} // namespace Swell

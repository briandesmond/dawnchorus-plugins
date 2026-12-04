#pragma once

#include "types.h"
#include <array>
#include <vector>

namespace Arpeggio {

// Manages chord input state and Hold modes
class ChordState {
public:
  ChordState();

  void setHoldMode(HoldMode mode) { holdMode = mode; }
  HoldMode getHoldMode() const { return holdMode; }

  void noteOn(uint8_t key, uint8_t velocity);
  void noteOff(uint8_t key);
  void allNotesOff();

  std::vector<uint8_t> getActiveNotes() const;
  // Same list, into a buffer the caller owns and reuses. The returning form
  // allocates, which the audio thread must not do.
  void collectActiveNotes(std::vector<uint8_t>& out) const;

  // Velocity the key was actually played at, for the Velocity offset.
  uint8_t velocityFor(uint8_t key) const {
    return key < 128 ? playedVelocity[key] : 100;
  }
  bool hasNotes() const;
  int getNoteCount() const;

  void clearToggleStates();

private:
  HoldMode holdMode;
  std::array<bool, 128> heldKeys;
  std::vector<uint8_t> activeNotes;
  std::array<bool, 128> toggleStates;
  std::array<uint8_t, 128> playedVelocity;

  void updateActiveNotes();
};

} // namespace Arpeggio

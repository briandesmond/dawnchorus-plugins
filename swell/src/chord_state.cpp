#include "chord_state.h"
#include <algorithm>

namespace Swell {

ChordState::ChordState() {
  heldKeys.fill(false);
  sustainedKeys.fill(false);
  playedVelocity.fill(100);
  // Every key at once is the most there can be. Reserved here, on the main
  // thread, so the first chord does not allocate on the audio thread.
  activeNotes.reserve(128);
}

void ChordState::noteOn(uint8_t key, uint8_t velocity) {
  if (key > 127) return;
  heldKeys[key] = true;
  if (pedal) sustainedKeys[key] = true;
  if (velocity > 0) playedVelocity[key] = velocity;
  updateActiveNotes();
}

void ChordState::noteOff(uint8_t key) {
  if (key > 127) return;
  heldKeys[key] = false;
  updateActiveNotes();
}

void ChordState::allNotesOff() {
  heldKeys.fill(false);
  sustainedKeys.fill(false);
  pedal = false;
  if (!activeNotes.empty()) released = true;
  activeNotes.clear();
}

void ChordState::setSustain(bool down) {
  if (down == pedal) return;
  pedal = down;
  // Down catches what is held now; up lets go of whatever only the pedal kept.
  if (down) sustainedKeys = heldKeys;
  else      sustainedKeys.fill(false);
  updateActiveNotes();
}

void ChordState::collectActiveNotes(std::vector<uint8_t>& out) const {
  // assign() reuses whatever capacity out already has.
  out.assign(activeNotes.begin(), activeNotes.end());
}

bool ChordState::hasNotes() const { return !activeNotes.empty(); }

int ChordState::getNoteCount() const { return static_cast<int>(activeNotes.size()); }

void ChordState::updateActiveNotes() {
  const bool had = !activeNotes.empty();
  activeNotes.clear();
  for (int i = 0; i < 128; i++)
    if (heldKeys[i] || sustainedKeys[i]) activeNotes.push_back(static_cast<uint8_t>(i));
  if (had && activeNotes.empty()) released = true;
}

} // namespace Swell

#include "chord_state.h"
#include <algorithm>

namespace Arpeggio {

// Hold Mode is no longer exposed: the arpeggio follows the keys and stops
// when they are released. HOLD_ALL would never let go of a note.
ChordState::ChordState() : holdMode(HoldMode::CHORD) {
  heldKeys.fill(false);
  toggleStates.fill(false);
  playedVelocity.fill(100);
  // Every key at once is the most there can be. Reserved here, on the main
  // thread, so the first chord does not allocate on the audio thread.
  activeNotes.reserve(128);
}

void ChordState::noteOn(uint8_t key, uint8_t velocity) {
  if (key > 127) return;

  heldKeys[key] = true;
  if (velocity > 0) playedVelocity[key] = velocity;

  switch (holdMode) {
    case HoldMode::HOLD_ALL:
      if (std::find(activeNotes.begin(), activeNotes.end(), key) == activeNotes.end()) {
        activeNotes.push_back(key);
        std::sort(activeNotes.begin(), activeNotes.end());
      }
      break;

    case HoldMode::LATCH:
      activeNotes.clear();
      activeNotes.push_back(key);
      break;

    case HoldMode::CHORD:
      updateActiveNotes();
      break;

    case HoldMode::TOGGLE:
      toggleStates[key] = !toggleStates[key];
      break;
  }
}

void ChordState::noteOff(uint8_t key) {
  if (key > 127) return;

  heldKeys[key] = false;

  if (holdMode == HoldMode::CHORD) {
    updateActiveNotes();
  }
  // HOLD_ALL, LATCH and TOGGLE deliberately keep the note latched.
}

void ChordState::allNotesOff() {
  heldKeys.fill(false);
  if (holdMode != HoldMode::TOGGLE) {
    activeNotes.clear();
  }
}

std::vector<uint8_t> ChordState::getActiveNotes() const {
  if (holdMode == HoldMode::TOGGLE) {
    std::vector<uint8_t> result;
    for (int i = 0; i < 128; i++) {
      if (toggleStates[i]) result.push_back(static_cast<uint8_t>(i));
    }
    return result;
  }
  return activeNotes;
}

void ChordState::collectActiveNotes(std::vector<uint8_t>& out) const {
  // Deliberately not implemented in terms of getActiveNotes(): that returns by
  // value, so routing through it would reintroduce the very allocation this
  // exists to avoid. assign() reuses whatever capacity out already has.
  out.clear();
  if (holdMode == HoldMode::TOGGLE) {
    for (int i = 0; i < 128; i++) {
      if (toggleStates[i]) out.push_back(static_cast<uint8_t>(i));
    }
    return;
  }
  out.assign(activeNotes.begin(), activeNotes.end());
}

bool ChordState::hasNotes() const {
  if (holdMode == HoldMode::TOGGLE) {
    return std::any_of(toggleStates.begin(), toggleStates.end(), [](bool b) { return b; });
  }
  return !activeNotes.empty();
}

int ChordState::getNoteCount() const {
  if (holdMode == HoldMode::TOGGLE) {
    return static_cast<int>(std::count(toggleStates.begin(), toggleStates.end(), true));
  }
  return static_cast<int>(activeNotes.size());
}

void ChordState::clearToggleStates() {
  toggleStates.fill(false);
  if (holdMode == HoldMode::TOGGLE) {
    activeNotes.clear();
  }
}

void ChordState::updateActiveNotes() {
  activeNotes.clear();
  for (int i = 0; i < 128; i++) {
    if (heldKeys[i]) {
      activeNotes.push_back(static_cast<uint8_t>(i));
    }
  }
}

} // namespace Arpeggio

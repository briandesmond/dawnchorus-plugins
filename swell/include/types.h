#pragma once
#include <cstdint>
#include <array>
#include <cmath>
#include "seabed/weyl.h"

namespace Arpeggio {
constexpr int MAX_VOICES = 128;
constexpr int PATTERN_LENGTH_MAX = 32;
// Both banks are GENERATED at 64 and then pruned to the 48 that are kept.
// The generators are unchanged -- the seeds, the rotation-canonical dedup and
// the evenness ranking all still run over the full set -- and a prune step
// afterwards drops the ones tools/score identified as the weakest quarter.
// Scoring the whole bank and then cutting is honest in a way that generating
// 48 directly would not be: the survivors are chosen, not merely the first 48.
constexpr int ANCHOR_GENERATED   = 64;
constexpr int ANCHOR_PATTERNS    = 48;
constexpr int MOVEMENT_GENERATED = 64;
constexpr int MOVEMENT_SHAPES    = 48;
constexpr double NOTE_FREQ_A4 = 440.0;
constexpr int MIDI_NOTE_A4 = 69;

struct Note {
  uint8_t key;
  uint8_t velocity;
  int32_t noteId;
  int16_t channel;
  int32_t sampleOffset;
  bool on;  // true = note-on, false = note-off
  Note() : key(0), velocity(0), noteId(-1), channel(0), sampleOffset(0), on(true) {}
  Note(uint8_t k, uint8_t v, int32_t id, int16_t ch = 0, int32_t offset = 0, bool isOn = true)
    : key(k), velocity(v), noteId(id), channel(ch), sampleOffset(offset), on(isOn) {}
};

// Which of the two voices a note belongs to. Swell is duophonic: the Anchor
// holds one note and Movement holds one, so each voice steals from itself and
// no more than two notes ever sound together.
enum class Voice : uint8_t { ANCHOR = 0, MOVEMENT = 1 };

// A note-on awaiting its matching note-off.
struct ActiveNote {
  uint8_t key;
  int32_t noteId;
  int16_t channel;
  double samplesRemaining;
  Voice voice;
  // Which row of the Waves the note came from (0 low, 1 mid, 2 high); 0 for
  // the Anchor. Each row is its own lane, as in Shoal: a row's note is ended
  // by that row's next note, never by another row's.
  uint8_t lane = 0;
};

enum class HoldMode : uint8_t { HOLD_ALL = 0, LATCH = 1, CHORD = 2, TOGGLE = 3 };
enum class PlaybackStyle : uint8_t { REPEAT = 0, ARPEGGIATE = 1 };
// Note Length / Velocity / Velocity Mode are shared by both voices. The two
// octave controls collapse into SPREAD: Anchor sits at 0 and SPREAD is how
// many octaves Movement rides above (or below) it.
enum class ParamID : uint32_t {
  ANCHOR_PATTERN = 0, ANCHOR_ON = 1,

  MOVEMENT_SHAPE = 2, MOVEMENT_ON = 3, MOVEMENT_STEPS = 4,

  // Each base value sits beside the chance that varies it.
  NOTE_LENGTH = 5, RAND_LENGTH = 6, VELOCITY = 7, RAND_VELOCITY = 8,

  // How far Spread may throw a note, and how often it does.
  SPREAD = 9, RAND_OCTAVE = 10,

  HUMANIZE = 11,      // late-nudges the timing
  MUTES = 12,         // how many of the wave's steps are dropped, spread Euclidean

  RATE = 13, DIVISION = 14, STEPS = 15, SHUFFLE = 16,
  RETRIG = 17, SYNC_TO_SONG = 18, MTS_ENABLE = 19,
  WAVE_DRIFT = 20, WAVE_CYCLE = 21, SEED = 22,
  REROLL_PER_LOOP = 23,
  APPEARANCE = 24,

  // How the Waves sit over the Anchor. Octave is the register they start in,
  // counted from the held chord: 0 (the default) plays them in the octave you
  // hold; +1 lifts them an octave clear of the root. Root adds the Anchor's
  // note an octave up to the Waves' pool, so a held C E G gives the Waves
  // E G C instead of E G E. Both are kept in the engine but are off the
  // interface and hidden from hosts: to hear the Waves higher, play higher,
  // and the root among the Waves takes away the colour they are there for.
  WAVE_OCTAVE = 25, WAVE_ROOT = 26,

  // Shift, per row of the graph, in steps (-16..16): Shoal's lane Shift. Each
  // slides that row's notes along the grid and nothing else.
  SHIFT_HIGH = 27, SHIFT_MID = 28, SHIFT_LOW = 29, SHIFT_ANCHOR = 30,

  // Randomize (the header's dice, 2026-12-15): where this instance's Weyl walk
  // starts, how many presses it has taken, and which panels it touches. The
  // page does the walking (seabed/ui/core.js); these only save it with the
  // project. Hidden from hosts and never in presets.
  RAND_SEED = 31, RAND_COUNT = 32, RAND_INCLUDE = 33,

  // Which way Spread throws (Brian, 2026-12-16): 0 Up, every throw goes up;
  // 1 Up + Down, throws alternate up and down (the only behaviour before).
  // Down throws land under the held chord, in the bass's register, so Up is
  // the default; a project saved without this key loads as Up + Down so it
  // plays as it did.
  SPREAD_DIR = 34,

  // Mix (experiment, Brian 2026-12-18). Bypass: Swell plays nothing of its
  // own and passes the held chord through, as a bypassed MIDI effect does
  // (flagged CLAP_PARAM_IS_BYPASS, so hosts can use it as their own bypass).
  // Amount: how much of Swell plays, 0..100%, thinning each voice's hits
  // evenly with the downbeat last (seabed::amountKept). A thinned hit is
  // silence the note before rings into, where a muted one cuts it. Settings,
  // not part of the sequence: never in presets, Copy Sequence or Randomize.
  BYPASS = 35, AMOUNT = 36,

  PARAM_COUNT = 37
};


// Rate multipliers for the Division control.
enum class Division : uint8_t { STRAIGHT = 0, TRIPLET = 1, DOTTED = 2 };

inline double divisionFactor(Division d) {
  switch (d) {
    case Division::TRIPLET: return 2.0 / 3.0;
    case Division::DOTTED:  return 3.0 / 2.0;
    case Division::STRAIGHT:
    default:                return 1.0;
  }
}

// hash01 lived here until 2026-09-03. Its last caller was Random Timing;
// every chance in Swell is now Weyl or Euclid, and a hash no one calls is
// a hash someone will call.

// Weyl moved to seabed/weyl.h on 2026-09-02, when Shoal turned out to need the
// same two slopes for the same reason. Swell keeps the names it always used;
// the definitions -- and the reasoning behind the two constants -- now live in
// one place that both products compile against.
using seabed::WEYL_A;
using seabed::WEYL_B;
using seabed::weyl01;

inline double midiNoteToFrequency(uint8_t midiNote, double a4Hz = NOTE_FREQ_A4) {
  return a4Hz * std::pow(2.0, (midiNote - MIDI_NOTE_A4) / 12.0);
}
} // namespace Arpeggio

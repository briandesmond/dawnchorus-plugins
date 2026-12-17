#pragma once
// Shoal: eight lanes, each a Euclidean figure on one MIDI note.
//
// The engine primitives are SHARED with Swell -- see ../seabed. Euclid answers
// which steps; Weyl answers whether a step that exists happens this pass, and
// how hard. Keeping that boundary is the whole design: using Weyl to place
// steps would give approximately-even instead of the three-gap theorem's
// provably-even, which is strictly worse.
#include <cstdint>
#include "seabed/weyl.h"
#include "seabed/euclid.h"

namespace Shoal {

using seabed::WEYL_A;
using seabed::WEYL_B;
using seabed::weyl01;
using seabed::weylIndex;

constexpr int LANES = 8;
constexpr int STEPS_MAX = 32;

// Which Weyl stream a control reads. Two controls MUST NOT share a slope --
// sharing one at different offsets makes them rotations of a single walk and
// they rise and fall together audibly. Chance and Accent are on the two
// different slopes; Drift walks the LOOP index rather than the step index, so
// it is a different domain entirely and may reuse a slope.
// One per independent decision. Numbers are load-bearing: the page indexes the
// same streams to draw what the engine will play, so these must not be
// renumbered without changing ui-preview.html to match.
enum class Stream : int {
  ACCENT = 1, DRIFT = 2, REPEATS = 3, FLAM_TIME = 4, RAND_VEL = 5, HUMANIZE = 6,
  GHOSTS
};

// A lane's identity, in the order the interface presents it.
struct Lane {
  bool    mute     = false;
  bool    solo     = false;
  uint8_t note     = 36;
  int     hits     = 8;
  int     mutes    = 0;
  int     rotate   = 0;
  int     repeats  = 0;     // 0 = one attack, n = n+1 attacks
  int     accent   = 0;     // how many of the hits land hard
  float   rate     = 1.0f;  // TIME multiplier: 2 = the row takes twice as long
  uint8_t velocity = 100;
  int     randVel  = 0;     // percent
  int     swing    = 0;     // percent
  int     humanize = 0;     // percent
  int     flamTime = 50;
  int ghosts = 0;       // soft hits on the empty steps, Euclid over the empties    // percent: where the second attack lands
};

// A lane's Speed, as a multiple of the main Rate: half, the same, or double.
// Stored as an index; this is the TIME one lane step takes, in grid steps, so
// x2 (twice as fast) is half a grid step and /2 is two.
constexpr float SPEED_TIME[3] = { 2.0f, 1.0f, 0.5f };
constexpr int   SPEED_COUNT   = 3;
constexpr int   SPEED_DEFAULT = 1;        // x1, the main Rate

// How many patterns pass between one step of Drift's walk and the next.
// Swell's DRIFT_CYCLES, unchanged.
// No 3 loops (Brian, 2026-12-17): five even knob steps, 4 loops at the top.
constexpr double DRIFT_CYCLES[5] = { 0.25, 0.5, 1.0, 2.0, 4.0 };

struct Note {
  uint8_t  key;
  uint8_t  velocity;
  int32_t  noteId;
  int16_t  channel;
  int32_t  sampleOffset;
  bool     on;
  int8_t   lane = -1;   // which lane made it (engine bookkeeping only)
};

} // namespace Shoal

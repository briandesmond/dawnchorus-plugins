#include "movement.h"
#include "seabed/euclid.h"
#include <algorithm>
#include <string>

namespace Arpeggio {
namespace {

// The wave bank, as data -- see the note in anchor.cpp for why this is a table
// rather than a generator. The first twenty are the classical arpeggio
// vocabulary written out by hand; the rest is generated fill, ranked and cut.
// tools/gen-banks.cpp reproduces it.
struct SeedShape { int length; uint8_t slots[8]; };
const SeedShape SHAPE_TABLE[MOVEMENT_SHAPES] = {
{3,{0,1,2}},  {3,{2,1,0}},  {4,{0,2,1,2}},  {4,{0,1,2,1}},
  {5,{0,1,2,1,0}},  {5,{2,1,0,1,2}},  {3,{0,1,1}},  {6,{2,2,1,1,0,0}},
  {4,{0,1,2,0}},  {4,{0,1,0,2}},  {4,{0,2,1,0}},  {4,{0,1,2,2}},
  {6,{0,1,2,2,1,0}},  {4,{0,1,1,2}},  {4,{2,2,1,0}},  {5,{2,0,1,2,0}},
  {4,{2,1,1,0}},  {5,{2,1,0,0,0}},  {5,{1,2,0,0,0}},  {5,{2,0,1,0,0}},
  {5,{1,0,2,0,0}},  {5,{2,1,2,0,0}},  {5,{2,1,0,1,0}},  {5,{1,2,0,1,0}},
  {5,{2,2,0,1,0}},  {5,{2,0,1,1,0}},  {6,{2,0,1,0,0,0}},  {6,{1,0,2,0,0,0}},
  {6,{2,1,2,0,0,0}},  {6,{2,0,0,1,0,0}},  {6,{2,1,0,1,0,0}},  {6,{1,2,0,1,0,0}},
  {6,{2,2,0,1,0,0}},  {5,{2,1,1,0,0}},  {5,{2,2,1,0,0}},  {5,{1,1,2,0,0}},
  {5,{1,2,2,0,0}},  {5,{2,1,1,1,0}},  {6,{2,1,0,0,0,0}},  {6,{1,2,0,0,0,0}},
  {6,{2,1,1,0,0,0}},  {6,{1,2,1,0,0,0}},  {6,{2,2,1,0,0,0}},  {6,{1,1,2,0,0,0}},
  {6,{1,2,2,0,0,0}},  {2,{2,0}},  {3,{2,0,0}},  {3,{2,2,0}},
};

}  // namespace

MovementEngine::MovementEngine() {
  rowScratch.reserve(4);
  for (int i = 0; i < MOVEMENT_SHAPES; i++) {
    shapes[static_cast<size_t>(i)].length = SHAPE_TABLE[i].length;
    shapes[static_cast<size_t>(i)].noteSequence.fill(0);
    shapes[static_cast<size_t>(i)].octaveOffsets.fill(0);
    for (int k = 0; k < SHAPE_TABLE[i].length; k++)
      shapes[static_cast<size_t>(i)].noteSequence[static_cast<size_t>(k)] = SHAPE_TABLE[i].slots[k];
  }
}

void MovementEngine::collectMovement(
  int shapeIdx,
  int currentStep,
  int patternLength,
  float density,
  int rotate,
  const std::vector<uint8_t>& availableNotes,
  float mutes,
  int octaveShift,
  uint8_t velocityBase,
  int32_t noteId,
  std::vector<Note>& out,
  int* hitRank,
  int* hitCount,
  int* slotOut
) const {
  out.clear();

  if (availableNotes.empty() || shapeIdx < 0 || shapeIdx >= MOVEMENT_SHAPES) {
    return;
  }

  const MovementShape& shape = shapes[shapeIdx];
  if (shape.length <= 0) return;

  // Rotate slides the trigger pattern in time: step s asks the gate what step
  // s-rotate answered, so every trigger moves by the same amount.
  //
  // Wrapped into [0, patternLength) so the rotation is a true carousel -- a
  // trigger leaving the last step reappears on the first, and rotating by a
  // whole pattern lands back where it started. Left unwrapped, the gate walked
  // into fresh hash territory instead of coming round, which is why a drifting
  // wave never returned home and its note count wandered as it went.
  //
  // This is NOT the old bug. That one wrapped the rotate VALUE, so changing
  // Steps changed the rotation itself and the pattern reshuffled under the
  // hand. Here the gate INDEX is wrapped, so at Rotate 0 every visible step
  // asks exactly what it asked before and dragging Steps disturbs nothing.
  // The grid is the full 32 columns, NOT the Steps setting. Steps decides where
  // the loop ends and nothing else -- so dragging the Steps handle can never
  // move a note, it only moves the point the pattern comes back round at.
  //
  // Wrapping to Steps instead made every note depend on the pattern length:
  // Euclidean density asks for k of n, so 8-of-16 became 6-of-12 the moment the
  // handle moved, and the whole rhythm rewrote itself under the hand.
  (void)patternLength;
  const int span = PATTERN_LENGTH_MAX;
  int gateStep = (currentStep - rotate) % span;
  if (gateStep < 0) gateStep += span;
  // Density is EUCLIDEAN, not a dice roll. It asks for k hits and spreads them
  // as evenly as the pattern allows -- k=3 over 8 gives x..x..x., the rhythm you
  // would have written by hand. A hash gate instead picked a random k steps, so
  // turning Density down thinned the wave into clumps and gaps, and the result
  // depended on the seed. This is a rhythm control, so it is now arithmetic and
  // nothing to do with chance.
  const int hits = static_cast<int>(std::lround(static_cast<double>(density) * span));
  if (hits <= 0) return;
  if (hits < span) {
    // Bresenham form: step i sounds when the running tally of hits ticks over.
    const long long acc = static_cast<long long>(gateStep) * hits;
    if (acc % span >= hits) return;
  }

  // Mutes punches evenly spaced holes in the steps Steps just laid down. It is
  // the second half of one idea -- Steps chooses the grid, Mutes drops notes
  // from it -- and it is arithmetic for the same reason Steps is.
  //
  // This was a dice roll (Skip) for a long time. Two things were wrong with
  // that. Change over time is Motion's job, and a second quiet source of
  // unpredictability made a pattern you had shaped impossible to read; and a
  // random mask is not reachable by hand, so a result worth keeping was not a
  // result you could return to.
  //
  // Nested Euclidean, and it does NOT collapse into simply lowering Steps: the
  // survivors are a subset of the Steps grid, so 16 steps with 4 muted is
  // eighth notes with every fourth dropped -- a figure 12 steps cannot make,
  // because 12 steps is a different subdivision entirely.
  //
  // The rank of this step among the sounding ones is floor(gateStep*hits/span)
  // -- the same Bresenham tally, read as a count instead of a remainder -- so
  // the mutes spread across the notes that exist rather than across the bar.
  //
  // The +1 phase matters musically. Without it hit 0 satisfies the gate at any
  // mute count, so the DOWNBEAT is the first thing to go: 16 steps with 4 muted
  // reads .xxx.xxx.xxx.xxx. Rotating the mask by one hit puts the hole at the
  // END of each group -- xxx.xxx.xxx.xxx. -- which is the figure you would have
  // written, and leaves the downbeat anchored the way the banks are.
  // Held as a PROPORTION of the sounding steps rather than an absolute count,
  // so that pulling Steps down thins the mutes with it instead of clamping and
  // near-silencing the voice. At full it leaves exactly one note standing --
  // silencing the wave entirely is what its power button is for.
  // The rank of this hit among the k: 0 for the first hit of the figure, k-1
  // for the last. Everything a note IS -- its pitch, its octave throw, its
  // Random velocity and length -- is keyed on this, so it belongs to the note.
  const int hitIndex = static_cast<int>((static_cast<long long>(gateStep) * hits) / span);
  if (hitRank)  *hitRank  = hitIndex;
  if (hitCount) *hitCount = hits;

  if (mutes > 0.0f && hits > 1) {
    const int m = std::clamp(
        static_cast<int>(std::lround(static_cast<double>(mutes) * (hits - 1))), 0, hits - 1);
    // Nested (seabed::nestedChosen): more Mutes only adds rests; the ones you
    // have stay put. The queue runs over hits 1..k-1 counted from the END, so
    // the first rest is the LAST hit and the downbeat is never taken.
    if (m > 0 && hitIndex > 0 && seabed::nestedChosen(m, hits - 1, hits - 1 - hitIndex)) return;
  }

  // Pick the note by the HIT, not by the step. Hits decides when the wave
  // plays; the shape decides what, in order: the first hit plays the shape's
  // first slot, the second its second, and so on round.
  //
  // It was the step. Hits then sampled a melody that ran underneath at the
  // full grid, so thinning the hits changed which slots you heard: shape
  // 2-1-0 ("descending") at 12 hits played 2 2 2 0 0 0 1 1 1, shape 0-1-2-1-0
  // at 16 played 0 2 0 1 1 0 2, and at 8 hits ten of the 48 shapes collapsed
  // to one repeated note. Keyed on the hit, the contour the thumbnail draws is
  // the contour you hear at every Hits setting. At full Hits rank and step are
  // the same number, so nothing changes there.
  //
  // A muted hit still takes its slot, as a muted Shoal hit keeps its rank: the
  // mute leaves a rest in the phrase instead of pulling the next note forward,
  // so turning Mutes thins the line without rewriting it.
  //
  // Rotate and Shift still move the melody with the rhythm: the rank comes
  // from the rotated step, so the whole figure slides as one piece.
  int effectiveStep = hitIndex % shape.length;
  if (effectiveStep < 0) effectiveStep += shape.length;

  // Walk off the top of the pool into the next octave rather than wrapping
  // back to the bottom. On a triad the pool is only two notes, so a plain
  // modulo made shape 0 (0,1,2 "ascending") and shape 1 (2,1,0 "descending")
  // sound identical, and turned the "outer notes" shape into a pedal. Slot 2
  // now means the first pool note an octave up, so the contour the thumbnail
  // draws is the contour you hear.
  // Shift is Rotate's other axis. Rotate slides the shape along time; Shift
  // slides it up and down the three slots, so the contour keeps its shape and
  // moves as a body. It used to offset the read position INTO the sequence,
  // which is a second time control wearing a pitch control's name -- turning it
  // rearranged the melody instead of transposing it.
  const uint8_t noteIdx = shape.noteSequence[static_cast<size_t>(effectiveStep)] % 3;
  if (slotOut) *slotOut = noteIdx;
  const size_t n = availableNotes.size();
  const size_t availIdx = static_cast<size_t>(noteIdx) % n;
  const int poolOctave = static_cast<int>(static_cast<size_t>(noteIdx) / n);

  const int octave = octaveShift + poolOctave
                   + shape.octaveOffsets[static_cast<size_t>(effectiveStep)];
  const int midiNote = static_cast<int>(availableNotes[availIdx]) + (octave * 12);

  if (midiNote >= 0 && midiNote <= 127) {
    out.emplace_back(static_cast<uint8_t>(midiNote), velocityBase, noteId, 0, 0);
  }

}

void MovementEngine::collectRows(
  int shapeIdx, int currentStep, int patternLength, float density,
  int rotate, const int rowShift[3], const std::vector<uint8_t>& availableNotes,
  float mutes, int octaveShift, uint8_t velocityBase, int32_t noteId,
  std::vector<Note>& out, int ranks[3], int slots[3], int* hitCount
) const {
  // Each row asks the figure what it would have played rowShift steps ago, and
  // keeps the answer only if it was that row's note. So a row's notes move in
  // time and nothing else: each keeps its rank, and with it its pitch, throw,
  // velocity and length -- and no other row's notes are touched.
  //
  // This used to let only one note sound per step, the highest row's, so a
  // moved row covered the notes it landed on. Covered notes read as new mutes
  // in rows nobody had touched. Rows are lanes now, as Shoal's are.
  out.clear();
  for (int slot = 2; slot >= 0; slot--) {
    int rank = 0, hits = 0, got = -1;
    collectMovement(shapeIdx, currentStep, patternLength, density,
                    rotate + rowShift[slot], availableNotes, mutes, octaveShift,
                    velocityBase, noteId, rowScratch, &rank, &hits, &got);
    // Hits is the same for every row, but a row whose shifted step is off the
    // grid reports none; take it only from a row that plays, or the last row
    // asked (the low one) zeroed Spread's span for the rows that did.
    if (rowScratch.empty() || got != slot) continue;
    if (hitCount) *hitCount = hits;
    const size_t i = out.size();
    ranks[i] = rank;
    slots[i] = slot;
    out.push_back(rowScratch.front());
  }
}

std::vector<Note> MovementEngine::generateMovement(
  int shapeIdx, int currentStep, int patternLength, float density,
  int rotate, const std::vector<uint8_t>& availableNotes,
  float mutes, int octaveShift, uint8_t velocityBase, int32_t noteId
) const {
  // Kept for the offline callers (the bank dumper and the tests), which are not
  // on the audio thread and would rather have a value back than manage a buffer.
  std::vector<Note> out;
  collectMovement(shapeIdx, currentStep, patternLength, density, rotate,
                  availableNotes, mutes, octaveShift, velocityBase, noteId, out);
  return out;
}

const MovementShape& MovementEngine::getShape(int idx) const {
  static MovementShape emptyShape = {};
  if (idx < 0 || idx >= MOVEMENT_SHAPES) return emptyShape;
  return shapes[idx];
}

std::vector<uint8_t> MovementEngine::danceNotes(const std::vector<uint8_t>& chordNotes,
                                                bool withRoot) {
  std::vector<uint8_t> out;
  out.reserve(chordNotes.size() + 1);
  collectDanceNotes(chordNotes, out, withRoot);
  return out;
}

void MovementEngine::collectDanceNotes(const std::vector<uint8_t>& chordNotes,
                                       std::vector<uint8_t>& out, bool withRoot) {
  out.clear();
  if (chordNotes.size() <= 1) {
    // One note held: there is nothing above the root, so the wave plays the
    // root itself and climbs in octaves from there.
    //
    // This used to hand back the note ALREADY an octave up, and the wave's
    // base octave then added another -- so a single held C came out two, three
    // and four octaves above, the top of it near the ceiling of MIDI. The lift
    // belongs to the base octave alone.
    //
    // Wave Root changes nothing here: the pool is already the root, and its
    // slots already climb in octaves, so adding the octave-up root would only
    // say the same thing twice.
    out.assign(chordNotes.begin(), chordNotes.end());
    return;
  }
  out.assign(chordNotes.begin() + 1, chordNotes.end());

  // Wave Root: the chord tones above the root, then the root an octave up, so
  // a held C E G gives the Waves E G C -- a closed triad sitting on the Anchor
  // -- where without it slot 2 wraps to the first tone again (E G E). Skipped
  // when that C is already held, and inserted in pitch order when the chord
  // spans more than an octave, so slot order stays low to high and the contour
  // the thumbnail draws is still the contour you hear.
  if (withRoot) {
    const int up = static_cast<int>(chordNotes.front()) + 12;
    if (up <= 127) {
      const auto key = static_cast<uint8_t>(up);
      auto at = std::lower_bound(out.begin(), out.end(), key);
      if (at == out.end() || *at != key) out.insert(at, key);
    }
  }
}

} // namespace Arpeggio

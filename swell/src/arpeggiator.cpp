#include "seabed/rtsort.h"
#include "arpeggiator.h"
#include "seabed/euclid.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace Arpeggio {

Arpeggiator::Arpeggiator(double sr)
  : sampleRate(sr), tempo(120.0), samplesPerStep(0.0), sampleCounter(0.0),
    anchorPattern(0), anchorNoteLength(1.0f), anchorVelocity(100), anchorOctave(0),
    movementShape(0), movementDensity(0.5f),
    movementNoteLength(1.0f), movementVelocity(100), movementOctave(1),
    rate(0.25f), patternLength(16), shuffle(0.0f), retrig(false), syncToSongPos(false),
    currentStep(0), nextNoteId(0), wasPlaying(false) {
  // Never allocate on the audio thread. Two voices x 4 ratchet slots is the
  // worst case in flight; the rest is headroom.
  activeNotes.reserve(64);
  pendingNotes.reserve(64);
  scratchChord.reserve(32);
  scratchAnchorNotes.reserve(8);
  scratchPool.reserve(129);   // every key, plus Wave Root's octave-up root
  scratchAnchorEvents.reserve(8);
  scratchMovementEvents.reserve(16);
  scratchProbe.reserve(4);
  scratchDry.reserve(128);
  computeSamplesPerStep();
}

void Arpeggiator::setSampleRate(double sr) {
  sampleRate = sr;
  computeSamplesPerStep();
}

void Arpeggiator::setTempo(double bpm) {
  if (bpm <= 0.0) return;
  // Called every block, so do nothing at all while the tempo is steady --
  // otherwise the re-phase below would run continuously.
  if (bpm == tempo) return;

  const double oldSamplesPerStep = samplesPerStep;
  tempo = bpm;
  computeSamplesPerStep();

  // Put the step boundary back on the beat, exactly as a Rate or Division
  // change does. A tempo change alters how many samples a step is worth while
  // one is already part-way through, so the count that was accumulating no
  // longer means what it did. Left alone during a tempo ramp the sequencer
  // recomputed the target underneath the running step every block and each
  // step finished early -- about 0.49 of a beat instead of 0.5 at 1/8 -- so
  // the pattern walked steadily off the grid for as long as the ramp lasted.
  if (hadNotes && samplesPerStep != oldSamplesPerStep)
    rephaseToBeat(oldSamplesPerStep);
}

// The base wait before the first step. It has to be long enough to CATCH the
// second note of a roll -- once one extra key lands inside the window, each
// further key extends it and the whole strum gathers. Too short and the chain
// never starts, which is exactly how a 32 ms roll slipped through a 22 ms
// window and sounded its third as the root.
double Arpeggiator::settleWindow() const {
  return std::min(sampleRate * 0.035, samplesPerStep * 0.5);
}

void Arpeggiator::computeSamplesPerStep() {
  if (sampleRate <= 0.0 || tempo <= 0.0 || rate <= 0.0f) {
    samplesPerStep = 0.0;
    return;
  }
  // rate is a fraction of a whole note: 0.25 = quarter note.
  const double samplesPerWhole = (60.0 * sampleRate / tempo) * 4.0;
  samplesPerStep = samplesPerWhole * static_cast<double>(rate);
}

// The song step that the NEXT step of this sequencer will sound on, with the
// transport at posBeats.
//
// Read from the sequencer's own clock, not from the transport alone. The step
// about to sound is (samplesPerStep - sampleCounter) samples away, so its song
// position is posBeats plus that distance; rounding lands it on its line.
//
// This used to be floor(pos) + 1: "the step the transport is INSIDE, plus
// one". That holds only when the transport is strictly inside a step. A host
// loop puts the transport EXACTLY on a line -- the loop start -- and there the
// step that sounds next is that line, not the one after it. Every loop of the
// host therefore pushed Rotate one step early: it turned on the last step of
// the pattern instead of the first, and at the host's loop point it turned
// again and came straight back. That was the second redraw.
long long Arpeggiator::nextSongStep(double posBeats, double beatsPerStep) const {
  if (samplesPerStep <= 0.0)
    return static_cast<long long>(std::floor(posBeats / beatsPerStep)) + 1;
  const double untilNext = std::max(0.0, samplesPerStep - sampleCounter);
  return static_cast<long long>(
      std::llround(posBeats / beatsPerStep + untilNext / samplesPerStep));
}

void Arpeggiator::setTransportInfo(double posBeats, bool isPlaying, bool valid,
                                   bool loop, double loopStartBeats,
                                   double loopEndBeats) {
  if (!isPlaying && wasPlaying) {
    currentStep = 0;
    sampleCounter = 0.0;
  }

  // A transport that JUMPS -- the host looping a section, or someone dragging
  // the playhead -- re-anchors Rotate.
  //
  // The drift is "the song step the pattern was armed to, plus the steps taken
  // since", and a jump leaves that describing a place the song has already
  // left. Looping is not an edge case: a DAW does it every few bars, all day.
  // Left alone, the turn walked by however long the loop was, every time it
  // came round.
  //
  // Detected rather than assumed: a backward move of any size is a jump, and so
  // is a forward one larger than a beat -- far more than the fraction of a beat
  // one block advances, and far less than any seek worth the name.
  const double beatsPerStep = static_cast<double>(rate) * 4.0;
  if (valid && songPosValid && songStepKnown && hadNotes && beatsPerStep > 0.0) {
    const double delta = posBeats - songPosBeats;
    if (delta < -1e-6 || delta > 1.0) {
      songStepAtStart = nextSongStep(posBeats, beatsPerStep) - stepsElapsed;
    }
  }

  loopActive = valid && loop && loopEndBeats > loopStartBeats;
  loopStart = loopStartBeats;
  loopEnd = loopEndBeats;
  wasPlaying = isPlaying;
  songPosBeats = posBeats;
  songPosValid = valid;
}

void Arpeggiator::process(std::vector<Note>& outputNotes, uint32_t sampleCount) {
  outputNotes.clear();

  // A voice that has just been switched off closes out whatever it is holding.
  // Letting the note play out its length instead meant powering a voice down
  // could leave it sounding for up to four steps, and with the chord still held
  // there is nothing else coming along to stop it.
  if (anchorReleasePending) {
    releaseVoice(outputNotes, Voice::ANCHOR, 0);
    anchorReleasePending = false;
  }
  if (movementReleasePending) {
    releaseVoice(outputNotes, Voice::MOVEMENT, 0);
    movementReleasePending = false;
  }

  // Nothing of Swell's playing (both voices off, or Bypass): no gaps to fill.
  if (dryOn && !anchorEnabled && !movementEnabled) releaseDry(outputNotes, 0);

  if (samplesPerStep <= 0.0) {
    return;
  }

  if (!chordState.hasNotes()) {
    // Chord released: close out anything still ringing.
    releaseAllNotes(outputNotes, 0);
    hadNotes = false;
    settling = false;
    lastFired = -1;
    return;
  }

  // First key of a new chord. Without this the first step waits for the next
  // step boundary, which is up to a whole step away -- half a second at 1/4 and
  // 120bpm -- so the arpeggio appears to start late, or not at all on a short
  // press. Marking the step as already due sounds it on this very sample.
  if (!hadNotes) {
    // Sync to Song Position: start where the timeline already is, so the
    // pattern lines up with the grid however late you come in. Without a
    // valid host position this falls back to starting at step 1.
    loopCount = 0;
    lastFiredLoop = 0;
    lastFiredDrift = 0;
    stepsElapsed = 0;
    // Synced, the timeline decides the step AND its phase -- see armFirstStep.
    if (!(syncToSongPos && songPosValid && wasPlaying) && retrig) {
      currentStep = 0;
    }

    // Hold the first step until the chord has stopped arriving, so a rolled
    // chord is complete before the Anchor picks a root. Without this the arp
    // fires on whichever key landed first -- roll a C major from the third and
    // the first Anchor note is an E.
    armFirstStep(settleWindow());
    settling = true;
    settleSpent = settleWindow();
    settleChordSize = chordState.getNoteCount();
  }
  hadNotes = true;

  // Still gathering: every key that joins restarts the window, up to a ceiling,
  // so a slow strum lands whole while a single note still starts promptly.
  if (settling) {
    const int size = chordState.getNoteCount();
    if (size > settleChordSize) {
      settleChordSize = size;
      if (settleSpent + settleWindow() <= sampleRate * 0.12) {
        settleSpent += settleWindow();
        // Re-aimed, not simply pushed back: shoving the counter to a fixed
        // distance from NOW would throw away the grid alignment that
        // armFirstStep just established, and a rolled chord would land off the
        // beat by however long the roll took.
        armFirstStep(settleWindow());
      }
    }
  }

  double consumed = 0.0;
  const double blockLength = static_cast<double>(sampleCount);

  while (consumed < blockLength) {
    const double untilNextStep = samplesPerStep - sampleCounter;
    const double remaining = blockLength - consumed;

    // Strictly less-than: a step landing exactly on the block boundary belongs
    // to the NEXT block at offset 0. Firing it here would emit an event at
    // time == frames_count, which is out of range, and sound the step twice.
    if (untilNextStep < remaining) {
      advanceActiveNotes(outputNotes, untilNextStep, static_cast<int32_t>(consumed));
      advancePendingNotes(outputNotes, untilNextStep, static_cast<int32_t>(consumed));
      consumed += untilNextStep;
      sampleCounter = 0.0;
      stepSequencer();
      if (dryCue > 0 || (dryOn && dryCue == 0)) driveDry(outputNotes, static_cast<int32_t>(consumed));
      else if (dryCue < 0) releaseDry(outputNotes, static_cast<int32_t>(consumed));
      // Anything the step scheduled for the step boundary itself is due now.
      advancePendingNotes(outputNotes, 0.0, static_cast<int32_t>(consumed));
    } else {
      advanceActiveNotes(outputNotes, remaining, static_cast<int32_t>(consumed));
      advancePendingNotes(outputNotes, remaining, static_cast<int32_t>(consumed));
      sampleCounter += remaining;
      consumed = blockLength;
    }
  }

  seabed::insertionSortStable(  // never allocates; see rtsort.h
      outputNotes.begin(), outputNotes.end(),
                   [](const Note& a, const Note& b) { return a.sampleOffset < b.sampleOffset; });
}

// Decides what this step plays and schedules it. Nothing is emitted here: the
// notes of a step are spread across the step, which is far wider than a host
// buffer, so they go into the pending queue and surface in the buffer they land
// in. See PendingNote.
void Arpeggiator::stepSequencer() {
  chordState.collectActiveNotes(scratchChord);
  const std::vector<uint8_t>& chordNotes = scratchChord;
  if (chordNotes.empty()) return;

  // One seed for every chance decision, and it is the Seed control -- nothing
  // else. It used to be derived from anchorPattern and movementShape, so
  // browsing Anchor patterns silently re-rolled everything; choosing a pattern
  // should change that pattern and nothing else. Seed is the one dial that is
  // ALLOWED to re-roll the lot, which is the whole point of it.
  // Re-roll Each Loop moves the seed itself rather than any one decision, so
  // every varied value in the plugin -- Spread, Velocity Random, Length
  // Random, Humanise -- moves together on each pass. Folding it into one
  // dial's key instead would have moved that dial alone.
  //
  // Nothing here is hashed or drawn at random. Spread is the shared nested
  // queue (seabed::nestedPlace); Velocity Random, Length Random and Humanise
  // are Weyl sequences (seabed/weyl.h). What Seed does to all of them is
  // ROTATE: neighbouring values are neighbouring rotations of one figure
  // instead of unrelated draws.
  //
  // A variant is five steps of rotation. Five because it is coprime with the
  // 32-step span, so the eight variants land on eight genuinely different
  // rotations instead of folding onto each other the way a stride of four
  // would -- at a Spread of eight thrown steps the figure repeats every four,
  // and all eight variants would have come out identical.
  //
  // Change Each Loop then means exactly what it says: the next pass plays the
  // next variant. One control picks where to start and the other decides
  // whether it stays there, which is one idea rather than two.
  const int variant = chanceSeed
      + (rerollPerLoop ? static_cast<int>(loopCount % 4096) : 0);
  const int phase = variant * 5;

  // --- Anchor ---
  scratchAnchorNotes.clear();
  // The Anchor's own Shift slides its pattern along the grid. Its per-note
  // values (Random velocity and length) ride the shifted step, so a note
  // moves with them; Humanise and Swing stay on the grid, as for the Waves.
  int anchorStep = (currentStep - anchorShift) % PATTERN_LENGTH_MAX;
  if (anchorStep < 0) anchorStep += PATTERN_LENGTH_MAX;
  if (anchorEnabled)
    anchor.collectStep(anchorPattern, anchorStep, chordNotes, anchorOctave,
                       scratchAnchorNotes);
  // Amount thins the Anchor's hits like the Waves': the hit's rank among its
  // pattern's 16 steps, in the shared queue, downbeat last.
  bool thinned = false;   // Amount took a hit on this step (see dryCue)
  if (mixAmount < 100 && !scratchAnchorNotes.empty()) {
    const auto& cells = anchor.getPattern(anchorPattern).noteIndices;
    const int at = anchorStep % AnchorPattern::STEPS;
    int k = 0, ord = 0;
    for (int s = 0; s < AnchorPattern::STEPS; s++)
      if (cells[s] >= 0) { if (s < at) ord++; k++; }
    if (!seabed::amountKept(mixAmount, k, ord)) { scratchAnchorNotes.clear(); thinned = true; }
  }
  const std::vector<uint8_t>& anchorNotes = scratchAnchorNotes;

  // Velocity is the value the control is set to, full stop -- a MIDI velocity
  // in 1..127 rather than a signed offset on however hard the key was struck.
  //
  // The consequence is deliberate and worth naming: the plugin no longer passes
  // your playing dynamics through. Every note it emits carries the set value.
  // For an arpeggiator that is usually what you want, because you hold a chord
  // and the sequencer decides the rhythm; if you want the keyboard back, that is
  // a separate control, not this one.
  auto velFor = [](uint8_t /*chordNote*/, int value) {
    return static_cast<uint8_t>(std::clamp(value, 1, 127));
  };

  std::vector<Note>& anchorEvents = scratchAnchorEvents;
  anchorEvents.clear();
  for (uint8_t note : anchorNotes) {
    const int unshifted = static_cast<int>(note) - (anchorOctave * 12);
    const uint8_t src = static_cast<uint8_t>(std::clamp(unshifted, 0, 127));
    anchorEvents.emplace_back(note, velFor(src, anchorVelocity), nextNoteId++);
  }

  // --- Movement ---
  // Everything above the root, every step. The Anchor owns the root and only
  // the root, so the two voices never contend for the same note.
  // Rotate plus whatever Drift is adding this loop. Everything the wave does --
  // its gate, its slot, its octave jumps, its ratchets -- keys off this single
  // number, so the phrase moves as one piece.
  wrapAtHostLoop();
  const int thisDrift = driftOffset();
  // Rotate's walk moves the whole Waves figure; each row's Shift then moves
  // that row's notes on from there -- the same sum Shoal's lanes make.
  const int effRotate = thisDrift;

  // The wave's own timeline, wrapped like its gate so every chance decision
  // rides the same carousel. Without the wrap the rolls and octave jumps kept
  // walking into new ground while the triggers came round, so a rotation that
  // should have repeated exactly came back wearing different ornaments.
  const int waveSpan = PATTERN_LENGTH_MAX;   // the grid, not the loop length
  int waveStep = (currentStep - effRotate) % waveSpan;
  if (waveStep < 0) waveStep += waveSpan;

  MovementEngine::collectDanceNotes(chordNotes, scratchPool, movementWithRoot);
  const std::vector<uint8_t>& movementPool = scratchPool;
  std::vector<Note>& movementEvents = scratchMovementEvents;
  movementEvents.clear();
  // One held note: the pool IS the root, so at Wave Octave 0 the wave's
  // lowest slot would be the Anchor's own note -- the same key from both
  // voices, which sounds like the Anchor doubling and lets one voice's
  // note-off cut the other's note short. There is nothing in the held octave
  // above the root to play, so the wave starts an octave up, as it does at +1.
  const int8_t waveOctave = (chordNotes.size() == 1 && movementOctave < 1)
      ? static_cast<int8_t>(1) : movementOctave;
  // Each Waves note's hit rank, and the hit count: what its per-note values
  // are keyed on, so a note keeps its throw, velocity and length as Hits and
  // Shift move. Up to one note per row; rows are independent lanes.
  int waveHits = waveSpan;
  if (movementEnabled)
    movement.collectRows(
      movementShape, currentStep, patternLength, movementDensity,
      effRotate, rowShift, movementPool, movementMutes, waveOctave,
      velFor(0, movementVelocity),
      nextNoteId++, movementEvents, waveRanks, waveSlots, &waveHits);
  // Amount: keep only the hits the mix lets through, by rank, so the rest
  // keep their pitch, throw and values and come back as Amount rises.
  if (mixAmount < 100) {
    size_t w = 0;
    for (size_t i = 0; i < movementEvents.size(); i++) {
      if (!seabed::amountKept(mixAmount, waveHits, waveRanks[i])) { thinned = true; continue; }
      movementEvents[w] = movementEvents[i];
      waveRanks[w] = waveRanks[i]; waveSlots[w] = waveSlots[i];
      w++;
    }
    movementEvents.resize(w);
  }
  // The dry chord comes in on a step where Amount took a hit and nothing
  // plays, and goes out on the next step that plays one.
  dryCue = (!scratchAnchorNotes.empty() || !movementEvents.empty()) ? -1
         : thinned ? 1 : 0;

  // --- Chance ---------------------------------------------------------------
  // Every one of these applies to both voices; there is no per-voice targeting.
  //

  // Mutes used to live here, as a dice roll against the wave's rotated step.
  // It is Euclidean now and belongs to the gate, so it is applied in
  // movement.cpp alongside Steps -- the two are one decision about which of
  // the wave's steps sound, and splitting them across two files was the reason
  // Rotate appeared to shuffle notes rather than slide them.

  // Octave Jump moves MOVEMENT only. It used to move the Anchor too, which
  // relocated the root by whole octaves at random -- the same note name in a
  // different register, which reads as the Anchor "changing note". The Anchor
  // exists to be the fixed reference, and the graph draws it on one rung, so
  // it stays put.
  // Keyed on the rotated hit, like the slot choice. Octave Spread
  // belongs to Movement alone, so it has to travel with the phrase: keyed on
  // absolute time, rotating slid the notes along but left the jumps nailed to
  // the timeline, and a phrase you had shaped came apart as you turned Rotate.
  //
  // Ratchet and Probability stay on absolute time deliberately -- both voices
  // share them, and keying them to Movement's rotation would pull the Anchor's
  // ratchets around with a control that is meant to move Movement only.
  // Keyed on the HIT, like the pitch: spread over the notes the wave plays,
  // not over the grid, so Spread is a share of what you hear at any Hits.
  // A throw that lands on the root's own key is thrown the other way. With
  // one note held the pool is the root, so a downward throw from the octave
  // above landed exactly on the Anchor: both voices on one key, which reads
  // as the Anchor doubling, and either voice's note-off cuts the other's
  // note short. Same distance, opposite direction, so Spread keeps its reach.
  const int rootKey = chordNotes.empty() ? -1 : static_cast<int>(chordNotes.front());
  for (size_t i = 0; i < movementEvents.size(); i++) {
    const int jump = ModifierEngine::octaveJump(randOctave, octaveRange, waveRanks[i],
                                                phase, waveHits, spreadBothWays);
    if (jump == 0) continue;
    Note& n = movementEvents[i];
    int k = static_cast<int>(n.key) + jump * 12;
    if (k == rootKey) k = static_cast<int>(n.key) - jump * 12;
    n.key = static_cast<uint8_t>(std::clamp(k, 0, 127));
  }
  // Two rows landing on one step with the same key (a throw can put the low
  // row's E on the high row's E) would be one key struck twice, and either
  // note-off would cut the other. Only one can play: the one from the row
  // shifted LEAST, so the rows you did not move keep their notes and it is
  // the moved row that gives way. Equal shifts: the higher row.
  {
    auto shiftOf = [&](size_t i) { return std::abs(rowShift[std::clamp(waveSlots[i], 0, 2)]); };
    size_t w = 0;
    for (size_t i = 0; i < movementEvents.size(); i++) {
      bool dup = false;
      for (size_t j = 0; j < w; j++)
        if (movementEvents[j].key == movementEvents[i].key) {
          dup = true;
          if (shiftOf(i) < shiftOf(j)) {
            movementEvents[j] = movementEvents[i];
            waveRanks[j] = waveRanks[i]; waveSlots[j] = waveSlots[i];
          }
          break;
        }
      if (dup) continue;
      movementEvents[w] = movementEvents[i];
      waveRanks[w] = waveRanks[i]; waveSlots[w] = waveSlots[i];
      w++;
    }
    movementEvents.resize(w);
  }

  // --- Emit -----------------------------------------------------------------
  // A ratchet marks its repeats with a slot index. Divide the step by the
  // number of slots so the repeats land in sequence; without this they would
  // all fire on the same sample and sound like one stacked chord.
  // Swing: hold every second step back. This was stored and never read, so
  // the Shuffle control did nothing at all until now.
  const double swing = (currentStep % 2 == 1)
      ? static_cast<double>(shuffle) * 0.5 * samplesPerStep : 0.0;

  // How long a Waves note may ring is decided in its own FIGURE, not by
  // whatever happens to play next. Each row's notes are the figure at that
  // row's Shift; the note ends where that figure has its next hit -- in any
  // row, sounding or muted -- and then it moves with its row. So:
  //   - every Shift equal: each note ends where the next one starts, exactly
  //     the one line Swell always played, strictly duophonic;
  //   - one row shifted: the other rows' notes end where they always ended,
  //     whether or not the moved row's note is still there, and the moved
  //     row's notes keep the lengths they had before it moved.
  // Cutting at whatever plays next instead made a shifted row change the
  // lengths of rows nobody touched (Brian, 2026-12-09, twice).
  //
  // nextStart is from this step boundary, in samples, including the next
  // note's swing and Humanise, as the real next note's start would be.
  auto delayAt = [&](int col) {
    double d = (col % 2 == 1) ? static_cast<double>(shuffle) * 0.5 * samplesPerStep : 0.0;
    if (weylTiming > 0.0f)
      d += weyl01(WEYL_A, static_cast<long long>(col) + phase + (1 << 20))
           * weylTiming * samplesPerStep * 0.33;
    return d;
  };
  for (size_t i = 0; i < movementEvents.size(); i++) {
    waveNextStart[i] = -1.0;
    waveNextGrid[i] = -1.0;
    const int shiftHere = effRotate + rowShift[std::clamp(waveSlots[i], 0, 2)];
    for (int d = 1; d <= patternLength; d++) {
      const int c2 = (currentStep + d) % patternLength;
      // Mutes 0: a MUTED hit ends the note as well. A mute is a rest you can
      // hear; at a long Length the note before it used to play straight
      // through it (Brian, 2026-12-15).
      int probeRank = 0, probeHits = 0;
      movement.collectMovement(movementShape, c2, patternLength, movementDensity,
                               shiftHere, movementPool, 0.0f, waveOctave,
                               0, 0, scratchProbe, &probeRank, &probeHits);
      if (scratchProbe.empty()) continue;
      // A hit Amount thins ends the note too, like a mute: the gap is the
      // held chord's (dryCue).
      waveNextStart[i] = d * samplesPerStep + delayAt(c2);
      waveNextGrid[i]  = d * samplesPerStep;
      break;
    }
  }

  // noteStep: the step whose Notes values this note carries. The Anchor's
  // own cell; for the wave, the hit's RANK, which its pitch and octave jump
  // already come from (the rank is read off the rotated step, so it travels
  // with Rotate and Shift, and stays put as Hits moves). Keyed on the cell, a note that
  // Rotate moved took on the length and velocity of whatever cell it landed
  // in, so the phrase kept its notes but changed their shapes every turn.
  // perNote: the wave's notes are one per row, each with its own rank and lane,
  // rather than a ratchet's repeats of one note.
  auto emit = [&](std::vector<Note>& events, float lengthScale, Voice voice,
                  int noteStep, const int* perNote = nullptr,
                  const int* lanes = nullptr, const double* nextStart = nullptr,
                  const double* nextGrid = nullptr) {
    if (events.empty()) return;

    int slots = 1;
    for (const auto& n : events) slots = std::max(slots, n.sampleOffset + 1);

    const double slotSamples = samplesPerStep / slots;

    for (size_t i = 0; i < events.size(); i++) {
      const Note& n = events[i];

      // The index the two even sequences are read at. Consecutive STEPS have to
      // be consecutive here or the spreading is wasted: it is the ordering that
      // stops three loud notes landing in a row, not the distribution alone.
      // A ratchet's repeats are offset by a stride rather than given their own
      // sequence, so they differ from each other without breaking that order.
      const long long wi = perNote
          ? static_cast<long long>(perNote[i]) + phase
          : static_cast<long long>(noteStep) + phase + static_cast<long long>(i) * 13;
      // Humanise is Feel, like swing: it belongs to the grid, not the note.
      const long long ti = static_cast<long long>(currentStep) + phase
                         + static_cast<long long>(i) * 13;

      // Random Velocity: +/- up to 45 either side, scaled by the amount.
      // Evenly spread rather than hashed, so the amount you dial is the range
      // you actually hear used, instead of a range the draws happen to clump in.
      int vel = n.velocity;
      if (randVelocity > 0.0f) {
        vel += static_cast<int>((weyl01(WEYL_A, wi) * 2.0 - 1.0)
                                * randVelocity * 45.0);
      }

      // Random Length: up to +/-75% around the set length.
      //
      // A ratchet is a run of separate attacks, so its notes are capped short
      // of their slot. At Note Length 1.0 they would otherwise butt up against
      // each other and a sustaining patch would render the whole ratchet as
      // one held note instead of a burst.
      // A rolled note is the same length whatever the roll's count. It used to
      // be a fraction of its SLOT, so a two-hit roll played notes twice as long
      // as a four-hit one -- the graph drew them at 10.1, 6.4 and 4.55 pixels
      // and the bursts read as three different objects rather than the same
      // gesture repeated. The count is carried by how many marks there are.
      //
      // MAX_ROLL is the tightest a roll gets, so the reference length is the
      // one a four-hit roll always had; the shorter counts come down to meet it.
      constexpr int MAX_DIVIDE = 4;
      const double scale = slots > 1
          ? std::min(static_cast<double>(lengthScale), 0.85)
          : static_cast<double>(lengthScale);
      const double unit = slots > 1 ? samplesPerStep / MAX_DIVIDE : slotSamples;
      double len = unit * scale;
      if (randLength > 0.0f) {
        // A different slope from Velocity's, not the same one at an offset:
        // two controls sharing a slope are rotations of one walk, and would
        // rise and fall together in a way you can hear.
        const double h = weyl01(WEYL_B, wi) * 2.0 - 1.0;          // -1..1
        // Land on the same quarter-step grid the Length control itself moves
        // on. Unquantised, Random handed out lengths like 0.83 of a step --
        // values Length cannot be set to by hand, so a result you liked was not
        // reachable, and against a grid of quarters the notes read as slightly
        // wrong rather than deliberately varied.
        //
        // Only when there is a whole step to divide: a ratchet's notes are a
        // fraction of a slot and are all shorter than the quantum, so rounding
        // them would stretch every one to the same length.
        if (slots == 1 && samplesPerStep > 0.0) {
          const double quantum = 0.25 * samplesPerStep;
          // Scale the RANGE in quarter-steps, not the length. Rounding the
          // result of a continuous scaling meant a small Random moved a note by
          // less than half a quantum and rounded straight back, so the first
          // third of this knob's travel did nothing at all -- and at short
          // Lengths, the first two thirds.
          //
          // A floor of one quantum makes the smallest setting audible: at a
          // range of one, half the notes hold and the rest go a quarter-step
          // either way, which is what a gentle Random should sound like.
          const double range = std::max(1.0, len * randLength * 0.75 / quantum);
          const double q = std::round(len / quantum) + std::round(h * range);
          len = std::max(1.0, q) * quantum;
        } else {
          len *= 1.0 + h * randLength * 0.75;
        }
      }

      // Random Timing: push the note late by up to a third of its slot. Only
      // ever late -- dragging a note earlier than its step would need to be
      // scheduled before the step, which the sequencer cannot do.
      double delay = n.sampleOffset * slotSamples + swing;
      if (weylTiming > 0.0f) {
        // The same walk as Velocity and Length, one stream over: bit 20 of the
        // index selects a Weyl stream, so Timing is its own sequence and not a
        // rotation of Velocity's. This was the last hashed draw in either
        // product; every chance in Swell and Shoal is now Weyl or Euclid.
        delay += weyl01(WEYL_A, ti + (1 << 20)) * weylTiming * slotSamples * 0.33;
      }

      // Scheduled, not emitted. `delay` is measured from this step boundary and
      // is routinely larger than the whole host buffer, so the note has to wait
      // for the buffer it actually belongs in.
      // Two caps. The note's LENGTH is capped on the grid, at the gap to its
      // line's next note -- so Swing and Humanise, which only move starts,
      // never make a note longer or shorter by moving its neighbour (Brian,
      // 2026-12-10: Swing lengthened some mid notes). Then it still ends where
      // the next note actually starts, so the line stays one voice: a swung
      // offbeat before an on-beat note is shorter, which is what swing is.
      if (nextGrid && nextGrid[i] > 0.0)
        len = std::min(len, nextGrid[i]);
      if (nextStart && nextStart[i] > 0.0)
        len = std::min(len, nextStart[i] - delay);
      scheduleNote(n.key, static_cast<uint8_t>(std::clamp(vel, 1, 127)),
                   std::max(1.0, len), delay, voice,
                   static_cast<uint8_t>(lanes ? lanes[i] : 0));
    }
  };

  emit(anchorEvents,   anchorNoteLength,   Voice::ANCHOR,   anchorStep);
  emit(movementEvents, movementNoteLength, Voice::MOVEMENT, 0, waveRanks, waveSlots,
       waveNextStart, waveNextGrid);

  settling = false;          // the pattern is under way; stop gathering
  lastFired = currentStep;
  lastFiredLoop = loopCount;
  lastFiredDrift = thisDrift;      // what THIS step played, not the next one
  stepsElapsed++;
  currentStep++;
  if (currentStep >= patternLength) {
    currentStep = 0;
    loopCount++;          // fresh probability roll on the next pass
  }
}

void Arpeggiator::startNote(std::vector<Note>& out, uint8_t key, uint8_t velocity,
                            double lengthSamples, int32_t sampleOffset, double delay,
                            Voice voice, uint8_t lane) {
  // A line ends what it is holding when it starts something new (see
  // stealVoice); so does any note on the same key, wherever it came from, or
  // two copies of one key would overlap and one note-off would end both.
  stealVoice(out, voice, sampleOffset, lane, key);

  const int32_t id = nextNoteId++;
  out.emplace_back(key, velocity, id, 0, sampleOffset, true);

  // The countdown runs from the step boundary, not from the note. A note that
  // begins `delay` samples into the step must carry that delay or it loses
  // exactly that much sounding time -- which silenced the last note of every
  // ratchet outright, and quietly shortened every swung or humanised note.
  activeNotes.push_back(ActiveNote{key, id, 0,
                                   std::max(1.0, delay + lengthSamples), voice, lane});
}

void Arpeggiator::scheduleNote(uint8_t key, uint8_t velocity,
                               double lengthSamples, double delay, Voice voice,
                               uint8_t lane) {
  pendingNotes.push_back(PendingNote{key, velocity, std::max(0.0, delay),
                                     lengthSamples, voice, lane});
}

// Swell is duophonic: one note from the Anchor, one from Movement, and never
// more. A Note Length above 1 runs a note past the start of the next one on the
// same voice, which stacked two, three, four copies of the Anchor -- audible as
// a chord where the design promises a line. Each voice therefore ends what it
// is holding at the instant it starts something new.
//
// The Waves' three rows are lanes, as Shoal's are: a row's note is ended by
// that row's next note, never by another row's. How long it rings is settled
// before it is scheduled (see waveNextStart in stepSequencer), from the row's
// own figure, so nothing another row does can shorten or lengthen it. With
// every Shift equal those lengths end exactly where the next note starts, so
// the line is strictly duophonic, as it always was.
void Arpeggiator::stealVoice(std::vector<Note>& out, Voice voice, int32_t sampleOffset,
                             int lane, int key) {
  auto sameLine = [&](const ActiveNote& a) {
    return a.voice == voice && (lane < 0 || a.lane == lane);
  };
  for (auto it = activeNotes.begin(); it != activeNotes.end();) {
    if (sameLine(*it) || (key >= 0 && it->key == key)) {
      // Same sample as the new note-on, emitted first. Events at equal times
      // keep the order they were pushed in, so the instrument sees the release
      // before the retrigger.
      out.emplace_back(it->key, 0, it->noteId, it->channel, sampleOffset, false);
      it = activeNotes.erase(it);
    } else {
      ++it;
    }
  }
}

void Arpeggiator::advancePendingNotes(std::vector<Note>& out, double samples, int32_t blockOffset) {
  for (auto& p : pendingNotes) p.samplesUntil -= samples;
  // Due notes start in TIME order, earliest first. In queue order a later note
  // could start first and then be stolen by an earlier one on its line or key:
  // its note-off landed before its own note-on and it hung (found by the fuzz
  // test).
  for (;;) {
    auto it = pendingNotes.end();
    for (auto j = pendingNotes.begin(); j != pendingNotes.end(); ++j)
      if (j->samplesUntil <= 0.0 && (it == pendingNotes.end() || j->samplesUntil < it->samplesUntil)) it = j;
    if (it == pendingNotes.end()) break;
    {
      // Where inside this chunk it falls. samplesUntil has gone negative by the
      // overshoot, so adding it back gives the exact position.
      const double into = std::clamp(samples + it->samplesUntil, 0.0, samples);
      const int32_t off = blockOffset + static_cast<int32_t>(into);

      // The active-note pass for this chunk has already run, so the new note's
      // countdown does not start ticking until the chunk ends. Rather than hand
      // startNote a negative credit -- which max(1.0, ...) then swallowed, so a
      // note SHORTER than the rest of the chunk could not end inside it and was
      // left ringing until the next note stole it -- give the note its full
      // length and settle the rest of this chunk right here.
      startNote(out, it->key, it->velocity, it->lengthSamples, off, 0.0, it->voice, it->lane);
      const double left = samples - into;          // chunk still to account for
      if (!activeNotes.empty() && left > 0.0) {
        ActiveNote& an = activeNotes.back();
        an.samplesRemaining -= left;
        if (an.samplesRemaining <= 0.0) {
          // It begins and ends inside this chunk, so its note-off belongs here.
          const int32_t end = off + static_cast<int32_t>(it->lengthSamples);
          out.emplace_back(an.key, 0, an.noteId, an.channel, end, false);
          activeNotes.pop_back();
        }
      }
      pendingNotes.erase(it);
    }
  }
}

void Arpeggiator::advanceActiveNotes(std::vector<Note>& out, double samples, int32_t blockOffset) {
  for (auto it = activeNotes.begin(); it != activeNotes.end();) {
    it->samplesRemaining -= samples;
    if (it->samplesRemaining <= 0.0) {
      const int32_t offset = blockOffset + static_cast<int32_t>(std::max(0.0, samples + it->samplesRemaining));
      out.emplace_back(it->key, 0, it->noteId, it->channel, offset, false);
      it = activeNotes.erase(it);
    } else {
      ++it;
    }
  }
}

void Arpeggiator::releaseAllNotes(std::vector<Note>& out, int32_t sampleOffset) {
  releaseDry(out, sampleOffset);
  for (const auto& an : activeNotes) {
    out.emplace_back(an.key, 0, an.noteId, an.channel, sampleOffset, false);
  }
  activeNotes.clear();

  // Drop anything still waiting its turn. Letting a scheduled note through
  // after the keys are up would sound a note out of nowhere.
  pendingNotes.clear();
}

void Arpeggiator::driveDry(std::vector<Note>& out, int32_t sampleOffset) {
  scratchDry.clear();
  chordState.collectActiveNotes(scratchDry);
  std::array<bool, 128> want{};
  for (uint8_t k : scratchDry) want[k & 0x7F] = true;
  for (int k = 0; k < 128; k++)
    if (dryKey[k] && !want[k]) {
      out.emplace_back(static_cast<uint8_t>(k), 0, dryId[k], 0, sampleOffset, false);
      dryKey[k] = false;
    }
  if (!dryOn) {
    // The gap is the chord's: what Swell still holds ends here.
    for (const auto& an : activeNotes)
      out.emplace_back(an.key, 0, an.noteId, an.channel, sampleOffset, false);
    activeNotes.clear();
  }
  for (int k = 0; k < 128; k++)
    if (want[k] && !dryKey[k]) {
      stealVoice(out, Voice::ANCHOR, sampleOffset, 0x7fff, k);   // the key only
      dryKey[k] = true;
      dryId[k] = nextNoteId++;
      out.emplace_back(static_cast<uint8_t>(k), chordState.velocityFor(static_cast<uint8_t>(k)),
                       dryId[k], 0, sampleOffset, true);
    }
  dryOn = true;
}

void Arpeggiator::releaseDry(std::vector<Note>& out, int32_t sampleOffset) {
  if (!dryOn) return;
  for (int k = 0; k < 128; k++)
    if (dryKey[k]) {
      out.emplace_back(static_cast<uint8_t>(k), 0, dryId[k], 0, sampleOffset, false);
      dryKey[k] = false;
    }
  dryOn = false;
}

void Arpeggiator::releaseVoice(std::vector<Note>& out, Voice voice,
                               int32_t sampleOffset) {
  stealVoice(out, voice, sampleOffset);
  // Anything of that voice's still waiting its turn goes too, or a note the
  // sequencer decided on before the switch sounds after it.
  for (auto it = pendingNotes.begin(); it != pendingNotes.end();) {
    it = (it->voice == voice) ? pendingNotes.erase(it) : it + 1;
  }
}

// deactivate() hands us no output stream, so there is nothing to emit into --
// the most we can do is make sure none of this survives to confuse a later
// activate(). Whether the notes already sounding downstream get stopped is the
// host's call at that point, not ours.
void Arpeggiator::panic() {
  activeNotes.clear();
  pendingNotes.clear();
  chordState.allNotesOff();
  hadNotes = false;
  settling = false;
  lastFired = -1;
}

void Arpeggiator::updateAnchorParams(int pattern, bool enabled, float noteLength,
                                     uint8_t velocity, int8_t octave) {
  anchorPattern = std::clamp(pattern, 0, ANCHOR_PATTERNS - 1);
  if (anchorEnabled && !enabled) anchorReleasePending = true;
  anchorEnabled = enabled;
  anchorNoteLength = std::clamp(noteLength, 0.1f, 4.0f);
  anchorVelocity = velocity;
  anchorOctave = std::clamp<int8_t>(octave, -2, 2);
}

void Arpeggiator::updateMovementParams(int shape, bool enabled, float density,
                                       float mutes, float noteLength,
                                       uint8_t velocity, int8_t octave,
                                       bool withRoot) {
  movementWithRoot = withRoot;
  movementShape = std::clamp(shape, 0, MOVEMENT_SHAPES - 1);
  if (movementEnabled && !enabled) movementReleasePending = true;
  movementEnabled = enabled;
  movementDensity = std::clamp(density, 0.0f, 1.0f);
  movementMutes = std::clamp(mutes, 0.0f, 1.0f);
  movementNoteLength = std::clamp(noteLength, 0.1f, 4.0f);
  movementVelocity = velocity;
  movementOctave = std::clamp<int8_t>(octave, -2, 2);
}

// Changing Rate or Division changes how long a step lasts. The counter that
// measures the current step does not know that, so it carried on holding a
// count taken against the OLD length: switch 1/8 to 1/16 halfway through a step
// and the count is already past the new step's end, so the sequencer fires at
// once and every step after that sits wherever that accident left it. The
// pattern kept playing, just no longer on the beat.
//
// Re-derive the phase from the host's timeline instead, so the next step lands
// on the grid. Only when the length actually changed -- this runs on every
// parameter edit, and re-phasing on all of them would nudge the sequencer
// every time any knob moved.
// Where the first step of a new chord lands, given the chord needs `wait`
// samples to gather before anything sounds.
//
// Unsynced this is simply `wait` from now: the pattern starts when you play,
// which is what an arpeggiator with no timeline should do.
//
// Synced, the step has to land on the GRID. This used to take only the step
// INDEX from the song position and then set the phase to `wait` from the key
// press, so pressing a third of a step late ran every note a third of a step
// late for as long as the chord was held, and nothing ever pulled it back --
// the pattern was in time with your fingers instead of with the bar. Even a
// press exactly on the beat came out a settle window late.
//
// Aim at the next grid line instead -- INCLUDING the one we are standing on.
//
// It briefly skipped forward to the next line whenever the current one was
// closer than the settle window, so the chord always had its full gathering
// time. That is wrong for the way the plugin is actually driven: notes from a
// clip land exactly on grid lines, so the skip fired on every one of them and
// cost the downbeat a whole step. Notes from a clip also arrive together, in
// one block, so there is nothing to gather -- the wait was buying protection
// that was not needed and paying for it with the first note.
//
// A chord rolled by hand still gathers, because a roll does not begin exactly
// on a line: the first key lands somewhere inside the step, the line is some
// distance off, and the keys that follow arrive before it -- and if they are
// slow, the settle extension above re-aims at a later line. The case this
// gives up is a roll begun precisely on a grid line, which fires on that line
// with whatever was held at the time. That is the correct reading of playing
// exactly on the beat.
void Arpeggiator::armFirstStep(double wait) {
  const double beatsPerStep = static_cast<double>(rate) * 4.0;
  if (syncToSongPos && songPosValid && wasPlaying &&
      samplesPerStep > 0.0 && beatsPerStep > 0.0) {
    const double inSteps = songPosBeats / beatsPerStep;
    const double frac    = inSteps - std::floor(inSteps);
    // ceil, not floor+1: standing exactly on a line, THAT line is the next one
    // and the note sounds now.
    const double line   = std::ceil(inSteps);
    const double toNext = (line - inSteps) * samplesPerStep;
    const double index  = line;
    (void)frac;
    currentStep = static_cast<int>(std::fmod(index, static_cast<double>(patternLength)));
    if (currentStep < 0) currentStep += patternLength;
    // The song step this pattern begins on. Rotate is reckoned from here, so
    // its turns land on the song's divisions rather than on whatever the
    // transport happened to read when the question was asked.
    songStepAtStart = static_cast<long long>(line);
    songStepKnown = true;
    sampleCounter = samplesPerStep - toNext;
    return;
  }
  songStepKnown = false;          // free-running: count from the chord instead
  sampleCounter = samplesPerStep - wait;
}

void Arpeggiator::rephaseToBeat(double oldSamplesPerStep) {
  if (samplesPerStep <= 0.0) return;

  if (songPosValid && wasPlaying) {
    const double beatsPerStep = static_cast<double>(rate) * 4.0;
    if (beatsPerStep > 0.0) {
      const double inSteps = songPosBeats / beatsPerStep;
      const double whole = std::floor(inSteps);
      sampleCounter = (inSteps - whole) * samplesPerStep;
      if (syncToSongPos) {
        // whole is the step the transport is INSIDE. The counter above still
        // has (1 - frac) of a step to run, and stepSequencer plays currentStep
        // when it gets there -- so the step that actually sounds next is the
        // one AFTER this one.
        //
        // Setting it to `whole` put the pattern one step behind the bar on
        // every rate change. It survived because the check for this only
        // measured PHASE, which stayed perfect: the notes were still exactly on
        // the grid, just playing the wrong step of the pattern. Reported by
        // hand as the Anchor no longer being where it should be after going
        // 1/8 -> 1/16 and back.
        int s = static_cast<int>(std::fmod(whole + 1.0, static_cast<double>(patternLength)));
        if (s < 0) s += patternLength;
        currentStep = s;

        // Re-anchor Rotate to the song at the same moment.
        //
        // The drift is "the song step the pattern was armed to, plus the steps
        // taken since". A Rate change breaks that sum: it alters what a step is
        // WORTH, so the steps counted before the change no longer measure the
        // same distance as the ones after, and the turn slides -- 1/8 to 1/16
        // and back moved it from beat 16 to beat 14.
        //
        // Adjust the ANCHOR, not the counter. stepsElapsed is still the
        // free-running clock for the unsynced case, and resetting it here would
        // restart Rotate for anyone playing without a transport; shifting the
        // anchor by the same amount leaves that alone and makes the sum come
        // out right again.
        //
        // Length is safe either way and always was: it moves where the loop
        // ends, not how long a step lasts.
        songStepAtStart = static_cast<long long>(whole) + 1 - stepsElapsed;
        songStepKnown = true;
      }
      return;
    }
  }

  // Free-running, with no timeline to consult: keep the same fraction of the
  // way through the step, so it neither fires instantly nor stalls.
  const double frac = oldSamplesPerStep > 0.0
      ? std::min(1.0, sampleCounter / oldSamplesPerStep) : 0.0;
  sampleCounter = frac * samplesPerStep;
}

void Arpeggiator::updateGlobalParams(float r, int steps, float sh,
                                     bool rt, bool sync) {
  const float newRate = std::clamp(r, 0.015625f, 1.0f);
  const bool lengthChanged = (newRate != rate);
  const double oldSamplesPerStep = samplesPerStep;
  rate = newRate;                          // 1/64 .. 1/1
  patternLength = std::clamp(steps, 4, PATTERN_LENGTH_MAX);
  shuffle = std::clamp(sh, 0.0f, 1.0f);   // Swing 0..100%: up to half a step, as Shoal
  retrig = rt;
  syncToSongPos = sync;
  if (currentStep >= patternLength) currentStep = 0;
  computeSamplesPerStep();

  if (lengthChanged && hadNotes) rephaseToBeat(oldSamplesPerStep);
}

void Arpeggiator::setChanceSeed(int s) { chanceSeed = std::clamp(s, 0, 7); }

void Arpeggiator::updateDriftParams(int drift, int cycle) {
  waveDrift = std::clamp(drift, -1, 1);     // -1 back, 0 off, +1 forward
  waveCycle = std::clamp(cycle,  0, 4);     // index into DRIFT_CYCLES
}

void Arpeggiator::updateShiftParams(int high, int mid, int low, int anchor) {
  // Steps, later when positive.
  rowShift[2]  = std::clamp(high,   -16, 16);
  rowShift[1]  = std::clamp(mid,    -16, 16);
  rowShift[0]  = std::clamp(low,    -16, 16);
  anchorShift  = std::clamp(anchor, -16, 16);
}

// How much of a pattern passes between one step of the walk and the next.
// Below 1 the walk advances INSIDE a loop, so the front of the pattern sits at
// one rotation and the back at the next -- the two halves phase against each
// other instead of the whole moving as a body. That is a different effect from
// the whole-loop settings, and a deliberate one.
// No 3 loops (Brian, 2026-12-17): five even knob steps, 4 loops at the top.
const double Arpeggiator::DRIFT_CYCLES[5] = { 0.25, 0.5, 1.0, 2.0, 4.0 };

// Drift walks the wave through the pattern: every `cycle` loops the rotation
// takes one more step, forward or back. It accumulates rather than oscillating,
// so the phrase keeps travelling in the direction you set.
//
// It advances ONCE PER CYCLE, never inside a loop. Changing the rotation partway
// through would rotate each step by a different amount, which warps the pattern
// rather than moving it; holding it for whole loops moves the phrase as a body,
// which is what Rotate means and what a wave travelling looks like.
//
// The count resets with each new chord, because loopCount does -- press again
// and the walk starts from where you left the Rotate knob.
// A step that lands on or past the host's loop end sounds at the loop START.
//
// The host only tells us it looped in the block AFTER the wrap. When the wrap
// falls inside a block, the step on the loop start is played before that news
// arrives, and it was reckoned at the song step past the loop end -- one turn
// further on -- then put back a step later when the jump was seen. Two turns in
// a step, on every pass of the host loop. Using the loop region the host
// already reports moves the anchor before the step is played instead.
void Arpeggiator::wrapAtHostLoop() {
  if (!loopActive || !songStepKnown || !songPosValid) return;
  const double beatsPerStep = static_cast<double>(rate) * 4.0;
  if (beatsPerStep <= 0.0) return;
  // Only when the transport is inside the loop. Started past its end, a host
  // plays straight on, and so must we.
  if (songPosBeats < loopStart - 1e-6 || songPosBeats >= loopEnd) return;
  const long long here = songStepAtStart + stepsElapsed;
  const double beat = static_cast<double>(here) * beatsPerStep;
  if (beat < loopEnd - 1e-6) return;
  const double wrapped = loopStart + (beat - loopEnd);
  songStepAtStart = std::llround(wrapped / beatsPerStep) - stepsElapsed;
}

int Arpeggiator::driftOffset() const {
  if (waveDrift == 0) return 0;

  // Cycle counts LOOPS of the Length setting, in both products (Brian,
  // 2026-12-10: "1 loop" should be one pass of what you hear). It counted
  // passes of the 32-step grid, which at Length 16 turned every two loops.
  // Still counted in steps elapsed, not in loops, so the turn lands on a loop
  // boundary while Length holds still; moving Length re-reckons the walk.
  const int perStep = std::max(1,
      static_cast<int>(std::lround(DRIFT_CYCLES[waveCycle] * patternLength)));

  // Reckoned against the SONG when there is one, and only against steps
  // elapsed when there is not.
  //
  // stepsElapsed starts at zero when the chord starts, so on its own it
  // measures time since your fingers landed. But when Sync to Song is on the
  // PATTERN is aligned to the song -- armFirstStep sets currentStep from
  // songPosBeats -- and the two clocks then disagree by however far into the
  // bar you happened to play. Reported as "rotate was happening on the 3rd and
  // 7th beat not the 4th and 8th", and that is exactly what it was: the turn
  // sitting wherever the chord had been pressed, for ever after.
  //
  // Rotate says "every two grids". Two grids of what is only a question if the
  // answer is not the song.
  // The absolute song step of the step being played -- the line the pattern was
  // armed to, plus the steps taken since. NOT the transport read at the moment
  // the question is asked: that moves within a step, and it can sit before zero
  // during a count-in, which put the very first step one turn behind.
  if (songStepKnown) {
    const long long here = songStepAtStart + stepsElapsed;
    const long long q = (here >= 0) ? here / perStep
                                    : -((-here + perStep - 1) / perStep);
    return waveDrift * static_cast<int>(q);
  }
  return waveDrift * static_cast<int>(stepsElapsed / perStep);
}

void Arpeggiator::updateRandomParams(float len, float vel, float humanize,
                                     float octave, int range,
                                     bool rerollPerLoopIn, bool bothWays) {
  randLength   = std::clamp(len,      0.0f, 1.0f);
  randVelocity = std::clamp(vel,      0.0f, 1.0f);
  weylTiming   = std::clamp(humanize, 0.0f, 1.0f);
  randOctave   = std::clamp(octave,   0.0f, 1.0f);
  octaveRange  = std::clamp(range,    0,    2);
  rerollPerLoop = rerollPerLoopIn;
  spreadBothWays = bothWays;
}

} // namespace Arpeggio

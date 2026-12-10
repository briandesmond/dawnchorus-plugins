#include <cstdio>
#include "engine.h"
#include <cmath>
#include <algorithm>

namespace Shoal {

// Flam Timing's bottom, as a share of the lane step. parameters.cpp and
// the page read the knob as FLAM_MIN..50%; keep the three together.
constexpr double FLAM_MIN = 0.15;

namespace {

// Choose n of the k hits, spread EUCLIDEAN across the hits themselves, with the
// selection rotated once per loop by a Weyl walk.
//
// This is the shape every "how many of them" control in Shoal takes, and it is
// the one Sea Lab already uses for Mutes. Two properties matter, and a per-step
// coin has neither: within a pass the chosen hits are as evenly spread as they
// can be -- the three-gap theorem -- and from pass to pass the choice rotates
// to a RELATED arrangement rather than an unrelated one. So a lane at 50%
// Chance plays half its hits, evenly spaced, every single pass, and WHICH half
// moves musically instead of flickering.
//
// The threshold this replaced was low-discrepancy over TIME, which is even if
// you average a minute of it and clumpy if you listen to one bar.

// Mutes, Accent, Ghosts and Flam are percent knobs, 0..50% of the hits each
// can take (seabed::shareOf; Brian, 2026-12-10): Mutes, Accent and Flam of all
// the hits, Ghosts of those Accent left. Mutes only turns hits into rests: it
// never changes which hits are accents, ghosts or flams (Brian, 2026-12-10;
// counting those over the PLAYING hits made a mute re-rank them, so muting a
// ghost moved the ghost onto a plain hit).
using seabed::shareOf;

// A flam's grace note (first attack) plays at this share of the hit's velocity.
constexpr double FLAM_GRACE = 0.70;

} // namespace


void Engine::setSampleRate(double sr) {
  if (sr > 0) sampleRate = sr;
  // Reserved here, at activation on the main thread. It used to happen on the
  // first process() call -- an allocation on the audio thread, once per
  // instance, exactly when a project starts playing.
  if (pending.capacity() < 256) pending.reserve(256);
  reset();
}

void Engine::reset() {
  for (int i = 0; i < LANES; i++) st[i] = LaneState{};
  gridStep = -1; internalBeats = 0.0; uiStep = 0; uiLoop = 0;
}

void Engine::readParams(const double* v) {
  if (!v) return;
  auto iv = [&](uint32_t id) { return static_cast<int>(std::lround(v[id])); };

  // Swell's seven note values, 1/1 .. 1/64. Beats per step, a beat a quarter.
  static constexpr float BEATS_PER_STEP[7] = { 4.0f, 2.0f, 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f };
  const int r = std::clamp(iv(globalId(Global::RATE)), 0, 6);
  globalRate = BEATS_PER_STEP[r];
  const int d = std::clamp(iv(globalId(Global::DIVISION)), 0, 2);
  divisionF = (d == 0) ? 1.0f : (d == 1) ? (2.0f / 3.0f) : 1.5f;

  const int newLength = std::clamp(iv(globalId(Global::LENGTH)), 2, STEPS_MAX);   // two steps is the shortest sequence
  // Dragging the handle changes where every lane is IN its loop, so every lane
  // would find a new step index and fire -- a burst of drum hits under the
  // mouse. Resync silently instead: adopt the new indices without playing them.
  lengthChanged = (newLength != seqLength);
  seqLength = newLength;

  anySolo = false;
  for (int L = 0; L < LANES; L++)
    if (iv(laneParamId(L, LaneParam::SOLO)) != 0) { anySolo = true; break; }

  for (int L = 0; L < LANES; L++) {
    Lane& ln = lanes[L];
    ln.mute     = iv(laneParamId(L, LaneParam::MUTE)) != 0;
    ln.solo     = iv(laneParamId(L, LaneParam::SOLO)) != 0;
    ln.note     = static_cast<uint8_t>(std::clamp(iv(laneParamId(L, LaneParam::NOTE)), 0, 127));
    ln.hits     = std::clamp(iv(laneParamId(L, LaneParam::HITS)), 0, STEPS_MAX);
    ln.mutes    = std::clamp(iv(laneParamId(L, LaneParam::MUTES)), 0, seabed::SHARE_MAX);     // % of the hits
    ln.rotate   = std::clamp(iv(laneParamId(L, LaneParam::ROTATE)), -16, 16);
    ln.repeats  = std::clamp(iv(laneParamId(L, LaneParam::REPEATS)), 0, seabed::SHARE_MAX);   // % of all the hits
    ln.accent   = std::clamp(iv(laneParamId(L, LaneParam::ACCENT)), 0, seabed::SHARE_MAX);    // % of all the hits
    ln.rate     = SPEED_TIME[std::clamp(iv(laneParamId(L, LaneParam::SPEED)), 0, SPEED_COUNT - 1)];
    ln.velocity = static_cast<uint8_t>(std::clamp(iv(laneParamId(L, LaneParam::VELOCITY)), 1, 127));
    ln.randVel  = std::clamp(iv(laneParamId(L, LaneParam::RAND_VELOCITY)), 0, 100);
    ln.swing    = std::clamp(iv(laneParamId(L, LaneParam::SWING)), 0, 100);
    ln.humanize = std::clamp(iv(laneParamId(L, LaneParam::HUMANIZE)), 0, 100);
    ln.flamTime = std::clamp(iv(laneParamId(L, LaneParam::FLAM_TIME)), 0, 100);
    ln.ghosts   = std::clamp(iv(laneParamId(L, LaneParam::GHOSTS)), 0, seabed::SHARE_MAX);    // % of the hits Accent left
    drift[L]    = std::clamp(iv(laneParamId(L, LaneParam::DRIFT)), -1, 1);
    cycle[L]    = std::clamp(iv(laneParamId(L, LaneParam::CYCLE)),  0, 5);
  }
}

void Engine::closeLane(int lane, int32_t offset, std::vector<Note>& out) {
  LaneState& s = st[lane];
  if (s.noteId < 0) return;
  out.push_back(Note{ s.key, 0, s.noteId, 0, offset, false, static_cast<int8_t>(lane) });
  s.noteId = -1;
  s.remaining = 0.0;
}

void Engine::fireLaneStep(int lane, int32_t offset, double stepSamples,
                          std::vector<Note>& out) {
  Lane& ln = lanes[lane];
  LaneState& s = st[lane];
  // Solo wins over mute, which is what every mixer does: soloing a muted lane
  // is how you audition it without first remembering to unmute it.
  const bool audible = anySolo ? ln.solo : !ln.mute;
  if (!audible || ln.hits <= 0) return;

  const int LEN = seqLength;

  // Drift WALKS the figure, exactly as Swell's does: every `cycle` patterns the
  // rotation takes one more step, forward or back, and it accumulates. The
  // phrase keeps travelling in the direction you set rather than being thrown
  // somewhere unrelated each pass -- which is what a Weyl jump did here before,
  // and why it read as noise rather than as motion.
  //
  // Reckoned in STEPS against the full 32-step figure, never against Length:
  // dragging the handle must not change how far the walk has come.
  int rot = ln.rotate;
  // How many turns the figure has taken. Zero unless Motion is on. It moves
  // the figure and nothing else: the choosers below key on the hit, so its
  // accent, ghost and flam travel with it instead of being re-chosen per turn.
  long long turn = 0;
  if (drift[lane] != 0) {
    const int perStep = std::max(1, static_cast<int>(
        std::lround(DRIFT_CYCLES[cycle[lane]] * LEN)));   // a loop is Length steps, as in Swell (Brian, 2026-12-10)
    // Counted on the MAIN grid, not the lane's own steps, so every lane turns
    // together whatever its Speed. Counting lane steps made a x2 lane turn
    // twice as often as its neighbours, and a /2 lane half as often.
    const long long g = gridStep < 0 ? 0 : gridStep;
    turn = g / perStep;
    rot += drift[lane] * static_cast<int>(turn);
  }

  // The figure is ALWAYS over the full 32 steps, and Length TRUNCATES it.
  //
  // It used to be euclid(hits, LEN), which re-spread the whole figure every
  // time you moved the handle -- so shortening the sequence rearranged the
  // rhythm instead of shortening it, which is not what a length control means.
  // Swell's Steps already works this way: the pattern is fixed and Steps says
  // how much of it you hear.
  const uint32_t figure = seabed::euclid(ln.hits, STEPS_MAX);
  // Where we are IN THE LOOP, then which step of the 32-long figure that is.
  //
  // Both mods matter and they are different: the loop is LEN long, the figure
  // is always 32. Folding the figure index by LEN as well -- which is what this
  // used to do -- made the mapping from column to figure step depend on the
  // length, so dragging the handle SHIFTED every note instead of simply
  // playing fewer of them. Truncation means column c is figure step c, at any
  // length.
  const int inLoop = static_cast<int>(((s.step % LEN) + LEN) % LEN);
  const int pos = ((inLoop - rot) % STEPS_MAX + STEPS_MAX) % STEPS_MAX;
  if (!seabed::hit(figure, pos)) return;
  const int k = seabed::popcount32(figure);
  const int ord = seabed::hitsBefore(figure, pos);
  // Nested, like the choosers below: more Mutes only adds rests, never the
  // downbeat (seabed::nestedMuted, which Swell's Mutes uses too).
  const int nMute = shareOf(ln.mutes, k);
  auto muted = [&](int o) { return seabed::nestedMuted(nMute, k, o); };
  if (muted(ord)) return;

  // Accent, Ghosts and Flam all ask the same question -- how many of the k
  // hits, and which -- and are all answered by the shared nested queue
  // (seabed::nestedTake / nestedTakeBack). Each starts at a fixed hit, so the
  // whole thing is a pure function of the figure: the same bar renders
  // identically whether you played into it, dropped the playhead on it, or
  // bounced it offline, with no random state to save.

  // Dynamics and Flam belong to the HIT, not to the cell or the turn. ord is
  // the hit's rank in the figure, and the figure is what Rotate moves, so
  // choosing by ord alone lets an accented hit stay accented as it travels.
  // These used to be re-chosen with every turn of Motion, so the hits slid
  // along and their accents, ghosts and flams jumped to different hits.
  // Chosen over ALL k hits, never over the ones that play: a mute must only
  // silence its hit, not re-rank the rest (Brian, 2026-12-10).
  const int nAcc = shareOf(ln.accent, k);
  // Accent starts on the downbeat (Brian, 2026-12-10): 2 of 8 accents hits 1
  // and 5. Every lane does the same, so lanes accent together on the beat.
  auto accented = [&](int o) {
    return seabed::nestedTake(nAcc, k, o, 0, [](int) { return true; });
  };
  const bool hard = accented(ord);

  // Ghosts: a share of the hits Accent did not take, from its
  // own queue. So more Ghosts only adds ghosts, and more Accent only takes the
  // one hit it accents. At full, every hit left is a ghost.
  const int nGhost = shareOf(ln.ghosts, k - nAcc);
  // Ghosts read the queue backwards like Mutes, from the last hit, so a ghost
  // falls on the hit before an accent: 2 of 8 ghosts hits 8 and 4.
  const bool ghost = !hard && seabed::nestedTakeBack(nGhost, k, ord,
      [&](int x) { return !accented(x); });

  s.firePos = pos;
  s.fireSeq++;

  // Flam: a DOUBLE, never a burst.
  //
  // WHICH hits flam is the shared nested queue from the downbeat -- the same
  // chooser as Accent, so "3 of 8" means three evenly spread hits double.
  //
  // WHERE the second attack lands is the Timing knob, exactly: 15% to 50% of
  // the step. It was a centre that a Weyl walk spread +/-15%, so a flam at 50%
  // split off-centre and the readout lied (Brian, 2026-12-10).
  // Flam starts on the downbeat like Accent, so flams land on strong hits.
  const bool flam = seabed::nestedTake(shareOf(ln.repeats, k), k, ord, 0,
                                       [](int) { return true; });
  double split = 0.0;
  if (flam) {
    // Timing runs from the tightest audible flam to exactly half the step, and
    // never past it: past half, the second attack is nearer the NEXT step than
    // its own. The floor is in milliseconds, not step fractions -- 6% of a
    // 1/16 at 120 was 7ms, which the ear hears as one thick hit, not a flam.
    // A share of the STEP, 15% to 50%, whatever the tempo, so the readout is
    // the truth (Brian, 2026-12-10). It had an 18 ms floor, which read as "0%".
    // 15% is 18.75 ms at 120 BPM on a 1/16 lane.
    const double half  = 0.5 * stepSamples;
    const double floor = FLAM_MIN * stepSamples;
    const double t     = ln.flamTime / 100.0;
    split = std::clamp(floor + (half - floor) * t, floor, half) / stepSamples;
  }
  const int reps = flam ? 2 : 1;
#ifdef SHOAL_TRACE
  fprintf(stderr, "fire lane=%d step=%lld pos=%d k=%d ord=%d hits=%d repeats=%d ghosts=%d flam=%d split=%.3f\n",
          lane, s.step, pos, k, ord, ln.hits, ln.repeats, ln.ghosts, (int)flam, split);
#endif
  // A drum is a one-shot and the instrument owns the decay, so the gate is
  // short. A flam's first note is capped before its second, or a sustaining
  // patch renders the pair as one held note.
  const double gate = flam ? std::max(1.0, split * stepSamples * 0.9)
                           : std::max(1.0, stepSamples * 0.5);

  // Humanize moves the whole HIT late, both attacks of a flam together. It used
  // to move only the first, so a late enough first attack landed after the
  // second: the pair played backwards, and the second's note-off for the
  // first came before the first had started (found by the fuzz test).
  int32_t late = 0;
  if (ln.humanize > 0) {
    // Low-discrepancy jitter, never negative: a note may only ever be late,
    // because early would mean scheduling before the block it belongs to.
    const double h = weyl01(WEYL_B, weylIndex(
        static_cast<int>(Stream::HUMANIZE) * LANES + lane, s.step));
    late = static_cast<int32_t>(
        std::lround(h * (ln.humanize / 100.0) * stepSamples * 0.33));   // a third, as Swell
  }
  for (int r = 0; r < reps; r++) {
    const int32_t at = offset + late + (r == 0 ? 0 :
        static_cast<int32_t>(std::lround(split * stepSamples)));
    if (r == 0) retireLane(lane, at, out);
    if (r > 0 || s.noteId >= 0) closeLane(lane, at, out);

    // Accent first, then Random spreads around whatever that gave. Swell's
    // Random Velocity, brought over whole: evenly spread rather than hashed, so
    // the amount you dial is the range you actually hear used instead of a
    // range the draws happen to clump in. Keyed on the HIT (pos), not the
    // attack, so both halves of a flam share one velocity.
    int vel = hard  ? ln.velocity + 30
            : ghost ? std::max(1, static_cast<int>(std::lround(ln.velocity * 0.35)))
            :         ln.velocity;
    if (ln.randVel > 0) {
      const double w = weyl01(WEYL_A, weylIndex(
          static_cast<int>(Stream::RAND_VEL) * LANES + lane, pos)) * 2.0 - 1.0;
      vel += static_cast<int>(w * (ln.randVel / 100.0) * 45.0);
    }
    vel = std::clamp(vel, 1, 127);
    // A flam's first attack is the grace note: 70% of the hit's own velocity,
    // so it sits under the main hit whether that is plain, accented or a ghost
    // (Brian, 2026-12-10). The grid draws that half dimmer.
    if (flam && reps > 1 && r == 0) vel = std::max(1, static_cast<int>(std::lround(vel * FLAM_GRACE)));
    const uint8_t velOut = static_cast<uint8_t>(vel);
    s.key       = ln.note;
    s.noteId    = nextNoteId++;
    s.remaining = static_cast<double>(at - offset) + gate;   // from the attack, which may be late
    out.push_back(Note{ s.key, velOut, s.noteId, 0, at, true, static_cast<int8_t>(lane) });
  }
}

// A lane fires again before its last hit has played out: a flam's second
// attack or a humanized note still scheduled past this one (fast Speed, a
// Length or Speed change mid-step). Whatever of that hit lies AFTER the new
// attack must not happen: its note-offs come now, its note-ons never. A
// dropped note-on was the lane's note, so forget it, or the new attack would
// close a note that never started while the one sounding hung. Found by the
// fuzz test.
void Engine::retireLane(int lane, int32_t at, std::vector<Note>& out) {
  LaneState& s = st[lane];
  // Note-ons first: each one dropped never sounded, so its note-off (if one is
  // scheduled too) must go with it. A lane has at most a flam's worth.
  int32_t gone[8]; int nGone = 0;
  auto isGone = [&](int32_t id) {
    for (int g = 0; g < nGone; g++) if (gone[g] == id) return true;
    return false;
  };
  auto drop = [&](const Note& n) {
    if (n.noteId == s.noteId) { s.noteId = -1; s.remaining = 0.0; }
    if (nGone < 8) gone[nGone++] = n.noteId;
  };
  // Pending notes are already counted from the start of the NEXT block.
  auto later = [&](const Note& n, bool pend) {
    return n.lane == lane && n.sampleOffset + (pend ? curFrames : 0) > at;
  };
  for (size_t i = 0; i < out.size();)
    if (out[i].on && later(out[i], false)) { drop(out[i]); out[i] = out.back(); out.pop_back(); }
    else i++;
  for (size_t i = 0; i < pending.size();)
    if (pending[i].on && later(pending[i], true)) { drop(pending[i]); pending[i] = pending.back(); pending.pop_back(); }
    else i++;
  // Then the note-offs: with their note-on gone, gone too; else they come now.
  for (size_t i = 0; i < out.size();) {
    Note& n = out[i];
    if (n.on || n.lane != lane) { i++; continue; }
    if (isGone(n.noteId)) { out[i] = out.back(); out.pop_back(); continue; }
    if (n.sampleOffset > at) n.sampleOffset = at;
    i++;
  }
  for (size_t i = 0; i < pending.size();) {
    Note n = pending[i];
    if (n.on || n.lane != lane) { i++; continue; }
    if (!isGone(n.noteId)) { n.sampleOffset = at; out.push_back(n); }
    pending[i] = pending.back(); pending.pop_back();
  }
}

void Engine::allNotesOff(std::vector<Note>& out) {
  // Notes scheduled for a later block first. A pending note-off closes a note
  // that IS sounding (a flam's first attack, cut by its second): send it now.
  // A pending note-on never sounded: drop it, and forget it as the lane's
  // note, or closeLane would send an off for a note that never started while
  // the one actually sounding hung forever. The fuzz test found this: a
  // transport jump or stop just before a flam's second attack left a note on.
  for (const Note& n : pending) {
    if (n.on) {
      for (int L = 0; L < LANES; L++)
        if (st[L].noteId == n.noteId) { st[L].noteId = -1; st[L].remaining = 0.0; }
      continue;
    }
    bool started = true;                  // its note-on is not still waiting
    for (const Note& m : pending) if (m.on && m.noteId == n.noteId) started = false;
    if (started) { Note now = n; now.sampleOffset = 0; out.push_back(now); }
  }
  pending.clear();
  for (int L = 0; L < LANES; L++) closeLane(L, 0, out);
}

void Engine::process(uint32_t frames, double tempo, double songBeats,
                     bool haveBeats, std::vector<Note>& out, bool loop,
                     double loopStart, double loopEnd) {
  if (tempo <= 0.0) tempo = 120.0;
  curFrames = static_cast<int32_t>(frames);
  const double bps = tempo / 60.0 / sampleRate;         // beats per sample
  const double gridBeats = std::max(1e-6,
      static_cast<double>(globalRate) * static_cast<double>(divisionF));

  if (!haveBeats) songBeats = internalBeats;
  // A jump in the timeline -- RTZ, a relocate, a loop wrap -- makes every
  // scheduled note a note from somewhere else. Drop them and close what
  // sounds; the new position fires its own.
  if (haveLast && std::fabs(songBeats - lastBeats) > gridBeats)
    allNotesOff(out);          // drops what was scheduled, closes what sounds
  // Notes held from earlier blocks: emit the ones that fall in this block,
  // move the rest one block closer.
  for (size_t i = 0; i < pending.size();) {
    if (pending[i].sampleOffset < static_cast<int32_t>(frames)) {
      out.push_back(pending[i]); pending[i] = pending.back(); pending.pop_back();
    } else { pending[i].sampleOffset -= static_cast<int32_t>(frames); i++; }
  }
  const double b0 = songBeats;

  // The host's loop, followed INSIDE the block. A host may hand over a buffer
  // that runs across its loop end and only report the jump in the next one.
  // Reading the timeline straight on, the samples past the end were steps
  // after the loop -- a turn further on for Motion -- and the step on the
  // loop start fired twice: once past the end, again when the jump arrived.
  // The figure moved on and straight back, and the downbeat doubled. Wrapping
  // here puts those samples where the host will actually be.
  //
  // Only while the block starts inside the loop: started past its end, a host
  // plays straight on, and so does this.
  const double loopLen = loopEnd - loopStart;
  const bool wrapping = haveBeats && loop && loopLen > 1e-9 &&
                        b0 >= loopStart - 1e-9 && b0 < loopEnd;
  auto host = [&](double x) {
    return (wrapping && x >= loopEnd) ? x - loopLen : x;
  };

  // No Realign. It folded the timeline every N loops so lanes at unrelated
  // Rates came back together. Speed is /2, x1 or x2 now, so they meet every
  // two main loops on their own, and the fold only did harm: at one loop a /2
  // lane never reached the second half of its figure, and at any setting it
  // quietly restarted Motion's walk.
  for (uint32_t i = 0; i < frames; i++) {
    const double beats = host(b0 + i * bps);

    for (int L = 0; L < LANES; L++) {
      if (st[L].noteId >= 0) {
        st[L].remaining -= 1.0;
        if (st[L].remaining <= 0.0) closeLane(L, static_cast<int32_t>(i), out);
      }
    }

    const long long g = static_cast<long long>(std::floor(beats / gridBeats));
    if (g != gridStep) {
      gridStep = g;
      uiStep = static_cast<int>(((g % seqLength) + seqLength) % seqLength);
      uiLoop = static_cast<int>(g / seqLength);
    }

    for (int L = 0; L < LANES; L++) {
      LaneState& s = st[L];
      // Rate is a TIME multiplier, so it MULTIPLIES the step duration: x2 makes
      // the row take twice as long. It used to divide, which made "x2" mean
      // twice as many notes -- the opposite of what the label says.
      const double laneBeats = gridBeats * lanes[L].rate;
      // Swing pushes every other lane step later. Per lane, because a lane at
      // x2 has twice as many offbeats to swing.
      const double idxF = beats / laneBeats;
      long long idx = static_cast<long long>(std::floor(idxF));
      const double sw = lanes[L].swing / 100.0;
      if (sw > 0.0 && (idx & 1) == 1) {
        const double into = idxF - static_cast<double>(idx);
        if (into < sw * 0.5) idx -= 1;             // still in the long half
      }
      if (idx == s.lastIdx) continue;
      // A Length change moves every lane within its loop. Adopt the new index
      // without playing it, or dragging the handle machine-guns the kit.
      if (lengthChanged) { s.lastIdx = idx; continue; }
      s.lastIdx = idx;
      s.step = idx;
      const double stepSamples = std::max(1.0, laneBeats / bps);
      fireLaneStep(L, static_cast<int32_t>(i), stepSamples, out);
    }
  }

  if (!haveBeats) internalBeats = b0 + frames * bps;
  // Where the host will be next, so a wrap this block already followed does
  // not read as a jump and throw away the flams scheduled across it.
  lastBeats = host(b0 + frames * bps); haveLast = true;

  // Anything this block produced for a later block waits for it. Without this
  // the plugin clamped every late note to the block's last sample: a 40 ms
  // flam became a 10 ms one, and humanize never moved a note past the block.
  for (size_t i = 0; i < out.size();) {
    if (out[i].sampleOffset >= static_cast<int32_t>(frames)) {
      Note n = out[i]; n.sampleOffset -= static_cast<int32_t>(frames);
      if (pending.size() < pending.capacity()) pending.push_back(n);
      out[i] = out.back(); out.pop_back();
    } else i++;
  }
}

} // namespace Shoal

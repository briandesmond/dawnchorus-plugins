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
// A stream's fixed rotation of the shared queue (see seabed::nestedPlace):
// each control turns it by its own Weyl offset, so Accent, Ghosts and Flam
// do not all start on the same hit.
int streamRot(int k, double alpha, int stream) {
  return static_cast<int>(weyl01(alpha, weylIndex(stream, 0)) * k);
}

// Mutes, Accent, Ghosts and Flam are SHARES, 0..100% of the hits each can take
// (Brian, 2026-12-10): Mutes of the hits (full leaves one), Accent and Flam of
// the hits that play, Ghosts of those Accent left. So full travel always means
// all of it, and a lane's Ghosts at full ghosts every hit it can.
int shareOf(int pct, int n) {
  if (n <= 0 || pct <= 0) return 0;
  return std::clamp(static_cast<int>(std::lround(pct * n / 100.0)), 0, n);
}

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
    ln.mutes    = std::clamp(iv(laneParamId(L, LaneParam::MUTES)), 0, 100);     // % of the hits
    ln.rotate   = std::clamp(iv(laneParamId(L, LaneParam::ROTATE)), -16, 16);
    ln.repeats  = std::clamp(iv(laneParamId(L, LaneParam::REPEATS)), 0, 100);   // % of the hits that play
    ln.accent   = std::clamp(iv(laneParamId(L, LaneParam::ACCENT)), 0, 100);    // % of the hits that play
    ln.rate     = SPEED_TIME[std::clamp(iv(laneParamId(L, LaneParam::SPEED)), 0, SPEED_COUNT - 1)];
    ln.velocity = static_cast<uint8_t>(std::clamp(iv(laneParamId(L, LaneParam::VELOCITY)), 1, 127));
    ln.randVel  = std::clamp(iv(laneParamId(L, LaneParam::RAND_VELOCITY)), 0, 100);
    ln.swing    = std::clamp(iv(laneParamId(L, LaneParam::SWING)), 0, 100);
    ln.humanize = std::clamp(iv(laneParamId(L, LaneParam::HUMANIZE)), 0, 100);
    ln.flamTime = std::clamp(iv(laneParamId(L, LaneParam::FLAM_TIME)), 0, 100);
    ln.ghosts   = std::clamp(iv(laneParamId(L, LaneParam::GHOSTS)), 0, 100);    // % of the playing hits Accent left
    drift[L]    = std::clamp(iv(laneParamId(L, LaneParam::DRIFT)), -1, 1);
    cycle[L]    = std::clamp(iv(laneParamId(L, LaneParam::CYCLE)),  0, 5);
  }
}

void Engine::closeLane(int lane, int32_t offset, std::vector<Note>& out) {
  LaneState& s = st[lane];
  if (s.noteId < 0) return;
  out.push_back(Note{ s.key, 0, s.noteId, 0, offset, false });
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
  const int nMute = shareOf(ln.mutes, k - 1);
  auto muted = [&](int o) { return seabed::nestedMuted(nMute, k, o); };
  if (muted(ord)) return;
  const int playing = k - nMute;

  // Chance, Accent and Repeats all ask the same question -- how many of the k
  // hits, and which -- and are all answered by seabed::nestedTake. Each takes its own
  // Weyl stream so they rotate independently; Chance and Accent additionally
  // take different SLOPES, because two controls sharing one slope are rotations
  // of a single walk and rise and fall together audibly.
  //
  // Indexing by the loop, which is derived from the host's position, keeps the
  // whole thing a pure function of where you are in the song: the same bar
  // renders identically whether you played into it or dropped the playhead on
  // it, and identically again offline, with no random state to save.

  // Dynamics and Flam belong to the HIT, not to the cell or the turn. ord is
  // the hit's rank in the figure, and the figure is what Rotate moves, so
  // choosing by ord alone lets an accented hit stay accented as it travels.
  // These used to be re-chosen with every turn of Motion, so the hits slid
  // along and their accents, ghosts and flams jumped to different hits.
  const int nAcc = shareOf(ln.accent, playing);
  const int rotA = streamRot(k, WEYL_B, static_cast<int>(Stream::ACCENT) * LANES + lane);
  auto accented = [&](int o) {
    return seabed::nestedTake(nAcc, k, o, rotA, [&](int x) { return !muted(x); });
  };
  const bool hard = accented(ord);

  // Ghosts: a share of the hits that play and Accent did not take, from its
  // own queue. So more Ghosts only adds ghosts, and more Accent only takes the
  // one hit it accents. At full, every hit left is a ghost.
  const int nGhost = shareOf(ln.ghosts, playing - nAcc);
  const int rotG = streamRot(k, WEYL_A, static_cast<int>(Stream::GHOSTS) * LANES + lane);
  const bool ghost = !hard && seabed::nestedTake(nGhost, k, ord, rotG,
      [&](int x) { return !muted(x) && !accented(x); });

  s.firePos = pos;
  s.fireSeq++;

  // Flam: a DOUBLE, never a burst.
  //
  // WHICH hits flam is nested Euclid over the hits, rotated per loop by Weyl --
  // the same chooser as Mutes and Accent, so "3 of 8" means three evenly
  // spread hits become doubles, and which three walks from pass to pass.
  //
  // WHERE the second attack lands is the Timing knob, and it is a centre, not
  // a position: a Weyl walk on the step spreads each flam a little either side
  // of it, so no two flams in a bar are the same length. 0% is a tight grace
  // note at 6% of the step; 100% is a full half-step. It used to be a 2/3/4
  // burst with the count drawn at random, which is a roll, not a flam.
  const int rotF = streamRot(k, WEYL_A, static_cast<int>(Stream::REPEATS) * LANES + lane);
  const bool flam = seabed::nestedTake(shareOf(ln.repeats, playing), k, ord, rotF,
                                       [&](int x) { return !muted(x); });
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
    const double centre = floor + (half - floor) * t;
    const double w = weyl01(WEYL_B, weylIndex(
        static_cast<int>(Stream::FLAM_TIME) * LANES + lane, pos)) * 2.0 - 1.0;
    split = std::clamp(centre * (1.0 + 0.15 * w), floor, half) / stepSamples;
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

  for (int r = 0; r < reps; r++) {
    int32_t at = offset + (r == 0 ? 0 :
        static_cast<int32_t>(std::lround(split * stepSamples)));
    if (r == 0 && ln.humanize > 0) {
      // Low-discrepancy jitter, never negative: a note may only ever be late,
      // because early would mean scheduling before the block it belongs to.
      const double h = weyl01(WEYL_B, weylIndex(
          static_cast<int>(Stream::HUMANIZE) * LANES + lane, s.step));
      at += static_cast<int32_t>(
          std::lround(h * (ln.humanize / 100.0) * stepSamples * 0.33));   // a third, as Swell
    }
    if (r > 0 || s.noteId >= 0) closeLane(lane, at, out);

    // Accent first, then Random spreads around whatever that gave. Swell's
    // Random Velocity, brought over whole: evenly spread rather than hashed, so
    // the amount you dial is the range you actually hear used instead of a
    // range the draws happen to clump in.
    int vel = hard  ? ln.velocity + 30
            : ghost ? std::max(1, static_cast<int>(std::lround(ln.velocity * 0.35)))
            :         ln.velocity;
    if (ln.randVel > 0) {
      const double w = weyl01(WEYL_A, weylIndex(
          static_cast<int>(Stream::RAND_VEL) * LANES + lane, pos + r)) * 2.0 - 1.0;
      vel += static_cast<int>(w * (ln.randVel / 100.0) * 45.0);
    }
    const uint8_t velOut = static_cast<uint8_t>(std::clamp(vel, 1, 127));
    s.key       = ln.note;
    s.noteId    = nextNoteId++;
    s.remaining = static_cast<double>(at - offset) + gate;   // from the attack, which may be late
    out.push_back(Note{ s.key, velOut, s.noteId, 0, at, true });
  }
}

void Engine::allNotesOff(std::vector<Note>& out) {
  for (int L = 0; L < LANES; L++) closeLane(L, 0, out);
}

void Engine::process(uint32_t frames, double tempo, double songBeats,
                     bool haveBeats, std::vector<Note>& out, bool loop,
                     double loopStart, double loopEnd) {
  if (tempo <= 0.0) tempo = 120.0;
  const double bps = tempo / 60.0 / sampleRate;         // beats per sample
  const double gridBeats = std::max(1e-6,
      static_cast<double>(globalRate) * static_cast<double>(divisionF));

  if (!haveBeats) songBeats = internalBeats;
  // A jump in the timeline -- RTZ, a relocate, a loop wrap -- makes every
  // scheduled note a note from somewhere else. Drop them and close what
  // sounds; the new position fires its own.
  if (haveLast && std::fabs(songBeats - lastBeats) > gridBeats) {
    pending.clear();
    allNotesOff(out);
  }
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

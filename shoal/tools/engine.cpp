/* The engine, driven directly. What the smoke test cannot see: that a step
   reports itself as fired, that Length truncates rather than re-spreads, that
   mute and solo mean what a mixer means, and that returning to zero starts the
   sequence over. */
#include "engine.h"
#include "parameters.h"
#include <cstdio>
#include <vector>
#include <map>
#include <cmath>
#include <algorithm>
#include <string>
using namespace Shoal;

static int failures = 0;
static void check(bool ok, const char* what, const char* detail = "") {
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail);
  if (!ok) failures++;
}

static std::vector<double> defaults() {
  std::vector<double> v(ParameterManager::TOTAL_PARAMS);
  for (uint32_t i = 0; i < v.size(); i++) v[i] = ParameterManager::getInfo(i).defaultValue;
  return v;
}

/* Run `beats` worth of transport from `startBeat`, returning notes played. */
static int run(Engine& e, std::vector<double>& v, double startBeat, double beats,
               std::vector<Note>& out, int* perKey = nullptr) {
  const double sr = 48000.0, tempo = 120.0;
  const uint32_t block = 128;
  const double beatsPerBlock = tempo / 60.0 * block / sr;
  int ons = 0;
  for (double b = startBeat; b < startBeat + beats; b += beatsPerBlock) {
    e.readParams(v.data());
    out.clear();
    e.process(block, tempo, b, true, out);
    for (const Note& n : out) if (n.on) { ons++; if (perKey) perKey[n.key]++; }
  }
  return ons;
}

/* Mutes, Accent, Ghosts and Flam are shares (0..100%) of the hits each can
   take, since 2026-12-10. The checks below are written in counts; this is the
   share that gives c of `of`. */
static int share(int c, int of) { return of <= 0 ? 0 : (int)lround(100.0 * c / of); }

int main() {
  printf("\n  ENGINE\n");
  std::vector<Note> out;

  /* ---- a fired step reports itself, which is what lights the interface ---- */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    run(e, v, 0.0, 4.0, out);
    bool anyFired = false;
    for (int L = 0; L < LANES; L++) if (e.fireSeq(L) > 0) anyFired = true;
    check(anyFired, "a lane reports its fires, so the UI can light a step");
    check(e.firePos(0) >= 0, "and says WHICH figure step fired");
  }

  /* ---- Length truncates; it does not re-spread the figure ---------------- */
  {
    Engine a, b; a.setSampleRate(48000); b.setSampleRate(48000);
    auto v32 = defaults(), v16 = defaults();
    v16[globalId(Global::LENGTH)] = 16;
    int k32[128] = {0}, k16[128] = {0};
    run(a, v32, 0.0, 8.0, out, k32);       /* 8 beats = one 32-step bar at 1/16 */
    run(b, v16, 0.0, 8.0, out, k16);
    char d[64];
    snprintf(d, sizeof d, "kick %d at 32, %d at 16", k32[36], k16[36]);
    /* Kick is E(8,32): steps 0,4,8,...  Half the sequence holds half of them,
       and playing 8 beats of a 16-step loop plays it twice -- so the count is
       unchanged while the FIGURE is half as long. Re-spreading would change
       neither count nor shape and this test would not catch it, so compare the
       fired positions instead. */
    check(k32[36] > 0 && k16[36] > 0, "both lengths still play", d);
    check(b.firePos(0) < 16, "a shortened sequence never reaches a step past its end");
  }

  /* ---- Length truncates: the SAME steps fire, there are just fewer ------- */
  {
    /* Collect which figure positions the kick fires at, at two lengths. The
       shorter run's set must be a PREFIX of the longer one's -- that is what
       "truncate" means, and it is exactly what folding the figure index by
       LEN broke: every note moved instead. */
    auto firedPositions = [&](int len) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[globalId(Global::LENGTH)] = len;
      std::vector<bool> seen(32, false);
      const double sr = 48000.0, tempo = 120.0;
      const double bpb = tempo / 60.0 * 128 / sr;
      for (double b = 0; b < 8.0; b += bpb) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, b, true, out);
        for (const Note& n : out)
          if (n.on && n.key == 36 && e.firePos(0) >= 0) seen[e.firePos(0)] = true;
      }
      return seen;
    };
    const auto full = firedPositions(32);
    const auto half = firedPositions(16);
    bool prefix = true;
    for (int i = 0; i < 16; i++) if (half[i] != full[i]) prefix = false;
    bool nothingPast = true;
    for (int i = 16; i < 32; i++) if (half[i]) nothingPast = false;
    check(prefix, "halving Length keeps the same steps in the first half");
    check(nothingPast, "and fires nothing past the new end");
  }

  /* ---- mute and solo ------------------------------------------------------ */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::MUTE)] = 1;
    int keys[128] = {0};
    run(e, v, 0.0, 8.0, out, keys);
    check(keys[36] == 0, "a muted lane is silent");
    check(keys[37] > 0,  "and mutes only itself");
  }
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(1, LaneParam::SOLO)] = 1;
    int keys[128] = {0};
    run(e, v, 0.0, 8.0, out, keys);
    check(keys[37] > 0, "a soloed lane plays");
    check(keys[36] == 0 && keys[42] == 0, "and silences every lane that is not soloed");
  }
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::MUTE)] = 1;
    v[laneParamId(0, LaneParam::SOLO)] = 1;
    int keys[128] = {0};
    run(e, v, 0.0, 8.0, out, keys);
    check(keys[36] > 0, "solo beats mute, so a muted lane can be auditioned");
  }

  /* ---- the sequence begins ON step one ----------------------------------- */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    out.clear();
    e.readParams(v.data());
    e.process(128, 120.0, 0.0, true, out);      /* the very first block */
    int firstKick = -1;
    for (const Note& n : out) if (n.on && n.key == 36) { firstKick = n.sampleOffset; break; }
    char d[64]; snprintf(d, sizeof d, "offset %d, figure step %d", firstKick, e.firePos(0));
    check(firstKick == 0, "the kick lands on sample 0 of the first block", d);
    check(e.firePos(0) == 0, "and it is step one of the figure, not some step in");
  }

  /* ---- return to zero ----------------------------------------------------- */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    int first[128] = {0}, second[128] = {0};
    run(e, v, 0.0, 4.0, out, first);
    run(e, v, 24.0, 4.0, out, nullptr);      /* wander off down the timeline */
    run(e, v, 0.0, 4.0, out, second);        /* RTZ and play again */
    bool same = true;
    for (int k = 0; k < 128; k++) if (first[k] != second[k]) same = false;
    check(same, "the same bar renders identically after a jump away and back");
  }

  /* ---- Rotate slides the figure ------------------------------------------ */
  {
    /* Reported broken three times. The page moves the notes when the parameter
       changes, so if the engine does not, the interface is drawing a pattern
       the plugin does not play. */
    /* WHEN they fire, not which figure step they are. firePos() reports the
       index into the 32-step figure, which rotation leaves alone by
       construction -- measuring that says "Rotate does nothing" however well it
       works. What moves is the TIME, so measure the time. */
    auto firedAt = [&](int rot) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::ROTATE)] = rot;
      std::vector<long> when;
      const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
      const int blocks = static_cast<int>(std::lround(8.0 / bpb));
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, i * bpb, true, out);
        for (const Note& n : out)
          if (n.on && n.key == 36) when.push_back((long)i * 128 + n.sampleOffset);
      }
      return when;
    };
    const auto at0 = firedAt(0), at3 = firedAt(3);
    char d[96];
    snprintf(d, sizeof d, "rot 0 first hit @%ld, rot 3 first hit @%ld",
             at0.empty() ? -1 : at0[0], at3.empty() ? -1 : at3[0]);
    check(!at0.empty() && at0.size() == at3.size(),
          "Rotate keeps the same number of hits", d);
    check(at0 != at3, "and moves them: the engine honours Rotate");
  }

  /* ---- Motion: Rotate walks one step per Cycle -------------------------- */
  {
    /* Reported "not working" twice. Fwd at Cycle "1 loop" must move the kick's
       first hit later by exactly one step each loop. Measured by TIME, not by
       figure index -- rotation leaves the figure index alone by construction. */
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::DRIFT)] = 1;      /* Fwd */
    v[laneParamId(0, LaneParam::CYCLE)] = 2;      /* "1 loop" = Length steps (32 here) */
    const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
    const int blocks = static_cast<int>(std::lround(8.0 / bpb));
    long first[3] = {-1, -1, -1};
    for (int loop = 0; loop < 3; loop++)
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, (loop * blocks + i) * bpb, true, out);
        for (const Note& n : out)
          if (n.on && n.key == 36 && first[loop] < 0) first[loop] = (long)i * 128 + n.sampleOffset;
      }
    const long step = 6000;                        /* one sixteenth at 120bpm, 48k */
    char d[96]; snprintf(d, sizeof d, "first hits at %ld, %ld, %ld", first[0], first[1], first[2]);
    check(first[1] - first[0] == step && first[2] - first[1] == step,
          "Motion Fwd moves the figure one step later each loop", d);
  }
  /* ---- and a loop is Length steps (Brian, 2026-12-10) ------------------- */
  {
    /* At Length 16, Cycle "1 loop" turns every 16 steps, not every 32. */
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[globalId(Global::LENGTH)] = 16;
    v[laneParamId(0, LaneParam::DRIFT)] = 1;
    v[laneParamId(0, LaneParam::CYCLE)] = 2;
    const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
    const int blocks = static_cast<int>(std::lround(4.0 / bpb));   /* 16 steps */
    long first[4] = {-1, -1, -1, -1};
    for (int loop = 0; loop < 4; loop++)
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, (loop * blocks + i) * bpb, true, out);
        for (const Note& n : out)
          if (n.on && n.key == 36 && first[loop] < 0) first[loop] = (long)i * 128 + n.sampleOffset;
      }
    /* Loops 1..3: loop 0 starts the transport, and Length 32 is checked above. */
    char d[96]; snprintf(d, sizeof d, "first hits at %ld, %ld, %ld", first[1], first[2], first[3]);
    check(first[2] - first[1] == 6000 && first[3] - first[2] == 6000,
          "at Length 16, Cycle 1 loop turns every 16 steps", d);
  }


  /* ---- Flam: a double, nested from the downbeat, split exactly at Timing -- */
  {
    auto flamsFor = [&](int count, int timing, std::vector<long>& gaps) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::REPEATS)]   = share(count, 8);
      v[laneParamId(0, LaneParam::FLAM_TIME)] = timing;
      const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
      const int blocks = static_cast<int>(std::lround(8.0 / bpb));
      std::vector<long> ons;
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, i * bpb, true, out);
        for (const Note& n : out) if (n.on && n.key == 36) {
          const long at = (long)i * 128 + n.sampleOffset;
          // A flam's grace plays ahead of its step, so the next loop's
          // downbeat grace falls inside this window: count by nearest step.
          if (std::lround(at / 6000.0) < 32) ons.push_back(at);
        }
      }
      gaps.clear();
      for (size_t i = 1; i < ons.size(); i++)
        if (ons[i] - ons[i-1] < 9000) gaps.push_back(ons[i] - ons[i-1]);   /* < 75% of a step: a flam (its cap is half) */
      return (int)ons.size();
    };
    std::vector<long> g;
    const int plain = flamsFor(0, 50, g);
    const int withFlam = flamsFor(3, 50, g);
    char d[96];
    snprintf(d, sizeof d, "%d hits alone, %d with 3 flams, %d doubles", plain, withFlam, (int)g.size());
    check(withFlam == plain + 3 && (int)g.size() == 3,
          "Flam 3 of 8 adds exactly three second attacks, never a burst", d);
    /* Timing is exact (Brian, 2026-12-10: at 50% some flams split
       off-centre): every flam at a setting has the same gap. */
    std::vector<long> mid;
    flamsFor(4, 50, mid);
    bool same = !mid.empty();
    for (long x : mid) same = same && std::labs(x - mid[0]) <= 1;
    snprintf(d, sizeof d, "%d flams, gaps %ld..%ld (want 1950: 32.5%% of 6000)", (int)mid.size(),
             mid.empty() ? 0 : *std::min_element(mid.begin(), mid.end()),
             mid.empty() ? 0 : *std::max_element(mid.begin(), mid.end()));
    check(same && std::labs(mid[0] - 1950) <= 1, "every flam splits exactly where Timing says", d);
    /* Both halves of a flam are one hit, with Random up and on plain,
       accented and ghosted hits alike: the first attack is the grace note at
       70% of the hit's velocity, the second is the hit (Brian, 2026-12-10). */
    for (int dyn = 0; dyn < 2; dyn++) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::REPEATS)] = 50;
      v[laneParamId(0, LaneParam::RAND_VELOCITY)] = 100;
      if (dyn) { v[laneParamId(0, LaneParam::ACCENT)] = 25; v[laneParamId(0, LaneParam::GHOSTS)] = 50; }
      const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
      const int blocks = static_cast<int>(std::lround(8.0 / bpb));
      std::vector<std::pair<long,int>> ons;
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, i * bpb, true, out);
        for (const Note& n : out) if (n.on && n.key == 36) ons.push_back({(long)i * 128 + n.sampleOffset, n.velocity});
      }
      int pairs = 0, differ = 0;
      for (size_t i = 1; i < ons.size(); i++)
        if (ons[i].first - ons[i-1].first < 4000) {
          pairs++;
          if (ons[i-1].second != std::max(1, (int)std::lround(ons[i].second * 0.70))) differ++;
        }
      // The main hit lands ON its step and the grace just ahead of it (Brian,
      // 2026-12-10), except a flam with no step before it (first after play),
      // which plays the grace on the beat instead. Flam starts on hit 2
      // (2026-12-15), so the first flam has a step before it.
      int onBeat = 0, offBeat = 0;
      for (size_t i = 1; i < ons.size(); i++)
        if (ons[i].first - ons[i-1].first < 4000 && ons[i-1].first > 0)
          // Within a sample: a step boundary computed from beats can round
          // one sample late (120001), which no one hears.
          (std::min(ons[i].first % 6000, 6000 - ons[i].first % 6000) <= 1 ? onBeat : offBeat)++;
      if (dyn == 0) {
        char t[96]; snprintf(t, sizeof t, "%d main hits on the beat, %d off it", onBeat, offBeat);
        check(onBeat >= 1 && offBeat == 0, "a flam's main hit lands on the beat, its grace just ahead", t);
      }
      snprintf(d, sizeof d, "%d flams, %d with the wrong grace", pairs, differ);
      check(pairs >= 2 && differ == 0, dyn ? "and on accented and ghosted flams too"
                                           : "a flam's first attack is the grace note, 70% of the hit", d);
    }
    std::vector<long> tight, wide;
    flamsFor(3, 0, tight); flamsFor(3, 100, wide);
    long tAvg = 0, wAvg = 0;
    for (long x : tight) tAvg += x; for (long x : wide) wAvg += x;
    snprintf(d, sizeof d, "avg gap %ld @0%% vs %ld @100%%",
             tight.empty() ? 0 : tAvg / (long)tight.size(), wide.empty() ? 0 : wAvg / (long)wide.size());
    check(!tight.empty() && !wide.empty() && wAvg / (long)wide.size() > 2.5 * (tAvg / (long)tight.size()),
          "Timing moves the second attack: 100% is far later than 0%", d);
    /* Bounds: 1/16 at 120 is 6000 samples a step at 48k. Half is 3000; the
       floor is 15% of the step, 900 samples (Brian, 2026-12-10: a fixed share
       of the step, not 18 ms). A flam past half the step belongs to the next
       step; one much tighter is one thick hit, not two. */
    long tMin = 1L << 30, wMax = 0;
    for (long x : tight) tMin = std::min(tMin, x);
    for (long x : wide)  wMax = std::max(wMax, x);
    snprintf(d, sizeof d, "min gap %ld @0%% (floor 900), max gap %ld @100%% (half 3000)", tMin, wMax);
    check(!tight.empty() && tMin >= 899, "the tightest flam is 15% of the step apart", d);
    check(!wide.empty() && wMax <= 3000, "and Timing never passes half the step", d);
  }

  /* ---- Ghosts: chosen hits play soft, as Accent's chosen hits play loud --- */
  {
    auto play = [&](int ghosts, int accent, std::vector<Note>& ons) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::GHOSTS)] = share(ghosts, 8 - accent);
      v[laneParamId(0, LaneParam::ACCENT)] = share(accent, 8);
      const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
      const int blocks = static_cast<int>(std::lround(16.0 / bpb));  /* 16 beats: two 32-step loops */
      ons.clear();
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, i * bpb, true, out);
        for (const Note& n : out) if (n.on && n.key == 36) { Note m = n; m.sampleOffset += i * 128; ons.push_back(m); }
      }
    };
    std::vector<Note> plain, ghosted, both;
    play(0, 0, plain); play(4, 0, ghosted); play(2, 3, both);
    int soft = 0, loud = 0;
    for (const Note& n : ghosted) (n.velocity < 60 ? soft : loud)++;
    char d[96];
    snprintf(d, sizeof d, "%d hits alone; with Ghosts 4: %d plain + %d soft", (int)plain.size(), loud, soft);
    check((int)ghosted.size() == (int)plain.size() && soft == 8, "Ghosts 4 of 8 turns four hits a loop soft and adds none", d);
    bool sameTimes = ghosted.size() == plain.size();
    for (size_t i = 0; sameTimes && i < plain.size(); i++) sameTimes = ghosted[i].sampleOffset == plain[i].sampleOffset;
    check(sameTimes, "and every note stays exactly where the hit was");
    bool relative = true;
    for (const Note& n : ghosted) if (n.velocity < 60 && (n.velocity < 30 || n.velocity > 40)) relative = false;
    check(relative, "and a ghost is 35% of the lane's Velocity (100 -> 35)");
    int acc = 0, gh = 0, mid = 0;
    for (const Note& n : both) (n.velocity > 110 ? acc : (n.velocity < 60 ? gh : mid))++;
    snprintf(d, sizeof d, "Accent 3 + Ghosts 2 of 8, two loops: %d loud, %d soft, %d plain", acc, gh, mid);
    check(acc == 6 && gh == 4 && mid == 6, "Accent and Ghosts never take the same hit: 3 loud, 2 soft, 3 plain a loop", d);
    /* Ghosts tops out at 50% of the hits Accent left (Brian, 2026-12-10). */
    std::vector<Note> full;
    play(5, 3, full);
    acc = gh = mid = 0;
    for (const Note& n : full) (n.velocity > 110 ? acc : (n.velocity < 60 ? gh : mid))++;
    snprintf(d, sizeof d, "Accent 3 of 8, Ghosts full, two loops: %d loud, %d soft, %d plain", acc, gh, mid);
    check(acc == 6 && gh == 6 && mid == 4, "full Ghosts (50%) ghosts half of what Accent left, rounded up", d);
  }

  /* ---- Mutes only rests: it never re-ranks accents, ghosts or flams ------
     Brian, 2026-12-10: turning Mutes up turned a plain hit into a ghost,
     because Accent, Ghosts and Flam were shares of the PLAYING hits, so every
     mute moved them. Now every hit that still plays keeps its exact velocity
     and its flam, at every Mutes setting. His lane: 14 hits, Accent 22%,
     Ghosts 32%, plus Flam 25%. */
  {
    auto loop = [&](int hits, int mutes, std::map<long, int>& ons) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::HITS)] = hits;
      v[laneParamId(0, LaneParam::MUTES)] = mutes;
      v[laneParamId(0, LaneParam::ACCENT)] = 22;
      v[laneParamId(0, LaneParam::GHOSTS)] = 32;
      v[laneParamId(0, LaneParam::REPEATS)] = 25;
      const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
      const int blocks = static_cast<int>(std::lround(8.0 / bpb));  /* one 32-step loop */
      ons.clear();
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, i * bpb, true, out);
        for (const Note& n : out) if (n.on && n.key == 36) ons[n.sampleOffset + i * 128L] = n.velocity;
      }
    };
    int bad = 0, tried = 0; char d[128] = "every hit kept";
    for (int hits : {5, 8, 14, 21, 32}) {
      std::map<long, int> base, now;
      loop(hits, 0, base);
      for (int m = 1; m <= seabed::SHARE_MAX; m++) {
        loop(hits, m, now); tried++;
        bool ok = now.size() <= base.size();
        for (auto& [t, vel] : now) {
          auto it = base.find(t);
          if (it == base.end() || it->second != vel) ok = false;
        }
        if (!ok && !bad++)
          snprintf(d, sizeof d, "%d hits, Mutes %d%%: a playing hit changed", hits, m);
      }
    }
    check(bad == 0, "Mutes only silences hits: the rest keep accent, ghost and flam", d);
  }

  /* ---- A host loop wrap does not play a flam's grace twice --------------
     Brian, 2026-12-10: with the DAW looping, the downbeat flam played THREE
     attacks every pass after the first. The grace went early, at the end of
     the loop; the host then jumped back, which dropped the "grace played"
     note, so the loop start played a fallback grace as well. And a loop
     shorter than the pattern played the grace of the step PAST its end,
     which never comes. Each wrap must sound exactly like the loop's start
     on the first pass: the same attacks, no more. Loops of two patterns, of
     one bar, one starting mid-pattern, and one ending off the step grid
     (its wrap falls inside a block; the others at a block boundary). A host
     that does not report its loop can only be followed after the jump: the
     grace at the end still sounds, and the hit it lands on is its main. */
  {
    struct HostLoop { double start, end; const char* name; };
    const HostLoop loops[] = { { 0.0, 16.0, "two patterns" }, { 0.0, 4.0, "one bar" },
                               { 2.0, 6.0, "mid-pattern" }, { 0.0, 4.1, "off the grid" } };
    for (int known = 1; known >= 0; known--) {
      int bad = 0; char d[128] = "every wrap sounds like the first pass";
      for (const HostLoop& hl : loops) {
        if (!known && hl.start != 0.0) continue;   // no way to know where it goes
        Engine e; e.setSampleRate(48000);
        auto v = defaults();
        v[laneParamId(0, LaneParam::HITS)] = 16;
        v[laneParamId(0, LaneParam::REPEATS)] = 20;
        v[laneParamId(0, LaneParam::FLAM_TIME)] = 40;
        const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
        const double len = hl.end - hl.start;
        const long passBlocks = std::lround(len / bpb) + 1;
        std::vector<long> ons;      // in beats-from-start * samples, unwrapped
        double beat = hl.start; long t = 0;
        for (long i = 0; i < passBlocks * 5; i++) {
          e.readParams(v.data()); out.clear();
          e.process(128, tempo, beat, true, out, known == 1, hl.start, hl.end);
          for (const Note& n : out) if (n.on && n.key == 36) ons.push_back(t + n.sampleOffset);
          t += 128;
          // Whole samples, so the wrap lands exactly on the loop start.
          const long lenS = std::lround(len * 48000.0 * 60.0 / tempo);
          beat = hl.start + static_cast<double>(((i + 1) * 128) % lenS) * tempo / 60.0 / 48000.0;
        }
        const double passSamples = len * 48000.0 * 60.0 / tempo;
        int first = 0;
        for (long x : ons) if (x < 3000) first++;
        for (int L = 1; L < 4; L++) {
          const double w = L * passSamples;
          int c = 0;
          for (long x : ons) if (x >= w - 2000 && x < w + 3000) c++;
          if (c != first && !bad++)
            snprintf(d, sizeof d, "%s, wrap %d: %d attacks, first pass %d", hl.name, L, c, first);
        }
      }
      check(bad == 0, known ? "a host loop wrap plays a flam's grace once, for the step it goes to"
                            : "and with a host that does not report its loop", d);
    }
  }

  /* ---- An older state's counts become the shares that give them --------- */
  {
    std::vector<double> v(ParameterManager::TOTAL_PARAMS, 0.0);
    v[laneParamId(0, LaneParam::HITS)] = 8;   v[laneParamId(0, LaneParam::MUTES)] = 2;
    v[laneParamId(0, LaneParam::ACCENT)] = 3; v[laneParamId(0, LaneParam::GHOSTS)] = 2;
    v[laneParamId(0, LaneParam::REPEATS)] = 3;
    v[laneParamId(1, LaneParam::HITS)] = 8;   v[laneParamId(1, LaneParam::REPEATS)] = 6;
    ParameterManager::sharesFromCounts(v.data());
    auto back = [](double pct, int n) { return seabed::shareOf((int)lround(pct), n); };
    const int over = back(v[laneParamId(1, LaneParam::REPEATS)], 8);
    // Accent and Flam are shares of all 8 hits, Ghosts of what Accent left.
    const int m = back(v[laneParamId(0, LaneParam::MUTES)], 8);
    const int a = back(v[laneParamId(0, LaneParam::ACCENT)], 8);
    const int g = back(v[laneParamId(0, LaneParam::GHOSTS)], 8 - a);
    const int f = back(v[laneParamId(0, LaneParam::REPEATS)], 8);
    char d[96]; snprintf(d, sizeof d, "8 hits: mutes %d, accent %d, ghosts %d, flam %d (want 2 3 2 3)", m, a, g, f);
    check(m == 2 && a == 3 && g == 2 && f == 3, "an older state's counts load as the same counts", d);
    snprintf(d, sizeof d, "flam 6 of 8 loads as %d", over);
    check(over == 4, "and a count past half loads as half", d);
  }

  /* ---- Mutes rest evenly, counted from the last hit (Brian, 2026-12-10) ---- */
  /* Both products share seabed::nestedMuted. A count that divides the hits
     gives the even Euclidean rests; the downbeat always plays. */
  {
    struct { int k, m; const char* want; } even[] = {
      { 16, 1, "xxxxxxxxxxxxxxx." }, { 16, 2, "xxxxxxx.xxxxxxx." },
      { 16, 4, "xxx.xxx.xxx.xxx." }, { 16, 8, "x.x.x.x.x.x.x.x." },
      { 16, 12, "x...x...x...x..." }, { 16, 14, "x.......x......." },
      { 8, 2, "xxx.xxx." }, { 8, 6, "x...x..." }, { 8, 4, "x.x.x.x." }, { 12, 4, "xx.xx.xx.xx." } };
    for (auto& c : even) {
      char got[33];
      for (int o = 0; o < c.k; o++) got[o] = seabed::nestedMuted(c.m, c.k, o) ? '.' : 'x';
      got[c.k] = 0;
      char what[64], d[96];
      snprintf(what, sizeof what, "Mutes %d of %d rests evenly", c.m, c.k);
      snprintf(d, sizeof d, "%s (want %s)", got, c.want);
      check(std::string(got) == c.want, what, d);
    }
    bool downbeat = true;
    for (int k = 2; k <= 32; k++) for (int m = 0; m < k; m++) downbeat &= !seabed::nestedMuted(m, k, 0);
    check(downbeat, "Mutes never rests the downbeat", "k 2..32, every count");
    /* Accent and Flam start on the downbeat; Ghosts read backwards like Mutes. */
    auto pat = [](int n, int k, bool back) {
      std::string p;
      for (int o = 0; o < k; o++) {
        auto all = [](int) { return true; };
        p += (back ? seabed::nestedTakeBack(n, k, o, all) : seabed::nestedTake(n, k, o, 0, all)) ? 'X' : '.';
      }
      return p;
    };
    check(pat(2, 8, false) == "X...X..." && pat(4, 16, false) == "X...X...X...X...",
          "Accent and Flam start on the downbeat", (pat(2, 8, false) + " " + pat(4, 16, false)).c_str());
    check(pat(2, 8, true) == "...X...X" && pat(4, 16, true) == "...X...X...X...X",
          "Ghosts start from the last hit, before the accents", (pat(2, 8, true) + " " + pat(4, 16, true)).c_str());
  }

  /* ---- Nested: a count turned up only ADDS (Brian, 2026-12-10) ----------- */
  /* Mutes, Accent, Ghosts and Flam each choose n of the hits from a fixed
     queue, so at n+1 every hit chosen at n is still chosen. They were
     Euclid(n, k), which re-spread the set at every n and moved hits you had. */
  {
    /* One loop of lane 0 at 16 hits: per figure step, the attacks and the
       loudest velocity there (0 = silent). */
    auto loop = [&](LaneParam which, int n, int accent, int* att, int* vel) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::HITS)] = 16;
      v[laneParamId(0, LaneParam::ACCENT)] = share(accent, 16);
      v[laneParamId(0, which)] = n * 8;            /* 8%, 16% ... 96% */
      const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
      const int blocks = static_cast<int>(std::lround(8.0 / bpb));   /* one 32-step loop */
      for (int i = 0; i < 32; i++) att[i] = vel[i] = 0;
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, i * bpb, true, out);
        for (const Note& nn : out)
          if (nn.on && nn.key == 36 && e.firePos(0) >= 0) {
            att[e.firePos(0)]++; vel[e.firePos(0)] = std::max(vel[e.firePos(0)], (int)nn.velocity);
          }
      }
    };
    struct { LaneParam p; int accent; const char* name; } cases[] = {
      { LaneParam::MUTES, 0, "Mutes" }, { LaneParam::ACCENT, 0, "Accent" },
      { LaneParam::GHOSTS, 3, "Ghosts (with Accent 3)" }, { LaneParam::REPEATS, 0, "Flam" } };
    for (auto& c : cases) {
      int moved = 0, worst = -1;
      int pa[32], pv[32], a[32], vv[32];
      loop(c.p, 0, c.accent, pa, pv);
      for (int n = 1; n <= 12; n++) {
        loop(c.p, n, c.accent, a, vv);
        for (int i = 0; i < 32; i++) {
          bool was, is;
          if (c.p == LaneParam::MUTES)        { was = pa[i] == 0; is = a[i] == 0; }
          else if (c.p == LaneParam::ACCENT)  { was = pv[i] > 110; is = vv[i] > 110; }
          else if (c.p == LaneParam::GHOSTS)  { was = pa[i] && pv[i] < 60; is = a[i] && vv[i] < 60; }
          else                                { was = pa[i] > 1; is = a[i] > 1; }
          if (was && !is) { moved++; worst = n; break; }
        }
        for (int i = 0; i < 32; i++) { pa[i] = a[i]; pv[i] = vv[i]; }
      }
      char d[64]; snprintf(d, sizeof d, "%d of 12 steps of 8%% moved one (last at %d)", moved, worst);
      char what[96]; snprintf(what, sizeof what, "more %s keeps every hit it already had", c.name);
      check(moved == 0, what, d);
    }
  }

  /* ---- with Motion off, a pass is the pass before it ---------------------- */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::HITS)]      = 10;
    v[laneParamId(0, LaneParam::ACCENT)]    = share(3, 10);
    v[laneParamId(0, LaneParam::GHOSTS)]    = share(4, 7);
    v[laneParamId(0, LaneParam::REPEATS)]   = share(2, 10);
    v[laneParamId(0, LaneParam::SOLO)]      = 1;
    v[laneParamId(0, LaneParam::DRIFT)]     = 0;      /* Motion off */
    const double tempo = 120.0, bpb = tempo / 60.0 * 128 / 48000.0;
    const double loopSamples = 48000.0 * 60.0 / tempo / 4.0 * 32.0;   /* 32 steps at 1/16 */
    const int blocks = static_cast<int>(std::lround(24.0 / bpb));     /* three loops */
    std::vector<std::pair<long, int>> pass[3];
    for (int i = 0; i < blocks; i++) {
      e.readParams(v.data()); out.clear();
      e.process(128, tempo, i * bpb, true, out);
      for (const Note& n : out) {
        if (!n.on || n.key != 36) continue;
        const long at = (long)i * 128 + n.sampleOffset;
        /* Nearest step: a flam's grace plays just AHEAD of its step (in the
           previous loop, for a downbeat), and belongs to it. */
        const long gs = std::lround(at / 6000.0);
        const int lp2 = (int)(gs / 32);
        /* By STEP, not by sample: a flam's second attack is spread a little
           either side of the Timing centre, so its exact sample is not the
           point. What must repeat is WHICH hits are accented, ghosted and
           doubled. */
        if (lp2 < 3) pass[lp2].push_back({ gs % 32, n.velocity });
      }
    }
    char d[128];
    snprintf(d, sizeof d, "%zu, %zu, %zu notes", pass[0].size(), pass[1].size(), pass[2].size());
    check(!pass[0].empty() && pass[0] == pass[1] && pass[1] == pass[2],
          "Motion off: every pass places the same accents, ghosts and flams", d);
    /* And with Motion on it travels: the same test must fail the other way. */
    Engine e2; e2.setSampleRate(48000);
    v[laneParamId(0, LaneParam::DRIFT)] = 1;
    v[laneParamId(0, LaneParam::CYCLE)] = 2;          /* one turn a loop */
    std::vector<std::pair<long, int>> moved[2];
    for (int i = 0; i < blocks; i++) {
      e2.readParams(v.data()); out.clear();
      e2.process(128, tempo, i * bpb, true, out);
      for (const Note& n : out) {
        if (!n.on || n.key != 36) continue;
        const long gs = std::lround(((long)i * 128 + n.sampleOffset) / 6000.0);
        const int lp2 = (int)(gs / 32);
        if (lp2 < 2) moved[lp2].push_back({ gs % 32, n.velocity });
      }
    }
    check(moved[0] != moved[1], "and Motion on still moves it");

    /* And what moves is the HIT, with its dynamics and flam. Rotate one step
       per loop: the second pass must be the first, one step later, every hit
       keeping its accent, ghost, flam and random velocity. These used to be
       re-chosen with each turn and keyed to the step clock, so the hits slid
       along and their accents and velocities stayed behind or jumped. */
    Engine e3; e3.setSampleRate(48000);
    v[laneParamId(0, LaneParam::RAND_VELOCITY)] = 60;
    std::vector<std::pair<long, int>> carried[2];
    for (int i = 0; i < blocks; i++) {
      e3.readParams(v.data()); out.clear();
      e3.process(128, tempo, i * bpb, true, out);
      for (const Note& n : out) {
        if (!n.on || n.key != 36) continue;
        const long gs = std::lround(((long)i * 128 + n.sampleOffset) / 6000.0);
        const int lp2 = (int)(gs / 32);
        if (lp2 >= 2) continue;
        long st = gs % 32;
        if (lp2 == 1) st = (st + 31) % 32;          /* undo the one-step turn */
        carried[lp2].push_back({ st, n.velocity });
      }
    }
    for (auto& c : carried) std::sort(c.begin(), c.end());
    snprintf(d, sizeof d, "%zu and %zu notes", carried[0].size(), carried[1].size());
    check(!carried[0].empty() && carried[0] == carried[1],
          "Rotate carries each hit's dynamics and flam with it", d);
    v[laneParamId(0, LaneParam::RAND_VELOCITY)] = 0;
  }

  /* ---- a host loop moves the figure once per turn, and fires once --------
     Reported in Bitwig: with its loop on, the lanes moved twice at the loop
     point, the second time right after the first. The host hands over a
     buffer that runs past its loop end and reports the jump in the next one,
     so the samples past the end read as steps after the loop -- a turn further
     on -- and the downbeat fired there and again after the jump.

     Four bars of loop, two passes of the 32-step figure at 1/16, Motion one
     turn a loop. Every pass of the host loop must be exactly the first 16
     beats of an unlooped run, and the interface must never be told about a
     loop past the second. The harness wraps at block ends, as such a host
     does. */
  {
    auto v = defaults();
    v[laneParamId(0, LaneParam::HITS)]          = 5;
    v[laneParamId(0, LaneParam::ACCENT)]        = share(2, 5);
    v[laneParamId(0, LaneParam::REPEATS)]       = share(1, 5);
    v[laneParamId(0, LaneParam::RAND_VELOCITY)] = 50;
    v[laneParamId(0, LaneParam::SOLO)]          = 1;
    v[laneParamId(0, LaneParam::DRIFT)]         = 1;
    v[laneParamId(0, LaneParam::CYCLE)]         = 2;
    const double tempo = 120.0, sr = 48000.0, bps = tempo / 60.0 / sr;
    const uint32_t block = 100;                 /* does not divide a step */
    const double hi = 16.0;
    auto collect = [&](bool looped, int passes, std::vector<std::vector<std::pair<long,int>>>& out2,
                       int& maxLoop) {
      Engine e; e.setSampleRate(sr);
      out2.assign(passes, {});
      maxLoop = 0;
      double b = 0.0; int pass = 0;
      while (pass < passes) {
        e.readParams(v.data()); out.clear();
        e.process(block, tempo, b, true, out, looped, 0.0, hi);
        maxLoop = std::max(maxLoop, e.currentLoop());
        for (const Note& n : out) {
          if (!n.on || n.key != 36) continue;
          double at = b + n.sampleOffset * bps;
          int pp = pass;
          // A flam's grace plays early, so the one for the next pass's
          // downbeat sounds just before this pass ends: half a step back
          // still counts as the next pass.
          if (at >= hi - 0.125) { at -= hi; pp++; }
          if (pp < passes)
            out2[pp].push_back({ std::lround(at * 4.0 * 1000.0), n.velocity });
        }
        b += block * bps;
        if (b >= hi) { b -= hi; pass++; if (!looped) break; }
      }
    };
    std::vector<std::vector<std::pair<long,int>>> plain, looped;
    int maxPlain = 0, maxLooped = 0;
    collect(false, 1, plain, maxPlain);
    collect(true, 4, looped, maxLooped);
    // The first pass plays like an unlooped run; every later pass like the
    // second (its downbeat flam has its grace early, from the loop end, where
    // the first after play has none before it).
    int bad = 0;
    if (looped[0] != plain[0]) bad++;
    for (int p = 1; p < 4; p++)
      if (looped[p] != looped[1] || looped[p].size() != plain[0].size()) bad++;
    char d[128];
    snprintf(d, sizeof d, "%d of 4 passes differ; %zu notes a pass", bad, plain[0].size());
    check(!plain[0].empty() && bad == 0, "a host loop plays every pass exactly like the first", d);
    snprintf(d, sizeof d, "highest loop reported %d", maxLooped);
    check(maxLooped <= 1, "and the interface never sees a turn past the loop end", d);
  }

  /* ---- Speed is a multiple of the main Rate ----------------------------- */
  {
    auto count = [&](int speed) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::HITS)]  = 32;     /* every step */
      v[laneParamId(0, LaneParam::SOLO)]  = 1;
      v[laneParamId(0, LaneParam::SPEED)] = speed;
      int keys[128] = {0};
      run(e, v, 0.0, 8.0, out, keys);               /* 8 beats = 32 steps at 1/16 */
      return keys[36];
    };
    const int half = count(0), same = count(1), twice = count(2);
    char d[96]; snprintf(d, sizeof d, "/2 %d, x1 %d, x2 %d hits in two bars", half, same, twice);
    check(same == 32 && half == 16 && twice == 64, "Speed /2, x1 and x2 play half, the same and double", d);

    /* Realign is retired. Set to its old "1 bar", it folded time every loop,
       so a /2 lane never reached the second half of its figure: a single hit
       shifted to step 16 never sounded. It must sound once per two loops. */
    {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[globalId(Global::REALIGN)] = 1;
      v[laneParamId(0, LaneParam::HITS)]   = 1;
      v[laneParamId(0, LaneParam::ROTATE)] = 16;
      v[laneParamId(0, LaneParam::SOLO)]   = 1;
      v[laneParamId(0, LaneParam::SPEED)]  = 0;
      int keys[128] = {0};
      run(e, v, 0.0, 32.0, out, keys);             /* 4 loops of 32 at 1/16 */
      char r[64]; snprintf(r, sizeof r, "%d hits in four loops", keys[36]);
      check(keys[36] == 2, "an old Realign value no longer cuts a /2 lane short", r);
    }

    /* Each lane reports its own column, on its own clock, for its own step
       marker: after 2.1 beats at 1/16 a x1 lane is on column 8, a x2 lane on
       16 and a /2 lane on 4. */
    int col[3];
    for (int sp = 0; sp < 3; sp++) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      v[laneParamId(0, LaneParam::SPEED)] = sp;
      run(e, v, 0.0, 2.1, out);
      col[sp] = e.laneColumn(0);
    }
    snprintf(d, sizeof d, "/2 on %d, x1 on %d, x2 on %d", col[0], col[1], col[2]);
    check(col[0] == 4 && col[1] == 8 && col[2] == 16, "each lane's step marker walks at the lane's Speed", d);
  }

  /* ---- Motion turns every lane together, whatever its Speed ------------- */
  {
    /* One hit, Rotate forward, Cycle one loop. Cycle counts loops of the
       MAIN grid, so a x2 lane -- two of its own loops per main loop -- moves
       its hit one column every second pass of its row: 0 0 1 1 2 2 3 3.
       Counted on the lane's own steps it moved every pass: 0 1 2 3 ... */
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::HITS)]   = 1;
    v[laneParamId(0, LaneParam::SOLO)]   = 1;
    v[laneParamId(0, LaneParam::SPEED)]  = 2;      /* x2 */
    v[laneParamId(0, LaneParam::DRIFT)]  = 1;
    v[laneParamId(0, LaneParam::CYCLE)]  = 2;      /* one loop */
    const double tempo = 120.0, sr = 48000.0, bps = tempo / 60.0 / sr;
    const double bpb = 128 * bps;
    int colOfPass[8]; for (int& c : colOfPass) c = -1;
    for (double b = 0.0; b < 32.0; b += bpb) {
      e.readParams(v.data()); out.clear();
      e.process(128, tempo, b, true, out);
      for (const Note& n : out) {
        if (!n.on || n.key != 36) continue;
        const long ls = std::lround((b + n.sampleOffset * bps) / 0.125);   /* x2 lane step */
        const int pass = (int)(ls / 32);
        if (pass < 8 && colOfPass[pass] < 0) colOfPass[pass] = (int)(ls % 32);
      }
    }
    const int want[8] = { 0, 0, 1, 1, 2, 2, 3, 3 };
    bool ok = true; char d[96]; int at = 0;
    for (int i = 0; i < 8; i++) { ok = ok && colOfPass[i] == want[i];
      at += snprintf(d + at, sizeof d - at, "%d ", colOfPass[i]); }
    check(ok, "Motion turns a x2 lane with the main loop, not its own", d);
  }

  /* ---- an older state's lane Rate becomes the nearest Speed ---------------- */
  {
    /* Old ladder, as time: x1/4, x1/2, x1, x2, x4. Speed is the inverse
       sense; the two ends no longer exist and fold onto x2 and /2. */
    const double want[5] = { 2, 2, 1, 0, 0 };
    bool ok = true;
    for (int i = 0; i < 5; i++) {
      double v = i;
      const int k = ParameterManager::legacyKey("lane3.rate", v);
      ok = ok && k == (int)laneParamId(2, LaneParam::SPEED) && v == want[i];
    }
    double v = 2;
    ok = ok && ParameterManager::legacyKey("lane9.rate", v) < 0
            && ParameterManager::legacyKey("lane1.rates", v) < 0
            && ParameterManager::legacyKey("global.rate", v) < 0;
    check(ok, "an old lane Rate loads as the nearest Speed");
  }

  /* ---- the timeline is the master: pause continues, RTZ restarts --------- */
  {
    /* Bar three renders the same whether you played into it or paused at it and
       started again -- because nothing in the engine remembers the transport,
       only the position. */
    const double sr = 48000.0, tempo = 120.0;
    const double bpb = tempo / 60.0 * 128 / sr;
    auto barThree = [&](bool playThrough) {
      Engine e; e.setSampleRate(48000);
      auto v = defaults();
      std::vector<int> fired;
      const int blocks = static_cast<int>(std::lround(8.0 / bpb));
      if (playThrough)                       /* play bars one and two first */
        for (int i = 0; i < blocks * 2; i++) {
          e.readParams(v.data()); out.clear();
          e.process(128, tempo, i * bpb, true, out);
        }
      else
        e.allNotesOff(out);                  /* stopped, then resumed */
      for (int i = 0; i < blocks; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, (blocks * 2 + i) * bpb, true, out);
        for (const Note& n : out) if (n.on && n.key == 36) fired.push_back(e.firePos(0));
      }
      return fired;
    };
    check(barThree(true) == barThree(false),
          "bar three is the same played into or resumed at");
  }

  /* ---- hanging notes ------------------------------------------------------ */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    int ons = 0, offs = 0;
    const double sr = 48000.0, tempo = 120.0;
    const double beatsPerBlock = tempo / 60.0 * 128 / sr;
    for (double b = 0; b < 8.0; b += beatsPerBlock) {
      e.readParams(v.data()); out.clear();
      e.process(128, tempo, b, true, out);
      for (const Note& n : out) n.on ? ons++ : offs++;
    }
    out.clear(); e.allNotesOff(out);
    for (const Note& n : out) if (!n.on) offs++;
    char d[64]; snprintf(d, sizeof d, "%d on, %d off", ons, offs);
    check(ons == offs, "every note that opened was closed", d);
  }

  /* ---- distribution: Accent picks n of the k hits, and rotates ----------- */
  {
    /* Accent 4 on the kick's 8 hits must accent exactly 4 EVERY pass -- evenly
       spread, not four on average. Velocity carries it: an accented hit is
       +24, so counting loud notes counts accents. */
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::ACCENT)] = share(4, 8);
    const double sr = 48000.0, tempo = 120.0;
    const double bpb = tempo / 60.0 * 128 / sr;
    /* The beat position comes from an integer block index, never accumulated:
       adding bpb 1500 times drifts a note across a loop boundary and makes the
       engine look uneven when it is the harness. */
    const int blocksPerLoop = static_cast<int>(std::lround(8.0 / bpb));
    int perLoop[8] = {0};
    for (int loop = 0; loop < 8; loop++)
      for (int i = 0; i < blocksPerLoop; i++) {
        e.readParams(v.data()); out.clear();
        e.process(128, tempo, (loop * blocksPerLoop + i) * bpb, true, out);
        for (const Note& n : out)
          if (n.on && n.key == 36 && n.velocity > 110) perLoop[loop]++;
      }
    bool steady = true;
    for (int i = 0; i < 8; i++) if (perLoop[i] != 4) steady = false;
    char d[96];
    snprintf(d, sizeof d, "%d %d %d %d %d %d %d %d per loop",
             perLoop[0],perLoop[1],perLoop[2],perLoop[3],
             perLoop[4],perLoop[5],perLoop[6],perLoop[7]);
    check(steady, "Accent 4 of 8 accents exactly four hits every pass", d);
  }

  /* ---- Repeats ratchets SOME hits, with bursts of differing length ------- */
  {
    Engine e; e.setSampleRate(48000);
    auto v = defaults();
    v[laneParamId(0, LaneParam::REPEATS)] = share(3, 8);
    const double sr = 48000.0, tempo = 120.0;
    const double bpb = tempo / 60.0 * 128 / sr;
    const int blocks = static_cast<int>(std::lround(8.0 / bpb));
    std::vector<int> perStep(32, 0);
    for (int i = 0; i < blocks; i++) {
      e.readParams(v.data()); out.clear();
      e.process(128, tempo, i * bpb, true, out);
      for (const Note& n : out)
        if (n.on && n.key == 36 && e.firePos(0) >= 0) perStep[e.firePos(0)]++;
    }
    int ratcheted = 0; std::vector<int> lengths;
    for (int i = 0; i < 32; i++) if (perStep[i] > 1) { ratcheted++; lengths.push_back(perStep[i]); }
    /* A flam is exactly two attacks, every time. This check used to assert
       the OPPOSITE -- that burst lengths varied -- back when Repeats drew a
       2/3/4 roll off a Weyl walk. That is a roll, not a flam, and it was
       replaced on request; what varies now is WHERE the second attack lands,
       which the Flam checks below pin. */
    bool allDoubles = true;
    for (int L : lengths) if (L != 2) allDoubles = false;
    char d[64]; snprintf(d, sizeof d, "%d of 8 hits flammed", ratcheted);
    check(ratcheted > 0 && ratcheted <= 4, "Flam Count doubles only some of the hits", d);
    check(allDoubles, "and every one of them is exactly two attacks, never a burst");
  }

  printf(failures ? "\n  FAIL %d check(s)\n\n" : "\n  OK  every check passed\n\n", failures);
  return failures ? 1 : 0;
}

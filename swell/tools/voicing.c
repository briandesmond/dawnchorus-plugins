/* Wave Octave and Wave Root: where the Waves sit over the Anchor.
 *
 * Held C E G (60 64 67), Wave 1 (slots 0 1 2, ascending), Anchor off so every
 * note captured is a wave note:
 *
 *   Octave +1, Root Off  ->  76 79 88   (E G E, an octave up: how Swell
 *                                         played until 2026-12-09)
 *   Octave  0, Root Off  ->  64 67 76   (E G E, in the octave held: the
 *                                         default, and the only voicing the
 *                                         interface offers)
 *   Octave  0, Root On   ->  64 67 72   (E G C, a closed triad on the bass)
 *   Octave +1, Root On   ->  76 79 84
 *
 * One held note has nothing above it in the held octave, so at Octave 0 the
 * wave still starts an octave up rather than doubling the Anchor.
 */
#include "harness.h"

static void fresh(const char* path){ hz_shutdown(); hz_boot(path); hz_clear_events(); }

/* The distinct wave pitches of one 32-step pass, low to high. */
static int pitches(const char* path, double octave, double root,
                   const int* held, int nheld, int* out, int cap){
  fresh(path);
  hz_param(HZ_ANCHOR_ON, 0.0);
  hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0); hz_param(HZ_OCTAVES, 0.0);
  hz_param(HZ_SHAPE, 0.0);
  hz_param(HZ_WAVE_OCTAVE, octave); hz_param(HZ_WAVE_ROOT, root);
  for (int i = 0; i < nheld; i++) hz_note_on(held[i]);
  hz_run_steps(32, 0.125);
  int seen[128] = {0}, n = 0;
  for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on) seen[hz_ev[i].key] = 1;
  for (int k = 0; k < 128; k++) if (seen[k] && n < cap) out[n++] = k;
  return n;
}

static int same(const int* a, int na, const int* b, int nb){
  if (na != nb) return 0;
  for (int i = 0; i < na; i++) if (a[i] != b[i]) return 0;
  return 1;
}

static void expect(const char* path, double oct, double root, const int* held, int nheld,
                   const int* want, int nwant, const char* what){
  int got[16]; int n = pitches(path, oct, root, held, nheld, got, 16);
  char buf[96]; int o = 0; buf[0] = 0;
  for (int i = 0; i < n && o < 80; i++) o += snprintf(buf + o, sizeof buf - o, "%d ", got[i]);
  hz_checkf(same(got, n, want, nwant), what, "played %s", buf);
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  const int ceg[] = {60, 64, 67};
  { const int w[] = {76, 79, 88};
    expect(path, 1, 0, ceg, 3, w, 3, "Wave Octave +1 plays the Waves an octave up"); }
  /* A fresh instance, nothing set: the product's voicing. */
  { fresh(path);
    hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32);
    for (int i = 0; i < 3; i++) hz_note_on(ceg[i]);
    hz_run_steps(32, 0.125);
    int seen[128] = {0}, got[16], n = 0;
    for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on) seen[hz_ev[i].key] = 1;
    for (int k = 0; k < 128; k++) if (seen[k] && n < 16) got[n++] = k;
    const int w[] = {64, 67, 76};
    hz_checkf(same(got, n, w, 3), "by default the Waves play E G E in the octave held",
              "%d pitches, lowest %d", n, n ? got[0] : -1); }
  { const int w[] = {64, 67, 76};
    expect(path, 0, 0, ceg, 3, w, 3, "Wave Octave 0 plays them in the octave held: E G E"); }
  { const int w[] = {64, 67, 72};
    expect(path, 0, 1, ceg, 3, w, 3, "Wave Root adds the root an octave up: E G C"); }
  { const int w[] = {76, 79, 84};
    expect(path, 1, 1, ceg, 3, w, 3, "the two combine: E G C an octave up"); }

  /* C4 already held: Wave Root does not double it. */
  const int cegc[] = {60, 64, 67, 72};
  { const int w[] = {64, 67, 72};
    expect(path, 0, 1, cegc, 4, w, 3, "a root already held above is not added twice"); }

  /* Wider than an octave: the added C lands in pitch order, under the high E. */
  const int wide[] = {60, 67, 76};
  { const int w[] = {67, 72, 76};
    expect(path, 0, 1, wide, 3, w, 3, "the added root sorts into place in a wide chord"); }

  /* One note: the pool is the root already; Wave Root changes nothing. */
  const int one[] = {60};
  { int a[16], b[16];
    int na = pitches(path, 1, 0, one, 1, a, 16), nb = pitches(path, 1, 1, one, 1, b, 16);
    hz_checkf(na > 0 && same(a, na, b, nb), "Wave Root leaves a single held note alone",
              "%d vs %d pitches", na, nb); }

  /* One note at Octave 0: the pool is the root itself, so without a guard
     the wave's low slot played the Anchor's own key. It starts an octave up. */
  { int a[16], b[16];
    int na = pitches(path, 0, 0, one, 1, a, 16), nb = pitches(path, 1, 0, one, 1, b, 16);
    hz_checkf(na > 0 && a[0] > 60 && same(a, na, b, nb),
              "a single held note at Octave 0 never plays the Anchor's note",
              "lowest wave note %d", na ? a[0] : -1); }

  /* Spread throws a wave note an octave or two either way. A throw that lands
     on the root's own key -- one held note, or Wave Root's octave-up root --
     goes the other way instead, so the Anchor's key is never played twice. */
  {
    int onRoot = 0, total = 0;
    for (int r = 0; r < 2; r++)
      for (int nh = 1; nh <= 3; nh += 2){
        fresh(path);
        hz_param(HZ_ANCHOR_ON, 0.0); hz_param(HZ_STEPS, 32); hz_param(HZ_HUMANIZE, 0.0);
        hz_param(HZ_WAVE_OCTAVE, 0); hz_param(HZ_WAVE_ROOT, r);
        hz_param(HZ_OCTAVES, 2); hz_param(HZ_SPREAD, 1.0);
        for (int i = 0; i < nh; i++) hz_note_on(ceg[i]);
        for (int sh = 0; sh < 48; sh++){ hz_param(HZ_SHAPE, sh); hz_run_steps(32, 0.125); }
        for (int i = 0; i < hz_nev; i++) if (hz_ev[i].on){ total++; if (hz_ev[i].key == 60) onRoot++; }
      }
    hz_checkf(total > 0 && onRoot == 0, "Spread never throws a wave note onto the Anchor's key",
              "%d of %d wave notes on the root", onRoot, total);
  }

  hz_shutdown();
  return hz_report();
}

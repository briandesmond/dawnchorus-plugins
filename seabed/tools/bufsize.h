/* Seabed: the host's buffer size must not change the music.
 *
 * A host picks its block size, and changes it (a bounce, a lower-latency
 * setting, Bitwig splitting a block at an automation point). Both plugins
 * once applied every input event at the START of the block it arrived in, so
 * a chord change or a knob move landed up to a block early, and the same
 * project played different notes at 64 and 512 frames (audit, 2026-12-18).
 *
 * A product's bufsize.c includes its harness.h, then this, and gives a
 * schedule: events at exact sample times, deliberately off any block edge.
 * The schedule is played at several block sizes on one instance and every
 * note-on and note-off must land on the same sample with the same key and
 * velocity. Only the first `len` samples are compared.
 */
#ifndef SEABED_BUFSIZE_H
#define SEABED_BUFSIZE_H

enum { HZ_S_PARAM = 0, HZ_S_ON = 1, HZ_S_OFF = 2 };
typedef struct { long at; int kind; uint32_t id; double v; } HzSched;

#define HZ_BS_MAX 20000
static HzEv hz_bs_ref[HZ_BS_MAX];
static int  hz_bs_nref = -1;

/* Plays `s` (sorted by time) for `len` samples at block size `frames`.
   `prep` puts the plugin in the scenario's starting state; it runs first, at
   block size 512, with the transport stopped and then rewound. */
static int hz_bs_play(const HzSched* s, int n, long len, uint32_t frames, void (*prep)(void)){
  hz_frames = 512;
  hz_playing = 0;
  if (prep) prep();
  hz_run_blocks(8);
  hz_plugin->reset(hz_plugin);
  hz_playing = 1;
  hz_rewind();
  hz_frames = frames;
  int k = 0;
  while (hz_clock < len){
    while (k < n && s[k].at < hz_clock + (long)hz_frames){
      hz_at = s[k].at < hz_clock ? 0 : (uint32_t)(s[k].at - hz_clock);
      if (s[k].kind == HZ_S_PARAM) hz_param(s[k].id, s[k].v);
      else hz_note((int)s[k].id, s[k].kind == HZ_S_ON);
      k++;
    }
    hz_block();
  }
  int m = 0;
  for (int i = 0; i < hz_nev; i++) if (hz_ev[i].at < len) m++;
  return m;
}

/* Every block size in `sizes` against the first. Returns the mismatches. */
static int hz_bufsize(const char* what, const HzSched* s, int n, long len,
                      const uint32_t* sizes, int nsizes, void (*prep)(void)){
  int bad = 0;
  for (int z = 0; z < nsizes; z++){
    const int m = hz_bs_play(s, n, len, sizes[z], prep);
    if (z == 0){
      hz_bs_nref = m < HZ_BS_MAX ? m : HZ_BS_MAX;
      int j = 0;
      for (int i = 0; i < hz_nev && j < hz_bs_nref; i++) if (hz_ev[i].at < len) hz_bs_ref[j++] = hz_ev[i];
      hz_checkf(m > 0, what, "%d notes at %u frames", m / 2, sizes[0]);
      continue;
    }
    int j = 0, diff = -1;
    for (int i = 0; i < hz_nev && diff < 0; i++){
      if (hz_ev[i].at >= len) continue;
      if (j >= hz_bs_nref) { diff = j; break; }
      const HzEv* a = &hz_bs_ref[j], *b = &hz_ev[i];
      if (a->at != b->at || a->key != b->key || a->on != b->on || a->vel != b->vel) diff = j;
      j++;
    }
    if (diff < 0 && j != hz_bs_nref) diff = j;
    if (diff >= 0){
      bad++;
      const HzEv* a = diff < hz_bs_nref ? &hz_bs_ref[diff] : NULL;
      hz_checkf(0, what, "%u vs %u frames: event %d differs (%s%ld key %d vs %d of %d events)",
                sizes[z], sizes[0], diff, a ? (a->on ? "on " : "off ") : "", a ? a->at : -1L,
                a ? a->key : -1, m, hz_bs_nref);
    } else {
      hz_checkf(1, what, "%u frames = %u frames", sizes[z], sizes[0]);
    }
  }
  return bad;
}
#endif /* SEABED_BUFSIZE_H */

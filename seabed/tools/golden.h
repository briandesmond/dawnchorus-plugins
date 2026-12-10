/* What the factory presets play, pinned.
 *
 * Each preset is loaded and played for a fixed stretch, and every note event
 * it produced (sample time, key, velocity, on/off) is compared with the golden
 * file next to the harness. A change to the engine, the queue, the rounding or
 * the preset table that alters what ANY preset plays fails here, by name, so it
 * is a decision rather than an accident. Times may differ by 2 samples and
 * velocities by 1, so a different compiler's floating point is not a change.
 *
 * Standing rule (Brian, 2026-12-10): when this fails, ask him whether the
 * presets may change before accepting it. To accept, run the harness with
 * --update, which rewrites the golden file, and commit that file.
 *
 * Include after harness.h.
 */
#ifndef SEABED_GOLDEN_H
#define SEABED_GOLDEN_H
#include <stdlib.h>

typedef struct { long at; int key, vel, on; } GoldenEv;
typedef struct { char key[64]; GoldenEv* ev; int n; } GoldenRow;
static GoldenRow golden_rows[64];
static int golden_n = 0, golden_loaded = 0;
static FILE* golden_out = NULL;

static void golden_load(const char* file) {
  golden_loaded = 1;
  FILE* f = fopen(file, "r");
  if (!f) return;
  char line[256];
  GoldenRow* cur = NULL; int cap = 0;
  while (fgets(line, sizeof line, f)) {
    char key[64]; long at; int k, v, on;
    if (sscanf(line, "preset %63s", key) == 1 && golden_n < 64) {
      cur = &golden_rows[golden_n++];
      snprintf(cur->key, sizeof cur->key, "%s", key);
      cap = 256; cur->ev = (GoldenEv*)malloc(sizeof(GoldenEv) * cap); cur->n = 0;
    } else if (cur && sscanf(line, "%ld %d %d %d", &at, &k, &v, &on) == 4) {
      if (cur->n == cap) { cap *= 2; cur->ev = (GoldenEv*)realloc(cur->ev, sizeof(GoldenEv) * cap); }
      cur->ev[cur->n].at = at; cur->ev[cur->n].key = k; cur->ev[cur->n].vel = v; cur->ev[cur->n].on = on;
      cur->n++;
    }
  }
  fclose(f);
}

/* 1 when the events captured now (hz_ev) match the golden file's for `key`.
   With update, records them instead (golden_begin opened the file). On a
   mismatch, `why` says where the two first part. */
static int golden_check(const char* file, const char* key, int update, char* why, size_t whyLen) {
  why[0] = 0;
  if (update) {
    if (!golden_out) return 0;
    fprintf(golden_out, "preset %s\n", key);
    for (int i = 0; i < hz_nev; i++)
      fprintf(golden_out, "%ld %d %d %d\n", hz_ev[i].at, hz_ev[i].key, hz_ev[i].vel, hz_ev[i].on);
    return 1;
  }
  if (!golden_loaded) golden_load(file);
  for (int g = 0; g < golden_n; g++) {
    if (strcmp(golden_rows[g].key, key) != 0) continue;
    const GoldenRow* r = &golden_rows[g];
    const int n = r->n < hz_nev ? r->n : hz_nev;
    for (int i = 0; i < n; i++) {
      const GoldenEv* e = &r->ev[i];
      if (labs(e->at - hz_ev[i].at) > 2 || e->key != hz_ev[i].key ||
          abs(e->vel - hz_ev[i].vel) > 1 || e->on != hz_ev[i].on) {
        snprintf(why, whyLen, "event %d: was %ld key %d vel %d, now %ld key %d vel %d",
                 i, e->at, e->key, e->vel, hz_ev[i].at, hz_ev[i].key, hz_ev[i].vel);
        return 0;
      }
    }
    if (r->n != hz_nev) { snprintf(why, whyLen, "%d events, was %d", hz_nev, r->n); return 0; }
    return 1;
  }
  snprintf(why, whyLen, "not in the golden file");
  return 0;
}

static void golden_begin(const char* file, int update) {
  if (update) golden_out = fopen(file, "w");
}
static void golden_end(const char* file, int update) {
  if (update && golden_out) { fclose(golden_out); printf("  wrote %s: commit it\n", file); }
}
#endif

/* CPU budget: the plugin at its busiest, timed block by block.
 *
 * The product's setup() puts every control where it costs most (fastest rate,
 * every hit, flams, randoms, a held chord). Then a minute of song in 64-sample
 * blocks -- the smallest buffer hosts commonly use, and the one where a fixed
 * per-block cost hurts most -- with each process() call timed.
 *
 * Budget, as a share of the block's own real time (64 samples at 48 kHz is
 * 1.33 ms): average under 1%, 99th percentile under 5%. A MIDI generator
 * should be noise next to the instrument it drives; these leave a wide margin
 * on a loaded CI machine and still catch an accidental O(n^2) or a lock.
 *
 * Include after the product's harness.h.
 */
#ifndef SEABED_CPU_H
#define SEABED_CPU_H
#include <stdlib.h>
#include <time.h>

static double cpu_now(void){
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}
static int cpu_cmp(const void* a, const void* b){
  const double x = *(const double*)a, y = *(const double*)b;
  return (x > y) - (x < y);
}

static int cpu_main(const char* path, void (*setup)(void)){
  hz_frames = 64;
  hz_boot(path);
  setup();
  const long blocks = (long)(60.0 * hz_sr / hz_frames);
  static double t[50000];
  const long n = blocks < 50000 ? blocks : 50000;
  long events = 0;
  hz_run_samples((long)hz_sr);                 /* a second to settle in */
  for (long b = 0; b < n; b++){
    const long n0 = hz_nev;
    const double a = cpu_now();
    hz_block();
    t[b] = cpu_now() - a;
    events += hz_nev - n0;
    if (hz_nev > HZ_MAX_EV - 4096) hz_clear_events();
  }
  const double real = hz_frames / hz_sr;
  double sum = 0; for (long b = 0; b < n; b++) sum += t[b];
  qsort(t, (size_t)n, sizeof t[0], cpu_cmp);
  const double avg = 100.0 * sum / n / real, p99 = 100.0 * t[(long)(n * 0.99)] / real;
  const double worst = 100.0 * t[n - 1] / real;
  hz_checkf(events > 1000, "the busiest setting is busy", "%ld note events in %ld blocks", events, n);
  hz_checkf(avg < 1.0, "average block under 1% of real time", "%.3f%%", avg);
  hz_checkf(p99 < 5.0, "99th percentile block under 5% of real time", "%.3f%% (worst %.2f%%)", p99, worst);
  hz_shutdown();
  return hz_report();
}
#endif

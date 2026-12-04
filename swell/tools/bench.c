/* How much of the audio budget does Swell actually use?
 *
 * At 48kHz a 512-sample block must be produced in 10.67ms or the host glitches.
 * This measures the worst case as well as the average, because a mean well
 * inside budget hides a single block that overran.
 */
#include <math.h>
#include <time.h>
#include "harness.h"

static double now_ms(void){
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void scenario(const char* name, const char* path,
                     void (*setup)(void), long blocks){
  hz_shutdown();
  hz_boot(path);
  hz_clear_events();
  setup();
  hz_note_on(60); hz_note_on(64); hz_note_on(67);
  hz_block();

  /* Warm: let any first-call allocation happen before timing. */
  for (int i = 0; i < 200; i++) hz_block();

  double worst = 0, total = 0;
  for (long i = 0; i < blocks; i++){
    double t0 = now_ms();
    hz_block();
    double dt = now_ms() - t0;
    total += dt;
    if (dt > worst) worst = dt;
  }
  double budget = (double)hz_frames / hz_sr * 1000.0;
  double avg = total / (double)blocks;
  printf("  %-34s avg %7.4f ms (%5.2f%%)   worst %7.4f ms (%5.2f%%)\n",
         name, avg, 100.0 * avg / budget, worst, 100.0 * worst / budget);
}

static void plain(void){
  hz_param(HZ_STEPS, 16);
}
static void everything(void){
  /* Every source of work turned up at once. */
  hz_param(HZ_STEPS, 32);
  hz_param(HZ_WAVE_STEPS, 1.0);
  hz_param(HZ_NOTE_LENGTH, 4.0);
  hz_param(HZ_RAND_LENGTH, 1.0);
  hz_param(HZ_RAND_VELOCITY, 1.0);
  hz_param(HZ_HUMANIZE, 1.0);
  hz_param(HZ_OCTAVES, 2.0);
  hz_param(HZ_SPREAD, 1.0);
  hz_param(HZ_MUTES, 0.5);
  hz_param(HZ_REROLL_PER_LOOP, 1.0);
  hz_param(HZ_MOTION_ROTATE, 1.0);
  hz_param(HZ_CYCLE, 0.0);
  hz_param(HZ_SWING, 0.75);
}
static void fastRate(void){
  everything();
  hz_param(HZ_RATE, 1.0 / 64.0);      /* 1/64 notes: the most steps per second */
}

int main(int argc, char** argv){
  (void)argc;
  const char* path = argv[1];
  hz_boot(path);

  printf("block %u samples at %.0f Hz -- budget %.2f ms per block\n\n",
         hz_frames, hz_sr, (double)hz_frames / hz_sr * 1000.0);

  scenario("idle defaults", path, plain, 4000);
  scenario("everything turned up", path, everything, 4000);
  scenario("everything, 1/64 notes", path, fastRate, 4000);

  /* Small buffers are the harder case: the same per-block overhead is spread
     over fewer samples, so the percentage is what suffers. */
  hz_frames = 64;
  hz_shutdown();
  printf("\nblock %u samples -- budget %.2f ms per block\n\n",
         hz_frames, (double)hz_frames / hz_sr * 1000.0);
  scenario("everything, 64-sample buffer", path, everything, 8000);

  printf("\n(informational -- always exits 0)\n");
  hz_shutdown();
  return 0;
}

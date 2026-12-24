/* Seabed: one instance plays while others come and go.
 *
 * A host adds and removes plugins on its main thread while its audio thread is
 * inside process(). Swell looked its instance up in a shared map on every call,
 * and a lookup that ran while the map was being changed missed: process()
 * returned an error for that block, and could have crashed (bug hunt,
 * 2026-12-23). Include after harness.h.
 */
#ifndef SEABED_THREADS_H
#define SEABED_THREADS_H
#include <pthread.h>

static volatile int hz_th_stop = 0;
static long hz_th_blocks = 0, hz_th_errors = 0;

static void* hz_th_audio(void* arg){
  (void)arg;
  hz_frames = 32;
  while (!hz_th_stop){
    hz_pr.frames_count = hz_frames;
    if (hz_plugin->process(hz_plugin, &hz_pr) == CLAP_PROCESS_ERROR) hz_th_errors++;
    hz_th_blocks++;
  }
  return NULL;
}

/* Plays the booted instance on a second thread while this one makes and
   destroys `rounds` batches of others. */
static void hz_threads(int rounds){
  enum { BATCH = 40 };
  const clap_plugin_t* others[BATCH];
  hz_run_blocks(2);                       /* the transport and lists are set up */
  pthread_t audio;
  if (pthread_create(&audio, NULL, hz_th_audio, NULL) != 0){
    hz_checkf(0, "a second thread starts", ""); return;
  }
  int made = 0;
  for (int r = 0; r < rounds; r++){
    int n = 0;
    for (int i = 0; i < BATCH; i++){
      const clap_plugin_t* p = hz_factory->create_plugin(hz_factory, &hz_host, HZ_PLUGIN_ID);
      if (!p) continue;
      p->init(p);
      others[n++] = p;
    }
    made += n;
    while (n > 0) { n--; others[n]->destroy(others[n]); }
  }
  hz_th_stop = 1;
  pthread_join(audio, NULL);
  hz_checkf(made == rounds * BATCH, "instances are made and removed while one plays",
            "%d of %d", made, rounds * BATCH);
  hz_checkf(hz_th_blocks > 0 && hz_th_errors == 0, "and the one playing never misses a block",
            "%ld of %ld blocks failed", hz_th_errors, hz_th_blocks);
}
#endif /* SEABED_THREADS_H */

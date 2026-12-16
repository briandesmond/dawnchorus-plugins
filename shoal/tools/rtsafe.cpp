/* Does the audio thread allocate?
 *
 * Same rule and same method as Swell's: count every operator new from the
 * first process() call on. ShoalPlugin is linked in directly -- a global
 * operator new here cannot see a separately dlopened bundle's allocations --
 * with the window stubbed out, since no window is ever opened.
 *
 * Counting starts at the first block, with no warm-up: a first-block
 * allocation is still an allocation, and a warm-up is how they hide. This is
 * what would have caught the thread_local vector process() used to keep.
 */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "plugin.h"

static long g_allocs = 0;
static bool g_counting = false;

void* operator new(std::size_t n){
  if (g_counting) g_allocs++;
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n){ return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  if (g_counting) g_allocs++;
  return std::malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace Shoal { namespace gui {
Gui* create(ShoalPlugin*) { return nullptr; }
void destroy(Gui*) {}
void park(Gui*) {}
void resume(Gui*) {}
bool setParent(Gui*, void*) { return false; }
void setSize(Gui*, uint32_t, uint32_t) {}
void setGround(Gui*, int, int, int) {}
void show(Gui*) {}
void hide(Gui*) {}
void eval(Gui*, const char*) {}
}}

static uint32_t in_size(const clap_input_events*) { return 0; }
static const clap_event_header* in_get(const clap_input_events*, uint32_t) { return nullptr; }
static long g_pushed = 0;
static bool out_push(const clap_output_events*, const clap_event_header*) { g_pushed++; return true; }

/* A state whose values all differ from the defaults would be nicer; any
   state is enough to make the main thread hand a patch to the audio thread. */
struct Mem { const char* p; size_t n, at; };
static int64_t mem_read(const clap_istream* s, void* buf, uint64_t size) {
  Mem* m = static_cast<Mem*>(s->ctx);
  const size_t k = (m->n - m->at) < size ? (m->n - m->at) : static_cast<size_t>(size);
  memcpy(buf, m->p + m->at, k); m->at += k; return static_cast<int64_t>(k);
}

int main(){
  clap_host host{};
  host.clap_version = CLAP_VERSION;
  Shoal::ShoalPlugin plug(&host);
  plug.init();
  plug.activate(48000.0);

  /* Loaded while active: the patch waits for the audio thread to take it. */
  const char state[] = "Shoal State 1\n";
  Mem m{state, sizeof state - 1, 0};
  clap_istream is{&m, mem_read};
  plug.stateLoad(&is);

  clap_input_events in{nullptr, in_size, in_get};
  clap_output_events out{nullptr, out_push};
  clap_event_transport tr{};
  tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE |
             CLAP_TRANSPORT_IS_PLAYING;
  tr.tempo = 120.0;
  clap_process proc{};
  proc.frames_count = 512;
  proc.transport = &tr;
  proc.in_events = &in;
  proc.out_events = &out;

  const int blocks = 20000;
  const double beatsPerBlock = 512.0 / 48000.0 * 2.0;
  g_counting = true;
  for (int i = 0; i < blocks; i++) {
    tr.song_pos_beats = static_cast<clap_beattime>(i * beatsPerBlock * CLAP_BEATTIME_FACTOR);
    if (i == blocks / 2) tr.flags &= ~CLAP_TRANSPORT_IS_PLAYING;   // a stop
    if (i == blocks / 2 + 50) tr.flags |= CLAP_TRANSPORT_IS_PLAYING;
    plug.process(&proc);
  }
  g_counting = false;

  printf("process(): %ld allocations over %d blocks, %ld events out\n",
         g_allocs, blocks, g_pushed);
  if (g_pushed == 0) { printf("\nFAIL  nothing was played, so nothing was tested\n"); return 1; }
  if (g_allocs == 0) { printf("\nOK    the audio path does not allocate\n"); return 0; }
  printf("\nFAIL  the audio path allocates on the real-time thread\n");
  return 1;
}

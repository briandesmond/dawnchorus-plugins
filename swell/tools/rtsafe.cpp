/* Does the audio thread allocate?
 *
 * This does not show up in a timing average -- the allocator is warm and fast,
 * so a malloc per block costs nanoseconds on an idle machine. It shows up as an
 * occasional dropout months later, when the allocator happens to take a lock or
 * hit the kernel for more memory while the audio thread is holding a 10ms
 * deadline. The rule for real-time audio is simply that the callback never
 * allocates, and the only way to know is to count.
 *
 * The engine is linked in directly rather than dlopened, because a global
 * operator new in this binary cannot intercept a separately loaded dylib's
 * allocations under a two-level namespace.
 */
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "arpeggiator.h"

static long g_allocs = 0;
static bool g_counting = false;

void* operator new(std::size_t n){
  if (g_counting) g_allocs++;
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  return p;
}
void* operator new[](std::size_t n){ return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace Swell;

int main(){
  const double SR = 48000.0;
  Arpeggiator arp(SR);
  arp.setTempo(120.0);
  arp.updateGlobalParams(0.125f, 32, 0.5f, true, false);
  arp.updateAnchorParams(0, true, 1.0f, 100, 0);
  arp.updateMovementParams(0, true, 1.0f, 0.25f, 1.0f, 100, 1);
  arp.updateRandomParams(1.0f, 1.0f, 1.0f, 1.0f, 2, true);
  arp.updateDriftParams(1, 0);
  arp.setChanceSeed(7);

  std::vector<Note> out;
  out.reserve(256);

  g_counting = true;
  arp.getChordState().noteOn(60, 100);
  arp.getChordState().noteOn(64, 100);
  arp.getChordState().noteOn(67, 100);

  /* No warm-up outside the count. Everything above is what the host does on
     the main thread before processing starts; from the first note on, it is
     the audio thread, and a first-chord allocation is still an allocation --
     a warm-up here is exactly what hid ChordState's. */
  for (int i = 0; i < 4000; i++) arp.process(out, 512);

  const int blocks = 20000;
  for (int i = 0; i < blocks; i++) arp.process(out, 512);

  // Every key at once: a sleeve on the keyboard, or a clip nobody meant. Past
  // 32 keys the step's own list grew, on the audio thread.
  for (int k = 0; k < 128; k++) arp.getChordState().noteOn(static_cast<uint8_t>(k), 100);
  for (int i = 0; i < 400; i++) arp.process(out, 512);
  g_counting = false;

  printf("steady-state process(): %ld allocations over %d blocks (%.3f per block)\n",
         g_allocs, blocks, (double)g_allocs / blocks);
  if (g_allocs == 0)
    printf("\nOK    the audio path does not allocate\n");
  else
    printf("\nFAIL  the audio path allocates on the real-time thread\n");
  return g_allocs == 0 ? 0 : 1;
}

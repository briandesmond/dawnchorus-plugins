/* Does a control moved in the plugin's own window reach the host?
 *
 * Only when the host is PROCESSING, it turned out. params.flush() -- the one
 * channel a host has while the engine is idle, transport stopped or track
 * disabled -- was discarding its output events: the third argument was unnamed
 * and drainUiEvents ran solely from process(). So a knob turned with the
 * transport stopped told the host nothing at all: no value, and no gesture.
 *
 * And nothing asked the host to come and collect. CLAP's own parameter
 * documentation names request_flush() as step three of "turning a knob on the
 * plugin interface", and it was never called, so even a queued edit waited for
 * the host to wander past of its own accord.
 *
 * Both are invisible in ordinary use -- the engine is usually running, so the
 * queue drains a few milliseconds later and nobody notices. They show up as
 * automation that did not record and a host that never learned which parameter
 * you touched.
 *
 * The plugin is linked in directly rather than dlopened: uiParam and uiGesture
 * are C++ methods, not part of the CLAP C ABI, so there is no other way in.
 */
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include "plugin.h"

// The real GUI is Objective-C++ and wants a window; none of that matters here.
namespace Swell { namespace gui {
Gui* create(SwellPlugin*) { return nullptr; }
void destroy(Gui*) {}
void park(Gui*) {}
void resume(Gui*) {}
bool setParent(Gui*, void*) { return false; }
void setSize(Gui*, uint32_t, uint32_t) {}
void setGround(Gui*, int, int, int) {}
void show(Gui*) {}
void hide(Gui*) {}
}}

using namespace Swell;

static int passed = 0, failed = 0;
static void check(bool ok, const char* what, const char* fmt, ...) {
  char detail[256] = "";
  va_list ap; va_start(ap, fmt); vsnprintf(detail, sizeof detail, fmt, ap); va_end(ap);
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail);
  ok ? passed++ : failed++;
}

// --- a host that records what it is told ------------------------------------
static int nVal, nBegin, nEnd, nFlushRequests;
static uint32_t lastId; static double lastVal;
static bool capture(const clap_output_events_t*, const clap_event_header_t* h) {
  if (h->type == CLAP_EVENT_PARAM_VALUE) {
    auto* e = (const clap_event_param_value_t*)h;
    nVal++; lastId = e->param_id; lastVal = e->value;
  } else if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) nBegin++;
  else if (h->type == CLAP_EVENT_PARAM_GESTURE_END)     nEnd++;
  return true;
}
static void on_request_flush(const clap_host_t*) { nFlushRequests++; }
// rescan, clear, request_flush -- three fields, not four.
static const clap_host_params_t HOST_PARAMS = {
  nullptr, nullptr, on_request_flush
};
static const void* host_ext(const clap_host_t*, const char* id) {
  if (strcmp(id, CLAP_EXT_PARAMS) == 0) return &HOST_PARAMS;
  return nullptr;
}

int main() {
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "flush-probe"; host.vendor = "t"; host.url = "t"; host.version = "1";
  host.get_extension = host_ext;

  SwellPlugin plug(&host);
  plug.init();
  plug.activate(48000, 32, 512);

  clap_output_events_t out{};
  out.try_push = capture;

  const uint32_t HITS = 4;

  /* ---- 1. the host is asked to collect ---------------------------------- */
  /* Queued is not sent. Without this the edit sits in the queue until the host
     happens to process, which while idle may be never. */
  nFlushRequests = 0;
  plug.uiParam(HITS, 13);
  check(nFlushRequests > 0, "moving a control asks the host for a flush",
        "%d request(s)", nFlushRequests);

  /* ---- 2. and flush actually delivers ----------------------------------- */
  /* The engine is idle: no process() is coming. flush() is the only channel. */
  nVal = nBegin = nEnd = 0;
  plug.drainUiEvents(&out);
  check(nVal == 1 && lastId == HITS,
        "a control moved while the engine is idle reaches the host",
        "%d value event(s), id %u -> %.4f", nVal, lastId, lastVal);

  /* ---- 3. with the gesture around it ------------------------------------ */
  /* The brackets are what let a host record a drag as a curve rather than a
     jump -- and what tells it which parameter you just touched, which is how
     "assign the thing I am holding" works at all. */
  nVal = nBegin = nEnd = 0;
  plug.uiGesture(HITS, true);
  plug.uiParam(HITS, 19);
  plug.uiGesture(HITS, false);
  plug.drainUiEvents(&out);
  check(nBegin == 1 && nEnd == 1 && nVal == 1,
        "the gesture brackets travel with it",
        "begin %d, value %d, end %d", nBegin, nVal, nEnd);

  /* ---- 4. a burst past the queue keeps its last value -------------------- */
  /* A Randomize is hundreds of edits. Past the queue, the last value moved
     must be the one the engine and the host end on, and a gesture whose begin
     went out must still be closed. */
  nVal = nBegin = nEnd = 0;
  plug.uiGesture(HITS, true);
  for (int i = 0; i < 9000; i++) plug.uiParam(HITS, 1 + (i % 32));
  plug.uiParam(HITS, 23);
  plug.uiGesture(HITS, false);
  plug.drainUiEvents(&out);
  plug.drainUiEvents(&out);
  { double v = 0; plug.getParamValue(HITS, &v);
    check(v == 23, "after a burst bigger than the queue, the value holds", "%g", v); }
  check(nBegin == nEnd, "and every gesture begun is ended", "begin %d, end %d", nBegin, nEnd);

  /* ---- 5. many at once: one hand-over, in its place in the queue -------- */
  /* Randomize and the graph menu send many parameters as one hand-over. An
     edit queued just before it must not land on top of it, and an edit just
     after it must. */
  nVal = nBegin = nEnd = 0;
  const uint32_t MUTES = 12;
  plug.uiParam(HITS, 3);
  plug.uiSetMany({ { HITS, 11 }, { MUTES, 25 } });
  plug.uiParam(MUTES, 30);
  plug.drainUiEvents(&out);
  check(plug.engineValue(HITS) == 11 && plug.engineValue(MUTES) == 30,
        "many at once land in order with the edits around them",
        "Hits %g (want 11), Mutes %g (want 30)", plug.engineValue(HITS), plug.engineValue(MUTES));
  check(nBegin == 0 && nEnd == 0, "and give the host no gesture per parameter",
        "%d begin, %d end", nBegin, nEnd);

  /* ---- 5b. a preset or project load keeps its place too ----------------- */
  /* A knob turned just before a preset loads, both inside one block, used to
     land on top of the preset. */
  auto load = [&](double hits, double mutes) {
    plug.setParamValue(HITS, hits);
    plug.setParamValue(MUTES, mutes);
  };
  plug.uiParam(HITS, 3);
  load(20, 10);
  plug.uiParam(MUTES, 35);
  plug.drainUiEvents(&out);
  check(plug.engineValue(HITS) == 20 && plug.engineValue(MUTES) == 35,
        "a preset lands after the knob moved before it",
        "Hits %g (want 20), Mutes %g (want 35)", plug.engineValue(HITS), plug.engineValue(MUTES));
  plug.uiSetMany({ { HITS, 11 } });
  plug.uiParam(HITS, 5);
  load(21, 12);
  plug.drainUiEvents(&out);
  check(plug.engineValue(HITS) == 21 && plug.engineValue(MUTES) == 12,
        "the same after a Randomize still waiting",
        "Hits %g (want 21), Mutes %g (want 12)", plug.engineValue(HITS), plug.engineValue(MUTES));
  for (int i = 0; i < 9000; i++) plug.uiParam(HITS, 1 + (i % 32));
  load(22, 13);
  plug.uiParam(MUTES, 36);
  plug.drainUiEvents(&out);
  plug.drainUiEvents(&out);
  check(plug.engineValue(HITS) == 22 && plug.engineValue(MUTES) == 36,
        "and with the queue full",
        "Hits %g (want 22), Mutes %g (want 36)", plug.engineValue(HITS), plug.engineValue(MUTES));
  plug.deactivate();
  plug.uiParam(HITS, 6);
  load(23, 14);
  plug.activate(48000, 32, 512);
  plug.drainUiEvents(&out);
  check(plug.engineValue(HITS) == 23, "and while the plugin is switched off",
        "Hits %g (want 23)", plug.engineValue(HITS));

  /* ---- 6. nothing is sent twice ----------------------------------------- */
  /* Draining leaves the queue empty; a second flush with no edits in between
     must be silent, or every idle callback would re-send the last move. */
  nVal = nBegin = nEnd = 0;
  plug.drainUiEvents(&out);
  check(nVal == 0 && nBegin == 0 && nEnd == 0,
        "a second flush with nothing pending sends nothing",
        "%d value, %d gesture", nVal, nBegin + nEnd);

  /* ---- 7. a null output is survivable ------------------------------------ */
  /* flush() may hand us no output queue. Dropping the events is correct; a
     crash is not. */
  plug.uiParam(HITS, 16);
  plug.drainUiEvents(nullptr);
  check(true, "flushing with no output queue does not crash", "");

  printf("\n%s  %d checks, %d failed\n", failed ? "FAIL" : "OK  ",
         passed + failed, failed);
  return failed ? 1 : 0;
}

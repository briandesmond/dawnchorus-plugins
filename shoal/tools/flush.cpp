/* Does a control moved in Shoal's window reach the host, idle or not?
 *
 * Swell's flush check, ported (audit, 2026-12-18). Shoal asked the host for a
 * process() call, which a host does not make for an inactive plugin, so an
 * edit made then waited for the next activation. It asks for a flush now, the
 * call CLAP gives for exactly this. And a burst bigger than the queue (a
 * Randomize is ~340 edits) lost the overflow while the window already showed
 * it; the last value moved must be the one the host and the engine end on.
 *
 * The plugin is linked in directly: uiParam and uiGesture are C++ methods, not
 * part of the CLAP C ABI.
 */
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include "plugin.h"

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
}}

using namespace Shoal;

static int passed = 0, failed = 0;
static void check(bool ok, const char* what, const char* fmt, ...) {
  char detail[256] = "";
  va_list ap; va_start(ap, fmt); vsnprintf(detail, sizeof detail, fmt, ap); va_end(ap);
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail);
  ok ? passed++ : failed++;
}

static int nVal, nBegin, nEnd, nFlushRequests, nProcessRequests;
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
static void on_request_process(const clap_host_t*) { nProcessRequests++; }
static void on_rescan(const clap_host_t*, clap_param_rescan_flags) {}
static const clap_host_params_t HOST_PARAMS = { on_rescan, nullptr, on_request_flush };
static const void* host_ext(const clap_host_t*, const char* id) {
  if (strcmp(id, CLAP_EXT_PARAMS) == 0) return &HOST_PARAMS;
  return nullptr;
}

int main() {
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "flush-probe"; host.vendor = "t"; host.url = "t"; host.version = "1";
  host.get_extension = host_ext;
  host.request_process = on_request_process;

  ShoalPlugin plug(&host);
  plug.init();                 // never activated: the case that waited before

  clap_output_events_t out{};
  out.try_push = capture;
  const uint32_t HITS = laneParamId(0, LaneParam::HITS);

  /* ---- 1. an idle plugin asks for a flush, not a process ----------------- */
  nFlushRequests = nProcessRequests = 0;
  plug.uiParam(HITS, 5);
  check(nFlushRequests > 0, "moving a control asks the host for a flush",
        "%d flush, %d process request(s)", nFlushRequests, nProcessRequests);

  /* ---- 2. and flush delivers it, under the host's id --------------------- */
  nVal = nBegin = nEnd = 0;
  plug.flush(nullptr, &out);
  check(nVal == 1 && lastId == stableId(HITS) && lastVal == 5,
        "a control moved while idle reaches the host", "%d value(s), id %u -> %g",
        nVal, lastId, lastVal);

  /* ---- 3. with the gesture around it ------------------------------------ */
  nVal = nBegin = nEnd = 0;
  plug.uiGesture(HITS, true); plug.uiParam(HITS, 9); plug.uiGesture(HITS, false);
  plug.flush(nullptr, &out);
  check(nBegin == 1 && nEnd == 1 && nVal == 1, "the gesture brackets travel with it",
        "begin %d, value %d, end %d", nBegin, nVal, nEnd);

  /* ---- 4. a burst past the queue keeps its last value -------------------- */
  nVal = nBegin = nEnd = 0;
  plug.uiGesture(HITS, true);
  for (int i = 0; i < 9000; i++) plug.uiParam(HITS, 1 + (i % 32));
  plug.uiParam(HITS, 23);
  plug.uiGesture(HITS, false);
  plug.flush(nullptr, &out);
  plug.flush(nullptr, &out);
  check(plug.paramValue(HITS) == 23, "after a burst bigger than the queue, the window's value holds",
        "%g", plug.paramValue(HITS));
  check(nBegin == nEnd, "and every gesture begun is ended", "begin %d, end %d", nBegin, nEnd);

  /* ---- 5. many at once: one hand-over, in its place in the queue -------- */
  /* Randomize and the lane menu send many parameters as one hand-over. An
     edit queued just before it must not land on top of it, and an edit just
     after it must. */
  nVal = nBegin = nEnd = 0;
  const uint32_t ACC = laneParamId(0, LaneParam::ACCENT);
  plug.uiParam(HITS, 3);
  plug.uiSetMany({ { HITS, 11 }, { ACC, 25 } });
  plug.uiParam(ACC, 30);
  plug.flush(nullptr, &out);
  check(plug.engineValue(HITS) == 11 && plug.engineValue(ACC) == 30,
        "many at once land in order with the edits around them",
        "Hits %g (want 11), Accents %g (want 30)", plug.engineValue(HITS), plug.engineValue(ACC));
  check(nBegin == 0 && nEnd == 0, "and give the host no gesture per parameter",
        "%d begin, %d end", nBegin, nEnd);

  /* ---- 5b. a preset or project load keeps its place too ----------------- */
  /* A knob turned just before a preset loads, both inside one block, used to
     land on top of the preset. */
  plug.activate(48000);
  auto load = [&](double hits, double accents) {
    plug.setParamValue(HITS, hits);
    plug.setParamValue(ACC, accents);
  };
  plug.uiParam(HITS, 3);
  load(20, 10);
  plug.uiParam(ACC, 35);
  plug.flush(nullptr, &out);
  check(plug.engineValue(HITS) == 20 && plug.engineValue(ACC) == 35,
        "a preset lands after the knob moved before it",
        "Hits %g (want 20), Accents %g (want 35)", plug.engineValue(HITS), plug.engineValue(ACC));
  plug.uiSetMany({ { HITS, 11 } });
  plug.uiParam(HITS, 5);
  load(21, 12);
  plug.flush(nullptr, &out);
  check(plug.engineValue(HITS) == 21 && plug.engineValue(ACC) == 12,
        "the same after a Randomize still waiting",
        "Hits %g (want 21), Accents %g (want 12)", plug.engineValue(HITS), plug.engineValue(ACC));
  for (int i = 0; i < 9000; i++) plug.uiParam(HITS, 1 + (i % 32));
  load(22, 13);
  plug.uiParam(ACC, 36);
  plug.flush(nullptr, &out);
  plug.flush(nullptr, &out);
  check(plug.engineValue(HITS) == 22 && plug.engineValue(ACC) == 36,
        "and with the queue full",
        "Hits %g (want 22), Accents %g (want 36)", plug.engineValue(HITS), plug.engineValue(ACC));
  plug.deactivate();
  plug.uiParam(HITS, 6);
  load(23, 14);
  plug.activate(48000);
  plug.flush(nullptr, &out);
  check(plug.engineValue(HITS) == 23, "and while the plugin is switched off",
        "Hits %g (want 23)", plug.engineValue(HITS));

  /* ---- 6. nothing is sent twice ----------------------------------------- */
  nVal = nBegin = nEnd = 0;
  plug.flush(nullptr, &out);
  check(nVal == 0 && nBegin == 0 && nEnd == 0, "a second flush with nothing pending sends nothing",
        "%d value, %d gesture", nVal, nBegin + nEnd);

  plug.uiParam(HITS, 4);
  plug.flush(nullptr, nullptr);
  check(true, "flushing with no output queue does not crash", "");

  printf("\n%s  %d checks, %d failed\n", failed ? "FAIL" : "OK  ", passed + failed, failed);
  return failed ? 1 : 0;
}

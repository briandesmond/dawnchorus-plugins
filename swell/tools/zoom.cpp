/* The plugin asking the HOST for a window size.
 *
 * CLAP's resize protocol runs both ways. The inbound half -- drag, adjust_size,
 * set_size -- is checked in size.c against the loaded bundle. This is the
 * outbound half, clap_host_gui->request_resize, which is what the Size menu
 * uses and the only mechanism the format offers for a plugin to change its own
 * window. The host may refuse, and refusing has to leave everything alone:
 * reporting a size the window never took is worse than not offering the menu.
 *
 * The plugin is linked in directly rather than dlopened, as in flush.cpp:
 * uiRequestScale is a C++ method, not part of the CLAP C ABI.
 */
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include "plugin.h"

// The real GUI is Objective-C++ and wants a window; none of that matters here.
namespace Arpeggio { namespace gui {
Gui* create(SwellPlugin*) { return nullptr; }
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

using namespace Arpeggio;

static int passed = 0, failed = 0;
static void check(bool ok, const char* what, const char* fmt, ...) {
  va_list ap; va_start(ap, fmt);
  char detail[256]; vsnprintf(detail, sizeof detail, fmt, ap); va_end(ap);
  printf("  %-4s %-52s %s\n", ok ? "ok" : "FAIL", what, detail);
  ok ? passed++ : failed++;
}

// --- the host under the plugin ---------------------------------------------
static int      nRequests = 0;
static uint32_t reqW = 0, reqH = 0;
static bool     hostAccepts = true;
static bool     hostOffersGui = true;

static bool on_request_resize(const clap_host_t*, uint32_t w, uint32_t h) {
  nRequests++; reqW = w; reqH = h;
  return hostAccepts;
}
static void on_hints_changed(const clap_host_t*) {}
// resize_hints_changed, request_resize, request_show, request_hide, request_closed
static const clap_host_gui_t HOST_GUI = {
  on_hints_changed, on_request_resize, nullptr, nullptr, nullptr
};
static const void* host_ext(const clap_host_t*, const char* id) {
  if (strcmp(id, CLAP_EXT_GUI) == 0 && hostOffersGui) return &HOST_GUI;
  return nullptr;
}

int main() {
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "zoom-probe"; host.vendor = "t"; host.url = "t"; host.version = "1";
  host.get_extension = host_ext;

  SwellPlugin plug(&host);
  plug.init();

  uint32_t w = 0, h = 0;

  /* ---- 1. a window opens at the menu's 100%: 1.25x the design size ------ */
  plug.guiGetSize(&w, &h);
  check(w == 1200 && h == 599, "before anything is asked, the size is 1200x599",
        "%ux%u", w, h);

  /* ---- 2. the menu asks the host, in pixels ----------------------------- */
  nRequests = 0; hostAccepts = true;
  const bool ok125 = plug.uiRequestScale(1.25);
  check(ok125 && nRequests == 1 && reqW == 1200 && reqH == 599,
        "scale 1.25 (menu 100%) asks the host for 1200x599",
        "%d request(s), %ux%u", nRequests, reqW, reqH);

  /* ---- 3. and an accepted size is what get_size then reports ------------ */
  /* A host that accepts need not call set_size -- the header says so -- so if
     the answer were only recorded there, get_size would still be describing
     the window we had before the menu. */
  plug.guiGetSize(&w, &h);
  check(w == 1200 && h == 599, "an accepted size is what get_size reports after",
        "%ux%u", w, h);

  nRequests = 0;
  plug.uiRequestScale(2.0);
  plug.guiGetSize(&w, &h);
  check(nRequests == 1 && reqW == 1920 && reqH == 958 && w == 1920,
        "scale 2.0 (menu 160%) asks for 1920x958", "%ux%u", reqW, reqH);

  /* ---- 4. a refusal leaves everything where it was ----------------------- */
  /* 200% does not fit on a small screen, and the host says so. The buttons in
     the menu are drawn from the real scale for exactly this reason. */
  hostAccepts = false;
  nRequests = 0;
  const bool refused = plug.uiRequestScale(1.5);
  plug.guiGetSize(&w, &h);
  check(!refused && nRequests == 1 && w == 1920 && h == 958,
        "a refused request changes nothing", "still %ux%u", w, h);
  hostAccepts = true;

  /* ---- 5. nonsense never reaches the host ------------------------------- */
  nRequests = 0;
  const bool zero  = plug.uiRequestScale(0.0);
  const bool neg   = plug.uiRequestScale(-2.0);
  const bool huge  = plug.uiRequestScale(99.0);
  const bool small = plug.uiRequestScale(0.5);   // below the design size
  check(!zero && !neg && !huge && !small && nRequests == 0,
        "a scale out of range is refused without asking the host",
        "%d request(s)", nRequests);

  /* ---- 6. a host with no gui extension ---------------------------------- */
  /* Not every host implements the outbound half. Asking one that does not has
     to be a quiet no, not a crash. */
  hostOffersGui = false;
  const bool noHost = plug.uiRequestScale(1.25);
  plug.guiGetSize(&w, &h);
  check(!noHost && w == 1920 && h == 958,
        "a host that takes no resize requests is a quiet no", "still %ux%u", w, h);
  hostOffersGui = true;

  printf("\n%-5s %d checks, %d failed\n", failed ? "FAIL" : "OK", passed + failed, failed);
  return failed ? 1 : 0;
}

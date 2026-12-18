// Swell's editor: seabed's web view (seabed/webview_mac.h) over this plugin.
// Everything the two products share lives there; what is here is the part
// only Swell has: the playhead with Rotate's position, MTS-ESP's status, and
// the page telling the plugin how tall its design is.
#define SEABED_MENU_TARGET SwellMenuTarget
#define SEABED_WEBVIEW_PREFIX Swell
#include "seabed/webview_mac.h"

#include "gui.h"
#include "plugin.h"

using Swell::SwellPlugin;
using Swell::ParameterManager;

namespace {

struct SwellPage : seabed::webview::Owner {
  explicit SwellPage(SwellPlugin* p) : plugin(p) {}
  SwellPlugin* plugin;
  int lastStep = -2, lastLoop = -1, lastDrift = 0, lastMts = -1;

  uint32_t paramCount() const override { return ParameterManager::TOTAL_PARAMS; }
  double paramValue(uint32_t i) const override { return plugin->pageValue(i); }
  double modValue(uint32_t i) const override { return plugin->modMirrorValue(i); }
  uint8_t indication(uint32_t i) const override { return plugin->indicationValue(i); }
  void setParam(uint32_t id, double v) override { plugin->uiParam(id, v); }
  void gesture(uint32_t id, bool begin) override { plugin->uiGesture(id, begin); }
  void setMany(const std::vector<std::pair<uint32_t, double>>& e) override { plugin->uiSetMany(e); }
  void contextMenu(uint32_t id, int32_t x, int32_t y) override { plugin->uiContextMenu(id, x, y); }
  bool requestScale(double s) override { return plugin->uiRequestScale(s); }
  void ground(int r, int g, int b) override { plugin->uiGround(r, g, b); }
  std::string sequenceText() const override { return plugin->sequenceText(); }
  bool pasteSequence(const char* t) override { return plugin->pasteSequenceText(t); }

  bool message(NSString* type, NSDictionary* d) override {
    if ([type isEqualToString:@"designheight"]) {
      NSNumber* h = d[@"h"];
      if ([h isKindOfClass:[NSNumber class]]) plugin->uiSetDesignHeight(h.unsignedIntValue);
      return true;
    }
    return false;
  }

  void pump(NSMutableString* js, bool reset) override {
    // The playhead moves far more often than any parameter, so it is diffed
    // on its own and only sent when the step actually changes. Rotate's
    // position comes from the engine rather than being recomputed in the page:
    // two implementations of the same sum are two chances to disagree, and
    // they did.
    const int step = plugin->playStep(), loop = plugin->playLoop(), drift = plugin->playDrift();
    if (reset || step != lastStep || loop != lastLoop || drift != lastDrift) {
      lastStep = step; lastLoop = loop; lastDrift = drift;
      [js appendFormat:@"Swell.onPlayhead(%d,%d,%d);", step, loop, drift];
    }
    const int mts = plugin->mtsConnected();
    if (reset || mts != lastMts) {
      lastMts = mts;
      [js appendFormat:@"Swell.onTuning(%d);", mts];
    }
  }
};

}  // namespace

namespace Swell {

struct Gui { seabed::webview::View* v = nullptr; };

namespace gui {

Gui* create(SwellPlugin* owner) {
  const seabed::webview::Config cfg = {
    @"Swell", @"swell", "Swell", "Swell " DC_VERSION,
    WIDTH, HEIGHT, OPEN_WIDTH, OPEN_HEIGHT };
  seabed::webview::View* v = seabed::webview::create(new SwellPage(owner), cfg);
  if (!v) return nullptr;
  return new Gui{v};
}
void destroy(Gui* g) { if (!g) return; seabed::webview::destroy(g->v); delete g; }
void park(Gui* g)    { if (g) seabed::webview::park(g->v); }
void resume(Gui* g)  { if (g) seabed::webview::resume(g->v); }
bool setParent(Gui* g, void* parent) { return g && seabed::webview::setParent(g->v, parent); }
void setSize(Gui* g, uint32_t w, uint32_t h) { if (g) seabed::webview::setSize(g->v, w, h); }
void setGround(Gui* g, int r, int gr, int b) { if (g) seabed::webview::setGround(g->v, r, gr, b); }
void show(Gui* g) { if (g) seabed::webview::show(g->v); }
void hide(Gui* g) { if (g) seabed::webview::hide(g->v); }

}  // namespace gui
}  // namespace Swell

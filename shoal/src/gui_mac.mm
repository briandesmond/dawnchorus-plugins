// Shoal's editor: seabed's web view (seabed/webview_mac.h) over this plugin.
// Everything the two products share lives there; what is here is the part
// only Shoal has: a playhead and a step marker per lane, the note map, and
// the layout handshake.
#define SEABED_MENU_TARGET ShoalMenuTarget
#define SEABED_WEBVIEW_PREFIX Shoal
#include "seabed/webview_mac.h"

#include "gui.h"
#include "plugin.h"

using Shoal::ShoalPlugin;
using Shoal::ParameterManager;

namespace {

struct ShoalPage : seabed::webview::Owner {
  explicit ShoalPage(ShoalPlugin* p) : plugin(p) {}
  ShoalPlugin* plugin;
  int lastStep = -2, lastLoop = -1;
  uint32_t lastFire[Shoal::LANES] = {0};
  int lastCol[Shoal::LANES] = {-2, -2, -2, -2, -2, -2, -2, -2};

  uint32_t paramCount() const override { return ParameterManager::TOTAL_PARAMS; }
  double paramValue(uint32_t i) const override { return plugin->mirrorValue(i); }
  double modValue(uint32_t i) const override { return plugin->modMirrorValue(i); }
  uint8_t indication(uint32_t i) const override { return plugin->paramIndication(i); }
  void setParam(uint32_t id, double v) override { plugin->uiParam(id, v); }
  void gesture(uint32_t id, bool begin) override { plugin->uiGesture(id, begin); }
  void setMany(const std::vector<std::pair<uint32_t, double>>& e) override { plugin->uiSetMany(e); }
  void contextMenu(uint32_t id, int32_t x, int32_t y) override { plugin->uiContextMenu(id, x, y); }
  bool requestScale(double s) override { return plugin->uiRequestScale(s); }
  void ground(int r, int g, int b) override { plugin->uiGround(r, g, b); }
  std::string sequenceText() const override { return plugin->sequenceText(); }
  bool pasteSequence(const char* t) override { return plugin->pasteSequenceText(t); }

  bool message(NSString* type, NSDictionary* d) override {
    if ([type isEqualToString:@"noteMap"]) {
      NSNumber* m = d[@"map"];
      if ([m isKindOfClass:[NSNumber class]]) plugin->uiNoteMap(m.intValue);
      return true;
    }
    return false;
  }

  void loaded(NSMutableString* js) override {
    // Layout handshake: the page compares this with its own tables and shows
    // a banner instead of smearing knobs onto the wrong slots.
    [js appendFormat:@"Shoal.onHello(%u,%u,%u);",
        (unsigned)ParameterManager::TOTAL_PARAMS, (unsigned)Shoal::GLOBAL_COUNT,
        (unsigned)Shoal::LANE_PARAMS];
    // The note map a new Shoal starts on, so double-click resets a note to it.
    [js appendFormat:@"Shoal.onNoteMap(%d);", plugin->rememberedNoteMap()];
  }

  void pump(NSMutableString* js, bool reset) override {
    // The playhead moves far more often than any parameter, so it is diffed
    // on its own and only sent when the step actually changes.
    const int step = plugin->playStep(), loop = plugin->playLoop();
    if (reset || step != lastStep || loop != lastLoop) {
      lastStep = step; lastLoop = loop;
      [js appendFormat:@"Shoal.onPlayhead(%d,%d);", step, loop];
    }
    // Each lane lights its own step, because each lane runs on its own clock --
    // a x2 lane is somewhere else entirely from a x1 one, and a single playhead
    // column would light the wrong note on both. A fire is an event, not a
    // state, so a reload marks where each lane is but does not replay a hit.
    for (int L = 0; L < Shoal::LANES; L++) {
      const uint32_t seq = plugin->fireSeq(L);
      if (seq == lastFire[L]) continue;
      lastFire[L] = seq;
      if (!reset) [js appendFormat:@"Shoal.onFire(%d,%d);", L, plugin->firePos(L)];
    }
    // And where each lane is, on its own clock, for its own step marker.
    for (int L = 0; L < Shoal::LANES; L++) {
      const int col = plugin->laneColumn(L);
      if (!reset && col == lastCol[L]) continue;
      lastCol[L] = col;
      [js appendFormat:@"Shoal.onLaneStep(%d,%d);", L, col];
    }
  }
};

}  // namespace

namespace Shoal {

struct Gui { seabed::webview::View* v = nullptr; };

namespace gui {

Gui* create(ShoalPlugin* owner) {
  const seabed::webview::Config cfg = {
    @"Shoal", @"shoal", "Shoal", "Shoal " DC_VERSION,
    WIDTH, HEIGHT, OPEN_WIDTH, OPEN_HEIGHT };
  seabed::webview::View* v = seabed::webview::create(new ShoalPage(owner), cfg);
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
}  // namespace Shoal

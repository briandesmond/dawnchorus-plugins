#pragma once
#include <cstdint>
#include <seabed/window.h>

namespace Shoal {

class ShoalPlugin;
struct Gui;

namespace gui {

// The design size, and also the minimum: the layout is dense and does not
// reflow, so it scales up rather than shrinking below this.
//
// 410, not Swell's 520: eight lanes of SQUARE 23px cells is 184px, and the
// picker banks Swell spends 200px on do not exist here -- Shoal has no pattern
// bank by design. 23px also happens to be Swell's own lane height to within a
// tenth of a pixel, so the two windows share a row rhythm.
constexpr uint32_t WIDTH  = 960;
// 421, not 410: the lane stack gained an 11px header naming the two gutters,
// and nothing was given up for it -- so the bottom lane hung 11px below the
// panel it lives in. The grid cell stays square at 23px; the window absorbs it.
constexpr uint32_t HEIGHT = 421;
// The size a new window opens at: the design size at seabed::DEFAULT_SCALE,
// which the Size menu calls 100%.
constexpr uint32_t OPEN_WIDTH  = seabed::openSize(WIDTH);
constexpr uint32_t OPEN_HEIGHT = seabed::openSize(HEIGHT);

Gui* create(ShoalPlugin* owner);
void destroy(Gui* g);
// Closing the window parks the editor rather than destroying it, so reopening
// does not build a new web view. resume() brings a parked one back.
void park(Gui* g);
void resume(Gui* g);
bool setParent(Gui* g, void* parent);
void setSize(Gui* g, uint32_t w, uint32_t h);
void setGround(Gui* g, int r, int gr, int b);
void show(Gui* g);
void hide(Gui* g);
// Runs a line of the page's script (main thread). Nothing without an editor.
void eval(Gui* g, const char* js);

} // namespace gui
} // namespace Shoal

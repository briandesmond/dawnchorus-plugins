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

#define SEABED_GUI_OWNER ShoalPlugin
#include <seabed/gui_api.inc>
#undef SEABED_GUI_OWNER

} // namespace gui
} // namespace Shoal

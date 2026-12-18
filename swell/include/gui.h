#pragma once

#include <cstdint>
#include <seabed/window.h>

namespace Swell {

class SwellPlugin;

// Opaque handle to the platform web view. Implemented in gui_mac.mm.
// Every entry point here is main-thread only.
struct Gui;

namespace gui {

// The design size, and also the minimum: the layout is dense and does not
// reflow, so it scales up rather than shrinking below this.
constexpr uint32_t WIDTH  = 960;
// 520, not 548: the pattern preview strips are gone (36px), and the picker grid
// gap went from 4px to the interface's standard 8px (+8px), so the window gives
// the thumbnails back exactly the size they had.
// 479: six banks of eight patterns is the default picker layout, which is
// one 33px cell row and its 8px gap shorter than four banks of twelve. The
// 4x3 layout is still offered in Settings and asks the host for 520.
constexpr uint32_t HEIGHT = 479;
// The size a new window opens at: the design size at seabed::DEFAULT_SCALE,
// which the Size menu calls 100%.
constexpr uint32_t OPEN_WIDTH  = seabed::openSize(WIDTH);
constexpr uint32_t OPEN_HEIGHT = seabed::openSize(HEIGHT);

#define SEABED_GUI_OWNER SwellPlugin
#include <seabed/gui_api.inc>
#undef SEABED_GUI_OWNER

} // namespace gui
} // namespace Swell

#pragma once
// Seabed: what both products know about their own window.
//
// The design SIZE is a product's own business -- Swell is 960x520, Shoal
// 960x410, and they are different because they hold different things. Every
// rule AROUND that size is shared, and was not: the two had drifted to
// different floors (1.0 and 0.5), different ceilings (none and 4.0) and
// different ladders (four steps and fourteen), so the same family of plugins
// answered "how big can I be" two different ways and one of them was stale.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace seabed {

// How far a window may be scaled from its design size. Half is the floor
// because how small is legible is the user's call on their own display, and
// every plugin they own lets them make it; 4x is the ceiling because past that
// a fixed layout is showing nothing extra.
constexpr double MIN_SCALE = 0.5;
constexpr double MAX_SCALE = 4.0;

// The size a new window opens at, and what the Size menu calls 100%. The
// interface was drawn at 960 wide, but on the screens it runs on it reads best
// a quarter larger, so that is the size people should meet first and the one
// the ladder counts from. The scale itself stays relative to the design size,
// so the floor, the ceiling and a saved window size all mean what they did.
constexpr double DEFAULT_SCALE = 1.25;

constexpr uint32_t openSize(uint32_t design) {
  return static_cast<uint32_t>(design * DEFAULT_SCALE + 0.5);
}

inline bool scaleAllowed(double s) {
  return s >= MIN_SCALE && s <= MAX_SCALE;
}

// The host proposes a size; this is the nearest one the plugin can draw. The
// aspect ratio is held, because the layout is dense and does not reflow -- it
// scales rather than rearranging.
//
// The scale is the geometric mean of the two ratios: the window on the
// diagonal with the same AREA as the rectangle the host asked for. It depends
// on the request alone, never on the size the window is at now.
//
// It used to depend on the current size. "The edge you dragged wins" compared
// how far each dimension moved from the current size and followed whichever
// moved further. A corner drag broke it: the pointer is almost never on the
// aspect diagonal, so after a step that followed the height the width was now
// the one far from the pointer, the next step followed the width, and the
// window jumped between two sizes on every mouse event -- a third of its size
// at a time in Bitwig, which read as violent flicker. A rule that only looks at
// the request cannot alternate: the same pointer gives the same window.
//
// An edge drag still works both ways. The host passes the untouched dimension
// at the window's current size, so each step moves the window part of the way
// toward the edge and the next step closes the rest -- it follows the mouse,
// out or in, a pixel or two behind.
inline void adjustToDesign(uint32_t designW, uint32_t designH,
                           uint32_t* w, uint32_t* h) {
  if (!w || !h || designW == 0 || designH == 0) return;
  const double kw = static_cast<double>(*w) / designW;
  const double kh = static_cast<double>(*h) / designH;
  double k = (kw > 0.0 && kh > 0.0) ? std::sqrt(kw * kh) : std::max(kw, kh);
  k = std::clamp(k, MIN_SCALE, MAX_SCALE);
  *w = static_cast<uint32_t>(designW * k + 0.5);
  *h = static_cast<uint32_t>(designH * k + 0.5);
}

} // namespace seabed

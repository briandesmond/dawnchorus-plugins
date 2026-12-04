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

inline bool scaleAllowed(double s) {
  return s >= MIN_SCALE && s <= MAX_SCALE;
}

// The host proposes a size; this is the nearest one the plugin can draw. The
// aspect ratio is held, because the layout is dense and does not reflow -- it
// scales rather than rearranging.
//
// THE EDGE YOU DRAGGED WINS. Taking the smaller of the two ratios is the
// obvious implementation and it is wrong to use: drag the bottom edge down and
// the window snaps back to its old height, because the untouched width still
// says "this size". Comparing how far each dimension moved from where it was
// says which edge the mouse is actually on, and follows that one.
//
// This is Swell's, recovered from a backup after the obvious version replaced
// it here and its own test caught the regression within a minute.
inline void adjustToDesign(uint32_t designW, uint32_t designH,
                           uint32_t currentW, uint32_t currentH,
                           uint32_t* w, uint32_t* h) {
  if (!w || !h || designW == 0 || designH == 0) return;
  const double movedW = std::fabs(static_cast<double>(*w) - currentW) / designW;
  const double movedH = std::fabs(static_cast<double>(*h) - currentH) / designH;
  double k = movedW >= movedH ? static_cast<double>(*w) / designW
                              : static_cast<double>(*h) / designH;
  k = std::clamp(k, MIN_SCALE, MAX_SCALE);
  *w = static_cast<uint32_t>(designW * k + 0.5);
  *h = static_cast<uint32_t>(designH * k + 0.5);
}

} // namespace seabed

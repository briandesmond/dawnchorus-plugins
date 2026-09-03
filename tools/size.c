/* The window-size contract.
 *
 * Two kinds of host resize a plugin. One asks -- adjust_size, then set_size --
 * and gets a window snapped onto the 960x479 diagonal. The other, Reaper among
 * them, resizes the view it handed us and tells us nothing. Swell used to
 * answer both with the same constant: get_size reported the design size
 * whatever the window was actually doing, and set_size refused anything
 * smaller, so in Reaper the interface hung off the right and bottom edges,
 * clipped rather than scaled.
 *
 * What can be checked here is the arithmetic and the answers -- no window is
 * opened, so this runs headless like every other suite.
 */
#include <math.h>
#include "harness.h"

/* The scale used to be snapped to a sixteenth here, so that an 8px gap came out
 * a whole number of device pixels. A sixteenth of 960 is 60 pixels, so the
 * window lurched in 60px steps under the mouse; the page now rounds its spacing
 * to whole device pixels at whatever scale it is given, and the window is free
 * to follow your hand. What is checked here is that it DOES follow: a one-pixel
 * request moves the window by about a pixel, not by sixty or by nothing. */

int main(int argc, char** argv){
  (void)argc;
  hz_boot(argv[1]);

  const clap_plugin_gui_t* g = (const clap_plugin_gui_t*)
    hz_plugin->get_extension(hz_plugin, CLAP_EXT_GUI);
  hz_checkf(g != NULL, "the gui extension is offered", "");
  if (!g){ hz_shutdown(); return hz_report(); }

  const char* api = NULL; bool floating = true;
  const bool pref = g->get_preferred_api(hz_plugin, &api, &floating);
  hz_checkf(pref && !floating && api && strcmp(api, CLAP_WINDOW_API_COCOA) == 0,
            "embedded Cocoa, never floating",
            "api %s, floating %d", api ? api : "(none)", (int)floating);

  hz_checkf(g->can_resize(hz_plugin), "the window resizes", "");

  clap_gui_resize_hints_t h; memset(&h, 0, sizeof h);
  const bool hints = g->get_resize_hints(hz_plugin, &h);
  hz_checkf(hints && h.preserve_aspect_ratio &&
            h.aspect_ratio_width == 960 && h.aspect_ratio_height == 479,
            "and holds the 960:479 shape",
            "%u:%u, preserve %d", h.aspect_ratio_width, h.aspect_ratio_height,
            (int)h.preserve_aspect_ratio);

  /* Before a window exists, the design size is the honest answer. */
  uint32_t w = 0, hh = 0;
  hz_checkf(g->get_size(hz_plugin, &w, &hh) && w == 960 && hh == 479,
            "with no window open, the size is the design size",
            "%ux%u", w, hh);

  /* A host that asks is told the floor, which is HALF the design size.
   *
   * It used to be the design size itself, on the reasoning that a dense
   * layout should not shrink. That is the user's call on their own display,
   * and every plugin they own lets them make it -- so the floor moved to 50%
   * when the rule became seabed's and shared with Shoal. */
  w = 400; hh = 200;
  g->adjust_size(hz_plugin, &w, &hh);
  hz_checkf(w == 480 && hh == 240, "a smaller window is pushed back up to the floor",
            "400x200 became %ux%u", w, hh);

  /* And it really is a floor, not merely a nearest step. */
  w = 100; hh = 50;
  g->adjust_size(hz_plugin, &w, &hh);
  hz_checkf(w == 480 && hh == 240, "and nothing gets below it",
            "100x50 became %ux%u", w, hh);

  /* The ceiling holds too, so a host cannot ask for a window the layout has
   * nothing more to put in. */
  w = 96000; hh = 52000;
  g->adjust_size(hz_plugin, &w, &hh);
  hz_checkf(w == 3840 && hh == 1916, "and nothing gets above the ceiling",
            "96000x52000 became %ux%u", w, hh);

  /* The edge under the mouse is the one that moved furthest from the size we
   * are at now, and it is the one that decides. Both directions, because
   * taking the larger ratio instead let the untouched dimension hold the
   * window open against an edge dragged inward. */
  w = 960; hh = 900;
  g->adjust_size(hz_plugin, &w, &hh);
  hz_checkf(hh >= 900 && w > 960, "dragging the bottom edge takes the width with it",
            "960x900 became %ux%u", w, hh);

  w = 1600; hh = 479;
  g->adjust_size(hz_plugin, &w, &hh);
  hz_checkf(w >= 1560 && hh > 479, "and dragging the right edge takes the height",
            "1600x479 became %ux%u", w, hh);

  /* The one that matters for how a drag FEELS: a small move of the mouse is a
   * small move of the window. The old sixteenth snapping answered a 1px drag
   * with either 0 or 60. */
  int stuck = 0, lurched = 0;
  for (uint32_t rw = 1000; rw <= 2000; rw += 1){
    uint32_t aw = rw, ah = 479;   /* the current height: only the width moves */
    g->adjust_size(hz_plugin, &aw, &ah);
    const double off = fabs((double)aw - rw);
    if (off > 1.0) { if (aw == 960) stuck++; else lurched++; }
  }
  hz_checkf(stuck == 0 && lurched == 0,
            "a one-pixel drag moves the window one pixel, at every width",
            "%d stuck, %d lurched", stuck, lurched);

  /* Whatever is asked for, the result is still on the diagonal. */
  int offShape = 0;
  for (uint32_t rw = 700; rw <= 2400; rw += 37){
    for (uint32_t rh = 380; rh <= 1400; rh += 53){
      uint32_t aw = rw, ah = rh;
      if (!g->adjust_size(hz_plugin, &aw, &ah)) { offShape++; continue; }
      const double k = (double)aw / 960.0;
      /* +-1px: the two edges are rounded independently. */
      if (fabs((double)ah - 479.0 * k) > 1.0) offShape++;
    }
  }
  hz_checkf(offShape == 0, "every adjusted size lands on the 960:479 diagonal",
            "%d off-shape", offShape);

  /* The Reaper case: a size we would never have chosen is still taken, because
   * refusing it does not stop the host -- it only leaves the interface clipped
   * against an edge instead of scaled into the window. */
  hz_checkf(g->set_size(hz_plugin, 640, 347),
            "a window smaller than the design size is accepted, not refused", "");
  hz_checkf(g->set_size(hz_plugin, 1920, 1040), "and so is a much larger one", "");
  hz_checkf(!g->set_size(hz_plugin, 0, 0), "a zero size is refused", "");

  hz_shutdown();
  return hz_report();
}

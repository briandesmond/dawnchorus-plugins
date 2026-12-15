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

  /* Before a window exists, the answer is the size one opens at: 1.25x the
     design size, which the Size menu calls 100%. */
  uint32_t w = 0, hh = 0;
  hz_checkf(g->get_size(hz_plugin, &w, &hh) && w == 1200 && hh == 599,
            "with no window open, the size is the opening size (menu 100%)",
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

  /* A host drives a drag as a loop: the pointer proposes a size, adjust_size
   * answers, set_size takes the answer, and the next proposal starts from the
   * window as it now is. drag() plays that loop for one step. */
#define DRAG(pw, ph, cw, ch) do { uint32_t _w = (pw), _h = (ph);              \
    g->adjust_size(hz_plugin, &_w, &_h); g->set_size(hz_plugin, _w, _h);      \
    (cw) = _w; (ch) = _h; } while (0)

  /* Dragging one edge: the host passes the other dimension at the window's
   * current size. The window has to follow that edge, out and back in. */
  {
    uint32_t cw = 960, ch = 479;
    for (int i = 0; i < 40; i++) DRAG(cw, 900, cw, ch);
    hz_checkf(ch >= 898 && ch <= 902 && cw > 960,
              "dragging the bottom edge down takes the width with it",
              "ended at %ux%u", cw, ch);
    for (int i = 0; i < 40; i++) DRAG(cw, 600, cw, ch);
    hz_checkf(ch >= 598 && ch <= 602,
              "and dragging it back up shrinks the window again",
              "ended at %ux%u", cw, ch);
    for (int i = 0; i < 40; i++) DRAG(1600, ch, cw, ch);
    hz_checkf(cw >= 1598 && cw <= 1602 && ch > 479,
              "and dragging the right edge takes the height",
              "ended at %ux%u", cw, ch);
    for (int i = 0; i < 40; i++) DRAG(1100, ch, cw, ch);
    hz_checkf(cw >= 1098 && cw <= 1102,
              "and dragging it back in shrinks the window",
              "ended at %ux%u", cw, ch);
  }

  /* The flicker. A corner drag where the pointer is off the 960:479 diagonal,
   * which is nearly every corner drag. The old rule followed whichever edge
   * had moved furthest from the CURRENT size, so the window jumped between two
   * sizes on every mouse event. The pointer moves steadily outward here, so
   * the window must grow steadily: never shrink, never jump. */
  {
    uint32_t cw = 960, ch = 479, pw = cw, reversals = 0, biggest = 0;
    for (int i = 0; i < 300; i++){
      pw = cw;
      DRAG(1000 + 3 * i, 560 + 3 * i, cw, ch);
      if (i > 0 && cw < pw) reversals++;
      if (i > 0 && cw - pw > biggest && cw > pw) biggest = cw - pw;
    }
    hz_checkf(reversals == 0 && biggest <= 8,
              "a corner drag off the diagonal grows smoothly, never back and forth",
              "%u reversals, largest step %upx", reversals, biggest);
  }

  /* The same pointer always gives the same window, whatever size it is at. */
  {
    uint32_t a = 1500, b = 900, c = 1500, d = 900;
    g->set_size(hz_plugin, 960, 479);  g->adjust_size(hz_plugin, &a, &b);
    g->set_size(hz_plugin, 2400, 1198); g->adjust_size(hz_plugin, &c, &d);
    hz_checkf(a == c && b == d, "the answer depends on the request, not the window",
              "%ux%u from 960x479, %ux%u from 2400x1198", a, b, c, d);
  }

  /* How a drag FEELS: a small move of the mouse is a small move of the window.
   * The old sixteenth snapping answered a 1px drag with either 0 or 60. */
  {
    uint32_t cw = 1000, ch = 499, prev = cw, worst = 0;
    g->set_size(hz_plugin, cw, ch);
    for (uint32_t rw = 1000; rw <= 2000; rw += 1){
      prev = cw;
      DRAG(rw, ch, cw, ch);
      const uint32_t step = cw > prev ? cw - prev : prev - cw;
      if (step > worst) worst = step;
    }
    hz_checkf(worst <= 2 && cw >= 1990,
              "a one-pixel drag moves the window about a pixel, at every width",
              "largest step %upx, ended at %u", worst, cw);
  }
#undef DRAG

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

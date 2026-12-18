// Seabed: the editor's entry points, the same in every product (audit,
// 2026-12-18: each product's gui.h was the same file apart from its names).
//
// Not a header on its own. A product's gui.h defines SEABED_GUI_OWNER (its
// plugin class), declares `struct Gui;` and includes this inside its own
// `namespace gui`, next to its design size. seabed/webview_mac.h implements
// them. Every entry point is main-thread only; Gui is an opaque handle to
// the platform web view.

Gui* create(SEABED_GUI_OWNER* owner);
void destroy(Gui* g);
// Closing the window parks the editor rather than destroying it, so reopening
// does not build a new web view. resume() brings a parked one back.
void park(Gui* g);
void resume(Gui* g);
// parent is the host's NSView*, from clap_window.cocoa.
bool setParent(Gui* g, void* parent);
void setSize(Gui* g, uint32_t w, uint32_t h);
// The colour WebKit paints behind the page, so a window growing faster than
// the page repaints shows the interface's ground rather than the host's.
void setGround(Gui* g, int r, int gr, int b);
void show(Gui* g);
void hide(Gui* g);

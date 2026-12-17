#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <QuartzCore/QuartzCore.h>   // CATransaction, to stop implicit animation

#include <dlfcn.h>
#include <array>
#include <cmath>

#include "gui.h"

// The settings menu, shared with the other product. The class name is ours
// so both plugins can live in one host process.
#define SEABED_MENU_TARGET ShoalMenuTarget
#include "seabed/menu_mac.h"
#include "plugin.h"

using Shoal::ShoalPlugin;
using Shoal::ParameterManager;

// ---------------------------------------------------------------------------
// Script message handler: the page posts {type,id,value} to
// window.webkit.messageHandlers.shoal. Runs on the main thread.
// ---------------------------------------------------------------------------
// A plain WKWebView answers NO to acceptsFirstMouse:, so a click arriving while
// the plugin window is not key is swallowed by the activation -- which is why
// the interface needed clicking twice: once to focus the window, once to reach
// the control. Accepting the first mouse makes that first click land.
@interface ShoalWebView : WKWebView
@end
@implementation ShoalWebView
- (BOOL)acceptsFirstMouse:(NSEvent*)event { (void)event; return YES; }
// WebKit's own right-click menu (Reload and the rest) is no part of a plugin.
- (void)willOpenMenu:(NSMenu*)menu withEvent:(NSEvent*)event {
  (void)event;
  seabed::menu::stripWebKitMenu(menu);
}
@end

@interface ShoalBridge : NSObject <WKScriptMessageHandler, WKNavigationDelegate>
@property (nonatomic, assign) ShoalPlugin* owner;
// Set when WebKit had to reload the page, so the poll sends every value again.
@property (nonatomic, assign) BOOL reloaded;
// The page and the folder it may read, kept so a dead page can be loaded again.
@property (nonatomic, strong) NSURL* pageURL;
@property (nonatomic, strong) NSURL* readURL;
// When the recent terminations started, and how many since, to back off a loop.
@property (nonatomic, assign) CFAbsoluteTime crashWindow;
@property (nonatomic, assign) int crashes;
// When the poll should load the page again; 0 when nothing is pending.
@property (nonatomic, assign) CFAbsoluteTime reloadAt;
@end

#define LOG_NAME @"Shoal"

@implementation ShoalBridge
// The web content process can die under the page: macOS may end one it thinks
// is idle while the editor is parked, and WebKit kills it when its GPU process
// stops answering (seen when coreaudiod is slow, since the GPU process connects
// to CoreAudio as it starts). Load the page again, or the window stays blank.
//
// Load it, don't reload it. When the process died before the first load
// finished there is no history item, and -reload answers "no current item to
// reload" and does nothing: that left both editors white for minutes.
//
// If it keeps dying, wait a few seconds between tries rather than spinning up
// a new process every time WebKit kills the last one. The poll timer does the
// load, not a dispatched block: the timer is invalidated when the editor goes,
// and a queued block could run after the host has unloaded this library.
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)webView {
  (void)webView;
  self.reloaded = YES;
  const CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
  if (now - self.crashWindow > 60.0) { self.crashWindow = now; self.crashes = 0; }
  self.crashes = self.crashes + 1;
  self.reloadAt = now + (self.crashes > 3 ? 5.0 : 0.0);
  NSLog(@"%@: editor page process ended (%d in the last minute); loading it again",
        LOG_NAME, self.crashes);
}
- (void)userContentController:(WKUserContentController*)controller
      didReceiveScriptMessage:(WKScriptMessage*)message {
  (void)controller;
  if (!self.owner) return;
  if (![message.body isKindOfClass:[NSDictionary class]]) return;

  NSDictionary* d = (NSDictionary*)message.body;
  NSString* type  = d[@"type"];
  if (![type isKindOfClass:[NSString class]]) return;

  // The settings menu (seabed/menu_mac.h). popUp() returns only once the
  // menu has closed, so the editor may have been destroyed meanwhile: keep
  // this bridge and the web view alive across it, and answer the page only
  // if the editor is still there (destroy() clears owner).
  if ([type isEqualToString:@"menu"]) {
    __attribute__((objc_precise_lifetime)) ShoalBridge* keep = self;
    WKWebView* web = message.webView;
    const NSInteger tag = seabed::menu::popUp(web, d);
    if (keep.owner == nullptr || web == nil) return;
    [web evaluateJavaScript:[NSString stringWithFormat:@"Seabed.menuDone(%ld);", (long)tag]
          completionHandler:nil];
    return;
  }
  // The messages that are about the window or the person rather than a
  // parameter, so they carry no parameter id and are answered before one is
  // required.
  // Copy Patch / Paste Patch from the settings menu: the patch as preset
  // text on the clipboard, to share in a message (seabed/patchtext.h).
  if ([type isEqualToString:@"copyPatch"]) {
    const std::string t = self.owner->patchText();
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    [pb clearContents];
    [pb setString:[NSString stringWithUTF8String:t.c_str()] forType:NSPasteboardTypeString];
    return;
  }
  if ([type isEqualToString:@"pastePatch"]) {
    NSString* t = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    if (t != nil) self.owner->pastePatchText(t.UTF8String);
    return;
  }
  if ([type isEqualToString:@"resize"]) {
    NSNumber* s = d[@"scale"];
    if ([s isKindOfClass:[NSNumber class]]) self.owner->uiRequestScale(s.doubleValue);
    return;
  }
  if ([type isEqualToString:@"ground"]) {
    NSNumber* r = d[@"r"], *g = d[@"g"], *b = d[@"b"];
    if ([r isKindOfClass:[NSNumber class]] && [g isKindOfClass:[NSNumber class]] &&
        [b isKindOfClass:[NSNumber class]])
      self.owner->uiGround(r.intValue, g.intValue, b.intValue);
    return;
  }

  if ([type isEqualToString:@"noteMap"]) {
    NSNumber* m = d[@"map"];
    if ([m isKindOfClass:[NSNumber class]]) self.owner->uiNoteMap(m.intValue);
    return;
  }

  NSNumber* pid = d[@"id"];
  if (![pid isKindOfClass:[NSNumber class]]) return;

  const uint32_t id = pid.unsignedIntValue;
  if ([type isEqualToString:@"param"]) {
    NSNumber* v = d[@"value"];
    if ([v isKindOfClass:[NSNumber class]]) self.owner->uiParam(id, v.doubleValue);
  } else if ([type isEqualToString:@"gestureBegin"]) {
    self.owner->uiGesture(id, true);
  } else if ([type isEqualToString:@"gestureEnd"]) {
    self.owner->uiGesture(id, false);
  } else if ([type isEqualToString:@"contextmenu"]) {
    // The page's own items for that menu (seabed/knobmenu.h).
    self.owner->knobMenu.begin(Shoal::stableId(id), id);   // the host knows it by its stable id
    NSArray* items = d[@"items"];
    if ([items isKindOfClass:[NSArray class]])
      for (NSDictionary* it in items) {
        if (![it isKindOfClass:[NSDictionary class]]) continue;
        NSNumber* a = it[@"action"]; NSString* t = it[@"title"];
        if ([a isKindOfClass:[NSNumber class]] && [t isKindOfClass:[NSString class]])
          self.owner->knobMenu.add(a.unsignedIntValue, t.UTF8String);
      }
    NSNumber* x = d[@"x"]; NSNumber* y = d[@"y"];
    if ([x isKindOfClass:[NSNumber class]] && [y isKindOfClass:[NSNumber class]])
      self.owner->uiContextMenu(id, x.intValue, y.intValue);
  }
}
@end

namespace Shoal {

struct Gui {
  ShoalPlugin*  owner   = nullptr;
  WKWebView*     web     = nil;
  ShoalBridge*  bridge  = nil;
  NSTimer*       timer   = nil;
  // The size the host last asked for, which is what get_size has to answer.
  uint32_t       w       = gui::OPEN_WIDTH;
  uint32_t       h       = gui::OPEN_HEIGHT;
  bool           loaded  = false;
  // The host's container and its window, painted the interface's ground
  // while the editor is in them (see paintHost). Weak: they are the host's.
  __weak NSView*   host      = nil;
  __weak NSWindow* hostWin   = nil;
  NSColor*         winColor  = nil;   // the window's own colour, put back on leave
  NSColor*         ground    = nil;
  // When create() started, for the load time written to the system log.
  CFAbsoluteTime started = 0;
  std::array<double, ParameterManager::TOTAL_PARAMS> lastSent{};
  // 0xFF so the first pump always sends, even when the answer is "nothing set".
  int lastStep = -2;
  int lastLoop = -1;
  uint32_t lastFire[Shoal::LANES] = {0};
  int lastCol[Shoal::LANES] = {-2, -2, -2, -2, -2, -2, -2, -2};
  double   lastMod[ParameterManager::TOTAL_PARAMS] = {0};
  uint8_t  lastInd[ParameterManager::TOTAL_PARAMS] = {0xFF};
};

namespace {

// The bundle is found from this dylib's own path rather than by identifier, so
// it works no matter how the host loaded us:
//   .../Shoal.clap/Contents/MacOS/<binary>  ->  .../Contents/Resources
NSString* resourceDirectory() {
  Dl_info info;
  if (dladdr(reinterpret_cast<const void*>(&resourceDirectory), &info) == 0) return nil;
  if (info.dli_fname == nullptr) return nil;

  NSString* binary   = [NSString stringWithUTF8String:info.dli_fname];
  NSString* macosDir = [binary stringByDeletingLastPathComponent];
  NSString* contents = [macosDir stringByDeletingLastPathComponent];
  return [contents stringByAppendingPathComponent:@"Resources"];
}

// Push any parameter the audio thread has changed out to the page. Values the
// page itself just sent are already correct there, and lastSent keeps us from
// echoing them back mid-drag.
void pumpToPage(Gui* g) {
  if (!g || !g->loaded || g->web == nil || g->owner == nullptr) return;

  NSMutableString* js = nil;
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    const double v = g->owner->mirrorValue(i);
    if (std::fabs(v - g->lastSent[i]) < 1e-9) continue;
    g->lastSent[i] = v;
    if (js == nil) js = [NSMutableString string];
    [js appendFormat:@"Shoal.onParam(%u,%.10g);", i, v];
  }
  // The playhead moves far more often than any parameter, so it is diffed
  // separately and only sent when the step actually changes.
  const int step  = g->owner->playStep();
  const int loop  = g->owner->playLoop();
  if (step != g->lastStep || loop != g->lastLoop) {
    g->lastStep = step; g->lastLoop = loop;
    if (js == nil) js = [NSMutableString string];
    [js appendFormat:@"Shoal.onPlayhead(%d,%d);", step, loop];
  }

  // How far modulation has pushed each control. Diffed like the values, so a
  // steady modulator does not re-send the same number sixty times a second.
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    const double m = g->owner->modMirrorValue(i);
    if (std::fabs(m - g->lastMod[i]) < 1e-9) continue;
    g->lastMod[i] = m;
    if (js == nil) js = [NSMutableString string];
    [js appendFormat:@"Shoal.onMod(%u,%.10g);", i, m];
  }

  // And whether the host has that control automated, so the interface can say
  // so without the user having to look at the host.
  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    const uint8_t ind = g->owner->paramIndication(i);
    if (ind == g->lastInd[i]) continue;
    g->lastInd[i] = ind;
    if (js == nil) js = [NSMutableString string];
    [js appendFormat:@"Shoal.onIndication(%u,%u);", i, ind];
  }

  // Each lane lights its own step, because each lane runs on its own clock --
  // a x2 lane is somewhere else entirely from a x1 one, and a single playhead
  // column would light the wrong note on both.
  for (int L = 0; L < Shoal::LANES; L++) {
    const uint32_t seq = g->owner->fireSeq(L);
    if (seq == g->lastFire[L]) continue;
    g->lastFire[L] = seq;
    if (js == nil) js = [NSMutableString string];
    [js appendFormat:@"Shoal.onFire(%d,%d);", L, g->owner->firePos(L)];
  }
  // And where each lane is, on its own clock, for its own step marker.
  for (int L = 0; L < Shoal::LANES; L++) {
    const int col = g->owner->laneColumn(L);
    if (col == g->lastCol[L]) continue;
    g->lastCol[L] = col;
    if (js == nil) js = [NSMutableString string];
    [js appendFormat:@"Shoal.onLaneStep(%d,%d);", L, col];
  }




  if (js != nil) [g->web evaluateJavaScript:js completionHandler:nil];
}

} // namespace

namespace gui {

// While the host grows its window, there is a moment -- about a frame --
// when the window is already bigger and the view we live in, or our web view
// inside it, has not caught up. What shows in that strip is whatever is
// behind us: the host's container and then its window, both white in Bitwig.
// It flashes on every change of drag direction, the moment the window starts
// growing again. Painting the container and the window in the ground colour
// makes that strip the same colour as the interface, so the lag is invisible.
// The window's own colour is put back when the editor leaves it.
static void paintHost(Gui* g) {
  if (!g || g->ground == nil) return;
  NSView* host = g->host;
  if (host == nil) return;
  host.wantsLayer = YES;
  host.layer.backgroundColor = g->ground.CGColor;
  NSWindow* win = host.window;
  if (win != nil && win != g->hostWin) {
    g->hostWin  = win;
    g->winColor = win.backgroundColor;
  }
  if (win != nil) win.backgroundColor = g->ground;
}

static void unpaintHost(Gui* g) {
  if (!g) return;
  NSWindow* win = g->hostWin;
  if (win != nil && g->winColor != nil) win.backgroundColor = g->winColor;
  g->hostWin = nil; g->winColor = nil; g->host = nil;
}

// The colour behind the page, in both places WebKit can paint it: the layer
// itself, and -- on the systems that have it -- the colour WebKit fills around
// and under the document while it is catching up with a new size.
void setGround(Gui* g, int r, int gr, int b) {
  if (!g || g->web == nil) return;
  NSColor* c = [NSColor colorWithSRGBRed:r / 255.0 green:gr / 255.0
                                    blue:b / 255.0 alpha:1.0];
  g->web.wantsLayer = YES;
  g->web.layer.backgroundColor = c.CGColor;
  if ([g->web respondsToSelector:@selector(setUnderPageBackgroundColor:)])
    g->web.underPageBackgroundColor = c;
  g->ground = c;
  paintHost(g);
}

// The poll that feeds the page. Its own function because a parked editor
// stops it and a reopened one starts it again.
static void startTimer(Gui* g) {
  // 30 Hz is plenty for reflecting host automation; the page owns its own
  // redraw while the user is interacting.
  // 60Hz, not 30. A step at 1/8 and 120bpm lasts 250ms, so a 33ms poll put the
  // playhead up to an eighth of a step behind the sound it was marking.
  //
  // Added in the COMMON modes, not scheduled in the default one. A default-mode
  // timer stops while the run loop is tracking -- a menu open, a window being
  // dragged or resized -- so the playhead and automation froze exactly while
  // someone was looking.
  g->timer = [NSTimer timerWithTimeInterval:1.0/60.0
                                    repeats:YES
                                      block:^(NSTimer* t) {
    (void)t;
    if (g->bridge.reloaded) { g->bridge.reloaded = NO; g->loaded = false; }
    if (g->bridge.reloadAt > 0) {
      // The page's process died: nothing to script until it is loaded again.
      if (CFAbsoluteTimeGetCurrent() < g->bridge.reloadAt) return;
      g->bridge.reloadAt = 0;
      g->started = CFAbsoluteTimeGetCurrent();
      [g->web loadFileURL:g->bridge.pageURL allowingReadAccessToURL:g->bridge.readURL];
      return;
    }
    if (!g->loaded) {
      // Wait for the first load to finish before scripting into the page.
      if (g->web.isLoading) return;
      g->loaded = true;
      NSLog(@"Shoal: editor page loaded in %.0f ms",
            (CFAbsoluteTimeGetCurrent() - g->started) * 1000.0);
      NSMutableString* js = [NSMutableString string];
      for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
        const double v = g->owner->mirrorValue(i);
        g->lastSent[i] = v;
        [js appendFormat:@"Shoal.onParam(%u,%.10g);", i, v];
      }
      [g->web evaluateJavaScript:js completionHandler:nil];
      // Layout handshake: the page compares this with its own tables and shows
      // a banner instead of smearing knobs onto the wrong slots.
      [g->web evaluateJavaScript:[NSString stringWithFormat:@"Shoal.onHello(%u,%u,%u);",
          (unsigned)Shoal::ParameterManager::TOTAL_PARAMS, (unsigned)Shoal::GLOBAL_COUNT, (unsigned)Shoal::LANE_PARAMS]
                completionHandler:nil];
      // The note map a new Shoal starts on, so double-click resets a note to it.
      [g->web evaluateJavaScript:[NSString stringWithFormat:@"Shoal.onNoteMap(%d);",
          g->owner->rememberedNoteMap()] completionHandler:nil];
      // The version, from the same macro as the CLAP descriptor.
      [g->web evaluateJavaScript:@"Seabed.showVersion(\"Shoal " DC_VERSION "\");"
                completionHandler:nil];
      return;
    }
    // Nothing to show while the window is hidden or closed: skip the work
    // rather than script a page nobody can see. Everything is diffed, so the
    // first tick after it reappears catches up in one go.
    if (g->web.hidden || g->web.window == nil) return;
    pumpToPage(g);
  }];
  [[NSRunLoop mainRunLoop] addTimer:g->timer forMode:NSRunLoopCommonModes];
}

Gui* create(ShoalPlugin* owner) {
  if (![NSThread isMainThread]) return nullptr;

  Gui* g = new Gui();
  g->owner = owner;
  g->started = CFAbsoluteTimeGetCurrent();

  WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
  g->bridge = [[ShoalBridge alloc] init];
  g->bridge.owner = owner;
  [cfg.userContentController addScriptMessageHandler:g->bridge name:@"shoal"];

  const NSRect frame = NSMakeRect(0, 0, WIDTH, HEIGHT);
  g->web = [[ShoalWebView alloc] initWithFrame:frame configuration:cfg];
  g->web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  g->web.navigationDelegate = g->bridge;

  // The page paints its own background; stop WebKit drawing white behind it.
  if ([g->web respondsToSelector:@selector(setValue:forKey:)]) {
    @try { [g->web setValue:@NO forKey:@"drawsBackground"]; } @catch (...) {}
  }

  // Transparent is the right answer for a view that has painted, and the wrong
  // one for a view that is one frame behind a resize: the strip the window has
  // just grown into shows whatever the host has back there until the page
  // paints into it. Give the view the interface's own ground colour so that
  // gap is the same colour as the plugin. The page sends the real value once
  // it knows its theme -- this is only what stands there until it does.
  setGround(g, 11, 11, 14);

  NSString* resDir = resourceDirectory();
  if (resDir == nil) { destroy(g); return nullptr; }

  NSString* htmlPath = [resDir stringByAppendingPathComponent:@"ui.html"];
  if (![[NSFileManager defaultManager] fileExistsAtPath:htmlPath]) { destroy(g); return nullptr; }

  g->bridge.pageURL = [NSURL fileURLWithPath:htmlPath];
  g->bridge.readURL = [NSURL fileURLWithPath:resDir];
  [g->web loadFileURL:g->bridge.pageURL allowingReadAccessToURL:g->bridge.readURL];

  for (uint32_t i = 0; i < ParameterManager::TOTAL_PARAMS; i++) {
    g->lastSent[i] = owner->mirrorValue(i);
  }

  startTimer(g);

  return g;
}

void destroy(Gui* g) {
  if (!g) return;
  if (g->timer) { [g->timer invalidate]; g->timer = nil; }
  if (g->web) {
    [g->web.configuration.userContentController removeScriptMessageHandlerForName:@"shoal"];
    unpaintHost(g);
    [g->web removeFromSuperview];
    g->web = nil;
  }
  if (g->bridge) { g->bridge.owner = nullptr; g->bridge = nil; }
  delete g;
}

// Closing the window parks the editor instead of destroying it. Building a
// WKWebView is the slow part of opening the window: WebKit starts a web
// content process, then parses and lays out the page. A parked view keeps all
// of that, so reopening is only re-adding a view to the host's window. The
// cost is the memory of one web content process per instance whose editor
// has been opened, until the instance is removed.
void park(Gui* g) {
  if (!g || g->web == nil) return;
  if (g->timer) { [g->timer invalidate]; g->timer = nil; }
  unpaintHost(g);
  [g->web removeFromSuperview];
}

void resume(Gui* g) {
  if (!g || g->web == nil) return;
  g->web.hidden = NO;
  // Everything the poll sends is diffed, so its first tick brings the page up
  // to date with whatever changed while the window was closed.
  if (g->timer == nil) startTimer(g);
  NSLog(@"Shoal: editor reopened from the parked view");
}

bool setParent(Gui* g, void* parent) {
  if (!g || g->web == nil || parent == nullptr) return false;
  NSView* host = (__bridge NSView*)parent;
  unpaintHost(g);
  [g->web removeFromSuperview];

  // Take the container's size, whatever it is. This used to fall back to
  // 960x520 whenever the container was smaller, which is how the interface
  // ended up clipped against the right and bottom edges in a host that opens
  // its window smaller than the design size. The page scales down as happily
  // as it scales up, so the honest answer is to fill what we were given.
  //
  // Tracking it after this point is the autoresizing mask's job and nobody
  // else's. Watching the container for frame changes and re-setting the frame
  // from the notification made every resize step land twice, which read as
  // choppy in a host that resizes smoothly.
  NSRect b = host.bounds;
  if (b.size.width < 1.0 || b.size.height < 1.0)
    b = NSMakeRect(0, 0, g->w, g->h);
  g->web.frame = NSMakeRect(0, 0, b.size.width, b.size.height);

  [host addSubview:g->web];
  g->host = host;
  paintHost(g);
  return true;
}

void setSize(Gui* g, uint32_t w, uint32_t h) {
  if (!g || g->web == nil) return;
  g->w = w; g->h = h;
  // The container may not have been in a window yet when setParent ran.
  if (g->hostWin == nil) paintHost(g);

  // A layer-backed view animates its bounds by default, so every step of a
  // drag started a quarter-second implicit animation that the next step
  // interrupted -- the view was always chasing a frame it never reached, which
  // is what read as flicker. Setting the frame inside a transaction with
  // actions disabled makes each step land immediately.
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  g->web.frame = NSMakeRect(0, 0, w, h);
  [CATransaction commit];
  // The page scales itself from its own resize handler; nothing to push here.
}

void show(Gui* g) { if (g && g->web) { g->web.hidden = NO; paintHost(g); } }
void hide(Gui* g) { if (g && g->web) g->web.hidden = YES; }
void eval(Gui* g, const char* js) {
  if (g && g->web && js) [g->web evaluateJavaScript:[NSString stringWithUTF8String:js] completionHandler:nil];
}

} // namespace gui
} // namespace Shoal

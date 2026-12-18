// Seabed: the editor window both products share -- a WKWebView showing the
// bundle's ui.html, the bridge the page talks through, and the 60 Hz poll that
// keeps the page in step with the plugin.
//
// It was one file per product, about 500 lines each and nine tenths the same.
// The copies drifted: Shoal's indication cache started at 0 for every control
// but the first, and neither copy reset its caches when WebKit reloaded a page
// whose process had died, so automation marks, modulation rings and the
// status lines stayed missing until each one next changed. One copy fixes both
// for both.
//
// HOW A PRODUCT USES IT. In the product's gui_mac.mm, compiled with ARC:
//
//   #define SEABED_WEBVIEW_PREFIX Swell        // names the Objective-C classes
//   #include "seabed/webview_mac.h"
//
// then implement seabed::webview::Owner for the plugin (the values the page
// shows, the edits it makes, and any messages of its own), and forward the
// product's gui:: functions to the ones below. Two products in one host
// process must not share an Objective-C class name, hence the prefix -- the
// same reason seabed/menu_mac.h takes SEABED_MENU_TARGET.
#pragma once

#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <QuartzCore/QuartzCore.h>   // CATransaction, to stop implicit animation

#include <dlfcn.h>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#ifndef SEABED_WEBVIEW_PREFIX
#error "define SEABED_WEBVIEW_PREFIX (e.g. Swell) before including seabed/webview_mac.h"
#endif
#ifndef SEABED_MENU_TARGET
#define SEABED_WEBVIEW_CAT2_(a, b) a##b
#define SEABED_WEBVIEW_CAT_(a, b) SEABED_WEBVIEW_CAT2_(a, b)
#define SEABED_MENU_TARGET SEABED_WEBVIEW_CAT_(SEABED_WEBVIEW_PREFIX, MenuTarget)
#endif
#include "seabed/menu_mac.h"

#define SEABED_WV_CAT2_(a, b) a##b
#define SEABED_WV_CAT_(a, b) SEABED_WV_CAT2_(a, b)
#define SeabedWebView SEABED_WV_CAT_(SEABED_WEBVIEW_PREFIX, WebView)
#define SeabedBridge  SEABED_WV_CAT_(SEABED_WEBVIEW_PREFIX, Bridge)

namespace seabed {
namespace webview {

// What the page talks to. The product implements it over its plugin.
struct Owner {
  virtual ~Owner() = default;
  // The page's parameter table, by index.
  virtual uint32_t paramCount() const = 0;
  virtual double   paramValue(uint32_t i) const = 0;      // what the page shows
  virtual double   modValue(uint32_t i) const = 0;        // modulation offset
  virtual uint8_t  indication(uint32_t i) const = 0;      // mapped / automated
  // Edits from the page.
  virtual void setParam(uint32_t id, double v) = 0;
  virtual void gesture(uint32_t id, bool begin) = 0;
  // Many parameters at once, handed over as one sequence (Seabed.setMany).
  virtual void setMany(const std::vector<std::pair<uint32_t, double>>& edits) = 0;
  virtual void contextMenu(uint32_t id, int32_t x, int32_t y) = 0;
  virtual bool requestScale(double scale) = 0;
  virtual void ground(int r, int g, int b) = 0;
  virtual std::string sequenceText() const = 0;
  virtual bool pasteSequence(const char* text) = 0;
  // A message only this product sends. True when it was handled.
  virtual bool message(NSString* type, NSDictionary* d) { (void)type; (void)d; return false; }
  // Script to run once each time the page has (re)loaded, after the values.
  virtual void loaded(NSMutableString* js) { (void)js; }
  // The product's own diffed state for the page: append what changed. `reset`
  // is true on the first pump after a (re)load -- send everything.
  virtual void pump(NSMutableString* js, bool reset) { (void)js; (void)reset; }
};

// Which product this is, as the page and the system log see it.
struct Config {
  NSString* logName;      // "Swell": the prefix of every line in the system log
  NSString* handler;      // "swell": window.webkit.messageHandlers.<handler>
  const char* jsName;     // "Swell": the page's global, Swell.onParam(...)
  const char* version;    // "Swell 0.11.0", shown in the settings menu
  uint32_t designW, designH;   // the frame the view is born with
  uint32_t openW, openH;       // the size get_size answers before the host asks
};

}  // namespace webview
}  // namespace seabed

// A plain WKWebView answers NO to acceptsFirstMouse:, so a click arriving while
// the plugin window is not key is swallowed by the activation -- which is why
// the interface needed clicking twice: once to focus the window, once to reach
// the control. Accepting the first mouse makes that first click land.
@interface SeabedWebView : WKWebView
@end
@implementation SeabedWebView
- (BOOL)acceptsFirstMouse:(NSEvent*)event { (void)event; return YES; }
// WebKit's own right-click menu (Reload and the rest) is no part of a plugin.
- (void)willOpenMenu:(NSMenu*)menu withEvent:(NSEvent*)event {
  (void)event;
  seabed::menu::stripWebKitMenu(menu);
}
@end

// Script message handler: the page posts {type, id, value, ...} to
// window.webkit.messageHandlers.<handler>. Runs on the main thread.
@interface SeabedBridge : NSObject <WKScriptMessageHandler, WKNavigationDelegate>
@property (nonatomic, assign) seabed::webview::Owner* owner;
@property (nonatomic, strong) NSString* logName;
// Set when WebKit had to reload the page, so the poll sends everything again.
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

@implementation SeabedBridge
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
        self.logName, self.crashes);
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
    __attribute__((objc_precise_lifetime)) SeabedBridge* keep = self;
    WKWebView* web = message.webView;
    const NSInteger tag = seabed::menu::popUp(web, d);
    if (keep.owner == nullptr || web == nil) return;
    [web evaluateJavaScript:[NSString stringWithFormat:@"Seabed.menuDone(%ld);", (long)tag]
          completionHandler:nil];
    return;
  }
  // The messages about the window or the person rather than a parameter:
  // they carry no parameter id and are answered before one is required.
  // Copy Sequence / Paste Sequence from the dice menu: the sequence as preset
  // text on the clipboard, to share in a message (seabed/sequencetext.h).
  if ([type isEqualToString:@"copySequence"]) {
    const std::string t = self.owner->sequenceText();
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    [pb clearContents];
    [pb setString:[NSString stringWithUTF8String:t.c_str()] forType:NSPasteboardTypeString];
    return;
  }
  if ([type isEqualToString:@"pasteSequence"]) {
    NSString* t = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    if (t != nil) self.owner->pasteSequence(t.UTF8String);
    return;
  }
  if ([type isEqualToString:@"setMany"]) {
    // { values: [[id, value], ...] }: Randomize, Undo, a lane or voice menu.
    NSArray* list = d[@"values"];
    if (![list isKindOfClass:[NSArray class]]) return;
    std::vector<std::pair<uint32_t, double>> edits;
    edits.reserve(list.count);
    for (NSArray* item in list) {
      if (![item isKindOfClass:[NSArray class]] || item.count < 2) continue;
      NSNumber* k = item[0]; NSNumber* v = item[1];
      if (![k isKindOfClass:[NSNumber class]] || ![v isKindOfClass:[NSNumber class]]) continue;
      if (!std::isfinite(v.doubleValue)) continue;
      edits.emplace_back(k.unsignedIntValue, v.doubleValue);
    }
    self.owner->setMany(edits);
    return;
  }
  if ([type isEqualToString:@"resize"]) {
    NSNumber* s = d[@"scale"];
    if ([s isKindOfClass:[NSNumber class]]) self.owner->requestScale(s.doubleValue);
    return;
  }
  if ([type isEqualToString:@"ground"]) {
    NSNumber* r = d[@"r"], *g = d[@"g"], *b = d[@"b"];
    if ([r isKindOfClass:[NSNumber class]] && [g isKindOfClass:[NSNumber class]] &&
        [b isKindOfClass:[NSNumber class]])
      self.owner->ground(r.intValue, g.intValue, b.intValue);
    return;
  }
  if (self.owner->message(type, d)) return;

  NSNumber* pid = d[@"id"];
  if (![pid isKindOfClass:[NSNumber class]]) return;

  const uint32_t id = pid.unsignedIntValue;
  if ([type isEqualToString:@"param"]) {
    NSNumber* v = d[@"value"];
    if ([v isKindOfClass:[NSNumber class]]) self.owner->setParam(id, v.doubleValue);
  } else if ([type isEqualToString:@"gestureBegin"]) {
    self.owner->gesture(id, true);
  } else if ([type isEqualToString:@"gestureEnd"]) {
    self.owner->gesture(id, false);
  } else if ([type isEqualToString:@"contextmenu"]) {
    // Coordinates are page pixels from the web view, which is the plugin's own
    // window -- exactly what popup() wants for an embedded GUI.
    NSNumber* x = d[@"x"]; NSNumber* y = d[@"y"];
    if ([x isKindOfClass:[NSNumber class]] && [y isKindOfClass:[NSNumber class]])
      self.owner->contextMenu(id, x.intValue, y.intValue);
  }
}
@end

namespace seabed {
namespace webview {

struct View {
  Owner*        owner   = nullptr;
  Config        cfg{};
  WKWebView*    web     = nil;
  SeabedBridge* bridge  = nil;
  NSTimer*      timer   = nil;
  // The size the host last asked for, which is what get_size has to answer.
  uint32_t      w = 0, h = 0;
  bool          loaded  = false;
  // The first pump after a (re)load sends everything (see pump()).
  bool          reset   = true;
  // The host's container and its window, painted the interface's ground
  // while the editor is in them (see paintHost). Weak: they are the host's.
  __weak NSView*   host      = nil;
  __weak NSWindow* hostWin   = nil;
  NSColor*         winColor  = nil;   // the window's own colour, put back on leave
  NSColor*         ground    = nil;
  // When the load started, for the load time written to the system log.
  CFAbsoluteTime started = 0;
  std::vector<double>  lastSent, lastMod;
  std::vector<uint8_t> lastInd;
};

namespace detail {

// The bundle is found from this dylib's own path rather than by identifier, so
// it works no matter how the host loaded us:
//   .../<Product>.clap/Contents/MacOS/<binary>  ->  .../Contents/Resources
// Each product compiles its own copy of this header, so the address is in
// that product's binary.
inline NSString* resourceDirectory() {
  Dl_info info;
  if (dladdr(reinterpret_cast<const void*>(&resourceDirectory), &info) == 0) return nil;
  if (info.dli_fname == nullptr) return nil;
  NSString* binary   = [NSString stringWithUTF8String:info.dli_fname];
  NSString* macosDir = [binary stringByDeletingLastPathComponent];
  NSString* contents = [macosDir stringByDeletingLastPathComponent];
  return [contents stringByAppendingPathComponent:@"Resources"];
}

// Everything that changed since the last tick, as one script. Values the page
// itself just sent are already correct there, and lastSent keeps us from
// echoing them back mid-drag. After a (re)load everything goes, because the
// new page knows nothing: caches that survived a reload were why automation
// marks and modulation rings stayed missing after WebKit recovered a page.
inline void pump(View* v) {
  if (!v || !v->loaded || v->web == nil || v->owner == nullptr) return;
  Owner* o = v->owner;
  const char* js0 = v->cfg.jsName;
  const bool reset = v->reset;
  v->reset = false;
  const uint32_t n = o->paramCount();
  if (reset) {
    // NaN and 0xFF never equal a real value, so every line below sends.
    v->lastMod.assign(n, std::numeric_limits<double>::quiet_NaN());
    v->lastInd.assign(n, 0xFF);
  }

  NSMutableString* js = [NSMutableString string];
  for (uint32_t i = 0; i < n; i++) {
    const double x = o->paramValue(i);
    if (!reset && std::fabs(x - v->lastSent[i]) < 1e-9) continue;
    v->lastSent[i] = x;
    [js appendFormat:@"%s.onParam(%u,%.10g);", js0, i, x];
  }
  // How far modulation has pushed each control, so a steady modulator does
  // not re-send the same number sixty times a second.
  for (uint32_t i = 0; i < n; i++) {
    const double m = o->modValue(i);
    if (std::fabs(m - v->lastMod[i]) < 1e-9) continue;
    v->lastMod[i] = m;
    [js appendFormat:@"%s.onMod(%u,%.10g);", js0, i, m];
  }
  // What the host has done to each control: mapped to hardware, or automated.
  for (uint32_t i = 0; i < n; i++) {
    const uint8_t ind = o->indication(i);
    if (ind == v->lastInd[i]) continue;
    v->lastInd[i] = ind;
    [js appendFormat:@"%s.onIndication(%u,%u);", js0, i, static_cast<unsigned>(ind)];
  }
  o->pump(js, reset);
  if (js.length > 0) [v->web evaluateJavaScript:js completionHandler:nil];
}

// While the host grows its window, there is a moment -- about a frame --
// when the window is already bigger and the view we live in, or our web view
// inside it, has not caught up. What shows in that strip is whatever is
// behind us: the host's container and then its window, both white in Bitwig.
// Painting the container and the window in the ground colour makes that strip
// the same colour as the interface, so the lag is invisible. The window's own
// colour is put back when the editor leaves it.
inline void paintHost(View* v) {
  if (!v || v->ground == nil) return;
  NSView* host = v->host;
  if (host == nil) return;
  host.wantsLayer = YES;
  host.layer.backgroundColor = v->ground.CGColor;
  NSWindow* win = host.window;
  if (win != nil && win != v->hostWin) {
    v->hostWin  = win;
    v->winColor = win.backgroundColor;
  }
  if (win != nil) win.backgroundColor = v->ground;
}

inline void unpaintHost(View* v) {
  if (!v) return;
  NSWindow* win = v->hostWin;
  if (win != nil && v->winColor != nil) win.backgroundColor = v->winColor;
  v->hostWin = nil; v->winColor = nil; v->host = nil;
}

// The poll that feeds the page. Its own function because a parked editor
// stops it and a reopened one starts it again.
//
// 60 Hz: a step at 1/8 and 120 bpm lasts 250 ms, so a 33 ms poll put the
// playhead up to an eighth of a step behind the sound it was marking. Added in
// the COMMON modes: a default-mode timer stops while the run loop is tracking
// -- a menu open, a window being dragged or resized -- so the playhead and
// automation froze exactly while someone was looking.
inline void startTimer(View* v) {
  v->timer = [NSTimer timerWithTimeInterval:1.0 / 60.0
                                    repeats:YES
                                      block:^(NSTimer* t) {
    (void)t;
    if (v->bridge.reloaded) { v->bridge.reloaded = NO; v->loaded = false; }
    if (v->bridge.reloadAt > 0) {
      // The page's process died: nothing to script until it is loaded again.
      if (CFAbsoluteTimeGetCurrent() < v->bridge.reloadAt) return;
      v->bridge.reloadAt = 0;
      v->started = CFAbsoluteTimeGetCurrent();
      [v->web loadFileURL:v->bridge.pageURL allowingReadAccessToURL:v->bridge.readURL];
      return;
    }
    if (!v->loaded) {
      // Wait for the load to finish before scripting into the page.
      if (v->web.isLoading) return;
      v->loaded = true;
      v->reset = true;
      NSLog(@"%@: editor page loaded in %.0f ms", v->cfg.logName,
            (CFAbsoluteTimeGetCurrent() - v->started) * 1000.0);
      pump(v);   // every value, mark and status, whatever the window shows
      NSMutableString* js = [NSMutableString string];
      v->owner->loaded(js);
      // The version, from the same macro as the CLAP descriptor.
      [js appendFormat:@"Seabed.showVersion(\"%s\");", v->cfg.version];
      [v->web evaluateJavaScript:js completionHandler:nil];
      return;
    }
    // Nothing to show while the window is hidden or closed: skip the work
    // rather than script a page nobody can see. Everything is diffed, so the
    // first tick after it reappears catches up in one go.
    if (v->web.hidden || v->web.window == nil) return;
    pump(v);
  }];
  [[NSRunLoop mainRunLoop] addTimer:v->timer forMode:NSRunLoopCommonModes];
}

}  // namespace detail

// The colour behind the page, in both places WebKit can paint it: the layer
// itself, and -- on the systems that have it -- the colour WebKit fills around
// and under the document while it is catching up with a new size.
inline void setGround(View* v, int r, int gr, int b) {
  if (!v || v->web == nil) return;
  NSColor* c = [NSColor colorWithSRGBRed:r / 255.0 green:gr / 255.0
                                    blue:b / 255.0 alpha:1.0];
  v->web.wantsLayer = YES;
  v->web.layer.backgroundColor = c.CGColor;
  if ([v->web respondsToSelector:@selector(setUnderPageBackgroundColor:)])
    v->web.underPageBackgroundColor = c;
  v->ground = c;
  detail::paintHost(v);
}

inline void destroy(View* v) {
  if (!v) return;
  if (v->timer) { [v->timer invalidate]; v->timer = nil; }
  if (v->web) {
    [v->web.configuration.userContentController removeScriptMessageHandlerForName:v->cfg.handler];
    detail::unpaintHost(v);
    [v->web removeFromSuperview];
    v->web = nil;
  }
  if (v->bridge) { v->bridge.owner = nullptr; v->bridge = nil; }
  delete v->owner;
  delete v;
}

// `owner` becomes the view's, and goes with it.
inline View* create(Owner* owner, const Config& cfg) {
  if (![NSThread isMainThread] || owner == nullptr) { delete owner; return nullptr; }

  View* v = new View();
  v->owner = owner;
  v->cfg = cfg;
  v->w = cfg.openW; v->h = cfg.openH;
  v->started = CFAbsoluteTimeGetCurrent();
  const uint32_t n = owner->paramCount();
  v->lastSent.assign(n, 0.0);
  v->lastMod.assign(n, 0.0);
  v->lastInd.assign(n, 0xFF);

  WKWebViewConfiguration* wcfg = [[WKWebViewConfiguration alloc] init];
  v->bridge = [[SeabedBridge alloc] init];
  v->bridge.owner = owner;
  v->bridge.logName = cfg.logName;
  [wcfg.userContentController addScriptMessageHandler:v->bridge name:cfg.handler];

  const NSRect frame = NSMakeRect(0, 0, cfg.designW, cfg.designH);
  v->web = [[SeabedWebView alloc] initWithFrame:frame configuration:wcfg];
  v->web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  v->web.navigationDelegate = v->bridge;

  // The page paints its own background; stop WebKit drawing white behind it.
  if ([v->web respondsToSelector:@selector(setValue:forKey:)]) {
    @try { [v->web setValue:@NO forKey:@"drawsBackground"]; } @catch (...) {}
  }

  // Transparent is the right answer for a view that has painted, and the wrong
  // one for a view that is one frame behind a resize: the strip the window has
  // just grown into shows whatever the host has back there until the page
  // paints into it. Give the view the interface's own ground colour so that
  // gap is the same colour as the plugin. The page sends the real value once
  // it knows its theme -- this is only what stands there until it does.
  setGround(v, 11, 11, 14);

  NSString* resDir = detail::resourceDirectory();
  if (resDir == nil) { destroy(v); return nullptr; }
  NSString* htmlPath = [resDir stringByAppendingPathComponent:@"ui.html"];
  if (![[NSFileManager defaultManager] fileExistsAtPath:htmlPath]) { destroy(v); return nullptr; }

  v->bridge.pageURL = [NSURL fileURLWithPath:htmlPath];
  v->bridge.readURL = [NSURL fileURLWithPath:resDir];
  [v->web loadFileURL:v->bridge.pageURL allowingReadAccessToURL:v->bridge.readURL];

  detail::startTimer(v);
  return v;
}

// Closing the window parks the editor instead of destroying it. Building a
// WKWebView is the slow part of opening the window: WebKit starts a web
// content process, then parses and lays out the page. A parked view keeps all
// of that, so reopening is only re-adding a view to the host's window. The
// cost is the memory of one web content process per instance whose editor
// has been opened, until the instance is removed.
inline void park(View* v) {
  if (!v || v->web == nil) return;
  if (v->timer) { [v->timer invalidate]; v->timer = nil; }
  detail::unpaintHost(v);
  [v->web removeFromSuperview];
}

inline void resume(View* v) {
  if (!v || v->web == nil) return;
  v->web.hidden = NO;
  // Everything the poll sends is diffed, so its first tick brings the page up
  // to date with whatever changed while the window was closed.
  if (v->timer == nil) detail::startTimer(v);
  NSLog(@"%@: editor reopened from the parked view", v->cfg.logName);
}

inline bool setParent(View* v, void* parent) {
  if (!v || v->web == nil || parent == nullptr) return false;
  NSView* host = (__bridge NSView*)parent;
  detail::unpaintHost(v);
  [v->web removeFromSuperview];

  // Take the container's size, whatever it is. Falling back to the design size
  // whenever the container was smaller clipped the interface in a host that
  // opens its window smaller than that. The page scales down as happily as it
  // scales up, so the honest answer is to fill what we were given.
  //
  // Tracking it after this point is the autoresizing mask's job and nobody
  // else's. Watching the container for frame changes and re-setting the frame
  // from the notification made every resize step land twice, which read as
  // choppy in a host that resizes smoothly.
  NSRect b = host.bounds;
  if (b.size.width < 1.0 || b.size.height < 1.0)
    b = NSMakeRect(0, 0, v->w, v->h);
  v->web.frame = NSMakeRect(0, 0, b.size.width, b.size.height);

  [host addSubview:v->web];
  v->host = host;
  detail::paintHost(v);
  return true;
}

inline void setSize(View* v, uint32_t w, uint32_t h) {
  if (!v || v->web == nil) return;
  v->w = w; v->h = h;
  // The container may not have been in a window yet when setParent ran.
  if (v->hostWin == nil) detail::paintHost(v);
  // A layer-backed view animates its bounds by default, so every step of a
  // drag started a quarter-second implicit animation that the next step
  // interrupted -- the view was always chasing a frame it never reached, which
  // is what read as flicker. Setting the frame inside a transaction with
  // actions disabled makes each step land immediately.
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  v->web.frame = NSMakeRect(0, 0, w, h);
  [CATransaction commit];
  // The page scales itself from its own resize handler; nothing to push here.
}

inline void show(View* v) { if (v && v->web) { v->web.hidden = NO; detail::paintHost(v); } }
inline void hide(View* v) { if (v && v->web) v->web.hidden = YES; }

}  // namespace webview
}  // namespace seabed

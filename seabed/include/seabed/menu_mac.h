#pragma once
// Seabed: the settings menu as a native macOS menu, shared by Swell and Shoal.
//
// The gear used to open a panel drawn inside the page. It is a real NSMenu
// now (Brian, 2026-12-10): submenus, checkmarks, the system's own look,
// keyboard and VoiceOver support, and it can hang outside the plugin window.
//
// The page decides what is in the menu and what each entry does
// (Seabed.settingsMenu in ../../ui/core.js). It posts {type:"menu", x, y,
// items} to the plugin; the plugin hands that dictionary to popUp() below,
// which draws it, waits for it to close, and returns the picked entry's tag
// or -1. The plugin then tells the page with Seabed.menuDone(tag). Nothing in
// here knows a parameter, a preset or a size, so the two plugins cannot draw
// their menus two different ways.
//
// An item is a dictionary:
//   { title, tag?, checked?, mixed?, disabled?, strong?, tip?, sub? }   or   { sep: 1 }
// strong: a disabled entry drawn in the normal text colour instead of grey,
// for a status line that reports something good (MTS-ESP "Connected").
//
// ObjC++ only, and included by exactly one .mm per product. Before including
// it, define SEABED_MENU_TARGET as a class name of the product's own
// (SwellMenuTarget, ShoalMenuTarget): both plugins can be loaded into one
// host process, and two classes of the same name in one process is the clash
// that already bit SwellBridge once.
//
// LIFETIME. popUp() runs the menu's own event loop and returns when it
// closes. No block is queued and nothing outlives the call, so there is
// nothing to run after the host unloads the library. The host CAN destroy
// the editor while the menu is open (its timers still fire), so the caller
// must check that its editor still exists after popUp() returns.
#import <Cocoa/Cocoa.h>

#ifndef SEABED_MENU_TARGET
#error "Define SEABED_MENU_TARGET to a product-unique class name before including seabed/menu_mac.h"
#endif

@interface SEABED_MENU_TARGET : NSObject
@property (nonatomic, assign) NSInteger picked;
- (void)pick:(NSMenuItem*)item;
@end

@implementation SEABED_MENU_TARGET
- (void)pick:(NSMenuItem*)item { self.picked = item.tag; }
@end

namespace seabed {
namespace menu {

// The page is ours, but a message is still input: cap what it can ask for, so
// a bug in the page cannot build a menu the size of the screen ten times over.
constexpr int MAX_DEPTH = 3;
constexpr int MAX_ITEMS = 256;

namespace detail {

// The menu popUp() is showing right now, or nil. The web view hears about
// every menu opened in it, ours included, through -willOpenMenu:withEvent:;
// stripWebKitMenu() must leave this one alone. Emptying it was why the gear
// showed nothing at all: the menu was cleared just before it was drawn.
inline NSMenu* showing = nil;

inline NSString* str(NSDictionary* d, NSString* key) {
  id v = d[key];
  return [v isKindOfClass:[NSString class]] ? (NSString*)v : nil;
}

inline bool flag(NSDictionary* d, NSString* key) {
  id v = d[key];
  return [v isKindOfClass:[NSNumber class]] && [(NSNumber*)v boolValue];
}

inline void fill(NSMenu* menu, NSArray* items, SEABED_MENU_TARGET* target,
                 int depth, int& budget) {
  // Entries are enabled or not as the page says, not by AppKit asking the
  // target whether it responds -- it always does.
  menu.autoenablesItems = NO;
  for (id raw in items) {
    if (budget-- <= 0) return;
    if (![raw isKindOfClass:[NSDictionary class]]) continue;
    NSDictionary* d = (NSDictionary*)raw;

    if (flag(d, @"sep")) { [menu addItem:[NSMenuItem separatorItem]]; continue; }

    NSString* title = str(d, @"title");
    if (title == nil) continue;
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];

    // Checked, or the dash AppKit draws for "partly": Swell's Start reads
    // Song with a dash when a host set Sync on and Retrigger off.
    if (flag(d, @"mixed"))        item.state = NSControlStateValueMixed;
    else if (flag(d, @"checked")) item.state = NSControlStateValueOn;
    item.enabled = !flag(d, @"disabled");

    // A status, not a choice: disabled so it neither highlights nor closes
    // the menu when clicked, but in the label colour rather than grey. An
    // enabled item with no action would read the same and pretend to be a
    // button. The attributed title carries the colour and the menu's font.
    if (!item.enabled && flag(d, @"strong")) {
      item.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:@{
        NSForegroundColorAttributeName: [NSColor labelColor],
        NSFontAttributeName: [NSFont menuFontOfSize:0] }];
    }

    NSString* tip = str(d, @"tip");
    if (tip != nil) item.toolTip = tip;

    id sub = d[@"sub"];
    if ([sub isKindOfClass:[NSArray class]] && depth < MAX_DEPTH) {
      NSMenu* child = [[NSMenu alloc] initWithTitle:title];
      fill(child, (NSArray*)sub, target, depth + 1, budget);
      item.submenu = child;
    } else {
      id tag = d[@"tag"];
      if ([tag isKindOfClass:[NSNumber class]] && item.enabled) {
        item.tag    = [(NSNumber*)tag integerValue];
        item.target = target;
        item.action = @selector(pick:);
      }
    }
    [menu addItem:item];
  }
}

} // namespace detail

// Show the menu the page described, just below the point it gave (page
// pixels, which are the web view's points), and return the picked entry's tag,
// or -1 when the menu closed without a pick. Main thread only.
inline NSInteger popUp(NSView* view, NSDictionary* msg) {
  if (view == nil || view.window == nil || ![NSThread isMainThread]) {
    NSLog(@"Seabed: settings menu not shown (no view, no window, or not the main thread)");
    return -1;
  }
  id items = msg[@"items"];
  if (![items isKindOfClass:[NSArray class]]) {
    NSLog(@"Seabed: settings menu not shown (no items)");
    return -1;
  }

  SEABED_MENU_TARGET* target = [[SEABED_MENU_TARGET alloc] init];
  target.picked = -1;

  NSMenu* menu = [[NSMenu alloc] initWithTitle:@""];
  int budget = MAX_ITEMS;
  detail::fill(menu, (NSArray*)items, target, 0, budget);
  if (menu.numberOfItems == 0) return -1;

  id xs = msg[@"x"], ys = msg[@"y"];
  const CGFloat x = [xs isKindOfClass:[NSNumber class]] ? [(NSNumber*)xs doubleValue] : 0;
  const CGFloat y = [ys isKindOfClass:[NSNumber class]] ? [(NSNumber*)ys doubleValue] : 0;
  // The page counts down from the top. WKWebView is flipped, so that is its
  // own coordinate system, but ask rather than assume.
  const NSPoint at = NSMakePoint(x, view.isFlipped ? y : NSHeight(view.bounds) - y);

  detail::showing = menu;
  [menu popUpMenuPositioningItem:nil atLocation:at inView:view];
  detail::showing = nil;
  // In Console (filter "Seabed"), so a menu that does not appear can be told
  // apart from one that was never asked for.
  NSLog(@"Seabed: settings menu closed, %ld items, picked %ld",
        (long)menu.numberOfItems, (long)target.picked);
  return target.picked;
}

// For a WKWebView subclass's -willOpenMenu:withEvent:. WebKit's own
// right-click menu (Reload, Back, Inspect Element) is not part of a plugin.
// The page already cancels the right-click (core.js), so this only catches
// what gets past it; an empty menu is not shown at all. Our own settings
// menu passes through the same hook, so it is let through.
inline void stripWebKitMenu(NSMenu* menu) {
  if (menu == nil || menu == detail::showing) return;
  [menu removeAllItems];
}

} // namespace menu
} // namespace seabed

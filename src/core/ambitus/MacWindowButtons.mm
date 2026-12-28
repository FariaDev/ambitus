/*
 * Ambitus
 *
 * The window buttons of macOS over the title bar (see MacWindowButtons.h).
 *
 * @license GNU GPLv2 or later
 */

#include "MacWindowButtons.h"

#include <cmath>
#include <utility>

#import <AppKit/AppKit.h>

// gdkquartz-cocoa-access.h has no extern "C" around its declarations, so including it from C++ asks the linker for a
// mangled name that libgdk does not export. The symbol is plain C; declare it here with the C linkage it has.
extern "C" NSWindow* gdk_quartz_window_get_nswindow(GdkWindow* window);

namespace ambitus::macwindow {

namespace {
constexpr CGFloat FIRST_BUTTON = 14;   ///< px from the left of the window
constexpr CGFloat BUTTON_STEP = 20;    ///< px from one button to the next
constexpr NSWindowButton BUTTONS[] = {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton};

/// The system lays its title bar out again on its own (a new title, a resize, the focus): each time the buttons go
/// back to the corner of a shorter bar, and this puts them in place again
void place(NSWindow* w, int barHeight) {
    static bool placing = false;  // moving them calls this again
    if (placing || ([w styleMask] & NSWindowStyleMaskFullScreen)) {
        return;
    }
    NSView* container = [[[w standardWindowButton:NSWindowCloseButton] superview] superview];
    if (!container) {
        return;
    }
    placing = true;
    NSRect frame = [container frame];
    frame.size.height = barHeight;
    frame.origin.y = NSHeight([w frame]) - barHeight;
    if (!NSEqualRects(frame, [container frame])) {
        [container setFrame:frame];
    }
    for (int i = 0; i < 3; i++) {
        NSButton* b = [w standardWindowButton:BUTTONS[i]];
        const NSPoint at =
                NSMakePoint(FIRST_BUTTON + BUTTON_STEP * i, round((barHeight - NSHeight([b frame])) / 2));
        if (!NSEqualPoints(at, [b frame].origin)) {
            [b setFrameOrigin:at];
        }
    }
    placing = false;
}

/// And once more when the system is done: it moves the buttons one by one, and the last one may come after us
void placeSoon(NSWindow* w, int barHeight) {
    static guint waiting = 0;
    if (waiting) {
        return;
    }
    using Later = std::pair<__weak NSWindow*, int>;
    waiting = g_idle_add_full(
            G_PRIORITY_HIGH_IDLE,
            +[](gpointer d) -> gboolean {
                waiting = 0;
                auto* later = static_cast<Later*>(d);
                if (NSWindow* window = later->first) {
                    place(window, later->second);
                }
                return G_SOURCE_REMOVE;
            },
            new Later(w, barHeight), [](gpointer d) { delete static_cast<Later*>(d); });
}

/// Puts the buttons in place each time `object` posts `name`
void placeOn(NSNotificationName name, id object, NSWindow* w, int barHeight) {
    __weak NSWindow* weak = w;  // the observers stay for good, and must not keep the window
    [[NSNotificationCenter defaultCenter] addObserverForName:name
                                                      object:object
                                                       queue:nil
                                                  usingBlock:^(NSNotification*) {
                                                      if (NSWindow* window = weak) {
                                                          place(window, barHeight);
                                                          placeSoon(window, barHeight);
                                                      }
                                                  }];
}

void follow(NSWindow* w, int barHeight, std::function<void(bool)> onFullscreen) {
    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    for (NSNotificationName name in @[
             NSWindowDidResizeNotification, NSWindowDidExitFullScreenNotification, NSWindowDidBecomeKeyNotification,
             NSWindowDidResignKeyNotification, NSWindowDidChangeScreenNotification,
             NSWindowDidChangeBackingPropertiesNotification, NSWindowDidDeminiaturizeNotification
         ]) {
        placeOn(name, w, w, barHeight);
    }
    NSView* titleBar = [[w standardWindowButton:NSWindowCloseButton] superview];
    for (NSView* v in @[
             [w standardWindowButton:NSWindowCloseButton], [w standardWindowButton:NSWindowMiniaturizeButton],
             [w standardWindowButton:NSWindowZoomButton], titleBar, [titleBar superview]
         ]) {
        [v setPostsFrameChangedNotifications:YES];
        placeOn(NSViewFrameDidChangeNotification, v, w, barHeight);
    }
    [center addObserverForName:NSWindowWillEnterFullScreenNotification
                        object:w
                         queue:nil
                    usingBlock:^(NSNotification*) {
                        onFullscreen(true);
                    }];
    [center addObserverForName:NSWindowDidExitFullScreenNotification
                        object:w
                         queue:nil
                    usingBlock:^(NSNotification*) {
                        onFullscreen(false);
                    }];
}
}  // namespace

void useSystemWindowButtons(GtkWindow* window, int barHeight, std::function<void(bool)> onFullscreen) {
    GdkWindow* gdkWindow = gtk_widget_get_window(GTK_WIDGET(window));
    if (!gdkWindow) {
        return;
    }
    NSWindow* nsWindow = gdk_quartz_window_get_nswindow(gdkWindow);
    if (!nsWindow) {
        return;
    }
    // The header bar of Ambitus is the title bar. FullSizeContentView lets it go under the system buttons, which need
    // the titled style to exist at all
    const NSWindowStyleMask buttons = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                      NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable |
                                      NSWindowStyleMaskFullSizeContentView;
    [nsWindow setStyleMask:[nsWindow styleMask] | buttons];
    [nsWindow setTitlebarAppearsTransparent:YES];
    [nsWindow setTitleVisibility:NSWindowTitleHidden];
    [nsWindow setCollectionBehavior:[nsWindow collectionBehavior] | NSWindowCollectionBehaviorFullScreenPrimary];
    place(nsWindow, barHeight);

    // the window of GTK is made again if it is unrealized: once for each NSWindow
    if (g_object_get_data(G_OBJECT(window), "amb-followed") != (__bridge void*)nsWindow) {
        g_object_set_data(G_OBJECT(window), "amb-followed", (__bridge void*)nsWindow);
        follow(nsWindow, barHeight, std::move(onFullscreen));
    }
}

void setSystemButtonsHidden(GtkWindow* window, bool hidden) {
    GdkWindow* gdkWindow = gtk_widget_get_window(GTK_WIDGET(window));
    NSWindow* w = gdkWindow ? gdk_quartz_window_get_nswindow(gdkWindow) : nil;
    for (NSWindowButton b: BUTTONS) {
        [[w standardWindowButton:b] setHidden:hidden];
    }
}

void bringAppForward() { [NSApp activateIgnoringOtherApps:YES]; }

}  // namespace ambitus::macwindow

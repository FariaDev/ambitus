/*
 * Ambitus
 *
 * The window buttons of macOS (close, minimize, zoom) over the title bar of the window, instead of the ones GTK draws.
 * Implemented in MacWindowButtons.mm; nothing here is called on the other systems.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>

#include <gtk/gtk.h>

namespace ambitus::macwindow {

/// Gives the NSWindow of `window` its title bar with the system buttons, transparent, so the header bar of GTK draws
/// under them, and keeps the buttons in the middle of a bar `barHeight` px high, whatever the system does with them.
/// onFullscreen tells when the window is about to take the whole screen (true) and when it has left it (false). Needs
/// the window realized (its NSWindow exists then); calling it again only puts the style back.
void useSystemWindowButtons(GtkWindow* window, int barHeight, std::function<void(bool)> onFullscreen);

/// Takes the system buttons off the window, or puts them back (while only the page is on screen)
void setSystemButtonsHidden(GtkWindow* window, bool hidden);

/// Brings the program in front of the others (gtk_window_present only orders the windows of the program)
void bringAppForward();

}  // namespace ambitus::macwindow

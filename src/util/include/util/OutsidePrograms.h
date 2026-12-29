/*
 * Ambitus
 *
 * What the app opens outside itself: a link, a folder, a file, LaTeX, a text editor. Run from an AppImage, the app
 * lives among variables that point at its own copies of GTK and of its modules; a program of the system that inherits
 * them loads the wrong ones and breaks. They are taken out before it starts.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <map>
#include <optional>
#include <string>

#include <gio/gio.h>
#include <gtk/gtk.h>

namespace xoj::outside {

/// What must change in the environment for a program of the system: a new value, or nothing to take the variable out.
/// Empty when the app does not run from an AppImage (no APPDIR).
std::map<std::string, std::optional<std::string>> changes(const std::map<std::string, std::string>& env);

/// Applies the changes to a launcher
void clean(GSubprocessLauncher* launcher);

/// gtk_show_uri_on_window, with the environment of the system
bool showUri(GtkWindow* window, const char* uri, GError** error);

}  // namespace xoj::outside

/*
 * Ambitus
 *
 * Names for the screen reader. A button with only an icon says what it does in its tooltip, which GTK gives to the
 * screen reader as a description of a button without a name.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>

#include <gtk/gtk.h>

namespace ambitus::screenreader {

/// From now on, a button (or another control) with no text of its own is named by its tip each time it comes on
/// screen. Once, before the first window.
void nameControls();

/// The name of a control that has neither a text nor a tip, or whose name is in another widget beside it
void name(GtkWidget* w, const std::string& text);

}  // namespace ambitus::screenreader

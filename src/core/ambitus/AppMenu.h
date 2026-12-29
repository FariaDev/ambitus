/*
 * Ambitus
 *
 * The entry in the applications menu of a Linux system, for the AppImage alone: the packages (.deb, .rpm) install
 * theirs, while the AppImage is a file that the system knows nothing about. The entry is also what lets Summa open
 * Ambitus while it is closed (`gtk-launch io.github.fariadev.Ambitus`), to come back to the page that was sent.
 *
 * It is written in the folder of the person, and only when they ask for it in the settings or in the notice. From then
 * on it follows the AppImage when the file changes place or name.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>

#include "filesystem.h"

class Control;

namespace ambitus::appmenu {

/// Where things are: from the environment in the app, made up in the tests
struct Places {
    fs::path appImage;  ///< the file of the AppImage; empty when Ambitus does not run from one
    fs::path icon;      ///< the icon inside of it
    fs::path data;      ///< the data folder of the person (~/.local/share)
};
Places places();

/// The path as the key "Exec" wants it: quoted, with what the quotes and the field codes ("%f") would change escaped
std::string execPath(const std::string& path);
/// Whether the menu has the entry that add() writes
bool added(const Places& p);
/// Writes the entry and its icon; gives the error, empty when it worked. An entry of somebody else is left alone
std::string add(const Places& p);
/// Takes the entry and the icon away; gives the error, empty when it worked
std::string remove(const Places& p);
/// The AppImage may have moved since: the entry goes along. Writes nothing when there is no entry
void follow(const Places& p);

/// Offers the entry, once, to the one that comes from Summa and runs an AppImage that is not in the menu
void offer(Control* control);

}  // namespace ambitus::appmenu

/*
 * Ambitus
 *
 * Tabs of open documents. Xournal++ has one document per window; the tabs keep
 * the others aside, each with a copy of its Document (the pages are shared, so
 * the undo history still points at them) and its undo history.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <limits>
#include <memory>
#include <string>

#include "model/Document.h"
#include "undo/UndoRedoHandler.h"

#include "filesystem.h"

namespace ambitus {

constexpr size_t NO_TAB = std::numeric_limits<size_t>::max();

struct Tab {
    fs::path path;
    /// null for the tab in the window
    std::unique_ptr<Document> doc;
    UndoRedoHandler::State undo;
    /// the last autosave of the document while it is aside (the one in the window keeps it in the Control)
    fs::path autosave;
    /// tells apart the autosaves of documents without a file
    unsigned serial = 0;
};

/// What the tab strip shows
struct TabInfo {
    fs::path path;
    bool active = false;
    bool modified = false;
};

namespace tabs {
/// Which tab is in the window after `closed` is closed among `count` tabs, `active` being in the window before; the
/// index is in the list without the closed tab. The tab to the right takes the place, else the one to the left; NO_TAB
/// when none is left.
size_t afterClose(size_t count, size_t active, size_t closed);
/// Where a new tab goes: right after the active one, at the end when none is active
size_t insertAt(size_t count, size_t active);
/// Where the autosave of a document kept aside goes: next to its file, as Xournal++ does, or in `autosaves` (the
/// cache folder) under a name of its own, for a document without a file
fs::path autosavePath(const fs::path& file, const fs::path& autosaves, long pid, unsigned serial);
/// The document of a tab aside, to be saved: `path` is its file (empty for one never saved) and `serial` tells the tabs
/// without a file apart
struct InactiveTabSave {
    fs::path path;
    unsigned serial = 0;
};

/// The tab showing the inactive document at `parked`, once the active tab `active` has its own object again (a copy of
/// `parked`, made while `parked` was in the window), and a saved `parked` takes back the history of the window: the
/// history of the tab aside becomes the one of the window. Swaps the two indices; NO_TAB when there is no tab in the
/// window or both are the same.
size_t afterParking(size_t active, size_t parked);
}  // namespace tabs

}  // namespace ambitus

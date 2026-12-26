/*
 * Ambitus
 *
 * What to do with the hidden copies that are left when the program closes by
 * accident: a copy newer than its notebook is offered when the notebook opens,
 * and one of a document that never had a file comes back as a draft. Nothing is
 * thrown away: the one not chosen goes to the earlier versions of the notebook.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <gtk/gtk.h>

#include "filesystem.h"

class Control;

namespace ambitus::recovery {

/// The hidden copy of the notebook, when there is one with something newer than the notebook has
std::optional<fs::path> newerCopy(const fs::path& notebook);

/// The copy takes the place of the notebook, which goes to its earlier versions first. False (nothing changed) when
/// it could not go there.
bool takeCopy(const fs::path& versionsRoot, const fs::path& notebook, const fs::path& copy);

/// The notebook stays, and the copy goes to its earlier versions
bool setCopyAside(const fs::path& versionsRoot, const fs::path& notebook, const fs::path& copy);

/// When there is a newer copy, asks which one to open and calls `open` after the answer. False when there is nothing
/// to ask (and `open` is not called).
bool askIfNewer(GtkWindow* window, const fs::path& notebook, std::function<void()> open);

/// The process a hidden copy of a document without a file belongs to, from its name ("1234.autosave.xopp",
/// "1234-tab2.autosave.xopp"); 0 when it is not one
long ownerOf(const std::string& fileName);

/// The copies in folder whose process is not running any more
std::vector<fs::path> abandoned(const fs::path& folder, const std::function<bool(long)>& isRunning);

/// Brings the abandoned copies of documents without a file back as drafts, and says so
void untitledToDrafts(Control* control);

}  // namespace ambitus::recovery

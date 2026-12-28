/*
 * Ambitus
 *
 * Going back from Summa to the page that was sent there. The person touches the card of the page in Summa; Summa
 * answers the long-poll of Ambitus (SummaPoll.h) with "abrir": the notebook, the page and the part that was sent.
 * Ambitus opens the notebook at that page, comes to the front and points at the part for a moment.
 *
 * A page sent gets an id, kept in the notebook (the attribute ambitusPage; Xournal++ ignores it): with it the page is
 * found after others were added before it, and the notebook after it was moved or renamed.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "library/InkReader.h"  // for OpenRequest, OpenResult

#include "filesystem.h"

class Control;
class XojPage;

namespace ambitus::returnpage {

/// The id of the page, given now when it has none (then `isNew` is true: the notebook has to be saved to keep it)
std::string ensureId(XojPage& page, bool* isNew = nullptr);

/// Whether a text is an id as ensureId makes them. Anything else read from a file or from Summa is left out
bool isId(const std::string& text);

/// Whether the notebook has the page (reads the file)
bool hasPage(const fs::path& notebook, const std::string& id);

/// The notebook to open: the path asked when it is there, else the one in `roots` that has the page `id` (first those
/// with the same file name, then the newest). Empty when there is none. Reads files: not for the UI thread.
fs::path findNotebook(const fs::path& asked, const std::string& id, const std::vector<fs::path>& roots);

/// UI thread. The folders of the library, where a notebook that was moved is looked for
std::vector<fs::path> libraryRoots(Control* control);

/// UI thread. Opens the notebook at the page, brings the window to the front and points at the part. `done` is called
/// once, when the page is on screen or could not be.
void open(Control* control, const fs::path& notebook, const library::OpenRequest& request,
          std::function<void(library::OpenResult)> done);

}  // namespace ambitus::returnpage

#include "ReturnToPage.h"

#include <algorithm>  // for all_of, stable_sort
#include <array>
#include <optional>
#include <system_error>
#include <utility>

#include <glib.h>
#include <gtk/gtk.h>
#include <zlib.h>

#include "control/Control.h"
#include "control/settings/Settings.h"
#include "gui/MainWindow.h"
#include "library/LibraryStore.h"
#include "library/NotebookScanner.h"
#include "library/SummaCourses.h"
#include "model/Document.h"
#include "model/XojPage.h"
#include "util/GzUtil.h"
#include "util/PathUtil.h"
#include "util/Util.h"  // for npos, execInUiThread

#include "Drafts.h"
#include "MacWindowButtons.h"
#include "SummaCrop.h"

namespace ambitus::returnpage {

namespace {
constexpr size_t ID_LENGTH = 16;

/// The page with the id, else npos
size_t indexOf(Document* doc, const std::string& id) {
    if (id.empty()) {
        return npos;
    }
    doc->lock_shared();
    size_t found = npos;
    for (size_t i = 0; i < doc->getPageCount() && found == npos; i++) {
        if (doc->getPage(i)->getAmbitusId() == id) {
            found = i;
        }
    }
    doc->unlock_shared();
    return found;
}

library::OpenResult show(Control* control, const fs::path& notebook, const library::OpenRequest& request) {
    library::OpenResult result;
    Document* doc = control->getDocument();
    doc->lock_shared();
    const bool opened = doc->getFilepath() == notebook;
    const size_t pages = doc->getPageCount();
    doc->unlock_shared();
    MainWindow* win = control->getWindow();
    if (!opened || !win) {
        result.error = library::OpenError::NotOpened;
        return result;
    }
    size_t page = indexOf(doc, request.pageId);
    // without the page that was sent, the number still takes the person close to it, but there is nothing to point at
    result.exact = page != npos || request.pageId.empty();
    if (page == npos) {
        page = request.page;
    }
    // the notebook is on screen: the window comes to the front in both cases
    win->showEditor();
    gtk_window_present(control->getGtkWindow());
#ifdef __APPLE__
    macwindow::bringAppForward();
#endif
    if (page >= pages) {
        result.error = library::OpenError::NoPage;
        return result;
    }
    result.notebook = notebook;
    result.page = page;
    std::optional<summacrop::Rect> part;
    if (request.crop) {
        part = summacrop::Rect{request.crop->x, request.crop->y, request.crop->width, request.crop->height};
    }
    win->pointAt(page, part, result.exact);
    return result;
}
}  // namespace

std::string ensureId(XojPage& page, bool* isNew) {
    const bool give = page.getAmbitusId().empty();
    if (give) {
        gchar* uuid = g_uuid_string_random();
        std::string id;
        for (const gchar* c = uuid; *c && id.size() < ID_LENGTH; c++) {
            if (*c != '-') {
                id += *c;
            }
        }
        g_free(uuid);
        page.setAmbitusId(std::move(id));
    }
    if (isNew) {
        *isNew = give;
    }
    return page.getAmbitusId();
}

bool isId(const std::string& text) {
    return text.size() == ID_LENGTH && std::all_of(text.begin(), text.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

bool hasPage(const fs::path& notebook, const std::string& id) {
    gzFile in = isId(id) ? GzUtil::openPath(notebook, "r") : nullptr;
    if (!in) {
        return false;
    }
    const std::string wanted = "ambitusPage=\"" + id + "\"";
    std::string text;
    std::array<char, 65536> buf{};
    bool found = false;
    for (int n = 0; !found && (n = gzread(in, buf.data(), static_cast<unsigned>(buf.size()))) > 0;) {
        text.append(buf.data(), static_cast<size_t>(n));
        found = text.find(wanted) != std::string::npos;
        // the attribute may be cut between two reads
        text.erase(0, text.size() - std::min(text.size(), wanted.size()));
    }
    gzclose(in);
    return found;
}

fs::path findNotebook(const fs::path& asked, const std::string& id, const std::vector<fs::path>& roots) {
    std::error_code ec;
    if (fs::is_regular_file(asked, ec)) {
        return asked;
    }
    if (!isId(id)) {
        return {};
    }
    std::vector<library::Notebook> books;
    for (auto const& root: roots) {
        auto found = library::scanNotebooks(root);
        books.insert(books.end(), std::make_move_iterator(found.begin()), std::make_move_iterator(found.end()));
    }
    const auto sameName = [&asked](const library::Notebook& b) { return b.path.filename() == asked.filename(); };
    std::stable_sort(books.begin(), books.end(), [&sameName](auto const& a, auto const& b) {
        const bool sa = sameName(a);
        const bool sb = sameName(b);
        return sa != sb ? sa : a.modified > b.modified;
    });
    for (auto const& book: books) {
        if (hasPage(book.path, id)) {
            return book.path;
        }
    }
    return {};
}

std::vector<fs::path> libraryRoots(Control* control) {
    std::vector<fs::path> roots;
    if (fs::path own = control->getSettings()->getAmbitusNotebooksFolder(); !own.empty()) {
        roots.push_back(std::move(own));
    }
    for (auto const& course: library::loadSummaCourses()) {
        roots.push_back(course.path);
    }
    for (auto const& folder: library::LibraryStore(Util::getConfigFile("library.ini")).folders()) {
        roots.push_back(folder.path);
    }
    roots.push_back(drafts::folder());
    return roots;
}

void open(Control* control, const fs::path& notebook, const library::OpenRequest& request,
          std::function<void(library::OpenResult)> done) {
    control->openInTab(notebook, -1, false, [control, notebook, request, done = std::move(done)] {
        // what the load left for the main loop (the page it was left on) goes first
        Util::execInUiThread([control, notebook, request, done] { done(show(control, notebook, request)); },
                             G_PRIORITY_LOW);
    });
}

}  // namespace ambitus::returnpage

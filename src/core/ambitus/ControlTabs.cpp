/*
 * Ambitus
 *
 * Tabs in the Control: one document is in the window, the others wait aside (ambitus/Tabs.h).
 *
 * @license GNU GPLv2 or later
 */

#include <algorithm>
#include <string>
#include <utility>

#include "ambitus/Rename.h"
#include "ambitus/Versions.h"
#include "control/Control.h"
#include "control/CrashHandler.h"
#include "control/RecentManager.h"
#include "control/ScrollHandler.h"
#include "control/actions/ActionDatabase.h"
#include "control/settings/MetadataManager.h"
#include "control/settings/Settings.h"
#include "control/xojfile/SaveHandler.h"
#include "control/zoom/ZoomControl.h"
#include "gui/dialog/XojSaveDlg.h"
#include "gui/MainWindow.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "undo/UndoRedoHandler.h"
#include "util/PathUtil.h"
#include "util/Util.h"

#include "Tabs.h"

namespace ambitus::tabs {

size_t afterClose(size_t count, size_t active, size_t closed) {
    if (active == NO_TAB || count <= 1) {
        return NO_TAB;
    }
    if (closed != active) {
        return closed < active ? active - 1 : active;
    }
    return closed + 1 < count ? closed : closed - 1;
}

size_t insertAt(size_t count, size_t active) { return active == NO_TAB ? count : active + 1; }

size_t afterParking(size_t active, size_t parked) {
    if (active == NO_TAB || parked == NO_TAB || active == parked) {
        return NO_TAB;
    }
    return parked;
}

fs::path autosavePath(const fs::path& file, const fs::path& autosaves, long pid, unsigned serial) {
    fs::path path;
    if (file.empty()) {
        path = autosaves / (std::to_string(pid) + "-tab" + std::to_string(serial) + ".xopp");
    } else {
        path = file;
        path.replace_filename(fs::path(".") += file.filename());
    }
    Util::clearExtensions(path);
    path += ".autosave.xopp";
    return path;
}

}  // namespace ambitus::tabs

namespace {
/// The documents kept aside tell nobody about their changes
DocumentHandler* quietHandler() {
    static DocumentHandler handler;
    return &handler;
}
}  // namespace

void Control::ensureActiveTab() {
    if (activeTab != ambitus::NO_TAB) {
        return;
    }
    doc->lock_shared();
    fs::path path = doc->getFilepath();
    bool empty = doc->getPageCount() == 0;
    doc->unlock_shared();
    if (empty || (path.empty() && !undoRedo->isChanged())) {
        return;  // nothing worth a tab (the blank document of the start, the library after the last tab)
    }
    for (auto& tab: tabs) {
        if (!path.empty() && tab.path == path) {
            return;  // a tab being put aside or brought back
        }
    }
    const size_t at = ambitus::tabs::insertAt(tabs.size(), newTabAfter);
    newTabAfter = ambitus::NO_TAB;
    tabs.insert(tabs.begin() + static_cast<std::ptrdiff_t>(at), ambitus::Tab{path, nullptr, {}, {}, nextTabSerial++});
    activeTab = at;
}

void Control::parkActiveTab() {
    if (activeTab == ambitus::NO_TAB) {
        return;
    }
    clearSelectionEndText();
    resetGeometryTool();

    doc->lock_shared();
    auto file = doc->getEvMetadataFilename();
    doc->unlock_shared();
    metadata->storeMetadata(file, static_cast<int>(getCurrentPageNo()), zoom->getZoomReal());
    metadata->documentChanged();

    auto& tab = tabs[activeTab];
    tab.doc = std::make_unique<Document>(quietHandler());
    tab.doc->lock();
    doc->lock_shared();
    *tab.doc = *doc;
    tab.path = doc->getFilepath();
    doc->unlock_shared();
    tab.doc->unlock();
    tab.undo = undoRedo->takeState();
    keepAutosaveAside(tab);
    activeTab = ambitus::NO_TAB;
}

void Control::keepAutosaveAside(ambitus::Tab& tab) {
    // The autosave of the document goes aside with it, or the next document autosaved would delete it
    // (setLastAutosaveFile). One without a file was autosaved under the name of the window (pid), which the next one
    // without a file would overwrite: it takes a name of its own.
    tab.autosave = std::exchange(lastAutosaveFilename, {});
    if (!tab.path.empty() || tab.autosave.empty()) {
        return;
    }
    auto own = ambitus::tabs::autosavePath({}, Util::getCacheSubfolder("autosaves"), static_cast<long>(Util::getPid()),
                                           tab.serial);
    try {
        if (fs::exists(tab.autosave)) {
            fs::rename(tab.autosave, own);
            tab.autosave = own;
        }
    } catch (const fs::filesystem_error& e) {
        g_warning("Could not keep the autosave of a tab aside: %s", e.what());
    }
}

void Control::autosaveTabsAside() {
    for (size_t i = 0; i < tabs.size(); i++) {
        auto& tab = tabs[i];
        if (i == activeTab || !tab.doc || !tab.undo.isChangedAutosave()) {
            continue;
        }
        // Nothing edits a document aside, so it is saved here, at once: each one only once after it is put aside
        auto path = ambitus::tabs::autosavePath(tab.path, Util::getCacheSubfolder("autosaves"),
                                                static_cast<long>(Util::getPid()), tab.serial);
        fs::path temp = path;
        temp += u8"~";
        SaveHandler handler;
        tab.doc->lock_shared();
        handler.prepareSave(tab.doc.get(), path);
        tab.doc->unlock_shared();
        handler.saveTo(temp);
        if (!handler.getErrorMessage().empty()) {
            g_warning("Could not autosave a tab: %s", handler.getErrorMessage().c_str());
            continue;
        }
        try {
            fs::rename(temp, path);
            if (!tab.autosave.empty() && tab.autosave != path && fs::exists(tab.autosave)) {
                fs::remove(tab.autosave);
            }
        } catch (const fs::filesystem_error& e) {
            g_warning("Could not autosave a tab: %s", e.what());
            continue;
        }
        tab.autosave = path;
        tab.undo.autosaved();
    }
}

void Control::deleteTabAutosaves() {
    for (auto& tab: tabs) {
        try {
            if (!tab.autosave.empty() && fs::exists(tab.autosave)) {
                fs::remove(tab.autosave);
            }
        } catch (const fs::filesystem_error& e) {
            g_warning("Could not remove the autosave of a tab: %s", e.what());
        }
        tab.autosave.clear();
    }
}

bool Control::isTabModifiedAside(const fs::path& path) const {
    for (size_t i = 0; i < tabs.size(); i++) {
        if (i != activeTab && tabs[i].path == path) {
            return tabs[i].undo.isChanged();
        }
    }
    return false;
}

void Control::saveTabAside(size_t index, const fs::path& as, std::function<void(bool)> done) {
    if (index >= tabs.size() || index == activeTab || !tabs[index].doc) {
        done(false);
        return;
    }
    auto& tab = tabs[index];
    const fs::path file = tab.path;
    const unsigned serial = tab.serial;
    if (!tab.undo.isChanged() && as.empty()) {
        done(true);
        return;
    }
    if (!as.empty()) {
        saveTabAsideTo(ambitus::tabs::InactiveTabSave{file, serial}, as);
        if (as != file) {
            // another file: the tab goes with the new one, as the tab in the window does in a Save As
            setTabPathAside(serial, as);
        }
        done(true);
        return;
    }
    // the question is the one of a save in the window: a document with a file asks where to save it, one without a file
    // only the first time; a name chosen here is the name of the tab
    const fs::path suggested = file.empty() ? saveFolderForTabAside(tab) / saveNameForTabAside(tab) : file;
    const bool named = file.empty();
    xoj::SaveExportDialog::showSaveFileDialog(
            getGtkWindow(), settings, suggested,
            [ctrl = this, file, serial, named, done = std::move(done)](std::optional<fs::path> chosen) {
                if (!chosen || chosen->empty()) {
                    done(false);
                    return;
                }
                ctrl->saveTabAsideTo(ambitus::tabs::InactiveTabSave{file, serial}, *chosen);
                if (named && *chosen != file) {
                    ctrl->setTabPathAside(serial, *chosen);  // the tab follows the name it was given
                }
                done(true);
            });
}

void Control::saveTabAsideTo(const ambitus::tabs::InactiveTabSave& save, const fs::path& target) {
    ambitus::Tab* tab = findTabAside(save.serial, save.path);
    if (!tab || !tab->doc) {
        return;
    }
    SaveHandler handler;
    tab->doc->lock_shared();
    handler.prepareSave(tab->doc.get(), target);
    tab->doc->unlock_shared();
    handler.saveTo(target);
    if (!handler.getErrorMessage().empty()) {
        g_warning("Could not save a tab aside: %s", handler.getErrorMessage().c_str());
        return;
    }
    tab->doc->lock();
    handler.updateDocumentInfo(tab->doc.get());
    tab->doc->setFilepath(target);
    tab->doc->unlock();
    tab->undo.saved();
    const fs::path autosave = ambitus::tabs::autosavePath(target, {}, 0, 0);
    if (!tab->autosave.empty() && tab->autosave != autosave) {
        try {
            if (fs::exists(tab->autosave)) {
                fs::remove(tab->autosave);
            }
        } catch (const fs::filesystem_error& e) {
            g_warning("Could not remove the autosave of a tab: %s", e.what());
        }
    }
    tab->autosave = fs::exists(autosave) ? autosave : fs::path{};
    tabsChanged();
}

void Control::setTabPathAside(unsigned serial, const fs::path& to) {
    if (ambitus::Tab* tab = findTabAside(serial, {}); tab && tab->doc) {
        tab->path = to;
        tab->doc->lock();
        tab->doc->setFilepath(to);
        tab->doc->unlock();
        tabsChanged();
    }
}

auto Control::findTabAside(unsigned serial, const fs::path& path) -> ambitus::Tab* {
    for (size_t i = 0; i < tabs.size(); i++) {
        if (i != activeTab && tabs[i].serial == serial && (path.empty() || tabs[i].path == path)) {
            return &tabs[i];
        }
    }
    return nullptr;
}

auto Control::saveFolderForTabAside(const ambitus::Tab& tab) -> fs::path {
    return tab.doc->createSaveFoldername(settings->getLastSavePath());
}

auto Control::saveNameForTabAside(const ambitus::Tab& tab) -> fs::path {
    return tab.doc->createSaveFilename(Document::XOPP, settings->getDefaultSaveName());
}

void Control::parkActiveTabForRename(size_t index, ambitus::Tab& parked) {
    // the active tab gets an object of its own, as in a tab put aside (parkActiveTab), so that `index` can take the one
    // in the window with the history as it is; the one that comes back writes its own autosave
    clearSelectionEndText();
    resetGeometryTool();

    doc->lock_shared();
    auto file = doc->getEvMetadataFilename();
    doc->unlock_shared();
    metadata->storeMetadata(file, static_cast<int>(getCurrentPageNo()), zoom->getZoomReal());
    metadata->documentChanged();

    const size_t active = activeTab;
    auto& current = tabs[active];
    current.doc = std::make_unique<Document>(quietHandler());
    current.doc->lock();
    doc->lock_shared();
    *current.doc = *doc;
    parked.path = doc->getFilepath();
    doc->unlock_shared();
    current.doc->unlock();
    current.undo = undoRedo->takeState();
    keepAutosaveAside(current);

    // the document aside takes the window and its history: the one of the tab aside, that nothing edits, as it is
    activeTab = index;
    doc->lock();
    *doc = *parked.doc;
    doc->unlock();
    parked.doc.reset();
    undoRedo->restoreState(std::move(parked.undo));
    parked.undo = {};
    lastAutosaveFilename = std::exchange(parked.autosave, {});
    setEmergencyDocument(doc);
    fileLoaded();  // the title and the view show the document that came to the window
    tabs.erase(tabs.begin() + static_cast<std::ptrdiff_t>(index));
    activeTab = active - (index < active ? 1 : 0);
    tabsChanged();
}

void Control::renameTabAside(size_t index, const fs::path& file, const std::string& name,
                             std::function<void(bool)> fallback) {
    if (activeTab == ambitus::NO_TAB || index >= tabs.size() || index == activeTab || tabs[index].path != file) {
        fallback(true);
        return;
    }
    const bool libraryShown = win && win->isLibraryShown();
    const fs::path shown = tabs[activeTab].path;
    const size_t shownTab = tabs[activeTab].serial;
    const bool board = isBoardOpen();

    // the document aside comes to the window with its history, so that a save of it says that it was saved
    parkActiveTabForRename(index, tabs[index]);

    // after a save that went through, the tab in the window closes, staying on what it showed (the library, or the
    // notebook it had, nothing having touched it meanwhile); after one that did not, the tab that was there comes back
    auto leave = [ctrl = this, shown, shownTab, libraryShown, board, file]() {
        if (libraryShown) {
            ctrl->win->showLibrary();
        } else if (auto* tab = ctrl->findTabAside(shownTab, shown); tab && !tab->undo.isChanged()) {
            ctrl->activateTab(static_cast<size_t>(tab - ctrl->tabs.data()));
            if (board) {
                ctrl->setBoardOpen(true);
            }
        } else {
            ctrl->win->showLibrary();  // the notebook it had changed while the save was asked about
        }
        ctrl->tabsChanged();
    };
    this->save([ctrl = this, file, name, fallback, leave](bool saved) {
        bool renamed = false;
        if (saved) {
            if (auto to = ambitus::rename::moveNotebook(file, name, ambitus::versions::defaultRoot())) {
                if (RecentManager::moveRecentFileFilename(file, *to)) {
                    RecentManager::addRecentFileFilename(*to);
                }
                if (ctrl->win) {
                    ctrl->win->notebookMoved(file, *to);
                }
                ctrl->followRenamedFile(file, *to);
                renamed = true;
            }
        }
        if (!renamed) {
            fallback(false);
            leave();  // the tab comes back to what it showed, with the tab aside untouched
            return;
        }
        // the tab aside is left in the window by the save; the notebook renamed follows the file as any other
        leave();
    });
}

void Control::activateTab(size_t index) {
    if (index >= tabs.size() || index == activeTab) {
        if (win && index == activeTab) {
            win->showEditor();
        }
        return;
    }
    parkActiveTab();

    auto& tab = tabs[index];
    activeTab = index;
    doc->lock();
    *doc = *tab.doc;  // fires DOCUMENT_CHANGE_COMPLETE
    doc->unlock();
    tab.doc.reset();
    undoRedo->restoreState(std::move(tab.undo));
    tab.undo = {};
    lastAutosaveFilename = std::exchange(tab.autosave, {});

    setEmergencyDocument(doc);
    fileLoaded();
    if (win) {
        win->showEditor();
    }
    tabsChanged();
}

void Control::openInTab(fs::path filepath, int scrollToPage) {
    for (size_t i = 0; i < tabs.size(); i++) {
        fs::path path = tabs[i].path;
        if (i == activeTab) {
            doc->lock_shared();
            path = doc->getFilepath();
            doc->unlock_shared();
        }
        if (!path.empty() && path == filepath) {
            activateTab(i);
            if (scrollToPage >= 0) {
                scrollHandler->scrollToPage(static_cast<size_t>(scrollToPage));
            }
            if (win) {
                win->showEditor();
            }
            return;
        }
    }

    startNewTab();
    const size_t previous = newTabAfter;  // the tab put aside, to come back to if the file does not open
    // the new document gets its tab when it is loaded (fileLoaded → updateWindowTitle → ensureActiveTab)
    openFileWithoutSavingTheCurrentDocument(std::move(filepath), false, scrollToPage, [ctrl = this, previous](bool ok) {
        ctrl->newTabAfter = ambitus::NO_TAB;
        if (!ok && ctrl->activeTab == ambitus::NO_TAB && previous != ambitus::NO_TAB) {
            ctrl->activateTab(previous);
        }
        ctrl->tabsChanged();
    });
}

void Control::startNewTab() {
    ensureActiveTab();
    const size_t previous = activeTab;
    parkActiveTab();
    newTabAfter = previous;
}

void Control::closeActiveTab() {
    if (activeTab != ambitus::NO_TAB) {
        closeTab(activeTab);
    }
}

void Control::closeTab(size_t index) {
    if (index >= tabs.size()) {
        return;
    }
    activateTab(index);
    fs::path path;
    doc->lock_shared();
    path = doc->getFilepath();
    doc->unlock_shared();
    const int page = static_cast<int>(getCurrentPageNo());
    this->close(
            [ctrl = this, path, page](bool closed) {
                if (closed) {
                    ctrl->closedTabs.push(path, page);  // unsaved new files (no path) are skipped
                }
                if (!closed || ctrl->activeTab == ambitus::NO_TAB) {
                    return;
                }
                const size_t closedTab = ctrl->activeTab;
                const size_t next = ambitus::tabs::afterClose(ctrl->tabs.size(), closedTab, closedTab);
                ctrl->tabs.erase(ctrl->tabs.begin() + static_cast<std::ptrdiff_t>(closedTab));
                ctrl->activeTab = ambitus::NO_TAB;
                if (next != ambitus::NO_TAB) {
                    ctrl->activateTab(next);
                } else {
                    ctrl->tabsChanged();
                    if (ctrl->win) {
                        ctrl->win->showLibrary();
                    }
                }
            },
            true, true);
}

auto Control::getTabs() const -> std::vector<ambitus::TabInfo> {
    std::vector<ambitus::TabInfo> infos;
    for (size_t i = 0; i < tabs.size(); i++) {
        ambitus::TabInfo info;
        info.active = i == activeTab;
        if (info.active) {
            doc->lock_shared();
            info.path = doc->getFilepath();
            doc->unlock_shared();
            info.modified = undoRedo->isChanged();
        } else {
            info.path = tabs[i].path;
            info.modified = tabs[i].undo.isChanged();
        }
        infos.push_back(std::move(info));
    }
    return infos;
}

void Control::followRenamedFile(const fs::path& from, const fs::path& to) {
    // the autosave beside the file moved with it (drafts::moveWithSideFiles): what is there under the new name is kept
    auto followAutosave = [](fs::path& autosave, const fs::path& was, const fs::path& now) {
        if (autosave.empty() || autosave != ambitus::tabs::autosavePath(was, {}, 0, 0)) {
            return;
        }
        const fs::path moved = ambitus::tabs::autosavePath(now, {}, 0, 0);
        autosave = fs::exists(moved) ? moved : fs::path{};
    };

    // the position of the open document is written under the old name first, then its entry is copied to the new one
    metadata->documentChanged();
    if (auto entry = MetadataManager::getForFile(from)) {
        metadata->storeMetadata(to, entry->page, entry->zoom);
        metadata->documentChanged();
    }

    doc->lock();
    const bool onScreen = doc->getFilepath() == from;
    if (onScreen) {
        doc->setFilepath(to);
    }
    doc->unlock();
    if (onScreen) {
        followAutosave(lastAutosaveFilename, from, to);
        updateWindowTitle();  // the title shows the name of the file
    }

    for (auto& tab: tabs) {
        if (tab.path != from) {
            continue;
        }
        tab.path = to;
        if (tab.doc) {
            tab.doc->lock();
            tab.doc->setFilepath(to);
            tab.doc->unlock();
        }
        followAutosave(tab.autosave, from, to);
    }
    tabsChanged();
}

void Control::updateReopenAction() {
    if (actionDB) {
        actionDB->enableAction(Action::REOPEN_CLOSED_TAB, !closedTabs.empty());
    }
}

bool Control::canReopenClosedTab() const { return !closedTabs.empty(); }

void Control::reopenClosedTab() {
    std::vector<fs::path> open;
    for (auto const& tab: getTabs()) {
        if (!tab.path.empty()) {
            open.push_back(tab.path);
        }
    }
    auto found = closedTabs.pop(
            [&open](const fs::path& path) { return std::find(open.begin(), open.end(), path) != open.end(); },
            [](const fs::path& path) {
                std::error_code err;
                return fs::exists(path, err);
            });
    if (found) {
        openInTab(found->path, found->page);
    }
    updateReopenAction();
}

std::vector<ambitus::restoretabs::SavedTab> Control::tabsForRestore() const {
    std::vector<ambitus::restoretabs::SavedTab> tabs;
    for (auto const& info: getTabs()) {
        if (info.path.empty()) {
            continue;
        }
        int page = 0;
        if (info.active) {
            page = static_cast<int>(getCurrentPageNo());
        } else if (auto metadata = MetadataManager::getForFile(info.path)) {
            page = metadata->page;
        }
        tabs.push_back({info.path, page, info.active});
    }
    return tabs;
}

bool Control::restoreTabsFromLastTime() {
    Settings* settings = getSettings();
    if (!settings->getAmbitusOpenTabsFromLastTime()) {
        return false;
    }
    std::vector<ambitus::restoretabs::SavedTab> tabs;
    for (auto& tab: ambitus::restoretabs::deserialize(settings->getAmbitusOpenTabs())) {
        if (tab.path.empty()) {
            continue;
        }
        if (std::error_code err; !fs::exists(tab.path, err)) {
            continue;
        }
        tabs.push_back(std::move(tab));
    }
    if (tabs.empty()) {
        return false;
    }
    size_t active = 0;
    for (size_t i = 0; i < tabs.size(); i++) {
        if (tabs[i].active) {
            active = i;
            break;
        }
    }
    for (auto const& tab: tabs) {
        openInTab(tab.path, tab.page);
    }
    activateTab(active);
    // Every load queues a metadata callback on the main loop. A tab parked before its callback runs would remember
    // page one instead of the page it was saved at. Once those callbacks have gone, put the pages back and show the
    // active notebook at its own page.
    Util::execInUiThread([ctrl = this, tabs = std::move(tabs), active]() {
        for (auto const& tab: tabs) {
            ctrl->metadata->storeMetadata(tab.path, tab.page, ctrl->zoom->getZoomReal());
            ctrl->metadata->documentChanged();
        }
        ctrl->scrollHandler->scrollToPage(static_cast<size_t>(tabs[active].page));
    });
    tabsChanged();
    return true;
}

void Control::tabsChanged() {
    updateReopenAction();
    if (win) {
        win->tabsChanged();
    }
}

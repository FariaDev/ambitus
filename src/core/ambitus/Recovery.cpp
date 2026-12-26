#include "Recovery.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <set>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif

#include "ambitus/Drafts.h"
#include "ambitus/Tabs.h"
#include "ambitus/Versions.h"
#include "control/Control.h"
#include "gui/MainWindow.h"
#include "util/PathUtil.h"
#include "util/PlaceholderString.h"
#include "util/XojMsgBox.h"
#include "util/i18n.h"

namespace ambitus::recovery {

std::optional<fs::path> newerCopy(const fs::path& notebook) {
    std::error_code ec;
    const fs::path copy = tabs::autosavePath(notebook, {}, 0, 0);
    if (!fs::is_regular_file(copy, ec) || !fs::is_regular_file(notebook, ec)) {
        return std::nullopt;
    }
    const auto copied = fs::last_write_time(copy, ec);
    if (ec) {
        return std::nullopt;
    }
    const auto saved = fs::last_write_time(notebook, ec);
    if (ec || copied <= saved) {
        return std::nullopt;
    }
    return copy;
}

bool takeCopy(const fs::path& versionsRoot, const fs::path& notebook, const fs::path& copy) {
    if (!versions::keep(versionsRoot, notebook, versions::Clock::now(), std::chrono::seconds(0), 30)) {
        return false;
    }
    std::error_code ec;
    const fs::path real = fs::canonical(notebook, ec);
    if (ec) {
        return false;
    }
    fs::rename(copy, real, ec);
    return !ec;
}

bool setCopyAside(const fs::path& versionsRoot, const fs::path& notebook, const fs::path& copy) {
    return versions::add(versionsRoot, notebook, copy, versions::Clock::now(), 30) && [&] {
        std::error_code ec;
        fs::remove(copy, ec);
        return !ec;
    }();
}

bool askIfNewer(GtkWindow* window, const fs::path& notebook, std::function<void()> open) {
    static std::set<fs::path> asked;  // an answer that could not be carried out is not asked again
    if (asked.count(notebook)) {
        return false;
    }
    const auto copy = newerCopy(notebook);
    if (!copy) {
        return false;
    }
    asked.insert(notebook);

    std::error_code ec;
    // file_clock has no portable way to system_clock before C++20 is complete everywhere
    const auto age = fs::file_time_type::clock::now() - fs::last_write_time(*copy, ec);
    const auto when = versions::Clock::now() - std::chrono::duration_cast<versions::Clock::duration>(age);

    enum { TAKE = 1, KEEP };
    XojMsgBox::askQuestion(
            window, _("There is a newer copy of this notebook"),
            FS(_F("Ambitus closed before saving \"{1}\". The copy is from {2}. The one you do not open stays in the "
                  "earlier versions of the notebook.") %
               notebook.stem().u8string() % versions::describe(when, versions::Clock::now())),
            {{_("Open the newer copy"), TAKE}, {_("Open as it was saved"), KEEP}},
            [window, notebook, copy = *copy, open = std::move(open)](int response) {
                const auto root = versions::defaultRoot();
                bool ok = true;
                if (response == TAKE) {
                    ok = takeCopy(root, notebook, copy);
                } else if (response == KEEP) {
                    ok = setCopyAside(root, notebook, copy);
                } else {
                    asked.erase(notebook);  // closed without an answer: the copy stays, and is offered next time
                }
                if (!ok) {
                    XojMsgBox::showErrorToUser(
                            window, FS(_F("Could not do it. The copy is still at \"{1}\".") % copy.u8string()));
                }
                open();
                asked.erase(notebook);
            });
    return true;
}

long ownerOf(const std::string& fileName) {
    const std::string ending = ".autosave.xopp";
    if (fileName.size() <= ending.size() ||
        fileName.compare(fileName.size() - ending.size(), ending.size(), ending) != 0) {
        return 0;
    }
    const std::string stem = fileName.substr(0, fileName.size() - ending.size());
    char* end = nullptr;
    const long pid = std::strtol(stem.c_str(), &end, 10);
    const std::string rest = end;
    return pid > 0 && (rest.empty() || rest.rfind("-tab", 0) == 0) ? pid : 0;
}

std::vector<fs::path> abandoned(const fs::path& folder, const std::function<bool(long)>& isRunning) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto const& entry: fs::directory_iterator(folder, ec)) {
        std::error_code fileError;
        const long pid = ownerOf(std::string(char_cast(entry.path().filename().u8string())));
        if (pid > 0 && entry.is_regular_file(fileError) && !isRunning(pid)) {
            out.push_back(entry.path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

namespace {
bool processRuns(long pid) {
#ifdef _WIN32
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!h) {
        return false;
    }
    DWORD code = 0;
    const bool runs = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return runs;
#else
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}
}  // namespace

void untitledToDrafts(Control* control) {
    const auto found = abandoned(Util::getCacheSubfolder("autosaves"), processRuns);
    if (found.empty()) {
        return;
    }
    const fs::path folder = drafts::folder();
    std::error_code ec;
    fs::create_directories(folder, ec);
    size_t back = 0;
    for (auto const& file: found) {
        GDateTime* now = g_date_time_new_now_local();
        std::tm t{};
        t.tm_year = g_date_time_get_year(now) - 1900;
        t.tm_mon = g_date_time_get_month(now) - 1;
        t.tm_mday = g_date_time_get_day_of_month(now);
        t.tm_hour = g_date_time_get_hour(now);
        t.tm_min = g_date_time_get_minute(now);
        g_date_time_unref(now);
        const std::string name = drafts::newName(t, [&folder](const std::string& n) {
            std::error_code e;
            return fs::exists(folder / (n + ".xopp"), e);
        });
        if (drafts::moveWithSideFiles(file, folder / (name + ".xopp"))) {
            back++;
        } else {
            g_warning("Could not bring back %s", char_cast(file.u8string().c_str()));
        }
    }
    if (back > 0 && control->getWindow()) {
        control->getWindow()->showToast(back == 1 ?
                                                std::string(_("What was not saved last time is in the drafts.")) :
                                                FS(_F("{1} documents not saved last time are in the drafts.") % back));
        control->getWindow()->refreshLibrary();
    }
}

}  // namespace ambitus::recovery

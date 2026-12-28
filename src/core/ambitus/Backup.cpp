/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include "Backup.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <utility>

#include <glib.h>
#include <zlib.h>

#include "control/Control.h"
#include "control/settings/Settings.h"
#include "gui/MainWindow.h"
#include "util/GzUtil.h"
#include "util/PathUtil.h"
#include "util/Util.h"
#include "util/i18n.h"

#include "Drafts.h"
#include "LiveSave.h"
#include "SettingsApply.h"

namespace ambitus {

using namespace std::chrono_literals;

namespace backup {

namespace {
/// Some disks (FAT) keep the time of a file to two seconds
constexpr auto TIME_TOLERANCE = 3s;
constexpr size_t MAX_XML = 64 * 1024 * 1024;  ///< Read to look for the name of the PDF, which comes near the start

bool sameContent(const fs::path& a, const fs::path& b) {
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    std::array<char, 65536> p{}, q{};
    while (x && y) {
        x.read(p.data(), p.size());
        y.read(q.data(), q.size());
        if (x.gcount() != y.gcount() || std::memcmp(p.data(), q.data(), static_cast<size_t>(x.gcount())) != 0) {
            return false;
        }
    }
    return x.eof() && y.eof();
}

/// The value of an attribute in a tag, with the entities of XML undone
std::string attribute(const std::string& tag, const std::string& name) {
    const std::string key = " " + name + "=\"";
    const size_t at = tag.find(key);
    if (at == std::string::npos) {
        return {};
    }
    const size_t from = at + key.size();
    const size_t to = tag.find('"', from);
    if (to == std::string::npos) {
        return {};
    }
    std::string v = tag.substr(from, to - from);
    // &amp; last, or "&amp;lt;" would be undone twice
    for (auto const& [entity, c]: {std::pair{"&lt;", "<"}, std::pair{"&gt;", ">"}, std::pair{"&quot;", "\""},
                                   std::pair{"&apos;", "'"}, std::pair{"&amp;", "&"}}) {
        for (size_t i = 0; (i = v.find(entity, i)) != std::string::npos; i++) {
            v.replace(i, std::strlen(entity), c);
        }
    }
    return v;
}

/// The PDF that the notebook is written over, when it is a file of its own
std::optional<fs::path> pdfOf(const fs::path& notebook) {
    gzFile in = GzUtil::openPath(notebook, "r");
    if (!in) {
        return std::nullopt;
    }
    std::string text;
    std::array<char, 65536> buf{};
    std::optional<fs::path> pdf;
    size_t total = 0;
    for (int n = 0; total < MAX_XML && (n = gzread(in, buf.data(), buf.size())) > 0; total += static_cast<size_t>(n)) {
        text.append(buf.data(), static_cast<size_t>(n));
        size_t at = 0;
        bool found = false;
        while ((at = text.find("<background", at)) != std::string::npos) {
            const size_t end = text.find('>', at);
            if (end == std::string::npos) {
                break;
            }
            const std::string tag = text.substr(at, end - at);
            const std::string file = attribute(tag, "filename");
            if (attribute(tag, "type") == "pdf" && !file.empty()) {
                if (attribute(tag, "domain") == "absolute") {
                    fs::path p(std::u8string(file.begin(), file.end()));
                    pdf = p.is_absolute() ? p : notebook.parent_path() / p;
                }
                found = true;  // the first page with a PDF names it, for all of them
                break;
            }
            at = end;
        }
        if (found) {
            break;
        }
        // a tag may be cut between two reads
        text.erase(0, at == std::string::npos ? text.size() - std::min<size_t>(text.size(), 16) : at);
    }
    gzclose(in);
    return pdf;
}

std::string hashOf(const fs::path& path) {
    const auto text = path.lexically_normal().generic_u8string();
    gchar* sum = g_compute_checksum_for_string(G_CHECKSUM_SHA1, reinterpret_cast<const char*>(text.data()),
                                               static_cast<gssize>(text.size()));
    std::string out(sum, 6);
    g_free(sum);
    return out;
}
}  // namespace

bool isInside(const fs::path& folder, const fs::path& parent) {
    if (folder.empty() || parent.empty()) {
        return false;
    }
    std::error_code ec;
    const fs::path f = fs::weakly_canonical(folder, ec);
    const fs::path p = fs::weakly_canonical(parent, ec);
    const auto [at, end] = std::mismatch(p.begin(), p.end(), f.begin(), f.end());
    return at == p.end() || (std::next(at) == p.end() && at->empty());
}

fs::path destinationOf(const fs::path& notebooks, const fs::path& backup, const fs::path& notebook) {
    if (isInside(notebook, notebooks)) {
        std::error_code ec;
        return backup / fs::weakly_canonical(notebook, ec).lexically_relative(fs::weakly_canonical(notebooks, ec));
    }
    const fs::path parent = notebook.parent_path();
    fs::path folder = parent.filename();
    folder += "-" + hashOf(parent);
    return backup / "Other folders" / folder / notebook.filename();
}

bool isStale(const fs::path& file, const fs::path& copy) {
    const auto a = livesave::stampOf(file);
    const auto b = livesave::stampOf(copy);
    if (!a) {
        return false;  // gone meanwhile: the copy stays
    }
    return !b || a->size != b->size || std::chrono::abs(a->time - b->time) > TIME_TOLERANCE;
}

std::string copyFile(const fs::path& file, const fs::path& copy, const std::function<fs::path()>& aside) {
    std::error_code ec;
    fs::create_directories(copy.parent_path(), ec);
    if (ec) {
        return ec.message();
    }
    const auto time = fs::last_write_time(file, ec);
    if (ec) {
        return ec.message();
    }
    if (fs::exists(copy, ec)) {
        const auto theirs = fs::last_write_time(copy, ec);
        if (!ec && theirs - time > TIME_TOLERANCE) {
            if (!sameContent(file, copy)) {
                fs::rename(copy, aside(), ec);
                if (ec) {
                    return ec.message();
                }
            }
        }
    }
    std::string error = livesave::replaceFile(copy, [&](const fs::path& temp) -> std::string {
        std::error_code e;
        fs::copy_file(file, temp, fs::copy_options::overwrite_existing, e);
        return e ? e.message() : std::string();
    });
    if (error.empty()) {
        fs::last_write_time(copy, time, ec);
    }
    return error;
}

std::vector<fs::path> companionsOf(const fs::path& notebook) {
    std::vector<fs::path> out;
    std::error_code ec;
    const std::u8string prefix = notebook.filename().u8string() + u8".";
    for (fs::directory_iterator it(notebook.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (it->is_regular_file(e) && it->path().filename().u8string().starts_with(prefix)) {
            out.push_back(it->path());
        }
    }
    if (auto pdf = pdfOf(notebook); pdf && fs::is_regular_file(*pdf, ec)) {
        out.push_back(*pdf);
    }
    return out;
}

std::string copyNotebook(const fs::path& notebooks, const fs::path& backup, const fs::path& notebook) {
    std::error_code ec;
    if (!fs::is_regular_file(notebook, ec)) {
        return {};  // renamed or deleted meanwhile: the copies there stay as they are
    }
    const fs::path copy = destinationOf(notebooks, backup, notebook);
    if (!isStale(notebook, copy)) {
        return {};
    }
    auto asideOf = [](const fs::path& file) {
        return [file]() {
            std::array<char, 32> when{};
            const std::time_t now = std::time(nullptr);
            std::strftime(when.data(), when.size(), " (%Y-%m-%d %H-%M-%S)", std::localtime(&now));
            fs::path out = file;
            out.replace_filename(file.stem() += fs::path(when.data()) += file.extension());
            return out;
        };
    };
    // the notebook goes last: while its time is not the one of the file, everything is tried again
    for (auto const& file: companionsOf(notebook)) {
        // a PDF from elsewhere goes beside the notebook, or where it is in the folder of the notebooks
        const fs::path to = isInside(file, notebooks) ? destinationOf(notebooks, backup, file) :
                                                        copy.parent_path() / file.filename();
        if (isStale(file, to)) {
            if (auto error = copyFile(file, to, asideOf(to)); !error.empty()) {
                return error;
            }
        }
    }
    return copyFile(notebook, copy, asideOf(copy));
}

std::vector<fs::path> notebooksIn(const fs::path& folder) {
    std::vector<fs::path> out;
    std::error_code ec;
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) {
        const auto name = it->path().filename().u8string();
        std::error_code e;
        if (name.starts_with(u8".")) {
            if (it->is_directory(e)) {
                it.disable_recursion_pending();
            }
        } else if (it->path().extension() == ".xopp" && it->is_regular_file(e)) {
            out.push_back(it->path());
        }
        it.increment(ec);
    }
    return out;
}
}  // namespace backup

namespace {
using Steady = std::chrono::steady_clock;
constexpr auto PAUSE = 20s;          ///< After the last save: a cloud program would send every small change
constexpr auto LONGEST_WAIT = 2min;  ///< When the writing does not pause
constexpr auto RETRY = 1min;         ///< The folder is not there, or a copy failed
constexpr auto AT_QUIT = 5s;
}  // namespace

struct Backup::Shared {
    Control* control = nullptr;  ///< Only in the interface thread, while alive
    bool alive = true;           ///< Only in the interface thread

    mutable std::mutex mutex;
    std::condition_variable wake;
    std::condition_variable finished;
    fs::path notebooks;
    fs::path folder;
    std::uint64_t round = 0;  ///< Another folder was chosen: what was going on is of no use
    bool sweep = false;       ///< Look at every notebook
    struct Wait {
        Steady::time_point first;
        Steady::time_point due;
    };
    std::map<fs::path, Wait> waiting;
    bool stop = false;
    bool ended = false;
    Status status;
    bool told = false;  ///< The problem was shown, until a copy works again
    std::function<void()> listener;
};

Backup::Backup(Control* control): control(control), shared(std::make_shared<Shared>()) { shared->control = control; }

Backup::~Backup() {
    shared->alive = false;
    if (!worker.joinable()) {
        return;
    }
    std::unique_lock lock(shared->mutex);
    shared->stop = true;
    shared->wake.notify_all();
    // a disk of the network may not answer: the program does not stay open for it, and the copy is made the next time
    if (shared->finished.wait_for(lock, AT_QUIT, [this] { return shared->ended; })) {
        lock.unlock();
        worker.join();
    } else {
        lock.unlock();
        worker.detach();
    }
}

void Backup::folderChanged() {
    Settings* settings = control->getSettings();
    auto pathOf = [](const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); };
    const std::string own = settings->getAmbitusNotebooksFolder();
    {
        std::lock_guard lock(shared->mutex);
        shared->notebooks = pathOf(own.empty() ? settingsapply::summaVault() : own);
        shared->folder = pathOf(settings->getAmbitusBackupFolder());
        shared->round++;
        shared->waiting.clear();
        shared->told = false;
        shared->sweep = !shared->folder.empty();
        shared->status.state = shared->folder.empty() ? State::Off : State::Waiting;
        shared->status.last =
                std::chrono::system_clock::time_point(std::chrono::seconds(settings->getAmbitusBackupLast()));
    }
    if (shared->sweep && !worker.joinable()) {
        worker = std::thread([shared = this->shared] { run(shared); });
    }
    shared->wake.notify_all();
}

void Backup::saved(const fs::path& notebook) {
    if (drafts::isDraft(notebook) || notebook.extension() != ".xopp") {
        return;
    }
    std::lock_guard lock(shared->mutex);
    if (shared->folder.empty()) {
        return;
    }
    const auto now = Steady::now();
    auto& w = shared->waiting.try_emplace(notebook, Shared::Wait{now, now}).first->second;
    w.due = std::min(now + PAUSE, w.first + LONGEST_WAIT);
    shared->wake.notify_all();
}

Backup::Status Backup::status() const {
    std::lock_guard lock(shared->mutex);
    return shared->status;
}

void Backup::setListener(std::function<void()> listener) { shared->listener = std::move(listener); }

void Backup::run(const std::shared_ptr<Shared>& s) {
    std::unique_lock lock(s->mutex);

    // the lock is held here and while the status is written; never while copying
    auto report = [&s](State state, const std::string& error) {
        s->status.state = state;
        s->status.error = error;
        const bool bad = state == State::NoFolder || state == State::Failed;
        const bool tell = bad && !std::exchange(s->told, bad);
        std::int64_t last = 0;
        if (state == State::Done) {
            s->status.last = std::chrono::system_clock::now();
            last = std::chrono::duration_cast<std::chrono::seconds>(s->status.last.time_since_epoch()).count();
        }
        if (s->stop) {
            return;
        }
        Util::execInUiThread([s, state, tell, last, error] {
            if (!s->alive) {
                return;
            }
            if (last) {
                s->control->getSettings()->setAmbitusBackupLast(last);
            }
            if (auto* win = s->control->getWindow(); tell && win) {
                win->showToastError(state == State::NoFolder ?
                                            _("The backup folder was not found. The copies go on when it is back.") :
                                            _("Could not copy a notebook to the backup folder. Trying again."),
                                    error);
            }
            if (s->listener) {
                s->listener();
            }
        });
    };

    std::optional<Steady::time_point> retry;
    while (true) {
        const auto now = Steady::now();
        if (s->folder.empty()) {
            if (s->stop) {
                break;
            }
            s->wake.wait(lock);
            retry.reset();
            continue;
        }

        std::optional<Steady::time_point> next = s->sweep ? std::optional(now) : std::nullopt;
        for (auto const& [file, w]: s->waiting) {
            next = std::min(next.value_or(w.due), w.due);
        }
        if (retry && next) {
            next = std::max(*retry, *next);
        }
        if (s->stop && (!next || retry)) {
            break;
        }
        if (!s->stop && (!next || *next > now)) {
            const auto round = s->round;
            if (next) {
                s->wake.wait_until(lock, *next);
            } else {
                s->wake.wait(lock);
            }
            if (s->round != round) {
                retry.reset();  // another folder: at once
            }
            continue;
        }

        const auto round = s->round;
        const fs::path folder = s->folder;
        const fs::path notebooks = s->notebooks;
        std::error_code ec;
        lock.unlock();
        const bool there = fs::is_directory(folder, ec);
        lock.lock();
        if (s->round != round) {
            continue;
        }
        if (!there) {
            retry = Steady::now() + RETRY;
            report(State::NoFolder, "");
            continue;
        }

        std::set<fs::path> files;
        const bool sweep = std::exchange(s->sweep, false);
        for (auto it = s->waiting.begin(); it != s->waiting.end();) {
            if (s->stop || it->second.due <= now) {
                files.insert(it->first);
                it = s->waiting.erase(it);
            } else {
                ++it;
            }
        }
        report(State::Copying, "");
        lock.unlock();
        if (sweep && !notebooks.empty()) {
            for (auto& f: backup::notebooksIn(notebooks)) {
                files.insert(std::move(f));
            }
        }
        std::string error;
        std::vector<fs::path> failed;
        for (auto const& file: files) {
            {
                std::lock_guard again(s->mutex);
                if (s->round != round) {
                    break;
                }
            }
            if (auto e = backup::copyNotebook(notebooks, folder, file); !e.empty()) {
                g_warning("Backup: could not copy %s: %s", char_cast(file.u8string().c_str()), e.c_str());
                error = std::string(char_cast(file.filename().u8string().c_str())) + ": " + e;
                failed.push_back(file);
            }
        }
        lock.lock();
        if (s->round != round) {
            continue;
        }
        if (failed.empty()) {
            retry.reset();
            s->told = false;
            report(State::Done, "");
        } else {
            const auto due = Steady::now() + RETRY;
            retry = due;
            for (auto& f: failed) {
                s->waiting.try_emplace(std::move(f), Shared::Wait{due, due});
            }
            report(State::Failed, error);
        }
    }
    s->ended = true;
    s->finished.notify_all();
}

}  // namespace ambitus

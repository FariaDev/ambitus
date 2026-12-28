#include "LiveSave.h"

#include <algorithm>
#include <chrono>
#include <memory>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#include "ambitus/Backup.h"
#include "ambitus/Versions.h"
#include "control/Control.h"
#include "control/jobs/Job.h"
#include "control/jobs/SaveJob.h"
#include "control/jobs/XournalScheduler.h"
#include "control/settings/Settings.h"
#include "control/xojfile/SaveHandler.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "model/Document.h"
#include "undo/UndoRedoHandler.h"
#include "util/OutputStream.h"
#include "util/PathUtil.h"
#include "util/Util.h"
#include "util/i18n.h"

namespace ambitus {

namespace livesave {
guint delayAfterChange(int64_t lastWriteMs) {
    return static_cast<guint>(std::clamp<int64_t>(lastWriteMs * 8, 1500, 20000));
}

int64_t longestWait(int64_t lastWriteMs) { return std::clamp<int64_t>(lastWriteMs * 30, 10000, 60000); }

std::optional<Stamp> stampOf(const fs::path& file) {
    std::error_code ec;
    Stamp s;
    s.time = fs::last_write_time(file, ec);
    if (ec) {
        return std::nullopt;
    }
    s.size = fs::file_size(file, ec);
    if (ec) {
        return std::nullopt;
    }
    return s;
}

namespace {
/// The content reaches the disk before the name does; best effort
void flushToDisk(const fs::path& file) {
#ifndef _WIN32
    if (const int fd = ::open(file.c_str(), O_RDONLY); fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
#else
    (void)file;
#endif
}
}  // namespace

std::string replaceFile(const fs::path& target, const std::function<std::string(const fs::path&)>& write) {
    std::error_code ec;
    const fs::path real = fs::is_symlink(target, ec) ? fs::canonical(target, ec) : target;
    if (ec && real.empty()) {
        return ec.message();
    }
    // hidden and without the extension: neither the library nor Summa take it for a notebook
    fs::path temp = real;
    temp.replace_filename(fs::path(".") += real.filename());
    temp += ".saving";

    std::string error = write(temp);
    if (error.empty()) {
        if (const auto status = fs::status(real, ec); !ec && fs::exists(status)) {
            fs::permissions(temp, status.permissions(), ec);  // a disk without permissions is no reason not to save
        }
        flushToDisk(temp);
        fs::rename(temp, real, ec);
        if (!ec) {
            return {};
        }
        error = ec.message();
    }
    std::error_code ignored;
    fs::remove(temp, ignored);
    return error;
}
}  // namespace livesave

class LiveSaveJob: public Job {
public:
    LiveSaveJob(LiveSave* owner, std::unique_ptr<SaveHandler> handler, fs::path file, std::uint64_t id,
                bool keepVersions):
            owner(owner), handler(std::move(handler)), file(std::move(file)), id(id), keepVersions(keepVersions) {}

    JobType getType() override { return JOB_TYPE_AUTOSAVE; }

    void run() override {
        result = owner->write(*handler, file, keepVersions);
        callAfterRun();
    }
    void afterRun() override { owner->finished(*handler, file, id, result); }

private:
    LiveSave* owner;
    std::unique_ptr<SaveHandler> handler;
    fs::path file;
    std::uint64_t id;
    bool keepVersions;
    LiveSave::Result result;
};

LiveSave::LiveSave(Control* control): control(control) {}

LiveSave::~LiveSave() { disarm(); }

void LiveSave::arm(guint ms) {
    if (timer) {
        g_source_remove(timer);
    }
    timer = g_timeout_add(
            ms,
            +[](gpointer d) -> gboolean {
                auto* self = static_cast<LiveSave*>(d);
                self->timer = 0;
                self->saveNow();
                return G_SOURCE_REMOVE;
            },
            this);
}

void LiveSave::disarm() {
    if (timer) {
        g_source_remove(timer);
        timer = 0;
    }
    firstChange = 0;
}

bool LiveSave::covers(const fs::path& file) const {
    std::error_code ec;
    return control->getSettings()->isAutosaveEnabled() && file.extension() == ".xopp" && !held.count(file) &&
           fs::is_regular_file(file, ec);
}

void LiveSave::documentChanged() {
    if (!control->getUndoRedoHandler()->isChanged()) {
        disarm();
        return;
    }
    const int64_t now = g_get_monotonic_time();
    if (!firstChange) {
        firstChange = now;
    }
    const int64_t left = livesave::longestWait(lastWriteMs) - (now - firstChange) / 1000;
    arm(static_cast<guint>(std::clamp<int64_t>(left, 0, livesave::delayAfterChange(lastWriteMs))));
}

void LiveSave::saveNow(std::function<void(bool)> done) {
    auto answer = [&done](bool ok) {
        if (done) {
            done(ok);
        }
    };
    auto* undo = control->getUndoRedoHandler();
    if (!undo->isChanged()) {
        disarm();
        answer(true);
        return;
    }
    Document* doc = control->getDocument();
    doc->lock_shared();
    const fs::path file = doc->getFilepath();
    doc->unlock_shared();
    if (file.empty() || !covers(file)) {
        disarm();
        answer(false);
        return;
    }
    auto* xournal = control->getWindow() ? control->getWindow()->getXournal() : nullptr;
    if (xournal && xournal->getSelection()) {
        // what is selected is out of its page until it is let go: a file without it would be a loss
        arm(livesave::delayAfterChange(lastWriteMs));
        answer(false);
        return;
    }
    disarm();

    const std::uint64_t id = undo->currentId();
    for (auto& p: pending) {
        if (p.file == file && p.id == id) {
            if (done) {
                p.done.push_back(std::move(done));
            }
            return;
        }
    }

    const int64_t start = g_get_monotonic_time();
    if (control->getCurrentPageNo() == 0) {
        SaveJob::updatePreview(control);  // the preview is of the first page
    }
    auto handler = std::make_unique<SaveHandler>();
    doc->lock_shared();
    handler->prepareSave(doc, file);
    doc->unlock_shared();

    g_debug("LiveSave: the pen waited %" G_GINT64_FORMAT " us", g_get_monotonic_time() - start);

    pending.push_back({file, id, {}});
    if (done) {
        pending.back().done.push_back(std::move(done));
    }
    auto* job = new LiveSaveJob(this, std::move(handler), file, id, control->getSettings()->getAmbitusKeepVersions());
    // the same priority as the save of the user: they run in the order they were asked for
    control->getScheduler()->addJob(job, JOB_PRIORITY_URGENT);
    job->unref();
}

LiveSave::Result LiveSave::write(SaveHandler& handler, const fs::path& file, bool keepVersions) {
    const int64_t start = g_get_monotonic_time();
    Result r;
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        r.outcome = Outcome::Skipped;  // renamed, moved or deleted meanwhile: do not bring the old name back
        return r;
    }
    std::optional<livesave::Stamp> known;
    {
        std::lock_guard lock(stampsMutex);
        if (auto it = stamps.find(file); it != stamps.end()) {
            known = it->second;
        }
    }
    if (known && livesave::stampOf(file) != known) {
        // another program wrote on it (a cloud folder, another window): that one goes to the earlier versions
        if (!versions::keep(versions::defaultRoot(), file, versions::Clock::now(), std::chrono::seconds(0), 30)) {
            r.error = _("The file was changed by another program, and there was no room to keep that version.");
            return r;
        }
    } else if (keepVersions) {
        versions::keepBeforeSave(file);
    }

    r.error = livesave::replaceFile(file, [&](const fs::path& temp) -> std::string {
        GzOutputStream out(temp);
        if (!out.getLastError().empty()) {
            return out.getLastError();
        }
        handler.saveTo(&out, file);  // the images of the pages are named after the notebook, not after temp
        out.close();
        return handler.getErrorMessage().empty() ? out.getLastError() : handler.getErrorMessage();
    });
    if (!r.error.empty()) {
        return r;
    }
    seen(file);
    if (keepVersions) {
        versions::markSaved(versions::defaultRoot(), file);
    }
    r.outcome = Outcome::Saved;
    r.ms = (g_get_monotonic_time() - start) / 1000;
    return r;
}

void LiveSave::finished(SaveHandler& handler, const fs::path& file, std::uint64_t id, const Result& result) {
    std::vector<std::function<void(bool)>> done;
    for (auto it = pending.begin(); it != pending.end(); ++it) {
        if (it->file == file && it->id == id) {
            done = std::move(it->done);
            pending.erase(it);
            break;
        }
    }
    const bool ok = result.outcome == Outcome::Saved;
    if (ok) {
        Document* doc = control->getDocument();
        doc->lock();
        handler.updateDocumentInfo(doc);
        doc->unlock();
        lastWriteMs = result.ms;
        failing.erase(file);
        control->savedInBackground(file, id);
        control->getBackup().saved(file);
    } else if (result.outcome == Outcome::Failed) {
        g_warning("Could not save %s: %s", char_cast(file.u8string().c_str()), result.error.c_str());
        if (failing.insert(file).second && control->getWindow()) {
            control->getWindow()->showToastError(_("Could not save the notebook. Trying again."), result.error);
        }
        if (!timer) {
            arm(30 * 1000);
        }
    } else if (!timer) {
        documentChanged();  // a renamed notebook is saved under its new name
    }
    for (auto& d: done) {
        d(ok);
    }
}

void LiveSave::seen(const fs::path& file) {
    auto stamp = livesave::stampOf(file);
    std::lock_guard lock(stampsMutex);
    if (stamp) {
        stamps[file] = *stamp;
    } else {
        stamps.erase(file);
    }
}

void LiveSave::hold(const fs::path& file) { held.insert(file); }

void LiveSave::release(const fs::path& file) { held.erase(file); }

void LiveSave::followMove(const fs::path& from, const fs::path& to) {
    if (held.erase(from)) {
        held.insert(to);
    }
    seen(from);
    seen(to);
}

}  // namespace ambitus

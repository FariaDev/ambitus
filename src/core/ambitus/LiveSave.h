/*
 * Ambitus
 *
 * Saves the notebook while it is written on, a moment after the last change,
 * without stopping the pen: the document is copied in the interface thread
 * (quick), and the file is written in the scheduler's. The new file takes the
 * place of the old one only when it is whole, so a crash or a power cut leaves
 * one or the other, never half of one.
 *
 * It leaves alone what is not safe to write over by itself: a file that did not
 * load well, one that is gone, a document without a file. The autosave of
 * Xournal++ (a hidden copy) goes on for those.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <glib.h>

#include "filesystem.h"

class Control;
class SaveHandler;

namespace ambitus {

namespace livesave {
/// How long after the last change the file is written (ms): more for a notebook that takes long to write, so a big one
/// does not keep the processor busy
guint delayAfterChange(int64_t lastWriteMs);
/// How long the changes may wait when they do not stop (ms)
int64_t longestWait(int64_t lastWriteMs);

/// What a file was like when it was last read or written here, to notice another program changing it
struct Stamp {
    fs::file_time_type time;
    std::uintmax_t size = 0;
    bool operator==(const Stamp& o) const { return time == o.time && size == o.size; }
};
std::optional<Stamp> stampOf(const fs::path& file);

/// Writes target whole or not at all: `write` fills a hidden file beside it (and returns what went wrong, or nothing),
/// which then takes its place. The permissions stay, and a link goes on being a link. What went wrong, or nothing.
std::string replaceFile(const fs::path& target, const std::function<std::string(const fs::path&)>& write);
}  // namespace livesave

class LiveSave {
public:
    explicit LiveSave(Control* control);
    ~LiveSave();
    LiveSave(const LiveSave&) = delete;
    LiveSave& operator=(const LiveSave&) = delete;

    /// The document in the window changed, or is another one now
    void documentChanged();

    /// Saves the document in the window now, in the background, if it has changes. done(true) when the file has them.
    void saveNow(std::function<void(bool)> done = {});

    /// The file was just read or written whole: what is on disk is known
    void seen(const fs::path& file);
    /// Never writes over this file by itself (it did not load well), until the user saves it
    void hold(const fs::path& file);
    void release(const fs::path& file);
    /// The program renamed or moved the file
    void followMove(const fs::path& from, const fs::path& to);

    /// Whether this file is one saved while it is written on
    bool covers(const fs::path& file) const;

private:
    friend class LiveSaveJob;
    enum class Outcome { Saved, Skipped, Failed };
    struct Result {
        Outcome outcome = Outcome::Failed;
        std::string error;
        int64_t ms = 0;
    };
    /// in the scheduler's thread
    Result write(SaveHandler& handler, const fs::path& file, bool keepVersions);
    /// back in the interface thread
    void finished(SaveHandler& handler, const fs::path& file, std::uint64_t id, const Result& result);
    void arm(guint ms);
    void disarm();

    Control* control;
    guint timer = 0;
    int64_t firstChange = 0;  ///< monotonic, in microseconds; 0 when nothing waits
    int64_t lastWriteMs = 0;
    std::set<fs::path> held;
    std::set<fs::path> failing;  ///< told once, until it works again

    struct Pending {
        fs::path file;
        std::uint64_t id;
        std::vector<std::function<void(bool)>> done;
    };
    std::vector<Pending> pending;

    std::mutex stampsMutex;
    std::map<fs::path, livesave::Stamp> stamps;
};

}  // namespace ambitus

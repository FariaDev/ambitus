/*
 * Ambitus
 *
 * A copy of the notebooks in another folder (another disk, a folder that a cloud program sends): a while after each
 * save the notebook is copied there, and when the program opens, the ones that changed meanwhile.
 *
 * Nothing is ever deleted there, a folder that is not there (a disk that was unplugged) is waited for instead of made,
 * and a copy that another computer wrote later is put aside before the one of this computer takes its place.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "filesystem.h"

class Control;

namespace ambitus {

namespace backup {
/// Where the copy of a notebook goes: the same path that it has in the folder of the notebooks, or, for one that is
/// somewhere else, "Other folders/<its folder>-<a number of that folder>"
fs::path destinationOf(const fs::path& notebooks, const fs::path& backup, const fs::path& notebook);

/// A folder inside the one of the notebooks would have the copies in the library, and in Summa, as notebooks
bool isInside(const fs::path& folder, const fs::path& parent);

/// Whether the copy is not there or is not of the file as it is now. The copies keep the time of their files
bool isStale(const fs::path& file, const fs::path& copy);

/// Copies the file whole or not at all, with its time. A copy with a later time, that this computer did not write, is
/// renamed first to `aside`. What went wrong, or nothing
std::string copyFile(const fs::path& file, const fs::path& copy, const std::function<fs::path()>& aside);

/// The files that the notebook needs beside it: its attachments and the PDF it is written over
std::vector<fs::path> companionsOf(const fs::path& notebook);

/// Copies the notebook and what it needs, only what is stale. What went wrong, or nothing
std::string copyNotebook(const fs::path& notebooks, const fs::path& backup, const fs::path& notebook);

/// Every notebook in the folder, in its subfolders too, without the hidden ones
std::vector<fs::path> notebooksIn(const fs::path& folder);
}  // namespace backup

class Backup {
public:
    explicit Backup(Control* control);
    /// Copies what still waits, for a few seconds at most
    ~Backup();
    Backup(const Backup&) = delete;
    Backup& operator=(const Backup&) = delete;

    /// The settings were read, or the person chose another folder: every notebook that changed is copied. An empty
    /// folder stops the copies (the ones made stay)
    void folderChanged();

    /// The notebook was saved: it is copied when the writing pauses
    void saved(const fs::path& notebook);

    enum class State { Off, Waiting, Copying, Done, NoFolder, Failed };
    struct Status {
        State state = State::Off;
        std::chrono::system_clock::time_point last{};  ///< Of the last copy, or zero
        std::string error;
    };
    Status status() const;
    /// Called in the interface thread when the status changes. One listener: the settings card
    void setListener(std::function<void()> listener);

private:
    struct Shared;
    static void run(const std::shared_ptr<Shared>& shared);

    Control* control;
    std::shared_ptr<Shared> shared;
    std::thread worker;
};

}  // namespace ambitus

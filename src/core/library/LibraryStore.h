/*
 * Ambitus
 *
 * What the library keeps on its own: the folders added by hand, the cover of
 * each notebook and the paper a new page of it gets. Stored as a key file
 * (library.ini) in the config folder, never inside the .xopp, so the notebooks
 * stay plain Xournal++ files.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "filesystem.h"  // for path

namespace ambitus::library {

/// How a notebook looks in the library. An own image goes over either.
enum class CoverStyle {
    Page,  ///< the first page, as it is written
    Plain  ///< the colour alone
};

const char* coverStyleToString(CoverStyle s);
std::optional<CoverStyle> coverStyleFromString(const std::string& s);

struct Cover {
    CoverStyle style = CoverStyle::Page;
    /// "#rrggbb"; empty means the colour of the course (or the default grey)
    std::string color;
    /// own image instead of the page or the colour; empty when unused
    fs::path image;

    bool operator==(const Cover&) const = default;
};

struct Folder {
    std::string name;
    fs::path path;
};

class LibraryStore {
public:
    /// Loads file if it exists; an unreadable file starts empty (and is only overwritten on save()).
    explicit LibraryStore(fs::path file);

    const std::vector<Folder>& folders() const { return folderList; }
    /// Adds a folder; the name is the last path component. Returns false if it was already there.
    bool addFolder(const fs::path& path);
    bool removeFolder(const fs::path& path);

    /// Cover of a notebook, default cover when none was chosen.
    Cover cover(const fs::path& notebook) const;
    void setCover(const fs::path& notebook, const Cover& cover);
    /// Keeps the cover when a notebook is renamed or moved inside the library. The default paper goes with it.
    void moveCover(const fs::path& from, const fs::path& to);

    /// Id of the paper ("summa", "ruled", "grid", "dotted", "plain") a new page of the notebook gets; nothing when the
    /// notebook has no choice of its own (the notebookpaper rule then decides).
    std::optional<std::string> paper(const fs::path& notebook) const;
    /// Stores that id; an empty id removes the choice.
    void setPaper(const fs::path& notebook, const std::string& paper);

    /// Writes the file atomically (g_file_set_contents). Returns false on failure.
    bool save() const;

private:
    fs::path file;
    std::vector<Folder> folderList;
    std::map<fs::path, Cover> covers;
    std::map<fs::path, std::string> papers;
};

}  // namespace ambitus::library

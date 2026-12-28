/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <string>

#include <glib.h>
#include <gtest/gtest.h>

#include "ambitus/Backup.h"

#include "filesystem.h"

using namespace ambitus;
using namespace std::chrono_literals;

namespace {
struct Folders {
    fs::path root, notebooks, backup;
    Folders() {
        gchar* d = g_dir_make_tmp("ambitus-backup-XXXXXX", nullptr);
        root = d;
        g_free(d);
        notebooks = root / "notebooks";
        backup = root / "backup";
        fs::create_directories(notebooks / "Calculus");
        fs::create_directories(backup);
    }
    ~Folders() { fs::remove_all(root); }
};
void write(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::trunc) << text; }
std::string read(const fs::path& p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), {}};
}
size_t filesIn(const fs::path& p) {
    return static_cast<size_t>(std::distance(fs::directory_iterator(p), fs::directory_iterator()));
}
}  // namespace

TEST(Backup, theCopyHasThePlaceOfTheNotebook) {
    Folders f;
    const fs::path file = f.notebooks / "Calculus" / "Limits.xopp";
    write(file, "one");
    EXPECT_EQ(backup::copyNotebook(f.notebooks, f.backup, file), "");
    EXPECT_EQ(read(f.backup / "Calculus" / "Limits.xopp"), "one");
    EXPECT_FALSE(backup::isStale(file, f.backup / "Calculus" / "Limits.xopp"));

    write(file, "three");
    EXPECT_EQ(backup::copyNotebook(f.notebooks, f.backup, file), "");
    EXPECT_EQ(read(f.backup / "Calculus" / "Limits.xopp"), "three");
    EXPECT_EQ(filesIn(f.backup / "Calculus"), 1u);  // no temporary file, and nothing put aside
}

TEST(Backup, notebooksFromElsewhereDoNotMix) {
    Folders f;
    const auto a = backup::destinationOf(f.notebooks, f.backup, f.root / "a" / "lists" / "One.xopp");
    const auto b = backup::destinationOf(f.notebooks, f.backup, f.root / "b" / "lists" / "One.xopp");
    EXPECT_TRUE(a != b);
    EXPECT_TRUE(backup::isInside(a, f.backup));
}

TEST(Backup, aDeletedNotebookKeepsItsCopy) {
    Folders f;
    const fs::path file = f.notebooks / "One.xopp";
    write(file, "one");
    backup::copyNotebook(f.notebooks, f.backup, file);
    fs::remove(file);
    EXPECT_EQ(backup::copyNotebook(f.notebooks, f.backup, file), "");
    EXPECT_EQ(read(f.backup / "One.xopp"), "one");
}

TEST(Backup, aLaterCopyOfAnotherComputerIsPutAside) {
    Folders f;
    const fs::path file = f.notebooks / "One.xopp";
    write(file, "here");
    write(f.backup / "One.xopp", "there!");
    fs::last_write_time(f.backup / "One.xopp", fs::last_write_time(file) + 1h);
    EXPECT_EQ(backup::copyNotebook(f.notebooks, f.backup, file), "");
    EXPECT_EQ(read(f.backup / "One.xopp"), "here");
    ASSERT_EQ(filesIn(f.backup), 2u);
    for (auto const& e: fs::directory_iterator(f.backup)) {
        if (e.path().filename() != "One.xopp") {
            EXPECT_EQ(read(e.path()), "there!");
            EXPECT_TRUE(e.path().extension() == ".xopp");
        }
    }
}

TEST(Backup, thePdfAndTheAttachmentsGoToo) {
    Folders f;
    const fs::path pdf = f.root / "Book & notes.pdf";
    const fs::path file = f.notebooks / "Calculus" / "One.xopp";
    write(pdf, "pdf");
    write(fs::path(file) += ".bg_1.png", "png");
    write(file, "<xournal><page><background type=\"pdf\" domain=\"absolute\" filename=\"" +
                        (f.root / "Book &amp; notes.pdf").string() + "\" pageno=\"1\"/></page></xournal>");
    EXPECT_EQ(backup::copyNotebook(f.notebooks, f.backup, file), "");
    EXPECT_EQ(read(f.backup / "Calculus" / "Book & notes.pdf"), "pdf");
    EXPECT_EQ(read(f.backup / "Calculus" / "One.xopp.bg_1.png"), "png");
}

TEST(Backup, whatCannotBeCopiedIsTold) {
    Folders f;
    const fs::path file = f.notebooks / "Calculus" / "One.xopp";
    write(file, "one");
    write(f.backup / "Calculus", "a file where the folder should be");
    EXPECT_NE(backup::copyNotebook(f.notebooks, f.backup, file), "");
    EXPECT_EQ(read(f.backup / "Calculus"), "a file where the folder should be");
}

TEST(Backup, findsTheNotebooksAndNotTheHiddenFiles) {
    Folders f;
    write(f.notebooks / "One.xopp", "");
    write(f.notebooks / "Calculus" / "Two.xopp", "");
    write(f.notebooks / ".One.xopp.saving", "");
    write(f.notebooks / "Book.pdf", "");
    fs::create_directories(f.notebooks / ".trash");
    write(f.notebooks / ".trash" / "Old.xopp", "");
    EXPECT_EQ(backup::notebooksIn(f.notebooks).size(), 2u);
    EXPECT_TRUE(backup::notebooksIn(f.root / "nowhere").empty());
}

TEST(Backup, aFolderInsideTheNotebooksIsNoticed) {
    Folders f;
    EXPECT_TRUE(backup::isInside(f.notebooks / "Calculus", f.notebooks));
    EXPECT_TRUE(backup::isInside(f.notebooks, f.notebooks));
    EXPECT_FALSE(backup::isInside(f.backup, f.notebooks));
    EXPECT_FALSE(backup::isInside(f.root / "notebooks 2", f.notebooks));
}

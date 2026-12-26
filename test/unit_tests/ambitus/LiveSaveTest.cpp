/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include <array>
#include <chrono>
#include <fstream>
#include <iterator>
#include <string>

#include <glib.h>
#include <gtest/gtest.h>

#include "ambitus/LiveSave.h"
#include "ambitus/Recovery.h"
#include "ambitus/Versions.h"
#include "undo/UndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/Util.h"

#include "filesystem.h"

using namespace ambitus;

namespace {
struct TempDir {
    fs::path path;
    TempDir() {
        gchar* d = g_dir_make_tmp("ambitus-livesave-XXXXXX", nullptr);
        path = d;
        g_free(d);
    }
    ~TempDir() { fs::remove_all(path); }
};
void write(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::trunc) << text; }
std::string read(const fs::path& p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), {}};
}
size_t filesIn(const fs::path& p) {
    return static_cast<size_t>(std::distance(fs::directory_iterator(p), fs::directory_iterator()));
}
class Nothing: public UndoAction {
public:
    Nothing(): UndoAction("Nothing") {}
    bool undo(Control*) override { return true; }
    bool redo(Control*) override { return true; }
    std::string getText() override { return ""; }
    std::vector<PageRef> getPages() override { return {}; }
};
}  // namespace

TEST(LiveSave, theNewFileTakesThePlaceOfTheOldOneWhole) {
    TempDir tmp;
    const auto nb = tmp.path / "Álgebra.xopp";
    write(nb, "antes");
    EXPECT_EQ(livesave::replaceFile(nb,
                                    [&](const fs::path& temp) {
                                        write(temp, "depois");
                                        EXPECT_EQ(read(nb), "antes");  // until the new one is complete
                                        EXPECT_EQ(temp.parent_path(), nb.parent_path());
                                        EXPECT_EQ(temp.filename().string()[0], '.');
                                        EXPECT_NE(temp.extension(), ".xopp");
                                        return std::string{};
                                    }),
              "");
    EXPECT_EQ(read(nb), "depois");
    EXPECT_EQ(filesIn(tmp.path), 1u);
}

TEST(LiveSave, aFailureLeavesTheFileAsItWas) {
    TempDir tmp;
    const auto nb = tmp.path / "a.xopp";
    write(nb, "antes");
    EXPECT_EQ(livesave::replaceFile(nb,
                                    [](const fs::path& temp) {
                                        write(temp, "meta");
                                        return std::string("disco cheio");
                                    }),
              "disco cheio");
    EXPECT_EQ(read(nb), "antes");
    EXPECT_EQ(filesIn(tmp.path), 1u);
}

#ifndef _WIN32
TEST(LiveSave, linksAndPermissionsStay) {
    TempDir tmp;
    const auto real = tmp.path / "real.xopp";
    const auto link = tmp.path / "link.xopp";
    write(real, "antes");
    fs::permissions(real, fs::perms::owner_read | fs::perms::owner_write);
    fs::create_symlink(real, link);
    EXPECT_EQ(livesave::replaceFile(link,
                                    [](const fs::path& temp) {
                                        write(temp, "depois");
                                        return std::string{};
                                    }),
              "");
    EXPECT_TRUE(fs::is_symlink(link));
    EXPECT_EQ(read(real), "depois");
    EXPECT_EQ(fs::status(real).permissions(), fs::perms::owner_read | fs::perms::owner_write);
}
#endif

TEST(LiveSave, aBigNotebookWaitsLonger) {
    EXPECT_EQ(livesave::delayAfterChange(0), 1500u);
    EXPECT_EQ(livesave::delayAfterChange(1000), 8000u);
    EXPECT_EQ(livesave::delayAfterChange(60000), 20000u);
    EXPECT_GT(livesave::longestWait(0), livesave::delayAfterChange(0));
    EXPECT_GT(livesave::longestWait(60000), livesave::delayAfterChange(60000));
}

TEST(LiveSave, whatComesAfterTheSaveIsStillAChange) {
    UndoRedoHandler undo(nullptr);
    EXPECT_FALSE(undo.isChanged());
    undo.addUndoAction(std::make_unique<Nothing>());
    const auto saving = undo.currentId();
    undo.addUndoAction(std::make_unique<Nothing>());  // written while the file was being saved
    undo.documentSavedAt(saving);
    EXPECT_TRUE(undo.isChanged());
    undo.undo();
    EXPECT_FALSE(undo.isChanged());
    undo.undo();
    EXPECT_TRUE(undo.isChanged());
    // a new action is never taken for the one saved, wherever it is in memory
    for (int i = 0; i < 50; i++) {
        undo.addUndoAction(std::make_unique<Nothing>());
        EXPECT_TRUE(undo.isChanged());
        undo.undo();
    }
}

TEST(LiveSave, theNumbersOfTheFileStayTheSame) {
    std::array<char, G_ASCII_DTOSTR_BUF_SIZE> a;
    std::array<char, G_ASCII_DTOSTR_BUF_SIZE> b;
    for (double v: {0.0, -0.0, 1.0, 0.1, 841.88976378, 595.275590551, 1.41, 99999999.5, 123456789.0, 1e-5, 1e-4, -3.25,
                    1.0 / 3.0}) {
        g_ascii_formatd(b.data(), G_ASCII_DTOSTR_BUF_SIZE, Util::PRECISION_FORMAT_STRING, v);
        EXPECT_EQ(Util::formatNumber(v, a), std::string_view(b.data()));
    }
}

TEST(Recovery, onlyACopyNewerThanTheNotebookIsOffered) {
    TempDir tmp;
    const auto nb = tmp.path / "aula.xopp";
    const auto copy = tmp.path / ".aula.autosave.xopp";
    write(nb, "salvo");
    EXPECT_FALSE(recovery::newerCopy(nb));
    write(copy, "mais novo");
    const auto now = fs::last_write_time(nb);
    fs::last_write_time(copy, now - std::chrono::seconds(5));
    EXPECT_FALSE(recovery::newerCopy(nb));
    fs::last_write_time(copy, now + std::chrono::seconds(5));
    EXPECT_EQ(recovery::newerCopy(nb), copy);
}

TEST(Recovery, theOneNotChosenStaysInTheVersions) {
    TempDir tmp;
    const auto root = tmp.path / "versions";
    const auto nb = tmp.path / "aula.xopp";
    const auto copy = tmp.path / ".aula.autosave.xopp";
    write(nb, "salvo");
    write(copy, "mais novo");
    ASSERT_TRUE(recovery::takeCopy(root, nb, copy));
    EXPECT_EQ(read(nb), "mais novo");
    EXPECT_FALSE(fs::exists(copy));
    ASSERT_EQ(versions::list(root, nb).size(), 1u);
    EXPECT_EQ(read(versions::list(root, nb)[0].file), "salvo");

    const auto other = tmp.path / "outra.xopp";
    const auto otherCopy = tmp.path / ".outra.autosave.xopp";
    write(other, "salvo");
    write(otherCopy, "mais novo");
    ASSERT_TRUE(recovery::setCopyAside(root, other, otherCopy));
    EXPECT_EQ(read(other), "salvo");
    EXPECT_FALSE(fs::exists(otherCopy));
    ASSERT_EQ(versions::list(root, other).size(), 1u);
    EXPECT_EQ(read(versions::list(root, other)[0].file), "mais novo");
}

TEST(Recovery, copiesOfAProcessThatIsGone) {
    EXPECT_EQ(recovery::ownerOf("123.autosave.xopp"), 123);
    EXPECT_EQ(recovery::ownerOf("123-tab4.autosave.xopp"), 123);
    EXPECT_EQ(recovery::ownerOf("aula.autosave.xopp"), 0);
    EXPECT_EQ(recovery::ownerOf("123 aula.autosave.xopp"), 0);
    EXPECT_EQ(recovery::ownerOf("123.xopp"), 0);
    TempDir tmp;
    for (auto const* n: {"10.autosave.xopp", "20.autosave.xopp", "20-tab1.autosave.xopp", "x.autosave.xopp"}) {
        write(tmp.path / n, "x");
    }
    auto found = recovery::abandoned(tmp.path, [](long pid) { return pid == 10; });
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].filename(), "20-tab1.autosave.xopp");
    EXPECT_EQ(found[1].filename(), "20.autosave.xopp");
}

TEST(Versions, anOlderDayKeepsItsLastCopy) {
    using namespace versions;
    const auto noon = Clock::from_time_t(1'763'000'000);
    std::vector<Version> v;
    for (int day = 0; day < 3; day++) {
        for (int k = 0; k < 4; k++) {
            v.push_back({{}, noon - std::chrono::hours(24 * day) - std::chrono::minutes(10 * k), 0});
        }
    }
    EXPECT_EQ(beyondKept(v, 4), (std::vector<size_t>{5, 6, 7, 9, 10, 11}));
    EXPECT_TRUE(beyondKept(v, 12).empty());
}

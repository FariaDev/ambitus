/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include <fstream>
#include <iterator>

#include <gtest/gtest.h>

#include "ambitus/AppMenu.h"
#include "util/PathUtil.h"

#include "filesystem.h"

using namespace ambitus;

namespace {
std::string read(const fs::path& file) {
    std::ifstream in(file);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

class AppMenu: public ::testing::Test {
protected:
    void SetUp() override {
        root = Util::getTmpDirSubfolder() / "app-menu-test";
        fs::remove_all(root);
        fs::create_directories(root);
        std::ofstream(root / "icon.svg") << "<svg/>";
        places = {root / "Apps" / "Ambitus.AppImage", root / "icon.svg", root / "share"};
        entry = places.data / "applications" / "io.github.fariadev.Ambitus.desktop";
    }
    void TearDown() override { fs::remove_all(root); }

    fs::path root;
    fs::path entry;
    appmenu::Places places;
};
}  // namespace

TEST_F(AppMenu, theExecPathIsQuoted) {
    EXPECT_EQ(appmenu::execPath("/home/me/My Apps/A.AppImage"), "\"/home/me/My Apps/A.AppImage\"");
    EXPECT_EQ(appmenu::execPath("/a$b/100%"), "env \"/a\\$b/100%%\"");
}

TEST_F(AppMenu, comesAndGoes) {
    EXPECT_FALSE(appmenu::added(places));
    EXPECT_EQ(appmenu::add(places), "");
    EXPECT_TRUE(appmenu::added(places));
    EXPECT_NE(read(entry).find("Ambitus.AppImage\" %f\n"), std::string::npos);
    EXPECT_EQ(appmenu::remove(places), "");
    EXPECT_FALSE(fs::exists(entry));
}

TEST_F(AppMenu, followsTheAppImageOnlyWhenItWasAskedFor) {
    appmenu::follow(places);
    EXPECT_FALSE(fs::exists(entry));
    appmenu::add(places);
    places.appImage = root / "Other" / "Ambitus-2.AppImage";
    appmenu::follow(places);
    EXPECT_NE(read(entry).find("Other/Ambitus-2.AppImage"), std::string::npos);
}

TEST_F(AppMenu, leavesTheEntryOfAnotherProgramAlone) {
    fs::create_directories(entry.parent_path());
    std::ofstream(entry) << "[Desktop Entry]\nName=Mine\n";
    EXPECT_EQ(appmenu::add(places), "");
    appmenu::follow(places);
    appmenu::remove(places);
    EXPECT_EQ(read(entry), "[Desktop Entry]\nName=Mine\n");
}

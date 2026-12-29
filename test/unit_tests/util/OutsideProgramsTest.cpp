/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include <gtest/gtest.h>

#include "util/OutsidePrograms.h"

using xoj::outside::changes;

TEST(OutsidePrograms, nothingChangesWithoutAnAppImage) {
    EXPECT_TRUE(changes({{"GTK_THEME", "Adwaita"}, {"PATH", "/usr/bin"}}).empty());
}

TEST(OutsidePrograms, whatPointsIntoTheAppImageGoes) {
    const std::string dir = "/tmp/.mount_Amb";
    const auto c = changes({{"APPDIR", dir},
                            {"GTK_PATH", dir + "/usr/lib/gtk-3.0"},
                            {"XDG_DATA_DIRS", dir + "/usr/share:/usr/share:/usr/local/share"},
                            {"GTK_THEME", "Adwaita:light"},
                            {"GDK_BACKEND", "x11"},
                            {"PATH", "/usr/bin"},
                            {"OTHER", dir + "itus/share"}});
    ASSERT_TRUE(c.count("GTK_PATH"));
    EXPECT_FALSE(c.at("GTK_PATH"));
    EXPECT_EQ(c.at("XDG_DATA_DIRS"), "/usr/share:/usr/local/share");
    EXPECT_FALSE(c.at("GTK_THEME"));
    EXPECT_FALSE(c.at("GDK_BACKEND"));
    EXPECT_FALSE(c.at("APPDIR"));
    EXPECT_FALSE(c.count("PATH"));
    EXPECT_FALSE(c.count("OTHER"));
}

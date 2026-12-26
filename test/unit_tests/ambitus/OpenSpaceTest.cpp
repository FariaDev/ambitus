/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include <vector>

#include <gtest/gtest.h>

#include "ambitus/OpenSpace.h"

using namespace ambitus::openspace;

TEST(OpenSpace, whatFitsStays) { EXPECT_TRUE(pastTheEnd({{100, 120}, {780, 800}}, 842).empty()); }

TEST(OpenSpace, aLineGoesWholeToTheNewPage) {
    // two letters of one line, and only the "g" goes past the end; the line above stays
    EXPECT_EQ(pastTheEnd({{796, 812}, {822, 838}, {822, 846}}, 842), (std::vector<size_t>{1, 2}));
    EXPECT_EQ(pastTheEnd({{900, 920}, {100, 120}}, 842), (std::vector<size_t>{0}));
}

TEST(OpenSpace, theLinesStayOnTheRuling) {
    for (double top: {822., 846., 1000.}) {
        const double shift = shiftUp(top);
        EXPECT_DOUBLE_EQ(shift / 24, static_cast<int>(shift / 24));
        EXPECT_GE(top - shift, 80 - 24);
        EXPECT_LT(top - shift, 80);
    }
}

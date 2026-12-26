/*
 * Ambitus
 *
 * The places a picture goes through when a notebook opens and when a piece goes to Summa
 *
 * @license GNU GPLv2 or later
 */

#include <gtest/gtest.h>

#include "gui/Flight.h"

using namespace ambitus;

namespace {
const FlightRect COVER{100, 200, 168, 222};
const FlightRect PAGE{300, 10, 600, 848};
const FlightRect BUTTON{900, -30, 100, 34};

void expectAt(const FlightRect& is, const FlightRect& should) {
    EXPECT_NEAR(is.x, should.x, .01);
    EXPECT_NEAR(is.y, should.y, .01);
    EXPECT_NEAR(is.width, should.width, .01);
    EXPECT_NEAR(is.height, should.height, .01);
}
}  // namespace

TEST(AmbitusFlight, coverGrowsIntoThePage) {
    expectAt(openingFrame(COVER, PAGE, 0).at, COVER);
    EXPECT_DOUBLE_EQ(openingFrame(COVER, PAGE, 0).opacity, 1);
    const auto end = openingFrame(COVER, PAGE, 1);
    expectAt(end.at, PAGE);
    EXPECT_NEAR(end.opacity, 0, 1e-9);
}

TEST(AmbitusFlight, pieceComesOffBeforeItGoes) {
    expectAt(sendingFrame(PAGE, BUTTON, 0).at, PAGE);
    EXPECT_NEAR(sendingFrame(PAGE, BUTTON, 0).shadow, 0, 1e-6);
    const auto off = sendingFrame(PAGE, BUTTON, .27);
    EXPECT_GT(off.at.width, PAGE.width);
    EXPECT_GT(off.shadow, .9);
    EXPECT_DOUBLE_EQ(off.opacity, 1);
}

TEST(AmbitusFlight, pieceKeepsItsShapeAndEndsAtTheButton) {
    const auto end = sendingFrame(PAGE, BUTTON, 1);
    EXPECT_NEAR(end.at.height, BUTTON.height, 1e-6);
    EXPECT_NEAR(end.at.width / end.at.height, PAGE.width / PAGE.height, 1e-6);
    EXPECT_NEAR(end.at.x + end.at.width / 2, BUTTON.x + BUTTON.width / 2, 1e-6);
    EXPECT_NEAR(end.opacity, 0, 1e-9);
}

TEST(AmbitusFlight, smallPieceDoesNotGrow) {
    const FlightRect word{400, 400, 40, 12};
    const auto end = sendingFrame(word, BUTTON, 1);
    EXPECT_NEAR(end.at.width, word.width, 1e-6);
}

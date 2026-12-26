/*
 * Ambitus
 *
 * Unit tests for the wait before the page takes the hand again, after the pen.
 *
 * @license GNU GPLv2 or later
 */

#include <gtest/gtest.h>

#include "gui/inputdevices/HandRecognition.h"

TEST(HandRecognition, theTouchComesBackAWhileAfterThePen) {
    EXPECT_EQ(HandRecognition::touchWait(5000, 5000, false, 1000), 1000);
    EXPECT_EQ(HandRecognition::touchWait(5400, 5000, false, 1000), 600);
    EXPECT_EQ(HandRecognition::touchWait(6000, 5000, false, 1000), 0);
    EXPECT_EQ(HandRecognition::touchWait(9000, 5000, false, 1000), 0);
}

TEST(HandRecognition, notWhileThePenIsHeldStillOnThePage) {
    EXPECT_GT(HandRecognition::touchWait(9000, 5000, true, 1000), 0);
}

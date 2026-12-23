// SPDX-License-Identifier: MIT
#include "earthforge/input/pointer_input.hpp"
#include <gtest/gtest.h>

TEST(PointerInput, ClickDragAndWheel) {
    using Release = earthforge::PointerInput::Release;
    earthforge::PointerInput input;
    auto click = [&](double x, double time, bool shift = false) {
        input.press(x, 4);
        return input.release(x, 4, time, shift);
    };
    EXPECT_TRUE(click(5, 0.1) == Release::click);
    EXPECT_TRUE(click(6, 0.3) == Release::zoom_in);
    EXPECT_TRUE(click(6, 0.4) == Release::click);
    EXPECT_TRUE(click(6, 0.6, true) == Release::zoom_out);
    EXPECT_TRUE(click(6, 1) == Release::click);
    EXPECT_TRUE(click(6, 1.5) == Release::click);
    EXPECT_TRUE(click(50, 1.6) == Release::click);

    input.press(50, 4);
    int calls = 0;
    auto pan = [&](double right, double up) {
        EXPECT_TRUE(right == -1 && up == 2);
        return ++calls > 1;
    };
    EXPECT_TRUE(!input.move(50, 4, pan));
    EXPECT_TRUE(!input.move(51, 6, pan));
    EXPECT_TRUE(input.move(52, 8, pan));
    EXPECT_TRUE(!input.move(53, 10, pan));
    EXPECT_TRUE(calls == 3);
    EXPECT_TRUE(input.release(53, 10, 1.7, false) == Release::ignored);
    EXPECT_TRUE(click(50, 1.8) == Release::click);
    input.press(50, 4);
    input = {};
    EXPECT_TRUE(input.release(50, 4, 1.9, false) == Release::ignored);
    EXPECT_TRUE(earthforge::wheel_zoom(0) == 0);
    EXPECT_TRUE(earthforge::wheel_zoom(1) > 0 &&
                earthforge::wheel_zoom(1) == -earthforge::wheel_zoom(-1));
}

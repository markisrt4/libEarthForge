// SPDX-License-Identifier: MIT
#include "earthforge/input/pointer_input.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main() {
    using Release = earthforge::PointerInput::Release;
    earthforge::PointerInput input;
    auto click = [&](double x, double time, bool shift = false) {
        input.press(x, 4);
        return input.release(x, 4, time, shift);
    };
    assert(click(5, 0.1) == Release::click);
    assert(click(6, 0.3) == Release::zoom_in);
    assert(click(6, 0.4) == Release::click);
    assert(click(6, 0.6, true) == Release::zoom_out);
    assert(click(6, 1) == Release::click);
    assert(click(6, 1.5) == Release::click);
    assert(click(50, 1.6) == Release::click);

    input.press(50, 4);
    int calls = 0;
    auto pan = [&](double right, double up) {
        assert(right == -1 && up == 2);
        return ++calls > 1;
    };
    assert(!input.move(50, 4, pan));
    assert(!input.move(51, 6, pan));
    assert(input.move(52, 8, pan));
    assert(!input.move(53, 10, pan));
    assert(calls == 3);
    assert(input.release(53, 10, 1.7, false) == Release::ignored);
    assert(click(50, 1.8) == Release::click);
    input.press(50, 4);
    input = {};
    assert(input.release(50, 4, 1.9, false) == Release::ignored);
    assert(earthforge::wheel_zoom(0) == 0);
    assert(earthforge::wheel_zoom(1) > 0 &&
           earthforge::wheel_zoom(1) == -earthforge::wheel_zoom(-1));
}

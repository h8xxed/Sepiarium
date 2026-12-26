// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the slider track geometry. Built and run by Scripts/test-slidertrack.sh.
#include <cmath>
#include <iostream>

#include "../widgets/basic/slidertrack.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const char* what)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << std::endl;
    }
}

}

int main()
{
    // A 218 px wide slider with an 18 px knob: the knob centre moves from 9 to 209.
    check(slidertrack::fraction(9, 218, 9) == 0., "the left end of the knob path is 0");
    check(slidertrack::fraction(209, 218, 9) == 1., "the right end of the knob path is 1");
    check(slidertrack::fraction(109, 218, 9) == 0.5, "the middle is 0.5");
    check(slidertrack::fraction(2, 218, 9) == 0., "a click at the very edge gives the minimum");
    check(slidertrack::fraction(216, 218, 9) == 1., "a click at the very right edge gives the maximum");
    check(slidertrack::fraction(-40, 218, 9) == 0., "a drag past the left side stops at 0");
    check(slidertrack::fraction(500, 218, 9) == 1., "a drag past the right side stops at 1");
    check(slidertrack::fraction(5, 18, 9) == 0., "no room for the knob to move gives 0");
    check(slidertrack::position(0.5, 218, 9) == 109., "0.5 puts the knob centre in the middle");
    check(slidertrack::position(0., 218, 9) == 9., "0 keeps the whole knob inside");
    check(slidertrack::position(1., 218, 9) == 209., "1 keeps the whole knob inside");
    check(slidertrack::length(218, 9) == 200., "the knob path is the width less one knob");
    check(slidertrack::length(10, 9) == 0., "the knob path is never negative");
    check(std::fabs(slidertrack::fraction(slidertrack::position(0.37, 218, 9), 218, 9) - 0.37) < 1e-12, "position and fraction are inverse");
    check(!slidertrack::differs(0.004, 0., 0.01), "less than half a step is the default");
    check(slidertrack::differs(0.01, 0., 0.01), "one step is a change");
    check(slidertrack::differs(6504., 6500., 0.), "without a step any difference is a change");

    if (failures) {
        std::cerr << "slidertrack: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "slidertrack: " << checks << " checks passed" << std::endl;
    return 0;
}

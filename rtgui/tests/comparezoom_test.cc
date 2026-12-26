// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>

#include "../comparezoom.h"

static int checks = 0;
static int failures = 0;

static void check(bool ok, const char* what)
{
    ++checks;

    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

int main()
{
    using comparezoom::fitAgain;

    // The view opened the photo at the largest zoom step that fits half the window.
    check(fitAgain(0.16, 0.168, 0.168), "a photo that fitted its half fits the whole window again");
    check(fitAgain(0.168, 0.168, 0.168), "a zoom step equal to the fit counts as fitted");
    // The halves may differ by a pixel, and the zoom comes from the "before" one.
    check(fitAgain(0.17, 0.1701, 0.1699), "fitted in the before half is enough");
    check(fitAgain(0.17, 0.1699, 0.1701), "fitted in the after half is enough");
    // Only the after half is cropped: it could be larger, the zoom still comes from the whole photo.
    check(fitAgain(0.16, 0.168, 0.40), "a crop on one side does not matter");
    check(fitAgain(0.10, 0.168, 0.168), "a photo zoomed out below the fit is fitted");

    // Zoomed in while comparing: the user looks at a detail, its zoom stays.
    check(!fitAgain(0.20, 0.168, 0.168), "a step above the fit is kept");
    check(!fitAgain(1.0, 0.168, 0.168), "100 % is kept");
    check(fitAgain(1.0, 1.4, 1.4), "a small photo that fits at 100 % is fitted");

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}

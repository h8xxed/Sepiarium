// SPDX-License-Identifier: GPL-3.0-or-later
// Slider delays: 30 ms after the last change, at least every 50 ms while dragging; the old
// RawTherapee defaults 100/200 found in a settings file are moved to the new ones.
#include <cstdio>

#include "../sliderdelay.h"

static int failures = 0;
static int checks = 0;

static void check(bool ok, const char* what)
{
    ++checks;

    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

static bool migrated(int minDelay, int maxDelay, int wantMin, int wantMax)
{
    sliderdelay::migrate(minDelay, maxDelay);
    return minDelay == wantMin && maxDelay == wantMax;
}

int main()
{
    check(sliderdelay::MIN_DELAY_MS == 30, "the delay after the last change is 30 ms");
    check(sliderdelay::MAX_DELAY_MS == 50, "a dragged slider sends a value at least every 50 ms");

    check(migrated(100, 200, 30, 50), "the old defaults 100/200 become 30/50");
    check(migrated(150, 300, 150, 300), "values set by hand stay");
    check(migrated(100, 300, 100, 300), "a pair that is only partly the old default stays");
    check(migrated(0, 0, 0, 0), "no delay stays no delay");
    check(migrated(30, 50, 30, 50), "the new defaults stay");

    std::printf("%s: %d of %d checks\n", failures ? "FAILED" : "ok", checks - failures, checks);
    return failures ? 1 : 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Texture (microcontrast) in a reduced preview: the strength at which it changes the reduced image as much
// as it changes the full export seen at that size (calibrated with Scripts/texture-calibrate.py).
#include <cmath>
#include <cstdio>

#include "../../rtengine/microcontrastscale.h"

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

static bool near(double a, double b)
{
    return std::fabs(a - b) < 0.0005;
}

int main()
{
    using microcontrastscale::previewFactor;
    check(previewFactor(1) == 1.0, "1:1 keeps the full strength");
    check(previewFactor(0) == 1.0 && previewFactor(-3) == 1.0, "no skip: full strength");
    check(near(previewFactor(2), 0.803), "skip 2: calibrated 0.803");
    check(near(previewFactor(3), 0.622), "skip 3: calibrated 0.622");
    check(near(previewFactor(4), 0.489), "skip 4: calibrated 0.489");
    check(near(previewFactor(6), 0.331), "skip 6: calibrated 0.331");
    check(near(previewFactor(8), 0.248), "skip 8: calibrated 0.248");
    check(near(previewFactor(5), (0.489 + 0.331) / 2), "skip 5: between 4 and 6");
    check(near(previewFactor(16), 0.248 * 8 / 16), "past 8 it keeps falling as 1/skip");

    bool falling = true;
    bool inRange = true;
    for (int s = 1; s <= 64; ++s) {
        falling = falling && previewFactor(s + 1) <= previewFactor(s);
        inRange = inRange && previewFactor(s) > 0.0 && previewFactor(s) <= 1.0;
    }
    check(falling, "never grows with the skip");
    check(inRange, "stays in (0; 1]");

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// LUTf with a float index: a NaN index must not read outside the table. (int)NaN is INT_MIN on x86,
// and NaN fails both "< 0" and "> max", so the old code read data[INT_MIN] and crashed (local
// adjustments, Colour & Light lightness/contrast, calclight).
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "../../rtengine/LUT.h"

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

static void crashed(int)
{
    std::printf("FAIL: access violation (NaN index read outside the table)\n");
    std::fflush(stdout);
    std::_Exit(1);
}

static void fill(LUTf& l)
{
    for (unsigned int i = 0; i < l.getSize(); ++i) {
        l[i] = 10.f + i;
    }
}

int main()
{
    std::signal(SIGSEGV, crashed);
    const float nan = std::numeric_limits<float>::quiet_NaN();

    LUTf clipped(100); // clips below and above (default)
    fill(clipped);
    LUTf open(100, 0); // no clipping
    fill(open);

    // Ordinary indices: unchanged behaviour.
    check(clipped[-1.f] == 10.f, "clipped: below the table gives the first value");
    check(clipped[1.5f] == 11.5f, "clipped: interpolates between entries");
    check(clipped[500.f] == 109.f, "clipped: above the table gives the last value");
    check(open[-0.5f] == 9.5f, "open: extrapolates below the table");
    check(open[2.25f] == 12.25f, "open: interpolates between entries");
    check(clipped.getVal01(0.5f) == clipped[49.5f], "getVal01 scales to the table");
    check(clipped.getVal01(-1.f) == 10.f, "getVal01: below gives the first value");

    // NaN: no read outside the table.
    check(clipped[nan] == 10.f, "clipped: NaN gives the first value");
    check(clipped.getVal01(nan) == 10.f, "getVal01: NaN gives the first value");
    check(std::isnan(open[nan]), "open: NaN stays NaN without reading outside the table");
    check(std::isnan(open.getVal01(nan)) || open.getVal01(nan) == 10.f, "open getVal01: NaN is harmless");

#if defined(__SSE2__)
    // The vector lookup already treats NaN as 0; the scalar one now agrees.
    float out[4];
    _mm_storeu_ps(out, clipped[_mm_set_ps(nan, 1.5f, nan, 0.f)]);
    check(out[0] == 10.f && out[1] == 10.f && out[2] == 11.5f && out[3] == 10.f, "vector: NaN gives the first value");
#endif

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}

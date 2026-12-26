// SPDX-License-Identifier: GPL-3.0-or-later
// While a slider is dragged below 100 % the image window is computed at twice the skip
// (a quarter of the pixels) and stretched to the screen; at 100 % and above nothing changes.
#include <cmath>
#include <cstdio>

#include "../cropdraft.h"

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

static bool near(float a, float b)
{
    return std::fabs(a - b) < 1e-5f;
}

int main()
{
    using namespace cropdraft;

    // zoom below 1000 means a scale of 10 / zoom; 1000 and above means zoom / 1000.
    check(normalSkip(53) == 5, "Fit at 18 %: every 5th pixel");
    check(draftSkip(53) == 10, "Fit at 18 %: the draft takes every 10th pixel");
    check(normalSkip(15) == 1, "66 %: full resolution");
    check(draftSkip(15) == 2, "66 %: the draft takes every 2nd pixel");
    check(draftSkip(999) == 198, "1 %: the draft doubles a large skip as well");
    check(draftSkip(1000) == 1, "100 %: no draft");
    check(draftSkip(2000) == 1, "200 %: no draft");

    check(near(displayScale(53, 5), 50.f / 53.f), "Fit, normal frame: shrunk a little to the screen");
    check(near(displayScale(53, 10), 100.f / 53.f), "Fit, draft frame: stretched about twice");
    check(near(displayScale(1000, 1), 1.f), "100 %: one to one");
    check(near(displayScale(2000, 1), 2.f), "200 %: enlarged twice");

    check(acceptsSkip(53, 5), "Fit takes a normal frame");
    check(acceptsSkip(53, 10), "Fit takes a draft frame");
    check(!acceptsSkip(53, 7), "Fit drops a frame of another zoom");
    check(acceptsSkip(1000, 1), "100 % takes its frame");
    check(!acceptsSkip(1000, 2), "100 % drops a reduced frame");

    std::printf("%s: %d of %d checks\n", failures ? "FAILED" : "ok", checks - failures, checks);
    return failures ? 1 : 0;
}

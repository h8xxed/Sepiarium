// SPDX-License-Identifier: GPL-3.0-or-later
// The navigator preview keeps the image after the geometry correction (lens, rotation, perspective) and
// uses it again while neither the preview's source nor the geometry settings (M_TRANSFORM) changed.
#include <cstdio>

#include "../../rtengine/refreshmap.h"
#include "../../rtengine/previewcache.h"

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

int main()
{
    check(!previewcache::reuseTransform(false, AUTOEXP, 3, 3), "nothing kept yet: compute");
    check(previewcache::reuseTransform(true, AUTOEXP, 3, 3), "exposure step, same source: use the kept image");
    check(previewcache::reuseTransform(true, RGBCURVE, 3, 3), "curve step, same source: use the kept image");
    check(previewcache::reuseTransform(true, SPOTADJUST, 3, 3), "spot event, source not touched: use the kept image");
    check(!previewcache::reuseTransform(true, AUTOEXP, 3, 4), "the source was read or edited again: compute");
    check(!previewcache::reuseTransform(true, M_TRANSFORM | M_RGBCURVE, 3, 3), "geometry settings changed: compute");
    check(!previewcache::reuseTransform(true, ALL, 3, 3), "a full refresh: compute");

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}

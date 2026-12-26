// SPDX-License-Identifier: GPL-3.0-or-later
// The preview window reads the source again on M_HDR (exposure, curves, HSV, B&W...) only when
// that can change what it reads: a tool edited the read data in place or a read input changed.
#include <cstdio>

#include "../../rtengine/refreshmap.h"
#include "../../rtengine/sourcereread.h"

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

static sourcereread::Inputs inputs()
{
    sourcereread::Inputs in;
    in.wbTemp = 5600.;
    in.wbGreen = 1.;
    in.wbEqual = 1.;
    in.hrEnabled = false;
    in.hrMethod = "Coloropp";
    in.hlbl = 0;
    in.hlth = 1.;
    in.clampOOG = true;
    in.coarseRotate = 0;
    in.coarseHFlip = false;
    in.coarseVFlip = false;
    return in;
}

static sourcereread::State readWith(const sourcereread::Inputs& in)
{
    sourcereread::State state;
    state.read = true;
    state.altered = false;
    state.inputs = in;
    return state;
}

int main()
{
    using sourcereread::needed;
    const sourcereread::Inputs in = inputs();
    const sourcereread::State last = readWith(in);

    check(!needed(AUTOEXP, last, in, false), "an exposure step keeps the data already read");
    check(needed(AUTOEXP | M_INIT, last, in, false), "M_INIT reads again");
    check(needed(HDR, last, in, false), "dehaze and tone mapping events (M_LINDENOISE) read again");
    check(!needed(RGBCURVE, last, in, false), "a change without M_HDR does not read");

    sourcereread::State never = last;
    never.read = false;
    check(needed(AUTOEXP, never, in, false), "nothing read yet: read");

    sourcereread::State altered = last;
    altered.altered = true;
    check(needed(AUTOEXP, altered, in, false), "dehaze or tone mapping changed the data in place: read again");

    check(needed(AUTOEXP, last, in, true), "a tool that edits the read data in place is on: read");

    sourcereread::Inputs warmer = in;
    warmer.wbTemp = 6000.;
    check(needed(AUTOEXP, last, warmer, false), "another white balance: read");

    sourcereread::Inputs blend = in;
    blend.hrMethod = "Blend";
    check(needed(AUTOEXP, last, blend, false), "another highlight reconstruction: read");

    sourcereread::Inputs turned = in;
    turned.coarseRotate = 90;
    check(needed(AUTOEXP, last, turned, false), "another rotation: read");

    // Spot removal, noise reduction, film negative and gamut compression change the data right after
    // the read. Removing the last spot or turning such a tool off sends M_HDR without M_INIT.
    const sourcereread::State withSpots = sourcereread::afterRead(in, true);
    check(needed(SPOTADJUST, withSpots, in, false), "a read edited by a tool that is now off: read again");
    check(!needed(AUTOEXP, sourcereread::afterRead(in, false), in, false), "a plain read is kept");

    std::printf("%s: %d of %d checks\n", failures ? "FAILED" : "ok", checks - failures, checks);
    return failures ? 1 : 0;
}

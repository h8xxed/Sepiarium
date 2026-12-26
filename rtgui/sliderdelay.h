// SPDX-License-Identifier: GPL-3.0-or-later
// How long a slider waits before it tells its tool about a new value. The engine merges requests
// that come while it works, so a short wait only costs the interface a few milliseconds a request:
// the image starts to change sooner and a dragged slider gives more frames.
#pragma once

namespace sliderdelay
{

// After the last change (a click, a wheel step, a key).
constexpr int MIN_DELAY_MS = 30;
// The longest gap between two values while the slider is dragged.
constexpr int MAX_DELAY_MS = 50;

// Settings written by earlier versions hold RawTherapee's defaults 100/200 (the keys are not in
// the preferences dialog, so nobody chose them): those become the new defaults.
inline void migrate(int& minDelay, int& maxDelay)
{
    if (minDelay == 100 && maxDelay == 200) {
        minDelay = MIN_DELAY_MS;
        maxDelay = MAX_DELAY_MS;
    }
}

}

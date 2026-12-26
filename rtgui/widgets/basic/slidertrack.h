// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

// Geometry of a slider drawn as a thin track with a round knob. The knob centre moves between
// inset and width - inset (inset is the knob radius), so the whole knob stays inside the widget.
namespace slidertrack
{

// Length of the knob path, never negative.
inline double length(double width, double inset)
{
    return std::max(0., width - 2. * inset);
}

// Fraction [0, 1] of the knob path at x; points beyond the path stop at its ends.
inline double fraction(double x, double width, double inset)
{
    const double path = length(width, inset);
    if (path <= 0.) {
        return 0.;
    }
    return std::min(1., std::max(0., (x - inset) / path));
}

// x of the knob centre for a fraction of the path.
inline double position(double fraction, double width, double inset)
{
    return inset + fraction * length(width, inset);
}

// True when the value differs from the default by more than half a step (any difference without a step).
inline bool differs(double value, double defaultValue, double step)
{
    const double difference = std::fabs(value - defaultValue);
    return step > 0. ? difference > step / 2. : difference > 0.;
}

}

// SPDX-License-Identifier: GPL-3.0-or-later
// A rounded rectangle as a Cairo path: the pill behind a row of the left panel's lists, the corners
// of the navigator's picture.
#pragma once

#include <algorithm>

#include <cairomm/context.h>

// Adds the outline as a new sub-path; the radius shrinks to fit the rectangle, 0 gives sharp corners.
inline void roundedRectPath(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w, double h, double radius)
{
    const double pi = 3.14159265358979323846;
    const double r = std::max(0.0, std::min(radius, std::min(w, h) / 2.0));
    cr->begin_new_sub_path();
    cr->arc(x + w - r, y + r, r, -pi / 2.0, 0.0);
    cr->arc(x + w - r, y + h - r, r, 0.0, pi / 2.0);
    cr->arc(x + r, y + h - r, r, pi / 2.0, pi);
    cr->arc(x + r, y + r, r, pi, 3.0 * pi / 2.0);
    cr->close_path();
}

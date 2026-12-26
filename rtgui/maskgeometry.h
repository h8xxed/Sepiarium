// SPDX-License-Identifier: GPL-3.0-or-later
// Geometry of a linear mask on the preview, without GTK: what a drag on the image makes of the
// spot (centre, angle, width) and where its handles are drawn. Centre in the spot's units
// (-1000..1000 across the image), width in 1/2000 of the longer image side (half the transition),
// angle in degrees from full strength towards none, y downwards (90 = full at the top).
#pragma once

#include <algorithm>
#include <cmath>

namespace maskgeometry
{

struct LinearDraw {
    int centerX, centerY;
    double angle;
    int width;
    bool dragged; // false: the press was a click, the defaults were used
};

struct Point {
    double x, y;
};

// In image pixels: the middle line (strength one half), the full-strength and the no-strength
// edges of the transition (drawn dashed), the centre and the rotation knob.
struct LinearHandles {
    Point middle[2], full[2], none[2];
    Point centre, knob;
};

constexpr double PI = 3.14159265358979323846;
constexpr int MIN_WIDTH = 2;
constexpr int MAX_WIDTH = 3000;
constexpr int DEFAULT_WIDTH = 300;
constexpr double DEFAULT_ANGLE = 90.;
constexpr double MIN_DRAG_PX = 8.;

inline int widthFromDistance(double px, int imW, int imH)
{
    const double unit = std::max(imW, imH) / 2000.;
    return std::max(MIN_WIDTH, std::min(MAX_WIDTH, static_cast<int>(std::lround(px / unit))));
}

inline double angleFromHandle(double cx, double cy, double hx, double hy)
{
    return std::atan2(hy - cy, hx - cx) * 180. / PI;
}

inline int toSpotX(double x, int imW)
{
    return static_cast<int>(std::lround((x / imW - 0.5) * 2000.));
}

inline int toSpotY(double y, int imH)
{
    return static_cast<int>(std::lround((y / imH - 0.5) * 2000.));
}

// Press at (x0, y0) where the effect is full, release at (x1, y1) where it has faded to nothing.
inline LinearDraw linearFromDrag(int x0, int y0, int x1, int y1, int imW, int imH)
{
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    const double length = std::sqrt(dx * dx + dy * dy);

    if (length < MIN_DRAG_PX) {
        return {toSpotX(x0, imW), toSpotY(y0, imH), DEFAULT_ANGLE, DEFAULT_WIDTH, false};
    }

    return {toSpotX((x0 + x1) / 2., imW), toSpotY((y0 + y1) / 2., imH), angleFromHandle(x0, y0, x1, y1),
            widthFromDistance(length / 2., imW, imH), true};
}

inline LinearHandles linearHandles(const LinearDraw& d, int imW, int imH)
{
    const double a = d.angle * PI / 180.;
    const double c = std::cos(a);
    const double s = std::sin(a);
    const double half = d.width * std::max(imW, imH) / 2000.;
    const double reach = std::sqrt(double(imW) * imW + double(imH) * imH); // lines cross the whole image
    const Point centre {imW / 2. + d.centerX * imW / 2000., imH / 2. + d.centerY * imH / 2000.};

    const auto line = [&](double offset, Point * out) {
        const double px = centre.x + c * offset;
        const double py = centre.y + s * offset;
        out[0] = {px - s * reach, py + c * reach};
        out[1] = {px + s * reach, py - c * reach};
    };

    LinearHandles h;
    line(0., h.middle);
    line(-half, h.full);
    line(half, h.none);
    h.centre = centre;
    const double knob = std::max(half * 0.5, std::max(imW, imH) * 0.04);
    h.knob = {centre.x + c * knob, centre.y + s * knob};
    return h;
}

} // namespace maskgeometry

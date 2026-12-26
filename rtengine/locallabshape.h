// SPDX-License-Identifier: GPL-3.0-or-later
// Strength of a local adjustment spot at a point of the image: the linear spot (an edge at any
// angle with a soft transition) used by the engine, and the ellipse and rectangle written out
// again for the mask overlay of the editor (the engine keeps its own code for those two).
#pragma once

#include <algorithm>
#include <cmath>

namespace rtengine
{
namespace locallabshape
{

// A straight edge through (xc, yc). (cosA, sinA) points from full strength towards none; the
// transition spans halfWidth on each side of the edge. Image pixels, y grows downwards.
struct Linear {
    float xc, yc, cosA, sinA, halfWidth;
};

// angleDeg: direction from full strength to none (90 = full at the top, -90 = at the bottom,
// 0 = on the left, 180 = on the right).
inline Linear makeLinear(float xc, float yc, double angleDeg, float halfWidth)
{
    const double a = angleDeg * 3.14159265358979323846 / 180.0;
    return {xc, yc, static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a)), std::max(1.f, halfWidth)};
}

// Same convention as the engine's transitions: zone 2 = full strength, 1 = transition (factor
// set), 0 = untouched. The transition is the engine's raised cosine, weakened by its exponent.
inline void linearZone(const Linear& l, float x, float y, float weak, int& zone, float& factor)
{
    const float d = (x - l.xc) * l.cosA + (y - l.yc) * l.sinA;

    if (d <= -l.halfWidth) {
        zone = 2;
    } else if (d >= l.halfWidth) {
        zone = 0;
    } else {
        zone = 1;
        const float t = (d + l.halfWidth) / (2.f * l.halfWidth);
        factor = std::pow(0.5f * (1.f + std::cos(3.14159265f * t)), weak);
    }
}

inline float linearStrength(const Linear& l, float x, float y, float weak)
{
    int zone = 0;
    float factor = 0.f;
    linearZone(l, x, y, weak, zone, factor);
    return zone == 2 ? 1.f : zone == 1 ? factor : 0.f;
}

// Ellipse and rectangle: centre and the extent to each side (right, left, bottom, top), as the
// engine's local_params lx, lxL, ly, lyT.
struct Box {
    float xc, yc, lx, lxL, ly, lyT;
};

// ach: start of the transition as a fraction of the size (transit / 100); gradient: the spot's
// X/Y transition differentiation. Mirrors calcTransition / calcLocalFactor of iplocallab.cc.
inline float ellipseStrength(const Box& b, float x, float y, float ach, float weak, float gradient)
{
    const float dx = x >= b.xc ? b.lx : b.lxL;
    const float dy = y >= b.yc ? b.ly : b.lyT;

    if (dx <= 0.f || dy <= 0.f || ach >= 1.f) {
        return 0.f;
    }

    const float inner = std::pow((x - b.xc) / (ach * dx), 2.f) + std::pow((y - b.yc) / (ach * dy), 2.f);
    if (inner < 1.f) {
        return 1.f;
    }
    const float outer = std::pow((x - b.xc) / dx, 2.f) + std::pow((y - b.yc) / dy, 2.f);
    if (outer >= 1.f) {
        return 0.f;
    }

    const float kelip = dx / dy;
    const float belip = std::max(0.0001f, std::sqrt(std::pow((x - b.xc) / kelip, 2.f) + std::pow(y - b.yc, 2.f)));
    const float rapy = std::fabs((y - b.yc) / belip);
    const float degrad = belip * kelip / dx;
    const float gradreal = gradient * rapy + 1.f;
    const float ap = 3.14159265f / (1.f - ach);
    const float bp = 3.14159265f - ap;
    const float f = std::pow(0.5f * (1.f + std::cos(degrad * ap + bp)), gradreal * gradreal);
    return std::pow(f, weak);
}

// Mirrors calcTransitionrect / calcLocalFactorrect of iplocallab.cc.
inline float rectStrength(const Box& b, float x, float y, float ach, float weak, float gradient)
{
    const float dx = x >= b.xc ? b.lx : b.lxL;
    const float dy = y >= b.yc ? b.ly : b.lyT;
    const float kx = x - b.xc;
    const float ky = y - b.yc;

    if (dx <= 0.f || dy <= 0.f || ach >= 1.f || std::fabs(kx) >= dx || std::fabs(ky) >= dy) {
        return 0.f;
    }
    if (std::fabs(kx) < dx * ach && std::fabs(ky) < dy * ach) {
        return 1.f;
    }

    constexpr float eps = 0.0001f;
    const float krap = std::fabs(dx / dy);
    const float ref = std::fabs(kx / (ky + eps)) < krap
                      ? std::sqrt(dy * dy * (1.f + std::pow(kx / (ky + eps), 2.f)))
                      : std::sqrt(dx * dx * (1.f + std::pow(ky / (kx + eps), 2.f)));
    const float rad = std::max(eps, std::sqrt(kx * kx + ky * ky));
    const float rapy = std::fabs(ky / rad);
    const float gradreal = gradient * rapy + 1.f;
    const float fact = std::min(1.f, std::max(0.f, (rad / ref - 1.f) / (ach - 1.f)));
    return std::pow(std::pow(fact, gradreal * gradreal), weak);
}

} // namespace locallabshape
} // namespace rtengine

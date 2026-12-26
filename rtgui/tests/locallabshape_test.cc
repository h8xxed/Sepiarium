// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of rtengine/locallabshape.h. Built and run by Scripts/test-locallabshape.sh.
#include <cmath>
#include <iostream>

#include "../../rtengine/locallabshape.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const char* what, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL line " << line << ": " << what << std::endl;
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

bool near(float a, float b)
{
    return std::fabs(a - b) < 1e-3f;
}

using namespace rtengine::locallabshape;

int zoneAt(const Linear& l, float x, float y)
{
    int zone = -1;
    float factor = -1.f;
    linearZone(l, x, y, 1.f, zone, factor);
    return zone;
}

} // namespace

int main()
{
    // Angle 90: from full strength (top) towards nothing (bottom); y grows downwards.
    const Linear down = makeLinear(500.f, 500.f, 90.0, 100.f);
    CHECK(zoneAt(down, 500.f, 300.f) == 2);
    CHECK(zoneAt(down, 500.f, 700.f) == 0);
    CHECK(zoneAt(down, 500.f, 500.f) == 1);
    CHECK(near(linearStrength(down, 500.f, 500.f, 1.f), 0.5f));
    CHECK(near(linearStrength(down, 900.f, 500.f, 1.f), 0.5f)); // along the line: same strength
    CHECK(near(linearStrength(down, 500.f, 300.f, 1.f), 1.f));
    CHECK(near(linearStrength(down, 500.f, 700.f, 1.f), 0.f));
    // The edges of the transition.
    CHECK(zoneAt(down, 500.f, 400.f) == 2);
    CHECK(zoneAt(down, 500.f, 600.f) == 0);

    // Angle -90: full strength at the bottom.
    const Linear up = makeLinear(500.f, 500.f, -90.0, 100.f);
    CHECK(zoneAt(up, 500.f, 700.f) == 2);
    CHECK(zoneAt(up, 500.f, 300.f) == 0);

    // Angle 0: full on the left; 180: full on the right.
    const Linear right = makeLinear(500.f, 500.f, 0.0, 100.f);
    CHECK(zoneAt(right, 300.f, 500.f) == 2);
    CHECK(zoneAt(right, 700.f, 500.f) == 0);
    const Linear left = makeLinear(500.f, 500.f, 180.0, 100.f);
    CHECK(zoneAt(left, 700.f, 500.f) == 2);
    CHECK(zoneAt(left, 300.f, 500.f) == 0);

    // Tilted (30°): a point on the normal half way to the full side is stronger than the middle.
    const Linear tilt = makeLinear(500.f, 500.f, 30.0, 100.f);
    const float c = std::cos(30.f * 3.14159265f / 180.f);
    const float s = std::sin(30.f * 3.14159265f / 180.f);
    CHECK(linearStrength(tilt, 500.f - 50.f * c, 500.f - 50.f * s, 1.f) > 0.5f);
    CHECK(linearStrength(tilt, 500.f + 50.f * c, 500.f + 50.f * s, 1.f) < 0.5f);

    // Strength falls steadily from the full side to the empty side.
    float previous = 2.f;
    bool monotonic = true;
    for (int y = 350; y <= 650; y += 10) {
        const float v = linearStrength(down, 500.f, static_cast<float>(y), 1.f);
        monotonic = monotonic && v <= previous + 1e-6f;
        previous = v;
    }
    CHECK(monotonic);

    // The weakening exponent of the spot applies as for the other shapes.
    const float half = linearStrength(down, 500.f, 450.f, 1.f);
    CHECK(near(linearStrength(down, 500.f, 450.f, 2.f), half * half));

    // A zero width still gives a usable, sharp edge.
    const Linear thin = makeLinear(500.f, 500.f, 90.0, 0.f);
    CHECK(zoneAt(thin, 500.f, 498.f) == 2);
    CHECK(zoneAt(thin, 500.f, 502.f) == 0);

    // Ellipse and rectangle as the engine computes them (overlay only): 200 px to each side,
    // transition from 60 % of the size (ach 0.6).
    const Box box {500.f, 500.f, 200.f, 200.f, 200.f, 200.f};
    CHECK(near(ellipseStrength(box, 500.f, 500.f, 0.6f, 1.f, 0.f), 1.f));
    CHECK(near(ellipseStrength(box, 500.f, 900.f, 0.6f, 1.f, 0.f), 0.f));
    CHECK(near(ellipseStrength(box, 500.f + 110.f, 500.f, 0.6f, 1.f, 0.f), 1.f)); // inside 0.6 × 200
    const float ring = ellipseStrength(box, 500.f + 160.f, 500.f, 0.6f, 1.f, 0.f);
    CHECK(ring > 0.f && ring < 1.f);
    CHECK(near(rectStrength(box, 500.f, 500.f, 0.6f, 1.f, 0.f), 1.f));
    CHECK(near(rectStrength(box, 900.f, 900.f, 0.6f, 1.f, 0.f), 0.f));
    const float edge = rectStrength(box, 500.f, 500.f - 160.f, 0.6f, 1.f, 0.f);
    CHECK(edge > 0.f && edge < 1.f);
    // Asymmetric box: the left side is shorter.
    const Box narrowLeft {500.f, 500.f, 200.f, 50.f, 200.f, 200.f};
    CHECK(near(ellipseStrength(narrowLeft, 430.f, 500.f, 0.6f, 1.f, 0.f), 0.f));
    CHECK(near(ellipseStrength(narrowLeft, 570.f, 500.f, 0.6f, 1.f, 0.f), 1.f));

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

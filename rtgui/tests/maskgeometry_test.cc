// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of rtgui/maskgeometry.h. Built and run by Scripts/test-maskgeometry.sh.
#include <cmath>
#include <iostream>

#include "../maskgeometry.h"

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

bool near(double a, double b, double eps = 1e-6)
{
    return std::fabs(a - b) < eps;
}

} // namespace

int main()
{
    using namespace maskgeometry;

    // Dragged from the top down on a 1000 x 1000 image: full strength at the top.
    const LinearDraw down = linearFromDrag(500, 100, 500, 500, 1000, 1000);
    CHECK(down.dragged);
    CHECK(down.centerX == 0);
    CHECK(down.centerY == -400);
    CHECK(near(down.angle, 90.));
    CHECK(down.width == 400);

    // From the bottom up: full strength at the bottom.
    const LinearDraw up = linearFromDrag(500, 500, 500, 100, 1000, 1000);
    CHECK(near(up.angle, -90.));
    CHECK(up.width == 400);

    // Left to right and right to left.
    CHECK(near(linearFromDrag(100, 500, 900, 500, 1000, 1000).angle, 0.));
    CHECK(near(std::fabs(linearFromDrag(900, 500, 100, 500, 1000, 1000).angle), 180.));

    // The long side sets the unit: 300 px dragged on 3000 x 2000 -> half 150 px -> 100.
    CHECK(linearFromDrag(1000, 1000, 1300, 1000, 3000, 2000).width == 100);

    // A short drag is a click: default horizontal edge at the press point.
    const LinearDraw click = linearFromDrag(250, 750, 253, 752, 1000, 1000);
    CHECK(!click.dragged);
    CHECK(near(click.angle, 90.));
    CHECK(click.width == 300);
    CHECK(click.centerX == -500);
    CHECK(click.centerY == 500);

    // Width is clamped to 2..3000.
    CHECK(linearFromDrag(0, 0, 10, 0, 100000, 100000).width == 2);

    // Rotation handle to the right of the centre: angle 0; below: 90.
    CHECK(near(angleFromHandle(500., 500., 700., 500.), 0.));
    CHECK(near(angleFromHandle(500., 500., 500., 800.), 90.));
    CHECK(widthFromDistance(150., 3000, 2000) == 100);
    CHECK(widthFromDistance(0., 3000, 2000) == 2);

    // Handles: the middle line goes through the centre across the direction; the dashed lines lie
    // half a width to each side; the rotation knob sits in the direction of the angle (towards no
    // strength), so dragging it gives the angle back through angleFromHandle.
    LinearDraw d {0, 0, 90., 400, true};
    const LinearHandles h = linearHandles(d, 1000, 1000);
    CHECK(near(h.centre.x, 500.) && near(h.centre.y, 500.));
    CHECK(near(h.middle[0].y, 500.) && near(h.middle[1].y, 500.));
    CHECK(h.middle[0].x < h.middle[1].x);
    CHECK(near(h.full[0].y, 300.) && near(h.full[1].y, 300.));   // full strength at the top
    CHECK(near(h.none[0].y, 700.) && near(h.none[1].y, 700.));
    CHECK(near(h.knob.x, 500.) && h.knob.y > 500.);
    CHECK(near(angleFromHandle(h.centre.x, h.centre.y, h.knob.x, h.knob.y), 90.));
    // Turned: knob direction follows the angle.
    d.angle = 0.;
    const LinearHandles r = linearHandles(d, 1000, 1000);
    CHECK(near(r.full[0].x, 300.) && near(r.none[0].x, 700.));
    CHECK(r.knob.x > 500. && near(r.knob.y, 500.));

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

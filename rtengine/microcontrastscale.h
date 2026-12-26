/*
 *  This file is part of RawTherapee.
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

// Texture (microcontrast) in a reduced preview. The crop of the preview reads the photo already reduced
// (skip) and then runs microcontrast on it, where the same strength acts on coarser detail than in the
// export. The factor scales the strength so that the reduced preview changes as much as the full export
// changes when seen at that size. It was measured with the fast export of rawtherapee-cli, which also
// reduces before the tools (Scripts/texture-calibrate.py, two photos, Texture 50 and 100 gave the same
// factors). From skip 4 on it follows 2/skip closely, so past the last point it keeps falling as 1/skip.
namespace microcontrastscale
{

inline double previewFactor(int skip)
{
    struct Point {
        int skip;
        double factor;
    };
    static const Point points[] = {{1, 1.0}, {2, 0.803}, {3, 0.622}, {4, 0.489}, {6, 0.331}, {8, 0.248}};
    const int count = sizeof(points) / sizeof(points[0]);

    if (skip <= 1) {
        return 1.0;
    }

    for (int i = 1; i < count; ++i) {
        if (skip <= points[i].skip) {
            const Point& a = points[i - 1];
            const Point& b = points[i];
            return a.factor + (b.factor - a.factor) * (skip - a.skip) / (b.skip - a.skip);
        }
    }

    const Point& last = points[count - 1];
    return last.factor * last.skip / skip;
}

}

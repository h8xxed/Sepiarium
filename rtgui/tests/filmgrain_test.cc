// SPDX-License-Identifier: GPL-3.0-or-later
// Film grain (rtengine/filmgrain): the pattern belongs to the frame, not to the window that shows it,
// a reduced preview looks like a reduced export, and the slider scales move the grain the right way.
#include <cmath>
#include <cstdio>
#include <vector>

#include "../../rtengine/filmgrain.h"

using namespace rtengine;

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

struct Plane {
    int w, h;
    std::vector<float> data;
    std::vector<float*> rows;

    Plane(int width, int height, float value) : w(width), h(height), data(width * height, value), rows(height)
    {
        for (int y = 0; y < h; ++y) {
            rows[y] = &data[y * w];
        }
    }

    float at(int x, int y) const { return data[y * w + x]; }
};

static Plane grained(int w, int h, const filmgrain::Settings& s, float value = 16384.f, int ox = 0, int oy = 0,
                     int fullW = -1, int fullH = -1, double previewScale = 1.0)
{
    Plane p(w, h, value);
    filmgrain::apply(p.rows.data(), w, h, s, ox, oy, fullW < 0 ? w : fullW, fullH < 0 ? h : fullH, previewScale, false);
    return p;
}

// A 600 x 400 window in the middle of an 8 Mp frame (3466 x 2306, the test photo).
static Plane grainedIn8Mp(const filmgrain::Settings& s)
{
    return grained(600, 400, s, 16384.f, 1400, 900, 3466, 2306);
}

static double mean(const Plane& p)
{
    double sum = 0;
    for (float v : p.data) {
        sum += v;
    }
    return sum / p.data.size();
}

static double deviation(const Plane& p)
{
    const double m = mean(p);
    double sum = 0;
    for (float v : p.data) {
        sum += (v - m) * (v - m);
    }
    return std::sqrt(sum / p.data.size());
}

// Mean absolute difference of horizontal neighbours relative to the deviation: high for fine grain.
static double fineness(const Plane& p)
{
    double sum = 0;
    for (int y = 0; y < p.h; ++y) {
        for (int x = 1; x < p.w; ++x) {
            sum += std::fabs(p.at(x, y) - p.at(x - 1, y));
        }
    }
    return sum / (p.h * (p.w - 1)) / deviation(p);
}

// Grain size: the horizontal lag (px) where the autocorrelation first drops below one half.
static int halfCorrelation(const Plane& p)
{
    const double m = mean(p);
    const double var = deviation(p) * deviation(p);
    for (int lag = 1; lag < 40; ++lag) {
        double c = 0;
        for (int y = 0; y < p.h; ++y) {
            for (int x = 0; x + lag < p.w; ++x) {
                c += (p.at(x, y) - m) * (p.at(x + lag, y) - m);
            }
        }
        if (c / (p.h * (p.w - lag) * var) < 0.5) {
            return lag;
        }
    }
    return 40;
}

static Plane boxDown(const Plane& p, int f)
{
    Plane out(p.w / f, p.h / f, 0.f);
    for (int y = 0; y < out.h; ++y) {
        for (int x = 0; x < out.w; ++x) {
            double sum = 0;
            for (int j = 0; j < f; ++j) {
                for (int i = 0; i < f; ++i) {
                    sum += p.at(x * f + i, y * f + j);
                }
            }
            out.data[y * out.w + x] = sum / (f * f);
        }
    }
    return out;
}

int main()
{
    const filmgrain::Settings standard = filmgrain::fromSliders(25, 25, 50);

    {   // windowMatchesFullFrame
        const Plane full = grained(600, 400, standard);
        const Plane window = grained(200, 120, standard, 16384.f, 150, 90, 600, 400);
        bool same = true;
        for (int y = 0; y < window.h; ++y) {
            for (int x = 0; x < window.w; ++x) {
                same = same && window.at(x, y) == full.at(x + 150, y + 90);
            }
        }
        check(same, "a window of the frame gets the same grain as the whole frame there");
    }

    {   // zeroAmountLeavesImage
        const Plane p = grained(300, 200, filmgrain::fromSliders(0, 25, 50));
        bool untouched = true;
        for (float v : p.data) {
            untouched = untouched && v == 16384.f;
        }
        check(untouched, "amount 0 leaves the image as it was");
    }

    {   // deterministic
        const Plane a = grained(300, 200, standard);
        const Plane b = grained(300, 200, standard);
        check(a.data == b.data, "the same settings give the same grain every time");
    }

    {   // meanPreserved
        const Plane p = grained(600, 400, standard);
        check(std::fabs(mean(p) - 16384.0) < 164.0, "grain does not brighten or darken mid grey");
        check(deviation(p) > 30.0, "grain at the default sliders is visible");
    }

    {   // amountScalesStrength
        const double weak = deviation(grained(600, 400, filmgrain::fromSliders(25, 25, 50)));
        const double strong = deviation(grained(600, 400, filmgrain::fromSliders(50, 25, 50)));
        check(strong > 1.5 * weak, "twice the amount gives clearly stronger grain");
    }

    {   // sizeCoarsens
        const double small = fineness(grainedIn8Mp(filmgrain::fromSliders(50, 10, 50)));
        const double large = fineness(grainedIn8Mp(filmgrain::fromSliders(50, 80, 50)));
        check(large < small, "a larger size gives coarser grain");
    }

    {   // roughnessAddsFineDetail
        const double smooth = fineness(grainedIn8Mp(filmgrain::fromSliders(50, 25, 0)));
        const double rough = fineness(grainedIn8Mp(filmgrain::fromSliders(50, 25, 100)));
        check(rough > smooth, "more roughness gives finer, more ragged grain");
    }

    {   // sizeSpansSliderRange: on an 8 Mp frame (3466 x 2306) size 25 gives 1-2 px grain, size 100 gives 3-6 px
        const int small = halfCorrelation(grainedIn8Mp(filmgrain::fromSliders(50, 25, 50)));
        const int large = halfCorrelation(grainedIn8Mp(filmgrain::fromSliders(50, 100, 50)));
        std::printf("  grain size: size 25 %d px, size 100 %d px\n", small, large);
        check(small >= 1 && small <= 2, "size 25 gives fine grain of 1-2 px");
        check(large >= 3 && large <= 6, "size 100 gives coarse grain of 3-6 px");
    }

    {   // roughnessKeepsStrength: roughness changes the character of the grain, not how strong it is
        const double smooth = deviation(grained(600, 400, filmgrain::fromSliders(50, 25, 0)));
        const double rough = deviation(grained(600, 400, filmgrain::fromSliders(50, 25, 100)));
        std::printf("  strength: roughness 0 %.0f, roughness 100 %.0f\n", smooth, rough);
        check(rough / smooth > 0.85 && rough / smooth < 1.18, "roughness 0 and 100 give grain of about the same strength");
    }

    {   // previewMatchesDownscaledExport: fine and coarse grain, 1:2 to 1:8
        bool alike = true;
        for (int size : {10, 25, 80}) {
            for (int factor : {2, 4, 8}) {
                const filmgrain::Settings s = filmgrain::fromSliders(50, size, 50);
                const double exported = deviation(boxDown(grained(1600, 1040, s), factor));
                const double preview = deviation(grained(1600 / factor, 1040 / factor, s, 16384.f, 0, 0,
                                                         1600 / factor, 1040 / factor, factor));
                const double ratio = preview / exported;
                std::printf("  size %d 1:%d preview/export %.2f\n", size, factor, ratio);
                alike = alike && ratio > 0.8 && ratio < 1.25;
            }
        }
        check(alike, "a reduced preview looks as strong as the export reduced as much");
    }

    {   // highlightsStayInRange
        const Plane p = grained(300, 200, filmgrain::fromSliders(100, 25, 50), 32000.f);
        bool inRange = true;
        for (float v : p.data) {
            inRange = inRange && v >= 0.f && v <= 32768.f * 1.02f;
        }
        check(inRange, "strong grain on highlights stays in range");
    }

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}

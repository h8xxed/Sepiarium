// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of histogramstyle. Built and run by Scripts/test-histogramstyle.sh.
#include <iostream>
#include <string>
#include <vector>

#include "../histogramstyle.h"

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

using V = std::vector<std::string>;

} // namespace

int main()
{
    // A single bin spreads to its neighbours by [1, 2, 1] / 4.
    std::vector<unsigned> flat(256, 0);
    flat[100] = 400;
    const auto s = histogramstyle::smooth(flat);
    CHECK(s[99] == 100.0);
    CHECK(s[100] == 200.0);
    CHECK(s[101] == 100.0);
    CHECK(s[98] == 0.0);

    // The clipping bins stay as they are and do not leak into their neighbours.
    std::vector<unsigned> edges(256, 10);
    edges[0] = 1000;
    edges[255] = 900;
    const auto e = histogramstyle::smooth(edges);
    CHECK(e[0] == 1000.0);
    CHECK(e[255] == 900.0);
    CHECK(e[1] == 10.0);
    CHECK(e[254] == 10.0);

    // An empty histogram stays empty.
    CHECK(histogramstyle::smooth(std::vector<unsigned>(256, 0))[128] == 0.0);

    // Clipping dots: 6 px from the corner, 8 px apart towards the centre.
    CHECK(histogramstyle::markCentreX(0, 300, false) == 6.0);
    CHECK(histogramstyle::markCentreX(1, 300, false) == 14.0);
    CHECK(histogramstyle::markCentreX(0, 300, true) == 294.0);
    CHECK(histogramstyle::markCentreX(2, 300, true) == 278.0);

    // The shot line: ISO, shutter, aperture, focal length.
    CHECK(histogramstyle::infoFields(400, 1.0 / 250, 8.0, 35.0, "с", "мм") == V({"ISO 400", "1/250 с", "f/8", "35 мм"}));
    CHECK(histogramstyle::infoFields(100, 2.0, 5.6, 24.4, "с", "мм") == V({"ISO 100", "2 с", "f/5.6", "24 мм"}));
    CHECK(histogramstyle::infoFields(100, 2.5, 4.0, 50.6, "с", "мм") == V({"ISO 100", "2.5 с", "f/4", "51 мм"}));
    CHECK(histogramstyle::infoFields(200, 0.5, 11.0, 18.0, "s", "mm") == V({"ISO 200", "1/2 s", "f/11", "18 mm"}));
    // Missing fields are left out; nothing at all gives an empty line.
    CHECK(histogramstyle::infoFields(0, 1.0 / 60, 0.0, 0.0, "с", "мм") == V({"1/60 с"}));
    CHECK(histogramstyle::infoFields(0, 0.0, 0.0, 0.0, "с", "мм").empty());
    CHECK(histogramstyle::infoFields(-1, -1.0, -2.0, 0.4, "с", "мм").empty());

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Checks that the mask overlay's strength (rtengine/locallabshape.h, the formulas MaskShade draws)
// matches what the engine applies. Inputs are exports decoded by `djpeg -grayscale -pnm`:
//   maskshade_engine_check <base.pgm> <full.pgm> <spot.pgm> <ELI|RECT|LIN> cx cy locX locXL locY locYT transit angle width
// base: no local adjustment; full: the same adjustment at full strength everywhere; spot: the
// adjustment in the spot. The measured strength (spot - base) / (full - base) is compared with the
// overlay formula where the adjustment is clearly visible (full - base >= 25 levels).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "../../rtengine/locallabshape.h"

namespace
{

struct Pgm {
    int w = 0, h = 0;
    std::vector<unsigned char> pix;
};

bool readPgm(const char* path, Pgm& out)
{
    std::ifstream in(path, std::ios::binary);
    std::string magic;
    int maxval = 0;
    in >> magic >> out.w >> out.h >> maxval;
    in.get();
    if (magic != "P5" || maxval > 255 || out.w <= 0 || out.h <= 0) {
        return false;
    }
    out.pix.resize(size_t(out.w) * out.h);
    in.read(reinterpret_cast<char*>(out.pix.data()), out.pix.size());
    return bool(in);
}

} // namespace

int main(int argc, char** argv)
{
    using namespace rtengine::locallabshape;

    if (argc != 14) {
        std::cerr << "usage: see the comment at the top" << std::endl;
        return 2;
    }

    Pgm base, full, spot;
    if (!readPgm(argv[1], base) || !readPgm(argv[2], full) || !readPgm(argv[3], spot) || base.w != full.w || base.w != spot.w || base.h != full.h || base.h != spot.h) {
        std::cerr << "cannot read the three images" << std::endl;
        return 2;
    }

    const std::string shape = argv[4];
    const int W = base.w, H = base.h;
    const float xc = W * (std::atof(argv[5]) / 2000.f + 0.5f);
    const float yc = H * (std::atof(argv[6]) / 2000.f + 0.5f);
    const Box box {xc, yc, W * float(std::atof(argv[7])) / 2000.f, W * float(std::atof(argv[8])) / 2000.f, H * float(std::atof(argv[9])) / 2000.f, H * float(std::atof(argv[10])) / 2000.f};
    const float ach = std::atof(argv[11]) / 100.f;
    const Linear lin = makeLinear(xc, yc, std::atof(argv[12]), std::atof(argv[13]) / 2000.f * std::max(W, H));

    std::vector<float> errors;
    for (int y = 8; y < H; y += 16) {
        for (int x = 8; x < W; x += 16) {
            const size_t i = size_t(y) * W + x;
            const float range = float(full.pix[i]) - base.pix[i];
            if (range < 25.f) {
                continue;
            }
            const float measured = std::max(0.f, std::min(1.f, (float(spot.pix[i]) - base.pix[i]) / range));
            const float expected = shape == "ELI" ? ellipseStrength(box, x, y, ach, 1.f, 0.f)
                                 : shape == "RECT" ? rectStrength(box, x, y, ach, 1.f, 0.f)
                                 : linearStrength(lin, x, y, 1.f);
            errors.push_back(std::fabs(measured - expected));
        }
    }

    if (errors.size() < 1000) {
        std::cerr << "too few samples: " << errors.size() << std::endl;
        return 1;
    }

    std::sort(errors.begin(), errors.end());
    double sum = 0;
    for (float e : errors) {
        sum += e;
    }
    const double mean = sum / errors.size();
    const float p95 = errors[errors.size() * 95 / 100];
    const bool ok = mean < 0.012 && p95 < 0.05;
    std::printf("%s %s: samples %zu, mean |measured - overlay| %.3f, 95%% %.3f\n", ok ? "OK" : "FAIL", shape.c_str(), errors.size(), mean, p95);
    return ok ? 0 : 1;
}

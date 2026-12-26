// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Turns the window background, drawn by cairo in floating point, into 8-bit pixels with a faint
// grain instead of the visible steps (rings) a smooth dark gradient gets from plain rounding.
namespace backgrounddither
{

// Noise of one 8-bit step for the pixel at x, y: triangular in (-1, 1), so the rounded values keep the
// exact average and the grain does not depend on the brightness. It depends only on the position, so
// a redrawn background is the same, and it is the same for the three channels (grey grain).
inline float noise(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x9e3779b1u ^ static_cast<uint32_t>(y) * 0x85ebca77u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return ((h & 0xffffu) + (h >> 16)) / 65536.f - 1.f;
}

// Converts an RGB96F image (three floats per pixel) into RGB24 (one 32-bit word per pixel).
inline void toRgb24(const unsigned char* source, int sourceStride, unsigned char* target, int targetStride, int width, int height)
{
#ifdef _OPENMP
    #pragma omp parallel for
#endif
    for (int y = 0; y < height; ++y) {
        const float* in = reinterpret_cast<const float*>(source + static_cast<long>(y) * sourceStride);
        uint32_t* out = reinterpret_cast<uint32_t*>(target + static_cast<long>(y) * targetStride);
        for (int x = 0; x < width; ++x) {
            const float grain = noise(x, y);
            uint32_t pixel = 0;
            for (int c = 0; c < 3; ++c) {
                const float v = std::min(255.f, std::max(0.f, std::round(in[3 * x + c] * 255.f + grain)));
                pixel = (pixel << 8) | static_cast<uint32_t>(v);
            }
            out[x] = pixel;
        }
    }
}

}

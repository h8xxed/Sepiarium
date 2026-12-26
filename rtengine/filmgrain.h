// SPDX-License-Identifier: GPL-3.0-or-later
// Film grain on a lightness plane (0..32768), ported from darktable: simplex noise in three octaves
// through a photographic paper response. The pattern is laid out in frame coordinates normalised to
// the shorter side, so any window of the frame, at any preview scale, gets the grain of the export there.
#pragma once

#include <array>

namespace rtengine
{
namespace filmgrain
{

struct Settings {
    double strength;                // 0..1
    double zoom;                    // noise zoom from darktable's coarseness
    std::array<double, 3> weights;  // octave amplitudes (darktable: 0.2340, 0.7850, 1.2150)
    double noiseScale;              // local adjustments' scale / 100; 1 for the Grain tool
    float gamma;                    // paper gamma (local adjustments' divgr); 1 for the Grain tool
    bool octavePreview;             // soften each octave by its size in a reduced preview (Grain tool);
                                    // false keeps darktable's max(scale / 3, 1) used by local adjustments
};

// The sliders Amount, Size and Roughness, each 0..100.
Settings fromSliders(int amount, int size, int roughness);
// The local adjustments' grain: coarseness (ISO), strength 0..100, scale %, gamma.
Settings fromLocallab(int iso, int strength, int scale, float gamma);

// Adds grain to L[0..H)[0..W), a window at (ox, oy) of a fullW x fullH frame. previewScale is how many
// frame pixels one pixel of L stands for; the grain softens as the export would when reduced.
void apply(float** L, int W, int H, const Settings& s, int ox, int oy, int fullW, int fullH, double previewScale,
           bool multithread);

}
}

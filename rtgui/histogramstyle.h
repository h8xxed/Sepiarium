// SPDX-License-Identifier: GPL-3.0-or-later
// The histogram drawn as in the concept: lightly smoothed channels, dots in the corners for clipping,
// and the shot line under the graph (ISO · shutter · aperture · focal length).
#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace histogramstyle
{

// [1, 2, 1] / 4 over bins 1..254. Bins 0 and 255 hold the clipped pixels: they are kept as they are
// and are not mixed into their neighbours (a neighbour that is a clipping bin is replaced by the bin
// itself), so the clipping spikes neither grow nor vanish.
template<class Bins>
std::array<double, 256> smooth(const Bins& data)
{
    std::array<double, 256> out;
    out[0] = data[0];
    out[255] = data[255];

    for (int i = 1; i < 255; ++i) {
        const double here = data[i];
        const double left = i - 1 == 0 ? here : static_cast<double>(data[i - 1]);
        const double right = i + 1 == 255 ? here : static_cast<double>(data[i + 1]);
        out[i] = (left + 2.0 * here + right) / 4.0;
    }

    return out;
}

// The centre of the order-th clipping dot (6 px across): shadows from the left corner, highlights
// from the right one, 8 px apart towards the centre.
inline double markCentreX(int order, double width, bool overexposed)
{
    return overexposed ? width - 6.0 - order * 8.0 : 6.0 + order * 8.0;
}

// The fields of the shot line; a missing value (zero or less) is left out. Shutter and aperture
// follow FramesMetaData::shutterToString and apertureToString, the aperture without a trailing ".0".
inline std::vector<std::string> infoFields(int iso, double shutter, double fnumber, double focal,
                                           const std::string& secondsUnit, const std::string& mmUnit)
{
    std::vector<std::string> fields;
    char buffer[64];

    if (iso > 0) {
        fields.push_back("ISO " + std::to_string(iso));
    }

    if (shutter > 0.0) {
        if (shutter <= 0.5) {
            std::snprintf(buffer, sizeof(buffer), "1/%0.0f", 1.0 / shutter);
        } else if (static_cast<int>(shutter) == shutter) {
            std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(shutter));
        } else {
            std::snprintf(buffer, sizeof(buffer), "%0.1f", shutter);
        }

        fields.push_back(std::string(buffer) + " " + secondsUnit);
    }

    if (fnumber > 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%0.1f", fnumber);
        std::string aperture = buffer;

        if (aperture.size() > 2 && aperture.compare(aperture.size() - 2, 2, ".0") == 0) {
            aperture.erase(aperture.size() - 2);
        }

        fields.push_back("f/" + aperture);
    }

    const long mm = std::lround(focal);

    if (mm > 0) {
        fields.push_back(std::to_string(mm) + " " + mmUnit);
    }

    return fields;
}

} // namespace histogramstyle

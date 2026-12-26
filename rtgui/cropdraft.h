// SPDX-License-Identifier: GPL-3.0-or-later
// The draft frame of an image window while a slider is dragged: below 100 % the window is computed
// at twice the skip (a quarter of the pixels) and stretched to the screen; the full frame follows
// the release. At 100 % and above the frame is never reduced.
//
// "zoom" is CropHandler's encoding: below 1000 the scale is 10 / zoom, from 1000 on zoom / 1000.
#pragma once

#include <algorithm>

namespace cropdraft
{

// Every how many source pixels the window is computed for this zoom (CropHandler::getWindow).
inline int normalSkip(int zoom)
{
    return zoom >= 1000 ? 1 : std::max(1, zoom / 10);
}

inline int draftSkip(int zoom)
{
    return zoom >= 1000 ? 1 : 2 * normalSkip(zoom);
}

// The factor that brings a frame computed at "skip" to the size of the screen.
inline float displayScale(int zoom, int skip)
{
    return zoom >= 1000 ? skip * (zoom / 1000.f) : skip * (10.f / zoom);
}

// A frame computed at "skip" belongs to this zoom: the normal one, or the draft one.
inline bool acceptsSkip(int zoom, int skip)
{
    return skip == normalSkip(zoom) || skip == draftSkip(zoom);
}

}

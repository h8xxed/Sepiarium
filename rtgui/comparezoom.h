// SPDX-License-Identifier: GPL-3.0-or-later
// The zoom of the photo when the before/after view is left.
#pragma once

#include <algorithm>

namespace comparezoom
{

// Whether the photo is fitted to the window again. The view opens with both halves at the largest
// zoom step that fits the "before" half, so a photo still at or below the fit of either half was
// shrunk by the view; above it the user zoomed in to look at a detail, and that zoom stays.
inline bool fitAgain(double zoom, double beforeFit, double afterFit)
{
    return zoom <= std::max(beforeFit, afterFit);
}

} // namespace comparezoom

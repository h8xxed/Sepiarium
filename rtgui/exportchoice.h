// SPDX-License-Identifier: GPL-3.0-or-later
// What an export choice does to a photo's processing parameters before it is queued.
#pragma once

namespace exportchoice
{

// The noise reduction model expects sRGB input, so a copy that goes through AI denoise is rendered with the sRGB output
// profile; without AI the photo's own output profile stays. Params is ProcParams (a template so the
// rule can be checked without rtengine).
template<class Params>
void applyAiDenoise(Params& params, bool aiDenoise)
{
    if (aiDenoise) {
        params.icm.outputProfile = "RTv4_sRGB";
    }
}

}

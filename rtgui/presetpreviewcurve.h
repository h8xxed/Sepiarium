// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace presetpreview
{

// The automatically matched tone curve is measured on the whole raw image by the editor
// (ImProcCoordinator); a thumbnail cannot do that, so a preset that turns matching on
// ("Auto-Matched Curve") would preview without it, far darker than applying it gives.
// The curve depends on the photo, not on the preset: when the editor has already matched
// it for this photo, the preview takes it, as the editor would after applying the preset.
// Curve is rtengine::procparams::ToneCurveParams. Returns whether the curve was taken.
template<typename Curve>
bool reuseMatchedCurve(const Curve& current, Curve& merged)
{
    if (!merged.histmatching || merged.fromHistMatching || !current.histmatching || !current.fromHistMatching) {
        return false;
    }

    merged.curve = current.curve;

    if (merged.autoexp) {
        merged.expcomp = 0.0;
    }

    merged.autoexp = false;
    merged.curveMode = current.curveMode;
    merged.curve2 = current.curve2;
    merged.brightness = 0;
    merged.contrast = 0;
    merged.black = 0;
    merged.fromHistMatching = true;
    return true;
}

} // namespace presetpreview

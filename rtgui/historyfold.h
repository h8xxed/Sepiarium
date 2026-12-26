// SPDX-License-Identifier: GPL-3.0-or-later
// Where the divider between the presets and the history goes when either section folds to its
// heading and when it unfolds again, and which side grows with the window.
#pragma once

namespace historyfold
{

// Past any screen: GTK clamps the divider right above the history's header, all other room goes
// to the navigator and the presets.
constexpr int foldedPosition = 1 << 20;

// Back where the user left the divider; with nothing remembered, or a divider that no longer fits,
// the history gets historyHeight (its usual few steps and the snapshots, already scaled) and the
// navigator and the presets the rest, but on a short panel the history takes at most 40 %.
inline int unfoldedPosition(int remembered, int height, int historyHeight)
{
    if (height <= 0) {
        return 0;
    }
    if (remembered > 0 && remembered < height) {
        return remembered;
    }

    const int position = height - historyHeight;
    const int lowest = height * 60 / 100;
    return position > lowest ? position : lowest;
}

// Folded presets: the divider goes to the top, and GTK clamps it right under the presets' heading
// (the upper half keeps its minimum: the navigator and that heading). Otherwise as for the history.
inline int dividerPosition(bool presetsFolded, bool historyFolded, int remembered, int height, int historyHeight)
{
    if (presetsFolded) {
        return 0;
    }

    return historyFolded ? foldedPosition : unfoldedPosition(remembered, height, historyHeight);
}

// Whether the navigator and the presets grow with the window: whenever they are open.
inline bool presetsResize(bool presetsFolded)
{
    return !presetsFolded;
}

// Whether the history grows with the window: only under folded presets (both folded, the empty room
// stays under the history's heading). Next to open presets it keeps its height.
inline bool historyResize(bool presetsFolded)
{
    return presetsFolded;
}

} // namespace historyfold

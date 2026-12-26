// SPDX-License-Identifier: GPL-3.0-or-later
// Where the filmstrip of «Develop» lies: above the photo and its panels, or below them.
// No GTK here, so it is tested on its own (Scripts/test-filmstripplace.sh).
#pragma once

namespace filmstripplace
{

// The divider follows the strip's own height.
constexpr int NATURAL = -1;

// The divider after the two parts change places. It lies at the end of the first part, so the height of the part
// that comes first now keeps both heights. dragged: the divider was moved by hand.
inline int dividerPosition(bool dragged, int firstHeight)
{
    return dragged && firstHeight > 1 ? firstHeight : NATURAL;
}

// The height the strip leaves for its scroll bar. The library hides the bar: if it was never laid out there,
// its height is still 1 when the strip is measured, and the thumbnails would lose their lower edge.
inline int barHeight(int allocated, int natural)
{
    return allocated > natural ? allocated : natural;
}

// The icon of the show / hide button: the arrow points where the strip goes.
inline const char* toggleIcon(bool onTop, bool shown)
{
    return onTop == shown ? "panel-to-top" : "panel-to-bottom";
}

// The command that moves the strip names the place it moves to, and so does its icon.
inline const char* moveKey(bool onTop)
{
    return onTop ? "EDITOR_FILMSTRIP_MOVE_BOTTOM" : "EDITOR_FILMSTRIP_MOVE_TOP";
}

inline const char* moveIcon(bool onTop)
{
    return onTop ? "pe-filmstrip-bottom" : "pe-filmstrip-top";
}

}

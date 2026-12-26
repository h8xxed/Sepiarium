// SPDX-License-Identifier: GPL-3.0-or-later
// "Copy Settings": the settings of one photo, all of them or the chosen groups of the
// partial paste dialog, go to the clipboard, and "Paste Settings" puts them on every selected photo (or on
// the photo of the editor). Rank, colour label and trash never travel: the dialog leaves the General section
// out, and Thumbnail::setProcParams keeps a photo's own. These are the rules; knows nothing of GTK widgets.
#pragma once

#include <cstddef>
#include <set>
#include <string>
#include <vector>

#include "presetsections.h"

namespace copysettings
{

enum class Key {
    None,
    CopyChosen, // Ctrl+Shift+C: the dialog with the setting groups
    CopyAll,    // Ctrl+C or Ctrl+Insert: everything, no dialog
    Paste       // Ctrl+V, Ctrl+Shift+V or Shift+Insert
};

// latin: the key as a Latin letter in any keyboard layout ('C', 'V', or 0 for another key); insert: the key
// was Insert.
inline Key keyAction(bool ctrl, bool shift, bool alt, char latin, bool insert)
{
    if (alt) {
        return Key::None;
    }
    if (insert) {
        if (ctrl && !shift) {
            return Key::CopyAll;
        }
        return shift && !ctrl ? Key::Paste : Key::None;
    }
    if (!ctrl) {
        return Key::None;
    }
    if (latin == 'C') {
        return shift ? Key::CopyChosen : Key::CopyAll;
    }
    return latin == 'V' ? Key::Paste : Key::None;
}

// What the release of the right button over the photo in Develop does.
enum class RightRelease {
    Nothing, // the right button finished a gesture of its own (a dragged handle, a deleted picker) or had Shift/Ctrl
    ToHand,  // the old way: another tool or a pipette was on, and the right button leaves it for the hand
    Menu     // the hand was on and nothing was being edited: the menu of the photo
};

// ownGesture: the press started something the release ends; editing: a tool listens to the photo (a curve
// pipette, the handles of a mask or a gradient).
inline RightRelease onPhotoRightRelease(bool ownGesture, bool shiftOrCtrl, bool handTool, bool editing)
{
    if (ownGesture || shiftOrCtrl) {
        return RightRelease::Nothing;
    }
    return handTool && !editing ? RightRelease::Menu : RightRelease::ToHand;
}

// Copying takes the settings of one photo; pasting needs something copied and a photo to put it on.
inline bool canCopy(std::size_t selected)
{
    return selected == 1;
}

inline bool canPaste(bool copied, std::size_t selected)
{
    return copied && selected > 0;
}

// The local adjustments (masks) group of the dialog has no section check of its own; the choice keeps it
// under this name.
const char* const MASKS = "locallab";

// The checks left off when the dialog opens: the last choice, or the first time what a new preset leaves off
// (what belongs to one photo: composition, spot removal, dark and flat field files, metadata).
inline std::set<std::string> uncheckedOnOpen(bool chosenBefore, const std::vector<std::string>& lastOff)
{
    if (!chosenBefore) {
        return presetsections::defaultUnchecked();
    }
    return std::set<std::string>(lastOff.begin(), lastOff.end());
}

}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

// The filmstrip of «Develop» opens a photo on one click; the library keeps the old
// behaviour (a click selects, a double click opens).
namespace filmstripclick
{

enum class Action {
    Default, // the browser's own handling: select, and open on a double click
    Open,    // select the photo and open it
    Ignore   // nothing: the first press of this double click opened the photo already
};

inline Action onPress(bool filmstrip, int button, bool doublePress, bool shift, bool ctrl, bool onEntry)
{
    if (!filmstrip || button != 1) {
        return Action::Default;
    }
    if (doublePress) {
        return Action::Ignore;
    }
    if (shift || ctrl || !onEntry) {
        return Action::Default;
    }
    return Action::Open;
}

// A click on the photo the editor shows does not load it again (that would rebuild the preview for nothing).
inline bool alreadyOpen(const std::string& editorFile, const std::string& file)
{
    return !editorFile.empty() && editorFile == file;
}

}

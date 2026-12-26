// SPDX-License-Identifier: GPL-3.0-or-later
// Which theme the program starts with.
#pragma once

namespace themechoice
{

constexpr const char* OWN = "Sepiarium Glass"; // the look of the program, chosen in new settings
constexpr const char* BASE = "RawTherapee";    // the plain theme the other ones build on

// The chosen theme; when its file is gone (an update removed or renamed it), the own one, or else the base.
// Installed tells whether a theme of that name has a file.
template<class Name, class Installed>
Name themeToLoad(const Name& chosen, Installed installed)
{
    if (!chosen.empty() && installed(chosen)) {
        return chosen;
    }

    return installed(Name(OWN)) ? Name(OWN) : Name(BASE);
}

}

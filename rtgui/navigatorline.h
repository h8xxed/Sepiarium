// SPDX-License-Identifier: GPL-3.0-or-later
// The two short lines of the compact navigator: the photo's size and name under the frame, and the
// values under the pointer in one colour model at a time (RGB, HSV, Lab), switched by a click.
#pragma once

#include <string>

namespace navigatorline
{

// 0 RGB, 1 HSV, 2 Lab; anything else counts as RGB.
inline int nextMode(int mode)
{
    return mode == 0 ? 1 : mode == 1 ? 2 : 0;
}

// "R 182   G 140   B 96": the channel letters of the mode, three spaces between the pairs.
inline std::string compose(int mode, const std::string& a, const std::string& b, const std::string& c)
{
    const char* const letters[3][3] = {{"R", "G", "B"}, {"H", "S", "V"}, {"L", "a", "b"}};
    const int m = (mode == 1 || mode == 2) ? mode : 0;
    return std::string(letters[m][0]) + " " + a + "   " + letters[m][1] + " " + b + "   " + letters[m][2] + " " + c;
}

// "R –   G –   B –": the same line while the pointer is not over the photo, so it does not jump.
inline std::string placeholder(int mode)
{
    const char* const dash = "\xE2\x80\x93";
    return compose(mode, dash, dash, dash);
}

// "3898 × 2594 · IMG_1707.CR2"; without a size only the name, without a name only the size.
inline std::string dimensions(int w, int h, const std::string& fileName)
{
    if (w <= 0 || h <= 0) {
        return fileName;
    }

    std::string text = std::to_string(w) + " \xC3\x97 " + std::to_string(h);

    if (!fileName.empty()) {
        text += " \xC2\xB7 " + fileName;
    }

    return text;
}

} // namespace navigatorline

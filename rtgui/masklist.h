// SPDX-License-Identifier: GPL-3.0-or-later
// Operations of the mask list over the photo on the local adjustment parameters: create,
// duplicate, remove, rename and the eye (the spot's activ). Templates over the parameters
// (fields of rtengine::procparams::LocallabParams) so that they are tested without GTK.
#pragma once

#include <algorithm>
#include <type_traits>

#include <glibmm/ustring.h>

#include "maskgeometry.h"
#include "maskpult.h"

namespace masklist
{

// The image and the visible part of it, in image pixels (EditDataProvider).
struct View {
    int imW, imH;
    int prX, prY; // centre of the visible part
    int prW, prH; // its size
};

// Smallest number n > the number of masks whose name namePattern ("%1" = n) is not taken.
template<class Locallab>
int freeNumber(const Locallab& l, const Glib::ustring& namePattern)
{
    for (int n = static_cast<int>(l.spots.size()) + 1;; ++n) {
        const Glib::ustring name = Glib::ustring::compose(namePattern, n);
        const bool taken = std::any_of(l.spots.begin(), l.spots.end(), [&name](const decltype(l.spots[0])& s) {
            return s.name == name;
        });

        if (!taken) {
            return n;
        }
    }
}

// Appends a new mask of that shape, centred on the visible part of the photo, selects it and
// turns local adjustments on. Returns its index.
template<class Locallab>
int create(Locallab& l, maskpult::Shape shape, const Glib::ustring& namePattern, const View& v)
{
    typename std::decay<decltype(l.spots[0])>::type spot;
    maskpult::prepareNew(spot, shape, freeNumber(l, namePattern), namePattern);
    maskpult::placeInView(spot, v.imW, v.imH, v.prX, v.prY, v.prW, v.prH);
    l.spots.push_back(spot);
    l.selspot = static_cast<int>(l.spots.size()) - 1;
    l.enabled = true;
    return l.selspot;
}

// Takes a line drawn on the photo. A click without dragging keeps the centre of the visible part
// that create() set, with the default angle and width (horizontal, full strength at the top).
template<class Spot>
void applyLinear(Spot& s, const maskgeometry::LinearDraw& d)
{
    if (d.dragged) {
        s.centerX = d.centerX;
        s.centerY = d.centerY;
    }

    s.gradAngle = d.angle;
    s.gradWidth = d.width;
}

// Appends a copy of mask i with all its tools, named copyPattern ("%1" = the name), and selects
// it. Returns its index, -1 when there is no mask i.
template<class Locallab>
int duplicate(Locallab& l, int i, const Glib::ustring& copyPattern)
{
    if (i < 0 || i >= static_cast<int>(l.spots.size())) {
        return -1;
    }

    auto copy = l.spots[i];
    copy.name = Glib::ustring::compose(copyPattern, l.spots[i].name);
    l.spots.push_back(copy);
    l.selspot = static_cast<int>(l.spots.size()) - 1;
    l.enabled = true;
    return l.selspot;
}

// Removes mask i. The selection stays on the same mask; a removed selected mask passes it to
// the next one (the one before when it was the last).
template<class Locallab>
bool remove(Locallab& l, int i)
{
    const int n = static_cast<int>(l.spots.size());

    if (i < 0 || i >= n) {
        return false;
    }

    l.spots.erase(l.spots.begin() + i);

    if (i < l.selspot) {
        --l.selspot;
    }

    l.selspot = std::max(0, std::min(l.selspot, n - 2));
    return true;
}

// Renames mask i; the name is trimmed, an empty or unchanged name changes nothing.
template<class Locallab>
bool rename(Locallab& l, int i, const Glib::ustring& name)
{
    if (i < 0 || i >= static_cast<int>(l.spots.size())) {
        return false;
    }

    Glib::ustring::size_type b = 0;
    Glib::ustring::size_type e = name.size();

    while (b < e && name[b] == ' ') {
        ++b;
    }

    while (e > b && name[e - 1] == ' ') {
        --e;
    }

    const Glib::ustring trimmed = name.substr(b, e - b);

    if (trimmed.empty() || trimmed == l.spots[i].name) {
        return false;
    }

    l.spots[i].name = trimmed;
    return true;
}

// The eye: a mask that is off stays in the list and does not touch the photo.
template<class Locallab>
bool setActive(Locallab& l, int i, bool on)
{
    if (i < 0 || i >= static_cast<int>(l.spots.size()) || l.spots[i].activ == on) {
        return false;
    }

    l.spots[i].activ = on;
    return true;
}

} // namespace masklist

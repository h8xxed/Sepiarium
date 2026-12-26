// SPDX-License-Identifier: GPL-3.0-or-later
// Test stand-in for rtgui/rtsurface.h: a fixed-size surface, so lwbutton.cc builds with gtkmm alone.
#pragma once

#include <cairomm/cairomm.h>

class RTSurface
{
public:
    RTSurface(int width, int height) :
        surface(Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, width, height)) {}

    int getWidth() { return surface->get_width(); }
    int getHeight() { return surface->get_height(); }
    bool hasSurface() { return true; }
    Cairo::RefPtr<Cairo::ImageSurface> get() { return surface; }

private:
    Cairo::RefPtr<Cairo::ImageSurface> surface;
};

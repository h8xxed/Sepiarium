// SPDX-License-Identifier: GPL-3.0-or-later
// Test stand-in for rtgui/rtimage.h: a plain Gtk::Image named by its icon, so sectionheading.cc
// builds with gtkmm alone.
#pragma once

#include <gtkmm.h>

class RTImage : public Gtk::Image
{
public:
    explicit RTImage(const Glib::ustring& iconName, const Gtk::IconSize iconSize = Gtk::ICON_SIZE_SMALL_TOOLBAR)
    {
        Gtk::Image::set_from_icon_name(iconName, iconSize);
    }

    void set_from_icon_name(const Glib::ustring& iconName)
    {
        Gtk::Image::set_from_icon_name(iconName, Gtk::ICON_SIZE_SMALL_TOOLBAR);
    }
};

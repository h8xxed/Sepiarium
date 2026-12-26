// SPDX-License-Identifier: GPL-3.0-or-later
// The folding view strip over the photo in Develop: the controls of the old rows above and below
// the photo, in captioned groups (viewstriplayout), under a small tongue that opens and closes it (T).
#pragma once

#include <map>

#include <gtkmm.h>

#include "viewstriplayout.h"

class RTImage;

class ViewStrip : public Gtk::Box
{
public:
    // The widgets are placed in the groups of viewstriplayout::groups(hasCatalog); a control that is
    // missing from the map or null is left out, and a group left without controls is not built.
    ViewStrip(const std::map<viewstriplayout::Control, Gtk::Widget*>& widgets, bool hasCatalog);

    void setOpen(bool open);
    bool isOpen() const;
    void toggle();

    // Height of the open strip (without the tongue), for what is placed below it over the photo.
    int openHeight() const;

    // Emitted with the new state when the strip opens or closes.
    sigc::signal<void, bool> signalOpenChanged();

private:
    void updateTongue();

    Gtk::Revealer* revealer;
    Gtk::ScrolledWindow* scroll;
    Gtk::Button* tongue;
    RTImage* tongueIcon;
    sigc::signal<void, bool> openChanged;
};

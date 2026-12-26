/*
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2004-2010 Gabor Horvath <hgabor@rawtherapee.com>
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

#include <memory>

#include <gtkmm.h>

#include "delayed.h"
#include "options.h"
#include "pointermotionlistener.h"

class PreviewWindow;

// The photo in small with the visible area, its size and name, and the colour under the pointer
// in one line (RGB, HSV or Lab, a click switches; the tooltip holds all of them).
class Navigator final :
    public Gtk::Frame,
    public PointerMotionListener
{

    typedef const double (*TMatrix)[3];

private:
    DelayedCall<bool, const rtengine::procparams::ColorManagementParams *, int, int, int, int, int, bool> pointer_moved_delayed_call;

    Options::NavigatorUnit currentRGBUnit;
    Options::NavigatorUnit currentHSVUnit;
    void cycleUnitsRGB (GdkEventButton *event);
    void cycleUnitsHSV (GdkEventButton *event);

    Gtk::Label* dimension;
    Gtk::Label* valueLine;
    std::unique_ptr<Gtk::Menu> unitsMenu;
    sigc::signal<void> hidePanelSignal;

    Glib::ustring fileName;
    int fullWidth;
    int fullHeight;
    // The values under the pointer: [0] RGB, [1] HSV, [2] Lab, and the position.
    Glib::ustring values[3][3];
    Glib::ustring position;
    bool hasValues;

    void updateLines ();
    bool valueButtonPressed (GdkEventButton* event);

public:
    PreviewWindow* previewWindow;

    Navigator();
    ~Navigator() override;

    // pointermotionlistener interface
    void pointerMoved(bool validPos, const rtengine::procparams::ColorManagementParams &cmp, int x, int y, int r, int g, int b, bool raw = false) override;
    void setInvalid (int fullWidth = -1, int fullHeight = -1);
    // The name shown after the size under the photo.
    void setFileName (const Glib::ustring& name);
    // The button in the heading that hides the left panel.
    sigc::signal<void>& signalHidePanel ()
    {
        return hidePanelSignal;
    }

    void getRGBText (int r, int g, int b, Glib::ustring &sR, Glib::ustring &sG, Glib::ustring &sB, bool isRaw = false) override;
    void getHSVText (float h, float s, float v, Glib::ustring &sH, Glib::ustring &sS, Glib::ustring &sV) override;
    void getLABText (float l, float a, float b, Glib::ustring &sL, Glib::ustring &sA, Glib::ustring &sB) override;

};

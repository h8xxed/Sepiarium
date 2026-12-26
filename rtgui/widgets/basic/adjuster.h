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

#include "editedstate.h"
#include "delayed.h"
#include "guiutils.h"
#include "motion.h"

class Adjuster;

class AdjusterListener
{
public:
    virtual ~AdjusterListener() = default;
    virtual void adjusterChanged (Adjuster* a, double newval) = 0;
    virtual void adjusterAutoToggled (Adjuster* a, bool newval) {}
};

typedef double(*double2double_fun)(double val);

// A slider in two rows: the name and the value above a thin track with a round knob. The fill
// runs from the fill origin to the knob, a double click on the track or the name resets it and a
// click on the value opens a field. The transparent MyHScale over the track row still handles the
// mouse and the keyboard. (Widget names keep the former "capsule" wording for the themes.)
class Adjuster final : public Gtk::Grid
{
public:
    enum class TrackTint { None, Temperature, Tint };

protected:
    Glib::ustring adjustmentName;
    Gtk::Overlay* capsule;
    Gtk::DrawingArea* capsuleView;
    Gtk::Label* label;
    Gtk::EventBox* labelBox;
    Gtk::Label* valueLabel;
    Gtk::EventBox* valueBox;
    Gtk::Image *imageIcon1;
    Gtk::Image *imageIcon2;
    MyHScale* slider;
    MySpinButton* spin;
    Gtk::CheckButton* automatic;
    AdjusterListener* adjusterListener;
    DelayedConnection<> spinChange;
    DelayedConnection<> sliderChange;
    sigc::connection editedChange;
    sigc::connection autoChange;
    sigc::connection buttonReleaseSlider;
    sigc::connection buttonReleaseSpin;
    double defaultVal;          // current default value (it can change when switching from ADD or SET mode)
    double ctorDefaultVal;      // default value at construction time
    EditedState editedState;
    EditedState defEditedState;
    int digits;
    Gtk::CheckButton* editedCheckBox;
    bool afterReset;
    bool blocked;
    bool addMode;
    double vMin;
    double vMax;
    double vStep;

    double logBase;
    double logPivot;
    bool logAnchorMiddle;

    bool hasFillOrigin;
    double fillOrigin;
    TrackTint trackTint;
    double spinValueBeforeEdit;
    double shownFraction;         // fill end while the reset animation runs
    motion::Tween resetTween;
    bool editingValue;
    bool dragging;
    bool dragFine;
    double dragStartX;
    double dragStartPosition;
    bool dragMoved;
    // A drag that has moved the value: the editor shows draft frames until it ends.
    bool dragGesture;

    double shapeValue (double a) const;
    double2double_fun value2slider, slider2value;

    double getSliderValue() const;
    void setSliderValue(double val);
    // Slider position of a value, including the log scale.
    double toSliderPosition(double val) const;
    // Position on the capsule in [0, 1] of a slider position.
    double sliderFraction(double sliderPosition) const;
    double originFraction() const;

    bool drawCapsule(const Cairo::RefPtr<Cairo::Context>& cr);
    // Name of the theme colour of the fill: slider_fill_<name> from the fill-<name> class of the
    // nearest card above, or "" for the theme's slider_fill. Found at the first draw after the
    // slider is placed in a window.
    const std::string& fillColorName();
    std::string fillColor;
    bool fillColorFound = false;
    bool onSliderButtonPress(GdkEventButton* event);
    bool onSliderMotion(GdkEventMotion* event);
    bool onSliderButtonRelease(GdkEventButton* event);
    bool onSliderKeyPress(GdkEventKey* event);
    void endDrag();
    void endDragGesture();
    // Sends a click-to-point value once it is clear that the click is not a double click.
    void commitClick();
    void openValueEdit();
    static void installCapsuleStyle();
    bool onSliderQueryTooltip(int x, int y, bool keyboardTooltip, const Glib::RefPtr<Gtk::Tooltip>& tooltip);
    double positionAt(double x) const;
    bool onValuePressed(GdkEventButton* event);
    // A double click on the name resets the value; a single click does nothing.
    bool onLabelPressed(GdkEventButton* event);
    // The wheel over the text row acts as over the track: with Shift it changes the value.
    bool onTextRowScroll(GdkEventScroll* event);
    bool onSpinKeyPress(GdkEventKey* event);
    void finishValueEdit();
    void updateValueLabel();

public:
    // Emitted with (adjuster, true) when a drag starts to move a slider and with (adjuster, false)
    // when it ends, after the last value has been sent. EditorPanel shows draft frames meanwhile.
    static sigc::signal<void, Gtk::Widget*, bool>& signalDragGesture();

    Adjuster(
        Glib::ustring vlabel,
        double vmin,
        double vmax,
        double vstep,
        double vdefault,
        Gtk::Image *imgIcon1 = nullptr,
        Gtk::Image *imgIcon2 = nullptr,
        double2double_fun slider2value = nullptr,
        double2double_fun value2slider = nullptr,
        const Glib::RefPtr<Gtk::SizeGroup>& inlineLabels = {}
    );
    ~Adjuster() override;

    // Where the fill starts. Default: 0 when the range contains it, otherwise the minimum.
    void setFillOrigin(double value);
    void setTrackTint(TrackTint tint);

    // Add an "Automatic" checkbox to the right of the capsule.
    void addAutoButton(const Glib::ustring &tooltip = "");
    // Send back the value of og the Auto checkbox
    void delAutoButton();
    bool getAutoValue() const;
    void setAutoValue(bool a);
    bool notifyListenerAutoToggled();
    void autoToggled();
    void setAutoInconsistent(bool i);
    bool getAutoInconsistent() const;
    void setAdjusterListener(AdjusterListener* alistener);
    // return the value trimmed to the limits at construction time
    double getValue() const;
    // return the value trimmed to the limits at construction time
    int getIntValue() const;
    // return the value trimmed to the limits at construction time,
    // method only used by the history manager, so decoration is added if addMode=true
    Glib::ustring getTextValue() const;
    void setLabel (const Glib::ustring &lbl);
    void setValue (double a);
    void setLimits (double vmin, double vmax, double vstep, double vdefault);
    void setEnabled (bool enabled);
    void setDefault (double def);
    // will let the adjuster throw it's "changed" signal when the mouse button is released. Can work altogether with the delay value.
    void throwOnButtonRelease(bool throwOnBRelease = true);
    void setEditedState (EditedState eState);
    EditedState getEditedState ();
    void setDefaultEditedState (EditedState eState);
    void showEditedCB ();
    bool block(bool isBlocked);
    void setAddMode(bool addM);
    bool getAddMode() const;
    void spinChanged ();
    void sliderChanged ();
    bool notifyListener ();
    void sliderReleased (GdkEventButton* event);
    void spinReleased (GdkEventButton* event);
    void resetValue (bool toInitial);
    void resetPressed (GdkEventButton* event);
    void editedToggled ();
    void trimValue (double &val) const;
    void trimValue (float &val) const;
    void trimValue (int &val) const;
    void setLogScale(double base, double pivot, bool anchorMiddle = false);
    void setDelay(unsigned int min_delay_ms, unsigned int max_delay_ms = 0);
    void showIcons(bool yes);
};

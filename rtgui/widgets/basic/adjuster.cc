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
#include "adjuster.h"

#include <sigc++/slot.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "multilangmgr.h"
#include "options.h"
#include "rtimage.h"
#include "rtscalable.h"
#include "slidertrack.h"
#include "toolcolors.h"
#include "rtengine/rt_math.h"

namespace {

// Pixels before scaling.
constexpr int SLIDER_HEIGHT = 40;               // drawn area: a text row over a track row
constexpr int SLIDER_MARGIN = 2;                // above and below: 44 px in all
constexpr int SLIDER_TEXT_ROW = 18;             // name and value
constexpr int SLIDER_TRACK_ROW = 20;            // the track runs through its middle; the input covers it
constexpr int SLIDER_TRACK_THICKNESS = 4;
constexpr int SLIDER_KNOB_DIAMETER = 18;
constexpr int SLIDER_INSET = 9;                 // knob radius: the knob centre keeps this far from the edges
constexpr double SLIDER_KNOB_PRESSED_SCALE = 1.12;
constexpr double SLIDER_ZERO_TICK_WIDTH = 1.5;
constexpr int SLIDER_ZERO_TICK_HEIGHT = 10;
constexpr int SLIDER_FOCUS_GAP = 3;
constexpr double SLIDER_FOCUS_WIDTH = 1.5;
constexpr int RESET_ANIMATION_MS = 200;
constexpr double DISABLED_OPACITY = 0.4;
constexpr double FINE_DRAG_FACTOR = 0.1;
constexpr int VALUE_GAP = 8;

double one2one(double val)
{
    return val;
}

Gdk::RGBA themeColor(const Glib::RefPtr<Gtk::StyleContext>& style, const char* name, const char* fallback)
{
    Gdk::RGBA color;
    if (!style->lookup_color(name, color)) {
        color.set(fallback);
    }
    return color;
}

// A theme color, or the text color with some opacity: themes without the slider colors may be light.
Gdk::RGBA themeColorOrText(const Glib::RefPtr<Gtk::StyleContext>& style, const char* name, double textAlpha)
{
    Gdk::RGBA color;
    if (!style->lookup_color(name, color)) {
        color = style->get_color(style->get_state());
        color.set_alpha(color.get_alpha() * textAlpha);
    }
    return color;
}

void setSource(const Cairo::RefPtr<Cairo::Context>& cr, const Gdk::RGBA& color, double alpha = 1.)
{
    cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), color.get_alpha() * alpha);
}

void addColorStop(const Cairo::RefPtr<Cairo::LinearGradient>& gradient, double offset, const Gdk::RGBA& color, double alpha)
{
    gradient->add_color_stop_rgba(offset, color.get_red(), color.get_green(), color.get_blue(), color.get_alpha() * alpha);
}

// Rounded rectangle whose ends are half circles.
void capsulePath(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w, double h)
{
    const double r = std::min(h, w) / 2.;
    cr->begin_new_sub_path();
    cr->arc(x + w - r, y + r, r, -rtengine::RT_PI / 2., rtengine::RT_PI / 2.);
    cr->arc(x + r, y + h - r, r, rtengine::RT_PI / 2., 3. * rtengine::RT_PI / 2.);
    cr->close_path();
}

}

Adjuster::Adjuster(
    Glib::ustring vlabel,
    double vmin,
    double vmax,
    double vstep,
    double vdefault,
    Gtk::Image *imgIcon1,
    Gtk::Image *imgIcon2,
    double2double_fun slider2value,
    double2double_fun value2slider,
    const Glib::RefPtr<Gtk::SizeGroup>& /*inlineLabels: kept for compatibility, the name is inside the capsule*/
) :
    adjustmentName(std::move(vlabel)),
    capsule(nullptr),
    capsuleView(nullptr),
    label(nullptr),
    labelBox(nullptr),
    valueLabel(nullptr),
    valueBox(nullptr),
    imageIcon1(imgIcon1),
    imageIcon2(imgIcon2),
    automatic(nullptr),
    adjusterListener(nullptr),
    spinChange(App::get().options().adjusterMinDelay, App::get().options().adjusterMaxDelay),
    sliderChange(App::get().options().adjusterMinDelay, App::get().options().adjusterMaxDelay),
    defaultVal(0.),
    ctorDefaultVal(0.),
    editedCheckBox(nullptr),
    afterReset(false),
    blocked(false),
    addMode(false),
    vMin(vmin),
    vMax(vmax),
    vStep(vstep),
    logBase(0),
    logPivot(0),
    logAnchorMiddle(false),
    hasFillOrigin(false),
    fillOrigin(0.),
    trackTint(TrackTint::None),
    spinValueBeforeEdit(0.),
    shownFraction(0.),
    editingValue(false),
    dragging(false),
    dragFine(false),
    dragStartX(0.),
    dragStartPosition(0.),
    dragMoved(false),
    dragGesture(false),
    value2slider(value2slider ? value2slider : &one2one),
    slider2value(slider2value ? slider2value : &one2one)

{
    installCapsuleStyle();

    set_hexpand(true);
    set_vexpand(false);
    set_column_spacing(RTScalable::scalePixelSize(4));
    set_column_homogeneous(false);
    set_row_spacing(0);
    set_row_homogeneous(false);

    // The icons sit beside the track, not beside the name: each takes the height of the track
    // row and draws itself in its middle (its own size is not known yet: it is loaded later).
    for (Gtk::Image* icon : {imageIcon1, imageIcon2}) {
        if (icon) {
            setExpandAlignProperties(icon, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_END);
            icon->set_size_request(-1, RTScalable::scalePixelSize(SLIDER_TRACK_ROW));
            icon->set_margin_bottom(RTScalable::scalePixelSize(SLIDER_MARGIN));
        }
    }

    // The drawing: the track row with the knob (the text row is drawn by the labels). It also
    // covers the margins above and below, where the knob shadow and the focus ring may reach.
    const int margin = RTScalable::scalePixelSize(SLIDER_MARGIN);
    capsuleView = Gtk::manage(new Gtk::DrawingArea());
    capsuleView->set_size_request(RTScalable::scalePixelSize(80), RTScalable::scalePixelSize(SLIDER_HEIGHT) + 2 * margin);
    capsuleView->add_events(Gdk::SCROLL_MASK);
    capsuleView->signal_draw().connect(sigc::mem_fun(*this, &Adjuster::drawCapsule));
    // A slider moved to another card (Favourites) or another theme looks up its fill again.
    signal_hierarchy_changed().connect([this](Gtk::Widget*) { fillColorFound = false; });
    capsuleView->signal_style_updated().connect([this]() { fillColorFound = false; });
    capsuleView->signal_scroll_event().connect(sigc::mem_fun(*this, &Adjuster::onTextRowScroll));

    capsule = Gtk::manage(new Gtk::Overlay());
    capsule->set_name("AdjusterCapsule");
    setExpandAlignProperties(capsule, true, false, Gtk::ALIGN_FILL, Gtk::ALIGN_CENTER);
    capsule->add(*capsuleView);

    // A transparent slider over the track row: keyboard, wheel (with Shift) and the mouse.
    slider = Gtk::manage(new MyHScale());
    slider->set_draw_value(false);
    slider->get_style_context()->add_class("capsule-input");
    slider->set_halign(Gtk::ALIGN_FILL);
    slider->set_valign(Gtk::ALIGN_END);
    slider->set_size_request(-1, RTScalable::scalePixelSize(SLIDER_TRACK_ROW));
    slider->set_margin_bottom(margin);
    slider->add_events(Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK);
    slider->set_has_tooltip(true);
    capsule->add_overlay(*slider);

    // The text lines up with the rounded ends of the track.
    const int textInset = RTScalable::scalePixelSize(SLIDER_INSET - SLIDER_TRACK_THICKNESS / 2);
    const int textRow = RTScalable::scalePixelSize(SLIDER_TEXT_ROW);

    // The name; a double click on it resets the value.
    label = Gtk::manage(new Gtk::Label(adjustmentName));
    label->set_name("AdjusterCapsuleLabel");
    label->set_ellipsize(Pango::ELLIPSIZE_END);
    label->set_xalign(0.0);
    label->set_valign(Gtk::ALIGN_CENTER);
    labelBox = Gtk::manage(new Gtk::EventBox());
    labelBox->set_visible_window(false);
    labelBox->add(*label);
    labelBox->set_halign(Gtk::ALIGN_START);
    labelBox->set_valign(Gtk::ALIGN_START);
    labelBox->set_size_request(-1, textRow);
    labelBox->set_margin_start(textInset);
    labelBox->set_margin_top(margin);
    labelBox->add_events(Gdk::BUTTON_PRESS_MASK | Gdk::SCROLL_MASK);
    labelBox->signal_button_press_event().connect(sigc::mem_fun(*this, &Adjuster::onLabelPressed));
    labelBox->signal_scroll_event().connect(sigc::mem_fun(*this, &Adjuster::onTextRowScroll));
    labelBox->set_has_tooltip(true);
    labelBox->signal_query_tooltip().connect(sigc::mem_fun(*this, &Adjuster::onSliderQueryTooltip));
    capsule->add_overlay(*labelBox);

    // The value; a click on it opens the number field.
    valueLabel = Gtk::manage(new Gtk::Label());
    valueLabel->set_name("AdjusterCapsuleValue");
    valueLabel->set_valign(Gtk::ALIGN_CENTER);
    valueLabel->set_margin_start(RTScalable::scalePixelSize(4));
    valueLabel->set_margin_end(RTScalable::scalePixelSize(4));
    valueBox = Gtk::manage(new Gtk::EventBox());
    valueBox->set_visible_window(false);
    valueBox->add(*valueLabel);
    valueBox->set_halign(Gtk::ALIGN_END);
    valueBox->set_valign(Gtk::ALIGN_START);
    valueBox->set_size_request(-1, textRow);
    valueBox->set_margin_top(margin);
    valueBox->set_margin_end(std::max(0, textInset - RTScalable::scalePixelSize(4)));
    valueBox->add_events(Gdk::BUTTON_PRESS_MASK | Gdk::SCROLL_MASK);
    valueBox->signal_button_press_event().connect(sigc::mem_fun(*this, &Adjuster::onValuePressed));
    valueBox->signal_scroll_event().connect(sigc::mem_fun(*this, &Adjuster::onTextRowScroll));
    capsule->add_overlay(*valueBox);
    // The room of the name depends on the width of the number in this font (updateValueLabel).
    valueLabel->signal_style_updated().connect(sigc::mem_fun(*this, &Adjuster::updateValueLabel));

    // The number field, shown in place of the value only while a value is typed.
    spin = Gtk::manage(new MySpinButton());
    spin->set_input_purpose(Gtk::INPUT_PURPOSE_DIGITS);
    spin->set_halign(Gtk::ALIGN_END);
    spin->set_valign(Gtk::ALIGN_START);
    spin->set_margin_end(textInset);
    spin->set_margin_top(margin);
    spin->set_no_show_all(true);
    capsule->add_overlay(*spin);

    if (imageIcon1) {
        attach(*imageIcon1, 1, 0, 1, 1);
    }
    attach(*capsule, 2, 0, 1, 1);
    if (imageIcon2) {
        attach(*imageIcon2, 3, 0, 1, 1);
    }

    setLimits(vmin, vmax, vstep, vdefault);

    defaultVal = ctorDefaultVal = shapeValue(vdefault);
    editedState = defEditedState = Irrelevant;

    spinChange.connect(
        spin->signal_value_changed(),
        sigc::mem_fun(*this, &Adjuster::spinChanged),
        [this]()
        {
            sliderChange.block(true);
            setSliderValue(addMode ? spin->get_value() : this->value2slider(spin->get_value()));
            sliderChange.block(false);
        }
    );
    sliderChange.connect(
        slider->signal_value_changed(),
        sigc::mem_fun(*this, &Adjuster::sliderChanged),
        [this]()
        {
            spinChange.block();
            const double v = shapeValue(getSliderValue());
            spin->set_value(addMode ? v : this->slider2value(v));
            spinChange.unblock();
        }
    );

    // Not delayed: the capsule and its number follow the pointer at once.
    spin->signal_value_changed().connect(sigc::mem_fun(*this, &Adjuster::updateValueLabel));
    slider->signal_value_changed().connect(
        [this]()
        {
            resetTween.stop();
            capsuleView->queue_draw();
        }
    );
    slider->signal_state_flags_changed().connect(
        [this](Gtk::StateFlags)
        {
            capsuleView->queue_draw();
        }
    );
    slider->signal_button_press_event().connect(sigc::mem_fun(*this, &Adjuster::onSliderButtonPress), false);
    slider->signal_motion_notify_event().connect(sigc::mem_fun(*this, &Adjuster::onSliderMotion), false);
    slider->signal_button_release_event().connect(sigc::mem_fun(*this, &Adjuster::onSliderButtonRelease), false);
    slider->signal_key_press_event().connect(sigc::mem_fun(*this, &Adjuster::onSliderKeyPress), false);
    slider->signal_grab_broken_event().connect(
        [this](GdkEventGrabBroken*) -> bool
        {
            endDrag();
            return false;
        }
    );
    slider->signal_unmap().connect(sigc::mem_fun(*this, &Adjuster::endDrag));
    slider->signal_state_flags_changed().connect(
        [this](Gtk::StateFlags)
        {
            if (!slider->is_sensitive()) {
                endDrag();
            }
        }
    );
    slider->signal_query_tooltip().connect(sigc::mem_fun(*this, &Adjuster::onSliderQueryTooltip));

    spin->signal_activate().connect(sigc::mem_fun(*this, &Adjuster::finishValueEdit));
    spin->signal_key_press_event().connect(sigc::mem_fun(*this, &Adjuster::onSpinKeyPress), false);
    spin->signal_focus_out_event().connect(
        [this](GdkEventFocus*) -> bool
        {
            finishValueEdit();
            return false;
        }
    );

    updateValueLabel();
    show_all();
}

Adjuster::~Adjuster ()
{

    resetTween.stop();
    if (dragGesture) {
        dragGesture = false;
        signalDragGesture().emit(this, false);
    }
    sliderChange.block();
    spinChange.block();
    adjusterListener = nullptr;

}

void Adjuster::setFillOrigin(double value)
{
    hasFillOrigin = true;
    fillOrigin = value;
    capsuleView->queue_draw();
}

void Adjuster::setTrackTint(TrackTint tint)
{
    trackTint = tint;
    capsuleView->queue_draw();
}

void Adjuster::addAutoButton (const Glib::ustring &tooltip)
{
    if (!automatic) {
        automatic = Gtk::manage(new Gtk::CheckButton());
        automatic->set_tooltip_markup(tooltip.length() ? Glib::ustring::compose("<b>%1</b>\n\n%2", M("GENERAL_AUTO"), tooltip) : M("GENERAL_AUTO"));
        setExpandAlignProperties(automatic, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_CENTER);
        autoChange = automatic->signal_toggled().connect( sigc::mem_fun(*this, &Adjuster::autoToggled) );
        attach(*automatic, 4, 0, 1, 1);
        automatic->show();
    }
}

void Adjuster::delAutoButton ()
{
    if (automatic) {
        removeIfThere(this, automatic);
        delete automatic;
        automatic = nullptr;
    }
}

void Adjuster::throwOnButtonRelease(bool throwOnBRelease)
{

    if (throwOnBRelease) {
        if (!buttonReleaseSlider.connected()) {
            buttonReleaseSlider = slider->signal_button_release_event().connect_notify( sigc::mem_fun(*this, &Adjuster::sliderReleased) );
        }

        if (!buttonReleaseSpin.connected()) {
            buttonReleaseSpin = spin->signal_button_release_event().connect_notify( sigc::mem_fun(*this, &Adjuster::spinReleased) );    // Use the same callback hook
        }
    } else {
        if (buttonReleaseSlider.connected()) {
            buttonReleaseSlider.disconnect();
        }

        if (buttonReleaseSpin.connected()) {
            buttonReleaseSpin.disconnect();
        }
    }
}

void Adjuster::setDefault (double def)
{

    defaultVal = shapeValue(def);
    updateValueLabel();
}

void Adjuster::setDefaultEditedState (EditedState eState)
{

    defEditedState = eState;
}

void Adjuster::autoToggled ()
{

    if (adjusterListener && !blocked) {
        adjusterListener->adjusterAutoToggled(this, automatic->get_active());
    }
}

void Adjuster::sliderReleased (GdkEventButton* event)
{

    if ((event != nullptr) && (event->button == 1)) {
        sliderChange.cancel();

        notifyListener();
    }
}

void Adjuster::spinReleased (GdkEventButton* event)
{

    if (event) {
        spinChange.cancel();

        notifyListener();
    }
}

void Adjuster::resetValue (bool toInitial)
{
    const double fromFraction = resetTween.running() ? shownFraction : sliderFraction(slider->get_value());

    if (editedState != Irrelevant) {
        editedState = defEditedState;

        if (editedCheckBox) {
            editedChange.block(true);
            editedCheckBox->set_active(defEditedState == Edited);
            editedChange.block(false);
        }

    }

    afterReset = true;

    if (toInitial) {
        // resetting to the initial editing value, when the image has been loaded
        setSliderValue(addMode ? defaultVal : value2slider(defaultVal));
    } else {
        // resetting to the slider default value
        if (addMode) {
            setSliderValue(0.);
        } else {
            setSliderValue(value2slider(ctorDefaultVal));
        }
    }

    // The value is already set; the fill only glides to it.
    const double toFraction = sliderFraction(slider->get_value());
    if (std::fabs(toFraction - fromFraction) > 1e-6) {
        shownFraction = fromFraction;
        resetTween.start(*capsuleView, fromFraction, toFraction, RESET_ANIMATION_MS,
            [this](double fraction)
            {
                shownFraction = fraction;
                capsuleView->queue_draw();
            }
        );
    }
}

// Please note that it won't change the "Auto" CheckBox's state, if there
void Adjuster::resetPressed (GdkEventButton* event)
{

    if ((event != nullptr) && (event->state & GDK_CONTROL_MASK) && (event->button == 1)) {
        resetValue(true);
    } else {
        resetValue(false);
    }
}

double Adjuster::shapeValue (double a) const
{
    const double pow10 = std::pow(10.0, digits);
    const double val = std::round(a * pow10) / pow10;
    return val == -0.0 ? 0.0 : val;
}

void Adjuster::setLimits (double vmin, double vmax, double vstep, double vdefault)
{
    sliderChange.block(true);
    spinChange.block(true);

    double pow10 = vstep;
    for (digits = 0; std::fabs(pow10 - floor(pow10)) > 0.000000000001; digits++, pow10 *= 10.0);

    const double shapeVal = shapeValue(vdefault);
    spin->set_digits(digits);
    spin->set_increments(vstep, 2.0 * vstep);
    spin->set_range(vmin, vmax);
    spin->updateSize();
    spin->set_value(shapeVal);

    slider->set_digits(digits);
    slider->set_increments(vstep, 2.0 * vstep);
    slider->set_range(addMode ? vmin : value2slider(vmin), addMode ? vmax : value2slider(vmax));
    setSliderValue(addMode ? shapeVal : value2slider(shapeVal));

    sliderChange.block(false);
    spinChange.block(false);

    updateValueLabel();
    capsuleView->queue_draw();
}

void Adjuster::setAddMode(bool addM)
{
    if (addM != addMode) {
        // Switching the Adjuster to the new mode
        addMode = addM;

        if (addM) {
            // Switching to the relative mode
            double range = -vMin + vMax;

            if (range < 0.) {
                range = -range;
            }

            setLimits(-range, range, vStep, 0);
        } else {
            // Switching to the absolute mode
            setLimits(vMin, vMax, vStep, defaultVal);
        }
    }
}

void Adjuster::spinChanged()
{
    if (adjusterListener && !blocked) {
        if (!buttonReleaseSlider.connected() || afterReset) {
            if (automatic) {
                setAutoValue(false);
            }
            adjusterListener->adjusterChanged(this, spin->get_value());
        }
    }

    if (editedState == UnEdited) {
        editedState = Edited;

        if (editedCheckBox) {
            editedChange.block(true);
            editedCheckBox->set_active(true);
            editedChange.block(false);
        }
    }

    afterReset = false;
}

void Adjuster::sliderChanged ()
{
    if (adjusterListener && !blocked) {
        if (!buttonReleaseSlider.connected() || afterReset) {
            if (automatic) {
                setAutoValue(false);
            }
            adjusterListener->adjusterChanged(this, spin->get_value());
        }
    }

    if (!afterReset && editedState == UnEdited) {
        editedState = Edited;

        if (editedCheckBox) {
            editedChange.block(true);
            editedCheckBox->set_active(true);
            editedChange.block(false);
        }
    }

    afterReset = false;
}

void Adjuster::setValue (double a)
{
    spinChange.block();
    sliderChange.block(true);
    spin->set_value(shapeValue(a));
    setSliderValue(addMode ? shapeValue(a) : value2slider(shapeValue(a)));
    sliderChange.block(false);
    spinChange.unblock();
    afterReset = false;
}

void Adjuster::setAutoValue (bool a)
{
    if (automatic) {
        const bool oldVal = autoChange.block(true);
        automatic->set_active(a);
        autoChange.block(oldVal);
    }
}

bool Adjuster::notifyListener ()
{
    if (adjusterListener != nullptr && !blocked) {
        if (automatic) {
            setAutoValue(false);
        }
        adjusterListener->adjusterChanged(this, spin->get_value());
    }

    return false;
}

bool Adjuster::notifyListenerAutoToggled ()
{

    if (adjusterListener != nullptr && !blocked) {
        adjusterListener->adjusterAutoToggled(this, automatic->get_active());
    }

    return false;
}

void Adjuster::setEnabled (bool enabled)
{

    const bool autoVal = automatic && !editedCheckBox ? automatic->get_active() : true;
    const bool sensitive = enabled && autoVal;
    spin->set_sensitive(sensitive);
    slider->set_sensitive(sensitive);
    labelBox->set_sensitive(sensitive);
    valueBox->set_sensitive(sensitive);

    if (automatic) {
        automatic->set_sensitive(enabled);
    }
}

void Adjuster::setEditedState (EditedState eState)
{

    if (editedState != eState) {
        if (editedCheckBox) {
            editedChange.block(true);
            editedCheckBox->set_active(eState == Edited);
            editedChange.block(false);
        }

        editedState = eState;
    }
}

EditedState Adjuster::getEditedState ()
{

    if (editedState != Irrelevant && editedCheckBox) {
        editedState = editedCheckBox->get_active() ? Edited : UnEdited;
    }

    return editedState;
}

void Adjuster::showEditedCB ()
{

    if (!editedCheckBox) {
        // The name stays inside the capsule, the box only marks the value as edited.
        editedCheckBox = Gtk::manage(new Gtk::CheckButton());
        editedCheckBox->set_tooltip_text(adjustmentName);
        setExpandAlignProperties(editedCheckBox, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_CENTER);
        attach(*editedCheckBox, 0, 0, 1, 1);
        editedChange = editedCheckBox->signal_toggled().connect( sigc::mem_fun(*this, &Adjuster::editedToggled) );
        editedCheckBox->show();
    }
}

void Adjuster::editedToggled ()
{
    if (adjusterListener && !blocked) {
        if (automatic) {
            setAutoValue(false);
        }
        adjusterListener->adjusterChanged(this, spin->get_value());
    }
}

void Adjuster::trimValue (double &val) const
{
    val = rtengine::LIM(val, vMin, vMax);
}

void Adjuster::trimValue (int &val) const
{
    val = rtengine::LIM<int>(val, vMin, vMax);
}

void Adjuster::trimValue (float &val) const
{
    val = rtengine::LIM<float>(val, vMin, vMax);
}

double Adjuster::getSliderValue() const
{
    double val = slider->get_value();
    if (logBase) {
        if (logAnchorMiddle) {
            double mid = (vMax - vMin) / 2;
            double mmid = vMin + mid;
            if (val >= mmid) {
                double range = vMax - mmid;
                double x = (val - mmid) / range;
                val = logPivot + (std::pow(logBase, x) - 1.0) / (logBase - 1.0) * (vMax - logPivot);
            } else {
                double range = mmid - vMin;
                double x = (mmid - val) / range;
                val = logPivot - (std::pow(logBase, x) - 1.0) / (logBase - 1.0) * (logPivot - vMin);
            }
        } else {
            if (val >= logPivot) {
                double range = vMax - logPivot;
                double x = (val - logPivot) / range;
                val = logPivot + (std::pow(logBase, x) - 1.0) / (logBase - 1.0) * range;
            } else {
                double range = logPivot - vMin;
                double x = (logPivot - val) / range;
                val = logPivot - (std::pow(logBase, x) - 1.0) / (logBase - 1.0) * range;
            }
        }
    }
    return val;
}

double Adjuster::toSliderPosition(double val) const
{
    if (logBase) {
        if (logAnchorMiddle) {
            double mid = (vMax - vMin) / 2;
            if (val >= logPivot) {
                double range = vMax - logPivot;
                double x = (val - logPivot) / range;
                val = (vMin + mid) + std::log1p(x * (logBase - 1.0)) / std::log(logBase) * mid;
            } else {
                double range = logPivot - vMin;
                double x = (logPivot - val) / range;
                val = (vMin + mid) - std::log1p(x * (logBase - 1.0)) / std::log(logBase) * mid;
            }
        } else {
            if (val >= logPivot) {
                double range = vMax - logPivot;
                double x = (val - logPivot) / range;
                val = logPivot + std::log1p(x * (logBase - 1.0)) / std::log(logBase) * range;
            } else {
                double range = logPivot - vMin;
                double x = (logPivot - val) / range;
                val = logPivot - std::log1p(x * (logBase - 1.0)) / std::log(logBase) * range;
            }
        }
    }
    return val;
}

void Adjuster::setSliderValue(double val)
{
    slider->set_value(toSliderPosition(val));
}

double Adjuster::sliderFraction(double sliderPosition) const
{
    const Glib::RefPtr<const Gtk::Adjustment> adjustment = slider->get_adjustment();
    const double lower = adjustment->get_lower();
    const double upper = adjustment->get_upper();
    if (!(upper > lower)) {
        return 0.;
    }
    return rtengine::LIM01((sliderPosition - lower) / (upper - lower));
}

double Adjuster::originFraction() const
{
    if (addMode) {
        return sliderFraction(toSliderPosition(0.));
    }

    double origin;
    if (hasFillOrigin) {
        origin = fillOrigin;
    } else {
        double lower, upper;
        spin->get_range(lower, upper);
        origin = lower < 0. && upper > 0. ? 0. : lower;
    }
    return sliderFraction(toSliderPosition(value2slider(origin)));
}

double Adjuster::positionAt(double x) const
{
    const Glib::RefPtr<const Gtk::Adjustment> adjustment = slider->get_adjustment();
    const double fraction = slidertrack::fraction(x, slider->get_allocated_width(), RTScalable::scalePixelSize(SLIDER_INSET));
    return adjustment->get_lower() + fraction * (adjustment->get_upper() - adjustment->get_lower());
}

const std::string& Adjuster::fillColorName()
{
    if (!fillColorFound) {
        fillColor = toolcolors::fillColorOfAncestors(
            static_cast<Gtk::Widget*>(this),
            [](Gtk::Widget* widget) {
                std::vector<std::string> classes;
                for (const auto& name : widget->get_style_context()->list_classes()) {
                    classes.push_back(name);
                }
                return classes;
            },
            [](Gtk::Widget* widget) { return widget->get_parent(); });
        fillColorFound = true;
    }
    return fillColor;
}

bool Adjuster::drawCapsule(const Cairo::RefPtr<Cairo::Context>& cr)
{
    const double w = capsuleView->get_allocated_width();
    const double h = capsuleView->get_allocated_height();
    if (w <= 0. || h <= 0.) {
        return true;
    }

    const Glib::RefPtr<Gtk::StyleContext> style = capsuleView->get_style_context();
    const bool sensitive = slider->is_sensitive();

    if (!sensitive) {
        cr->push_group();
    }

    // The track runs through the middle of the track row; the knob centre moves between
    // inset and w - inset, and the rounded ends of the track sit under the knob at the ends.
    const double inset = RTScalable::scalePixelSize(SLIDER_INSET);
    const double thickness = RTScalable::scalePixelSize(SLIDER_TRACK_THICKNESS);
    const double cy = h - RTScalable::scalePixelSize(SLIDER_MARGIN) - RTScalable::scalePixelSize(SLIDER_TRACK_ROW) / 2.;
    const double trackStart = inset - thickness / 2.;
    const double trackEnd = w - inset + thickness / 2.;
    const double trackTop = cy - thickness / 2.;

    const double origin = originFraction();
    const double value = resetTween.running() ? shownFraction : sliderFraction(slider->get_value());
    const double originX = slidertrack::position(origin, w, inset);
    const double valueX = slidertrack::position(value, w, inset);

    if (trackEnd > trackStart) {
        capsulePath(cr, trackStart, trackTop, trackEnd - trackStart, thickness);
        if (trackTint != TrackTint::None) {
            // A color scale instead of the fill: cold or magenta, neutral at the origin, warm or green.
            const bool temperature = trackTint == TrackTint::Temperature;
            const Gdk::RGBA left = themeColor(style, temperature ? "capsule_temp_cold" : "capsule_tint_magenta", temperature ? "#2f6bd8" : "#c048c8");
            const Gdk::RGBA right = themeColor(style, temperature ? "capsule_temp_warm" : "capsule_tint_green", temperature ? "#d8b52f" : "#3fb24f");
            const Gdk::RGBA middle = themeColor(style, "slider_tint_mid", "#b9c3cf");
            const Cairo::RefPtr<Cairo::LinearGradient> gradient = Cairo::LinearGradient::create(trackStart, 0., trackEnd, 0.);
            addColorStop(gradient, 0., left, 1.);
            addColorStop(gradient, rtengine::LIM01((originX - trackStart) / (trackEnd - trackStart)), middle, 1.);
            addColorStop(gradient, 1., right, 1.);
            cr->set_source(gradient);
        } else {
            setSource(cr, themeColorOrText(style, "slider_track", 0.14));
        }
        cr->fill();

        if (trackTint == TrackTint::None) {
            // The fill from the origin to the knob; an origin at an end of the path starts at the rounded end.
            const double originEdgeX = origin <= 0. ? trackStart : origin >= 1. ? trackEnd : originX;
            const double fillStart = std::min(originEdgeX, valueX);
            const double fillEnd = std::max(originEdgeX, valueX);
            if (fillEnd > fillStart) {
                cr->save();
                capsulePath(cr, trackStart, trackTop, trackEnd - trackStart, thickness);
                cr->clip();
                Gdk::RGBA fill;
                const std::string& fillName = fillColorName();
                if (fillName.empty() || !style->lookup_color(fillName, fill)) {
                    fill = themeColorOrText(style, "slider_fill", 0.82);
                }
                setSource(cr, fill);
                cr->rectangle(fillStart, trackTop, fillEnd - fillStart, thickness);
                cr->fill();
                cr->restore();
            }
        }
    }

    if (origin > 0.02 && origin < 0.98) {
        const double tickWidth = RTScalable::scalePixelSize(SLIDER_ZERO_TICK_WIDTH);
        const double tickHeight = RTScalable::scalePixelSize(SLIDER_ZERO_TICK_HEIGHT);
        setSource(cr, themeColorOrText(style, "slider_zero", 0.28));
        cr->rectangle(originX - tickWidth / 2., cy - tickHeight / 2., tickWidth, tickHeight);
        cr->fill();
    }

    // The knob, a little larger while it is held, over a soft shadow.
    const double radius = RTScalable::scalePixelSize(SLIDER_KNOB_DIAMETER) / 2. * (dragging ? SLIDER_KNOB_PRESSED_SCALE : 1.);
    const double shadowOffset = RTScalable::scalePixelSize(1.);
    const Gdk::RGBA shadow = themeColor(style, "slider_shadow", "rgba(0,0,0,0.5)");
    setSource(cr, shadow, 0.36);
    cr->arc(valueX, cy + shadowOffset, radius + RTScalable::scalePixelSize(1.5), 0., 2. * rtengine::RT_PI);
    cr->fill();
    setSource(cr, shadow, 0.56);
    cr->arc(valueX, cy + shadowOffset, radius + RTScalable::scalePixelSize(0.75), 0., 2. * rtengine::RT_PI);
    cr->fill();

    const Gdk::RGBA knob = themeColor(style, "slider_knob", "#ffffff");
    setSource(cr, knob);
    cr->arc(valueX, cy, radius, 0., 2. * rtengine::RT_PI);
    cr->fill();

    if (slider->has_visible_focus()) {
        cr->set_line_width(RTScalable::scalePixelSize(SLIDER_FOCUS_WIDTH));
        setSource(cr, knob, 0.6);
        cr->arc(valueX, cy, radius + RTScalable::scalePixelSize(SLIDER_FOCUS_GAP), 0., 2. * rtengine::RT_PI);
        cr->stroke();
    }

    if (!sensitive) {
        cr->pop_group_to_source();
        cr->paint_with_alpha(DISABLED_OPACITY);
    }

    return true;
}

bool Adjuster::onSliderButtonPress(GdkEventButton* event)
{
    if (event->button != 1) {
        return false;
    }

    if (event->type == GDK_2BUTTON_PRESS) {
        // The first click of the pair has already been sent; the reset value follows it.
        dragging = false;
        resetValue(event->state & GDK_CONTROL_MASK);
        return true;
    }

    if (event->type != GDK_BUTTON_PRESS) {
        return true;
    }

    slider->grab_focus();
    dragging = true;
    dragMoved = false;
    capsuleView->queue_draw();
    dragFine = event->state & GDK_SHIFT_MASK;
    if (!dragFine) {
        // The capsule jumps to the point of the click at once; the listener waits for the release.
        slider->set_value(positionAt(event->x));
        sliderChange.cancel();
    }
    dragStartX = event->x;
    dragStartPosition = slider->get_value();
    return true;
}

sigc::signal<void, Gtk::Widget*, bool>& Adjuster::signalDragGesture()
{
    static sigc::signal<void, Gtk::Widget*, bool> signal;
    return signal;
}

void Adjuster::endDrag()
{
    if (dragging) {
        dragging = false;
        // The knob returns to its size.
        capsuleView->queue_draw();
    }
    endDragGesture();
}

void Adjuster::endDragGesture()
{
    if (dragGesture) {
        dragGesture = false;
        // The last value goes now, while the editor still shows drafts; the editor then
        // asks for full frames, which also covers a value that was sent before the release.
        sliderChange.flush();
        signalDragGesture().emit(this, false);
    }
}

void Adjuster::commitClick()
{
    afterReset = false;
    if (editedState == UnEdited) {
        editedState = Edited;

        if (editedCheckBox) {
            editedChange.block(true);
            editedCheckBox->set_active(true);
            editedChange.block(false);
        }
    }
    notifyListener();
}

bool Adjuster::onSliderMotion(GdkEventMotion* event)
{
    if (!dragging) {
        return false;
    }
    if (!(event->state & GDK_BUTTON1_MASK)) {
        // The release was lost (window switch, grab taken away): stop following the pointer.
        endDrag();
        return false;
    }
    dragMoved = true;
    if (!dragGesture) {
        dragGesture = true;
        signalDragGesture().emit(this, true);
    }

    // Shift moves the value ten times slower; pressing or releasing it continues from here.
    const bool fine = event->state & GDK_SHIFT_MASK;
    if (fine != dragFine) {
        dragFine = fine;
        dragStartX = event->x;
        dragStartPosition = slider->get_value();
    }

    const Glib::RefPtr<const Gtk::Adjustment> adjustment = slider->get_adjustment();
    // The pointer moves the knob by as many pixels as it moves itself.
    const double path = slidertrack::length(slider->get_allocated_width(), RTScalable::scalePixelSize(SLIDER_INSET));
    if (path > 0.) {
        const double range = adjustment->get_upper() - adjustment->get_lower();
        const double delta = (event->x - dragStartX) / path * range * (dragFine ? FINE_DRAG_FACTOR : 1.);
        slider->set_value(rtengine::LIM(dragStartPosition + delta, adjustment->get_lower(), adjustment->get_upper()));
    }
    return true;
}

bool Adjuster::onSliderButtonRelease(GdkEventButton* event)
{
    if (event->button != 1 || !dragging) {
        return false;
    }

    endDrag();
    if (!dragMoved) {
        // A click without a drag sends its value at once (waiting for a possible second click
        // cost half a second on Windows). A double click that follows resets the value; the image
        // may start on the clicked value for a moment.
        commitClick();
        return true;
    }
    // A drag: throwOnButtonRelease() also listens to the release.
    return false;
}

bool Adjuster::onSliderKeyPress(GdkEventKey* event)
{
    if (event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) {
        openValueEdit();
        return true;
    }
    return false;
}

void Adjuster::installCapsuleStyle()
{
    // Structural rules of the slider live here, so that every theme gets them; themes only
    // set the colors (@slider_*, @capsule_temp_*, @capsule_tint_*). The priority is above the
    // theme so that no theme rule draws a trough or a knob over the drawn track.
    static bool installed = false;
    const Glib::RefPtr<Gdk::Screen> screen = Gdk::Screen::get_default();
    if (installed || !screen) {
        return;
    }
    installed = true;

    const int height = RTScalable::scalePixelSize(SLIDER_TRACK_ROW);
    const Glib::ustring css = Glib::ustring::compose(
        "scale.capsule-input { margin: 0; padding: 0; min-height: %1px; }\n"
        "scale.capsule-input trough, scale.capsule-input trough highlight, scale.capsule-input slider,"
        " scale.capsule-input:disabled trough, scale.capsule-input:disabled slider, scale.capsule-input slider:hover {"
        " margin: 0; padding: 0; border: none; border-radius: 0; background-color: transparent;"
        " background-image: none; box-shadow: none; outline: none; min-width: 0; min-height: 0; }\n"
        "scale.capsule-input trough { min-height: %1px; }\n"
        "scale.capsule-input slider { min-width: 1px; min-height: %1px; }\n"
        "#AdjusterCapsuleValue { font-feature-settings: \"tnum\"; }\n"
        "#AdjusterCapsule spinbutton { margin: 0; min-height: 0; }\n"
        "#AdjusterCapsule spinbutton entry { min-height: 0; padding: 2px 4px; }\n"
        "#AdjusterCapsule spinbutton button { min-width: 0; min-height: 0; margin: 0; padding: 0; border: none;"
        " background-color: transparent; background-image: none; box-shadow: none; color: transparent;"
        " -gtk-icon-source: none; }\n",
        height);

    const Glib::RefPtr<Gtk::CssProvider> provider = Gtk::CssProvider::create();
    try {
        provider->load_from_data(css);
        Gtk::StyleContext::add_provider_for_screen(screen, provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    } catch (const Glib::Error& e) {
        printf("Adjuster: capsule style not loaded: %s\n", e.what().c_str());
    }
}

bool Adjuster::onSliderQueryTooltip(int, int, bool, const Glib::RefPtr<Gtk::Tooltip>& tooltip)
{
    // The full name when it is cut; otherwise the tooltip of the tool, if any.
    if (label->get_layout()->is_ellipsized()) {
        tooltip->set_text(label->get_text());
        return true;
    }
    return false;
}

bool Adjuster::onValuePressed(GdkEventButton* event)
{
    if (event->button != 1 || event->type != GDK_BUTTON_PRESS || !spin->is_sensitive()) {
        return false;
    }

    openValueEdit();
    return true;
}

bool Adjuster::onLabelPressed(GdkEventButton* event)
{
    if (event->button != 1) {
        return false;
    }

    if (event->type == GDK_2BUTTON_PRESS && slider->is_sensitive()) {
        // As a double click on the track: Ctrl resets to the initial value.
        resetValue(event->state & GDK_CONTROL_MASK);
    }
    return true;
}

bool Adjuster::onTextRowScroll(GdkEventScroll* event)
{
    // The rule of MyHScale: with Shift the wheel changes the value, otherwise the panel scrolls.
    if (event->state & GDK_SHIFT_MASK) {
        slider->event(reinterpret_cast<GdkEvent*>(event));
        return true;
    }
    return false;
}

void Adjuster::openValueEdit()
{
    if (editingValue || !spin->is_sensitive()) {
        return;
    }

    editingValue = true;
    spinValueBeforeEdit = spin->get_value();
    valueBox->hide();
    spin->show();
    spin->grab_focus();
    spin->select_region(0, -1);
}

bool Adjuster::onSpinKeyPress(GdkEventKey* event)
{
    if (editingValue && event->keyval == GDK_KEY_Escape) {
        // Restores the number and its text, then closes the field.
        spin->set_value(spinValueBeforeEdit);
        finishValueEdit();
        return true;
    }
    return false;
}

void Adjuster::finishValueEdit()
{
    if (!editingValue) {
        return;
    }

    editingValue = false;
    spin->update();
    spin->hide();
    valueBox->show();
    updateValueLabel();
}

void Adjuster::updateValueLabel()
{
    const Glib::ustring text = Glib::Markup::escape_text(spin->get_text());
    valueLabel->set_markup(addMode ? "<i>" + text + "</i>" : text);

    // The name never runs under the number. The room is set here and not while the number is
    // placed: a margin changed during the allocation reaches the name one layout late, with a
    // stale width (the name was cut whenever the number grew).
    int minimum;
    int natural;
    valueLabel->get_preferred_width(minimum, natural);
    const int room = natural + RTScalable::scalePixelSize(SLIDER_INSET - SLIDER_TRACK_THICKNESS / 2) + RTScalable::scalePixelSize(VALUE_GAP);
    if (labelBox->get_margin_end() != room) {
        labelBox->set_margin_end(room);
    }

    // The number is dimmed while a plain double click would change nothing: the value equals the
    // slider's own default (in the batch add mode, "no change"). defaultVal is not used: it holds
    // the value the photo was opened with, so a saved +1,00 would look untouched.
    const Glib::RefPtr<Gtk::StyleContext> style = valueLabel->get_style_context();
    if (slidertrack::differs(getValue(), addMode ? 0. : ctorDefaultVal, vStep)) {
        style->add_class("changed");
    } else {
        style->remove_class("changed");
    }
}

void Adjuster::setLogScale(double base, double pivot, bool anchorMiddle)
{
    spinChange.block(true);
    sliderChange.block(true);

    const double cur = getSliderValue();
    logBase = base;
    logPivot = pivot;
    logAnchorMiddle = anchorMiddle;
    setSliderValue(cur);

    sliderChange.block(false);
    spinChange.block(false);

    capsuleView->queue_draw();
}

bool Adjuster::getAutoValue() const
{
    return automatic ? automatic->get_active() : false;
}

void Adjuster::setAutoInconsistent(bool i)
{
    if (automatic) {
        automatic->set_inconsistent(i);
    }
}

bool Adjuster::getAutoInconsistent() const
{
    return automatic ? automatic->get_inconsistent() : true /* we have to return something */;
}

void Adjuster::setAdjusterListener (AdjusterListener* alistener)
{
    adjusterListener = alistener;
}

double Adjuster::getValue() const
{
    return shapeValue(spin->get_value());
}

int Adjuster::getIntValue() const
{
    return spin->get_value_as_int();
}

Glib::ustring Adjuster::getTextValue() const
{
    if (addMode) {
        return Glib::ustring::compose("<i>%1</i>", spin->get_text());
    } else {
        return spin->get_text();
    }
}

void Adjuster::setLabel(const Glib::ustring &lbl)
{
    label->set_label(lbl);
}

bool Adjuster::block(bool isBlocked)
{
    bool oldValue = blocked;
    blocked = isBlocked;
    return oldValue;
}

bool Adjuster::getAddMode() const
{
    return addMode;
}

void Adjuster::setDelay(unsigned int min_delay_ms, unsigned int max_delay_ms)
{
    spinChange.setDelay(min_delay_ms, max_delay_ms);
    sliderChange.setDelay(min_delay_ms, max_delay_ms);
}

void Adjuster::showIcons(bool yes)
{
    if (imageIcon1) {
        imageIcon1->set_visible(yes);
        imageIcon1->set_no_show_all(!yes);
    }
    if (imageIcon2) {
        imageIcon2->set_visible(yes);
        imageIcon2->set_no_show_all(!yes);
    }
}

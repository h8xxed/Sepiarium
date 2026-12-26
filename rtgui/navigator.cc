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
#include <iomanip>
#include "navigator.h"
#include "navigatorline.h"
#include "previewwindow.h"
#include "rtimage.h"
#include "rtscalable.h"
#include "widgets/basic/sectionheading.h"
#include "toolpanel.h"
#include "rtengine/color.h"
#include "rtengine/improcfun.h"
#include "rtengine/rt_math.h"
#include "options.h"

using namespace rtengine;

Navigator::Navigator() :
    pointer_moved_delayed_call(50, 100),
    currentRGBUnit(App::get().options().navRGBUnit),
    currentHSVUnit(App::get().options().navHSVUnit),
    fullWidth(0),
    fullHeight(0),
    hasValues(false)
{
    pointer_moved_delayed_call.setFunction(
        [this](bool validPos, const rtengine::procparams::ColorManagementParams *cmp, int x, int y, int r, int g, int b, bool isRaw)
        {
            if (!validPos) {
                setInvalid (x, y);
            } else {
                position = Glib::ustring::compose ("x: %1, y: %2", x, y);

                getRGBText (r, g, b, values[0][0], values[0][1], values[0][2], isRaw);
                if (isRaw) {
                    for (int row = 1; row < 3; ++row) {
                        for (auto& value : values[row]) {
                            value = "--";
                        }
                    }
                } else {
                    float h, s, v;
                    float LAB_a, LAB_b, LAB_l;
                    Color::rgb2hsv01(r / 255.f, g / 255.f, b / 255.f, h, s, v);
                    getHSVText (h, s, v, values[1][0], values[1][1], values[1][2]);

                    ImProcFunctions::rgb2lab(
                        static_cast<std::uint8_t>(r),
                        static_cast<std::uint8_t>(g),
                        static_cast<std::uint8_t>(b),
                        LAB_l, LAB_a, LAB_b,
                        cmp != nullptr ? *cmp : App::get().fallbackColorCmp(),
                        true);
                    LAB_l /= 327.68f;
                    LAB_a /= 327.68f;
                    LAB_b /= 327.68f;
                    getLABText (LAB_l, LAB_a, LAB_b, values[2][0], values[2][1], values[2][2]);
                }

                hasValues = true;
                updateLines ();
            }
        }
    );

    set_name("Navigator");
    Gtk::Box* mbox = Gtk::manage (new Gtk::Box(Gtk::ORIENTATION_VERTICAL));

    // Heading with the button that hides the left panel. The navigator does not fold: the presets
    // show their preview in its frame.
    SectionHeading* header = Gtk::manage (new SectionHeading("NavigatorHeader", "pe-section-navigator", M("MAIN_MSG_NAVIGATOR"), false));
    Gtk::Button* hidePanel = Gtk::manage (new Gtk::Button());
    hidePanel->set_image(*Gtk::manage (new RTImage("panel-to-left", Gtk::ICON_SIZE_BUTTON)));
    hidePanel->set_relief(Gtk::RELIEF_NONE);
    hidePanel->set_tooltip_markup(M("MAIN_TOOLTIP_HIDEHP"));
    hidePanel->signal_clicked().connect([this]() { hidePanelSignal.emit(); });
    header->packButton(*hidePanel);
    mbox->pack_start(*header, Gtk::PACK_SHRINK);

    previewWindow = Gtk::manage (new PreviewWindow ());
    mbox->pack_start (*previewWindow, Gtk::PACK_EXPAND_WIDGET, 2);

    dimension = Gtk::manage (new Gtk::Label ());
    dimension->set_name("NavigatorDimension");
    dimension->set_halign(Gtk::ALIGN_START);
    dimension->set_margin_start(RTScalable::scalePixelSize(4));
    dimension->set_ellipsize(Pango::ELLIPSIZE_END);
    mbox->pack_start (*dimension, Gtk::PACK_SHRINK, 2);

    // One line of values; a click switches RGB, HSV and Lab, a right click picks the units.
    Gtk::EventBox* valueBox = Gtk::manage (new Gtk::EventBox());
    valueLine = Gtk::manage (new Gtk::Label ());
    valueLine->set_name("NavigatorValueLine");
    valueLine->set_halign(Gtk::ALIGN_START);
    valueLine->set_margin_start(RTScalable::scalePixelSize(4));
    valueLine->set_ellipsize(Pango::ELLIPSIZE_END);
    valueBox->add(*valueLine);
    valueBox->signal_button_press_event().connect(sigc::mem_fun(*this, &Navigator::valueButtonPressed));
    mbox->pack_start (*valueBox, Gtk::PACK_SHRINK, 2);

    unitsMenu.reset(new Gtk::Menu());
    Gtk::MenuItem* rgbUnits = Gtk::manage (new Gtk::MenuItem(M("NAVIGATOR_UNITS_RGB")));
    rgbUnits->signal_activate().connect([this]() { cycleUnitsRGB(nullptr); });
    Gtk::MenuItem* hsvUnits = Gtk::manage (new Gtk::MenuItem(M("NAVIGATOR_UNITS_HSV")));
    hsvUnits->signal_activate().connect([this]() { cycleUnitsHSV(nullptr); });
    unitsMenu->append(*rgbUnits);
    unitsMenu->append(*hsvUnits);
    unitsMenu->show_all();
    unitsMenu->attach_to_widget(*valueBox);

    add (*mbox);

    setInvalid ();
    show_all ();
}

Navigator::~Navigator()
{
    pointer_moved_delayed_call.cancel();
}

void Navigator::setInvalid (int fullWidth, int fullHeight)
{
    if (fullWidth > 0 && fullHeight > 0) {
        this->fullWidth = fullWidth;
        this->fullHeight = fullHeight;
    }

    hasValues = false;
    updateLines ();
}

void Navigator::setFileName (const Glib::ustring& name)
{
    fileName = name;
    position.clear();
    updateLines ();
}

void Navigator::updateLines ()
{
    dimension->set_text (navigatorline::dimensions(fullWidth, fullHeight, fileName));

    const int mode = App::get().options().navigatorValues;
    const int m = (mode == 1 || mode == 2) ? mode : 0;

    // Without values the line keeps the mode's letters with dashes, pale, so it does not jump.
    if (hasValues) {
        valueLine->set_text (navigatorline::compose(m, values[m][0], values[m][1], values[m][2]));
        valueLine->get_style_context()->remove_class ("placeholder");
    } else {
        valueLine->set_text (navigatorline::placeholder(m));
        valueLine->get_style_context()->add_class ("placeholder");
    }

    // The tooltip keeps the last values under the pointer: the line is reached by leaving the photo.
    Glib::ustring tooltip = M("NAVIGATOR_VALUES_TOOLTIP");

    if (!position.empty()) {
        tooltip += "\n\n" + position
                   + "\n" + M("NAVIGATOR_R") + " " + values[0][0] + "   " + M("NAVIGATOR_G") + " " + values[0][1] + "   " + M("NAVIGATOR_B") + " " + values[0][2]
                   + "\n" + M("NAVIGATOR_H") + " " + values[1][0] + "   " + M("NAVIGATOR_S") + " " + values[1][1] + "   " + M("NAVIGATOR_V") + " " + values[1][2]
                   + "\n" + M("NAVIGATOR_LAB_L") + " " + values[2][0] + "   " + M("NAVIGATOR_LAB_A") + " " + values[2][1] + "   " + M("NAVIGATOR_LAB_B") + " " + values[2][2];
    }

    valueLine->get_parent()->set_tooltip_text (tooltip);
}

bool Navigator::valueButtonPressed (GdkEventButton* event)
{
    if (event->type != GDK_BUTTON_PRESS) {
        return true;
    }

    if (event->button == 1) {
        auto& options = App::get().mut_options();
        options.navigatorValues = navigatorline::nextMode(options.navigatorValues);
        updateLines ();
        return true;
    }

    if (event->button == 3) {
        unitsMenu->popup_at_pointer(reinterpret_cast<GdkEvent*>(event));
        return true;
    }

    return false;
}

void Navigator::getRGBText (int r, int g, int b, Glib::ustring &sR, Glib::ustring &sG, Glib::ustring &sB, bool isRaw)
{
    if (isRaw) {
        sR = Glib::ustring::format(std::fixed, std::setprecision(0), r);
        sG = Glib::ustring::format(std::fixed, std::setprecision(0), g);
        sB = Glib::ustring::format(std::fixed, std::setprecision(0), b);
    } else {
        switch (currentRGBUnit) {
        case (Options::NavigatorUnit::R0_1):
            sR = Glib::ustring::format(std::fixed, std::setprecision(4), r / 255.f);
            sG = Glib::ustring::format(std::fixed, std::setprecision(4), g / 255.f);
            sB = Glib::ustring::format(std::fixed, std::setprecision(4), b / 255.f);
            break;
        case (Options::NavigatorUnit::R0_255):
            sR = Glib::ustring::format(std::fixed, std::setprecision(0), r);
            sG = Glib::ustring::format(std::fixed, std::setprecision(0), g);
            sB = Glib::ustring::format(std::fixed, std::setprecision(0), b);
            break;
        case (Options::NavigatorUnit::PERCENT):
        default:
            sR = Glib::ustring::format(std::fixed, std::setprecision(1), r * 100.f / 255.f) + Glib::ustring("%");
            sG = Glib::ustring::format(std::fixed, std::setprecision(1), g * 100.f / 255.f) + Glib::ustring("%");
            sB = Glib::ustring::format(std::fixed, std::setprecision(1), b * 100.f / 255.f) + Glib::ustring("%");
        }
    }
}

void Navigator::getHSVText (float h, float s, float v, Glib::ustring &sH, Glib::ustring &sS, Glib::ustring &sV)
{
    switch (currentHSVUnit) {
    case (Options::NavigatorUnit::R0_1):
        sH = Glib::ustring::format(std::fixed, std::setprecision(4), h);
        sS = Glib::ustring::format(std::fixed, std::setprecision(4), s);
        sV = Glib::ustring::format(std::fixed, std::setprecision(4), v);
        break;
    case (Options::NavigatorUnit::R0_255):
        sH = Glib::ustring::format(std::fixed, std::setprecision(0), h * 255);
        sS = Glib::ustring::format(std::fixed, std::setprecision(0), s * 255);
        sV = Glib::ustring::format(std::fixed, std::setprecision(0), v * 255);
        break;
    case (Options::NavigatorUnit::PERCENT):
    default:
        sH = Glib::ustring::format(std::fixed, std::setprecision(1), h * 360.f) + Glib::ustring("\xc2\xb0");
        sS = Glib::ustring::format(std::fixed, std::setprecision(1), s * 100.f) + Glib::ustring("%");
        sV = Glib::ustring::format(std::fixed, std::setprecision(1), v * 100.f) + Glib::ustring("%");
    }
}

void Navigator::getLABText (float l, float a, float b, Glib::ustring &sL, Glib::ustring &sA, Glib::ustring &sB)
{
    sL = Glib::ustring::format(std::fixed, std::setprecision(1), l);
    sA = Glib::ustring::format(std::fixed, std::setprecision(1), a);
    sB = Glib::ustring::format(std::fixed, std::setprecision(1), b);
}

// if !validPos then x/y contain the full image size
void Navigator::pointerMoved (bool validPos, const rtengine::procparams::ColorManagementParams &cmp, int x, int y, int r, int g, int b, bool isRaw)
{
    pointer_moved_delayed_call(validPos, &cmp, x, y, r, g, b, isRaw);
}

// The line shows the units chosen until the pointer is over the photo again.
void Navigator::cycleUnitsRGB (GdkEventButton *event) {
    uint16_t v = (uint16_t)currentRGBUnit;
    ++v;
    if (v == (uint16_t)Options::NavigatorUnit::_COUNT) {
        v = 0;
    }
    App::get().mut_options().navRGBUnit = currentRGBUnit = (Options::NavigatorUnit)v;

    Glib::ustring unit;
    switch (currentRGBUnit) {
    case Options::NavigatorUnit::R0_1:
        unit = "[0-1]";
        break;
    case Options::NavigatorUnit::R0_255:
        unit = "[0-255]";
        break;
    case Options::NavigatorUnit::PERCENT:
    default:
        unit = "[%]";
        break;
    }
    valueLine->set_text (navigatorline::compose(0, unit, unit, unit));
    sig_cycle_rgb.emit();
}

void Navigator::cycleUnitsHSV (GdkEventButton *event) {
    uint16_t v = (uint16_t)currentHSVUnit;
    ++v;
    if (v == (uint16_t)Options::NavigatorUnit::_COUNT) {
        v = 0;
    }
    App::get().mut_options().navHSVUnit = currentHSVUnit = (Options::NavigatorUnit)v;

    switch (currentHSVUnit) {
    case Options::NavigatorUnit::R0_1:
        valueLine->set_text (navigatorline::compose(1, "[0-1]", "[0-1]", "[0-1]"));
        break;
    case Options::NavigatorUnit::R0_255:
        valueLine->set_text (navigatorline::compose(1, "[0-255]", "[0-255]", "[0-255]"));
        break;
    case Options::NavigatorUnit::PERCENT:
    default:
        valueLine->set_text (navigatorline::compose(1, "[\xc2\xb0]", "[%]", "[%]"));
        break;
    }
    sig_cycle_hsv.emit();
}

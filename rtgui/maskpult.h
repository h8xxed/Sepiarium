// SPDX-License-Identifier: GPL-3.0-or-later
// The mask sliders written onto the tools of a local adjustment spot: which
// tool and field each slider drives, when the slider is available, and how a new mask is set
// up. Templates over the spot type (fields of rtengine::procparams::LocallabParams::LocallabSpot)
// so that the logic is tested without GTK and without the engine.
#pragma once

#include <algorithm>
#include <cmath>

#include <glibmm/ustring.h>

namespace maskpult
{

enum class Slider { Exposure, Contrast, Highlights, Shadows, Whites, Blacks, Warmth, Saturation, Texture, Clarity, Dehaze, Feather };

// The spot tool a slider writes to; Spot = the spot itself (its transition).
enum class Tool { Exposure, Shadows, Vibrance, Cbdl, Contrast, Retinex, Spot };

inline Tool toolOf(Slider s)
{
    switch (s) {
        case Slider::Exposure:
            return Tool::Exposure;

        case Slider::Contrast:
        case Slider::Highlights:
        case Slider::Shadows:
        case Slider::Whites:
        case Slider::Blacks:
            return Tool::Shadows;

        case Slider::Warmth:
        case Slider::Saturation:
            return Tool::Vibrance;

        case Slider::Texture:
            return Tool::Cbdl;

        case Slider::Clarity:
            return Tool::Contrast;

        case Slider::Dehaze:
            return Tool::Retinex;

        case Slider::Feather:
        default:
            return Tool::Spot;
    }
}

// label: language key.
struct Info {
    const char* label;
    double min, max, step;
    int digits;
};

inline Info info(Slider s)
{
    switch (s) {
        case Slider::Exposure:
            return {"MASKS_SLIDER_EXPOSURE", -1.5, 1.5, 0.01, 2};

        case Slider::Contrast:
            return {"MASKS_SLIDER_CONTRAST", -100., 100., 1., 0};

        case Slider::Highlights:
            return {"MASKS_SLIDER_HIGHLIGHTS", -100., 100., 1., 0};

        case Slider::Shadows:
            return {"MASKS_SLIDER_SHADOWS", -100., 100., 1., 0};

        case Slider::Whites:
            return {"MASKS_SLIDER_WHITES", -100., 100., 1., 0};

        case Slider::Blacks:
            return {"MASKS_SLIDER_BLACKS", -100., 100., 1., 0};

        case Slider::Warmth:
            return {"MASKS_SLIDER_WARMTH", -100., 100., 1., 0};

        case Slider::Saturation:
            return {"MASKS_SLIDER_SATURATION", -100., 100., 1., 0};

        case Slider::Texture:
            return {"MASKS_SLIDER_TEXTURE", -100., 100., 1., 0};

        case Slider::Clarity:
            return {"MASKS_SLIDER_CLARITY", 0., 100., 1., 0};

        case Slider::Dehaze:
            return {"MASKS_SLIDER_DEHAZE", -100., 100., 1., 0};

        case Slider::Feather:
        default:
            return {"MASKS_SLIDER_FEATHER", 2., 100., 1., 0};
    }
}

enum class Shape { Linear, Radial, Rect, Whole, Excluding };

template<class Spot>
Shape shapeOf(const Spot& s)
{
    if (s.spotMethod == "exc") {
        return Shape::Excluding;
    }
    if (s.spotMethod == "full" || s.spotMethod == "main") {
        return Shape::Whole;
    }
    if (s.shape == "LIN") {
        return Shape::Linear;
    }
    return s.shape == "ELI" ? Shape::Radial : Shape::Rect;
}

namespace detail
{

// Band of the shadows/highlights tone equalizer for each slider (as "Basic": blacks 0,
// shadows 1, highlights 4, whites 5). Contrast drives the middle bands 2 (down) and 3 (up).
inline int band(Slider s)
{
    return s == Slider::Blacks ? 0 : s == Slider::Shadows ? 1 : s == Slider::Highlights ? 4 : 5;
}

template<class Spot>
bool toolOn(const Spot& s, Tool t)
{
    switch (t) {
        case Tool::Exposure:
            return s.expexpose;

        case Tool::Shadows:
            return s.expshadhigh;

        case Tool::Vibrance:
            return s.expvibrance;

        case Tool::Cbdl:
            return s.expcbdl;

        case Tool::Contrast:
            return s.expcontrast;

        case Tool::Retinex:
            return s.expreti;

        case Tool::Spot:
        default:
            return true;
    }
}

// Turns the tool on. When it was off: shown in the spot, scope 100 (the mask acts on everything
// inside its shape), the mode the pult uses and neutral values for the fields of that mode.
template<class Spot>
void switchOn(Spot& s, Tool t)
{
    if (toolOn(s, t)) {
        return;
    }

    switch (t) {
        case Tool::Exposure:
            s.visiexpose = s.expexpose = true;
            s.sensiex = 100;
            break;

        case Tool::Shadows:
            s.visishadhigh = s.expshadhigh = true;
            s.sensihs = 100;
            s.shMethod = "tone";
            std::fill(s.multsh, s.multsh + 6, 0);
            break;

        case Tool::Vibrance:
            s.visivibrance = s.expvibrance = true;
            s.sensiv = 100;
            break;

        case Tool::Cbdl:
            s.visicbdl = s.expcbdl = true;
            s.sensicb = 100;
            std::fill(s.mult, s.mult + 6, 1.);
            break;

        case Tool::Contrast:
            s.visicontrast = s.expcontrast = true;
            s.sensilc = 100;
            s.localcontMethod = "loc";
            break;

        case Tool::Retinex:
            s.visireti = s.expreti = true;
            s.sensih = 100;
            break;

        case Tool::Spot:
            break;
    }
}

} // namespace detail

// The tool's switch (exp*), which the engine reads; the spot itself is always on.
template<class Spot>
bool isOn(const Spot& s, Tool t)
{
    return detail::toolOn(s, t);
}

// Turns the tool off and leaves it in the spot (visi*), with its values.
template<class Spot>
void switchOff(Spot& s, Tool t)
{
    switch (t) {
        case Tool::Exposure:
            s.expexpose = false;
            break;

        case Tool::Shadows:
            s.expshadhigh = false;
            break;

        case Tool::Vibrance:
            s.expvibrance = false;
            break;

        case Tool::Cbdl:
            s.expcbdl = false;
            break;

        case Tool::Contrast:
            s.expcontrast = false;
            break;

        case Tool::Retinex:
            s.expreti = false;
            break;

        case Tool::Spot:
            break;
    }
}

// False when the pult must not touch the slider: an excluding spot; shadows/highlights turned on
// in another mode than the tone equalizer; local contrast turned on in the wavelet mode; feather
// of a linear or whole-image mask.
template<class Spot>
bool available(const Spot& s, Slider k)
{
    const Shape shape = shapeOf(s);

    if (shape == Shape::Excluding) {
        return false;
    }

    switch (toolOf(k)) {
        case Tool::Shadows:
            return !s.expshadhigh || s.shMethod == "tone";

        case Tool::Contrast:
            return !s.expcontrast || s.localcontMethod == "loc";

        case Tool::Spot:
            return shape == Shape::Radial || shape == Shape::Rect;

        default:
            return true;
    }
}

// Value of the slider; a tool that is off reads 0 whatever its fields hold.
template<class Spot>
double get(const Spot& s, Slider k)
{
    if (!detail::toolOn(s, toolOf(k))) {
        return 0.;
    }

    switch (k) {
        case Slider::Exposure:
            return s.expcomp;

        case Slider::Contrast:
            // Mean spread of the middle bands: exact for what the pult writes, close for bands
            // edited apart in the advanced settings.
            return (s.multsh[3] - s.multsh[2]) / 2.;

        case Slider::Highlights:
        case Slider::Shadows:
        case Slider::Whites:
        case Slider::Blacks:
            return s.multsh[detail::band(k)];

        case Slider::Warmth:
            return s.warm;

        case Slider::Saturation:
            // While pastel and saturated tones are linked, the vibrance panel shows the pastels.
            return s.pastsattog ? s.pastels : s.saturated;

        case Slider::Texture:
            return (s.mult[0] - 1.) * 200.;

        case Slider::Clarity:
            return s.lcamount * 100.;

        case Slider::Dehaze:
            return s.dehaz;

        case Slider::Feather:
        default:
            return s.transit;
    }
}

// Writes the slider, turning its tool on. Does nothing when the slider is not available.
template<class Spot>
void set(Spot& s, Slider k, double v)
{
    if (!available(s, k)) {
        return;
    }

    detail::switchOn(s, toolOf(k));
    const int i = static_cast<int>(std::lround(v));

    switch (k) {
        case Slider::Exposure:
            s.expcomp = v;
            break;

        case Slider::Contrast:
            s.multsh[2] = -i;
            s.multsh[3] = i;
            break;

        case Slider::Highlights:
        case Slider::Shadows:
        case Slider::Whites:
        case Slider::Blacks:
            s.multsh[detail::band(k)] = i;
            break;

        case Slider::Warmth:
            s.warm = i;
            break;

        case Slider::Saturation:
            // Linked (the default): both tones, a uniform saturation; unlinked: the saturated tones.
            if (s.pastsattog) {
                s.pastels = i;
            }
            s.saturated = i;
            break;

        case Slider::Texture:
            s.mult[0] = s.mult[1] = 1. + v / 200.;
            break;

        case Slider::Clarity:
            s.lcamount = v / 100.;
            break;

        case Slider::Dehaze:
            s.dehaz = i;
            break;

        case Slider::Feather:
            s.transit = v;
            break;
    }
}

// True when every field the pult drives in this tool is neutral (the tool changes nothing the
// pult can see). The spot itself is never "at zero".
template<class Spot>
bool toolAtZero(const Spot& s, Tool t)
{
    switch (t) {
        case Tool::Exposure:
            return s.expcomp == 0.;

        case Tool::Shadows:
            return std::all_of(s.multsh, s.multsh + 6, [](int b) { return b == 0; });

        case Tool::Vibrance:
            return s.warm == 0 && (s.pastsattog ? s.pastels : s.saturated) == 0;

        case Tool::Cbdl:
            return s.mult[0] == 1. && s.mult[1] == 1.;

        case Tool::Contrast:
            return s.lcamount == 0.;

        case Tool::Retinex:
            return s.dehaz == 0;

        case Tool::Spot:
        default:
            return false;
    }
}

// A new mask: name from namePattern ("%1" = number); linear: shape LIN with loc 3000 on all
// sides; whole image: as the spot panel's "Full image" (rectangle, loc 3000, transit 100);
// radial and rectangle keep the default size.
template<class Spot>
void prepareNew(Spot& s, Shape shape, int number, const Glib::ustring& namePattern)
{
    s.name = Glib::ustring::compose(namePattern, number);
    s.spotMethod = "norm";

    switch (shape) {
        case Shape::Linear:
            s.shape = "LIN";
            std::fill(s.loc.begin(), s.loc.end(), 3000);
            break;

        case Shape::Whole:
            s.spotMethod = "full";
            s.shape = "RECT";
            std::fill(s.loc.begin(), s.loc.end(), 3000);
            s.transit = 100.;
            break;

        case Shape::Rect:
            s.shape = "RECT";
            break;

        case Shape::Radial:
        case Shape::Excluding:
        default:
            s.shape = "ELI";
            break;
    }
}

// Centre on the preview and, for a radial or rectangular mask, a size that fits the preview: the
// formula of Locallab::write for a new spot. Linear and whole-image masks keep loc 3000.
template<class Spot>
void placeInView(Spot& s, int imW, int imH, int prX, int prY, int prW, int prH)
{
    if (imW <= 0 || imH <= 0) {
        return;
    }

    const auto lim = [](int v, int lo, int hi) {
        return std::max(lo, std::min(v, hi));
    };
    s.centerX = lim(int(int((double)prX - (double)imW / 2.) * 2000. / (double)imW), -1000, 1000);
    s.centerY = lim(int(int((double)prY - (double)imH / 2.) * 2000. / (double)imH), -1000, 1000);

    const Shape shape = shapeOf(s);
    if (shape != Shape::Radial && shape != Shape::Rect) {
        return;
    }

    const int w = int(((double)prW / 2. - 5.) * 2000. / (double)imW);
    const int h = int(((double)prH / 2. - 5.) * 2000. / (double)imH);
    s.loc.at(0) = lim(w, 2, s.loc.at(0));
    s.loc.at(1) = lim(w, 2, s.loc.at(1));
    s.loc.at(2) = lim(h, 2, s.loc.at(2));
    s.loc.at(3) = lim(h, 2, s.loc.at(3));
}

} // namespace maskpult

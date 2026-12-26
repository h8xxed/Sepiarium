// SPDX-License-Identifier: GPL-3.0-or-later
// Test of maskpult.h: the mask sliders written onto the tools of a local adjustment spot.
#include "../maskpult.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{

// Same field names as rtengine::procparams::LocallabParams::LocallabSpot, defaults as there.
struct FakeSpot {
    Glib::ustring name;
    Glib::ustring shape = "ELI";
    Glib::ustring spotMethod = "norm";
    std::vector<int> loc{150, 150, 150, 150};
    int centerX = 0;
    int centerY = 0;
    double transit = 60.;
    // Colour and light
    bool visicolor = false, expcolor = false;
    int contrast = 0;
    int sensi = 30;
    // Exposure
    bool visiexpose = false, expexpose = false;
    double expcomp = 0.;
    int sensiex = 60;
    // Shadows / highlights
    bool visishadhigh = false, expshadhigh = false;
    Glib::ustring shMethod = "micha";
    int multsh[6] = {0, 0, 0, 0, 0, 0};
    int sensihs = 30;
    // Vibrance
    bool visivibrance = false, expvibrance = false;
    int saturated = 0;
    int pastels = 0;
    bool pastsattog = true; // pastels and saturated linked
    int warm = 0;
    int sensiv = 30;
    // Retinex / dehaze
    bool visireti = false, expreti = false;
    int dehaz = 0;
    int sensih = 60;
    // Local contrast
    bool visicontrast = false, expcontrast = false;
    double lcamount = 0.;
    int sensilc = 60;
    Glib::ustring localcontMethod = "wav";
    // Contrast by detail levels
    bool visicbdl = false, expcbdl = false;
    double mult[6] = {1., 1., 1., 1., 1., 1.};
    int sensicb = 60;
};

int failures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

bool near(double a, double b)
{
    return std::fabs(a - b) < 1e-9;
}

using maskpult::Slider;
using maskpult::Shape;
using maskpult::Tool;

} // namespace

int main()
{
    {
        FakeSpot s;
        maskpult::set(s, Slider::Exposure, 0.6);
        check(s.expexpose && s.visiexpose, "exposure turns the exposure tool on");
        check(s.sensiex == 100, "exposure scope 100");
        check(near(s.expcomp, 0.6), "expcomp written");
        check(near(maskpult::get(s, Slider::Exposure), 0.6), "exposure read back");
    }
    {
        FakeSpot s;
        check(near(maskpult::get(s, Slider::Contrast), 0.), "tool off reads 0");
        s.contrast = 33; // value kept while the tool is off
        check(near(maskpult::get(s, Slider::Contrast), 0.), "tool off reads 0 whatever its value");
        s.multsh[2] = 33;
        check(near(maskpult::get(s, Slider::Contrast), 0.), "tool off reads 0 whatever its bands");
        maskpult::set(s, Slider::Contrast, 20);
        check(s.expshadhigh && s.visishadhigh && s.sensihs == 100 && s.shMethod == "tone", "contrast on the tone equalizer");
        check(!s.expcolor && s.contrast == 33, "colour and light untouched");
        check(s.multsh[2] == -20 && s.multsh[3] == 20, "contrast: band 2 down, band 3 up");
        check(near(maskpult::get(s, Slider::Contrast), 20.), "contrast read back");
        check(!maskpult::toolAtZero(s, Tool::Shadows), "tone equalizer with contrast not at zero");
        maskpult::set(s, Slider::Shadows, 30);
        check(s.multsh[1] == 30 && s.multsh[2] == -20 && s.multsh[3] == 20, "shadows keep the contrast bands");
        s.multsh[2] = -10; // bands edited apart in the advanced settings
        s.multsh[3] = 30;
        check(near(maskpult::get(s, Slider::Contrast), 20.), "contrast reads the mean spread of bands 2 and 3");
        maskpult::set(s, Slider::Shadows, 0);
        maskpult::set(s, Slider::Contrast, 0);
        check(maskpult::toolAtZero(s, Tool::Shadows), "tone equalizer at zero");
        s.shMethod = "std";
        check(!maskpult::available(s, Slider::Contrast), "contrast not available in std mode");
    }
    {
        FakeSpot s;
        s.multsh[2] = 15; // left over from an earlier use of the tool
        maskpult::set(s, Slider::Shadows, 30);
        check(s.expshadhigh && s.visishadhigh && s.sensihs == 100, "shadows turn shadows/highlights on");
        check(s.shMethod == "tone", "shadows use the tone equalizer mode");
        check(s.multsh[1] == 30, "shadows band 1");
        check(s.multsh[0] == 0 && s.multsh[2] == 0 && s.multsh[3] == 0 && s.multsh[4] == 0 && s.multsh[5] == 0, "other bands zeroed when turned on");
        maskpult::set(s, Slider::Highlights, -40);
        maskpult::set(s, Slider::Whites, 10);
        maskpult::set(s, Slider::Blacks, -5);
        check(s.multsh[4] == -40 && s.multsh[5] == 10 && s.multsh[0] == -5 && s.multsh[1] == 30, "bands 4, 5, 0 kept apart");
        check(near(maskpult::get(s, Slider::Shadows), 30.) && near(maskpult::get(s, Slider::Blacks), -5.), "bands read back");
    }
    {
        FakeSpot s;
        maskpult::set(s, Slider::Texture, -50);
        check(s.expcbdl && s.visicbdl && s.sensicb == 100, "texture turns CBDL on");
        check(near(s.mult[0], 0.75) && near(s.mult[1], 0.75), "texture -50 gives levels 0.75");
        check(near(s.mult[2], 1.) && near(s.mult[5], 1.), "other levels 1");
        check(near(maskpult::get(s, Slider::Texture), -50.), "texture read back");
    }
    {
        FakeSpot s;
        s.mult[3] = 1.7;
        maskpult::set(s, Slider::Texture, 20);
        check(near(s.mult[3], 1.), "CBDL levels reset to 1 when turned on");
    }
    {
        FakeSpot s;
        maskpult::set(s, Slider::Clarity, 40);
        check(s.expcontrast && s.visicontrast && s.sensilc == 100, "clarity turns local contrast on");
        check(near(s.lcamount, 0.4) && s.localcontMethod == "loc", "clarity amount and mode");
        check(near(maskpult::get(s, Slider::Clarity), 40.), "clarity read back");
    }
    {
        FakeSpot s;
        maskpult::set(s, Slider::Dehaze, 25);
        maskpult::set(s, Slider::Warmth, -12);
        maskpult::set(s, Slider::Saturation, 18);
        check(s.expreti && s.visireti && s.sensih == 100 && s.dehaz == 25, "dehaze on retinex");
        check(s.expvibrance && s.visivibrance && s.sensiv == 100 && s.warm == -12 && s.saturated == 18, "warmth and saturation on vibrance");
        check(!maskpult::toolAtZero(s, Tool::Vibrance), "vibrance not at zero");
        maskpult::set(s, Slider::Warmth, 0);
        check(!maskpult::toolAtZero(s, Tool::Vibrance), "vibrance with saturation not at zero");
        maskpult::set(s, Slider::Saturation, 0);
        check(maskpult::toolAtZero(s, Tool::Vibrance), "vibrance at zero");
        check(!maskpult::toolAtZero(s, Tool::Retinex), "dehaze not at zero");
    }
    {
        FakeSpot s;
        s.expshadhigh = true;
        s.shMethod = "std";
        check(!maskpult::available(s, Slider::Highlights), "shadows/highlights in std mode not available");
        maskpult::set(s, Slider::Highlights, 50);
        check(s.multsh[4] == 0 && s.shMethod == "std" && s.sensihs == 30, "unavailable slider writes nothing");
        s.shMethod = "tone";
        check(maskpult::available(s, Slider::Highlights), "tone mode available");
        s.expshadhigh = false;
        s.shMethod = "micha";
        check(maskpult::available(s, Slider::Highlights), "tool off: available, the pult switches the mode");
    }
    {
        FakeSpot s;
        s.expcontrast = true;
        s.localcontMethod = "wav";
        check(!maskpult::available(s, Slider::Clarity), "wavelet local contrast not available");
        maskpult::set(s, Slider::Clarity, 30);
        check(near(s.lcamount, 0.) && s.localcontMethod == "wav", "unavailable clarity writes nothing");
    }
    {
        FakeSpot s;
        s.spotMethod = "exc";
        const Slider all[] = {Slider::Exposure, Slider::Contrast, Slider::Highlights, Slider::Shadows, Slider::Whites, Slider::Blacks,
                              Slider::Warmth, Slider::Saturation, Slider::Texture, Slider::Clarity, Slider::Dehaze, Slider::Feather};
        bool any = false;
        for (Slider k : all) {
            any = any || maskpult::available(s, k);
        }
        check(!any, "excluding spot: nothing available");
    }
    {
        FakeSpot s;
        check(maskpult::available(s, Slider::Feather), "feather on radial");
        s.shape = "RECT";
        check(maskpult::available(s, Slider::Feather), "feather on rectangle");
        s.shape = "LIN";
        check(!maskpult::available(s, Slider::Feather), "no feather on linear");
        s.shape = "RECT";
        s.spotMethod = "full";
        check(!maskpult::available(s, Slider::Feather), "no feather on whole image");
        s.spotMethod = "norm";
        maskpult::set(s, Slider::Feather, 35);
        check(near(s.transit, 35.) && near(maskpult::get(s, Slider::Feather), 35.), "feather is transit");
    }
    {
        FakeSpot s;
        check(maskpult::shapeOf(s) == Shape::Radial, "ELI is radial");
        s.shape = "RECT";
        check(maskpult::shapeOf(s) == Shape::Rect, "RECT is rectangle");
        s.shape = "LIN";
        check(maskpult::shapeOf(s) == Shape::Linear, "LIN is linear");
        s.spotMethod = "full";
        check(maskpult::shapeOf(s) == Shape::Whole, "full is whole image");
        s.spotMethod = "main";
        check(maskpult::shapeOf(s) == Shape::Whole, "global is whole image");
        s.spotMethod = "exc";
        check(maskpult::shapeOf(s) == Shape::Excluding, "exc is excluding");
    }
    {
        check(maskpult::toolOf(Slider::Exposure) == Tool::Exposure && maskpult::toolOf(Slider::Contrast) == Tool::Shadows
              && maskpult::toolOf(Slider::Whites) == Tool::Shadows && maskpult::toolOf(Slider::Warmth) == Tool::Vibrance
              && maskpult::toolOf(Slider::Texture) == Tool::Cbdl && maskpult::toolOf(Slider::Clarity) == Tool::Contrast
              && maskpult::toolOf(Slider::Dehaze) == Tool::Retinex && maskpult::toolOf(Slider::Feather) == Tool::Spot, "toolOf");
        const maskpult::Info e = maskpult::info(Slider::Exposure);
        check(near(e.min, -1.5) && near(e.max, 1.5) && e.digits == 2, "exposure range");
        const maskpult::Info c = maskpult::info(Slider::Clarity);
        check(near(c.min, 0.) && near(c.max, 100.) && c.digits == 0, "clarity range");
        const maskpult::Info f = maskpult::info(Slider::Feather);
        check(near(f.min, 2.) && near(f.max, 100.), "feather range");
        const maskpult::Info t = maskpult::info(Slider::Texture);
        check(near(t.min, -100.) && near(t.max, 100.) && Glib::ustring(t.label) == "MASKS_SLIDER_TEXTURE", "texture range and key");
    }
    {
        FakeSpot s;
        maskpult::prepareNew(s, Shape::Linear, 3, "Mask %1");
        check(s.name == "Mask 3" && s.shape == "LIN" && s.spotMethod == "norm", "new linear");
        check(s.loc[0] == 3000 && s.loc[1] == 3000 && s.loc[2] == 3000 && s.loc[3] == 3000, "linear loc 3000");
        FakeSpot w;
        maskpult::prepareNew(w, Shape::Whole, 1, "Mask %1");
        check(w.spotMethod == "full" && w.loc[0] == 3000 && w.loc[3] == 3000, "new whole image");
        FakeSpot r;
        maskpult::prepareNew(r, Shape::Radial, 2, "Mask %1");
        check(r.name == "Mask 2" && r.shape == "ELI" && r.spotMethod == "norm" && r.loc[0] == 150, "new radial");
        FakeSpot q;
        maskpult::prepareNew(q, Shape::Rect, 4, "Mask %1");
        check(q.shape == "RECT" && q.loc[2] == 150, "new rectangle");
    }
    {
        FakeSpot s;
        maskpult::placeInView(s, 3000, 2000, 1500, 1000, 1200, 800);
        check(s.centerX == 0 && s.centerY == 0, "centre of the view");
        check(s.loc[0] == 150 && s.loc[2] == 150, "large view keeps the default size");
        FakeSpot t;
        maskpult::placeInView(t, 3000, 2000, 1800, 1200, 300, 200);
        check(t.centerX == 200 && t.centerY == 200, "off-centre view");
        check(t.loc[0] == 96 && t.loc[1] == 96 && t.loc[2] == 95 && t.loc[3] == 95, "small view shrinks the size");
        FakeSpot l;
        maskpult::prepareNew(l, Shape::Linear, 1, "Mask %1");
        maskpult::placeInView(l, 3000, 2000, 1800, 1200, 300, 200);
        check(l.centerX == 200 && l.loc[0] == 3000, "linear: centre only, loc stays 3000");
    }

    {
        FakeSpot s;
        check(!maskpult::isOn(s, Tool::Cbdl) && maskpult::isOn(s, Tool::Spot), "isOn");
        maskpult::set(s, Slider::Texture, 10);
        check(maskpult::isOn(s, Tool::Cbdl), "texture turned CBDL on");
        maskpult::switchOff(s, Tool::Cbdl);
        check(!s.expcbdl && s.visicbdl, "switchOff clears exp, keeps the tool in the spot");
        check(near(maskpult::get(s, Slider::Texture), 0.), "switched off reads 0");
        maskpult::set(s, Slider::Exposure, 0.3);
        maskpult::switchOff(s, Tool::Exposure);
        check(!s.expexpose, "switchOff exposure");
    }

    {
        FakeSpot s;
        maskpult::set(s, Slider::Saturation, 25);
        check(s.saturated == 25 && s.pastels == 25, "linked: saturation writes pastel and saturated tones");
        check(near(maskpult::get(s, Slider::Saturation), 25.), "linked: read back");
        s.saturated = 0; // the vibrance panel copies pastels into saturated while linked
        check(near(maskpult::get(s, Slider::Saturation), 25.), "linked: read from pastels");
        check(!maskpult::toolAtZero(s, Tool::Vibrance), "linked: pastels count");
        FakeSpot u;
        u.expvibrance = u.visivibrance = true;
        u.pastsattog = false;
        u.pastels = 7;
        maskpult::set(u, Slider::Saturation, 30);
        check(u.saturated == 30 && u.pastels == 7, "unlinked: only saturated tones");
        check(near(maskpult::get(u, Slider::Saturation), 30.), "unlinked: read saturated");
    }

    std::printf(failures ? "%d failures\n" : "maskpult: all OK\n", failures);
    return failures ? 1 : 0;
}

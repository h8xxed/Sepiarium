// SPDX-License-Identifier: GPL-3.0-or-later
// Test of the mask list operations (masklist.h) on fake local adjustment parameters.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../masklist.h"

namespace
{

struct FakeSpot {
    Glib::ustring name = "Spot";
    Glib::ustring spotMethod = "norm";
    Glib::ustring shape = "ELI";
    std::vector<int> loc{150, 150, 150, 150};
    double transit = 60.;
    int centerX = 0, centerY = 0;
    double gradAngle = 90.;
    int gradWidth = 300;
    bool activ = true;
    double expcomp = 0.;
};

struct FakeLocallab {
    bool enabled = false;
    int selspot = 0;
    std::vector<FakeSpot> spots;
};

int failures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

FakeLocallab three()
{
    FakeLocallab l;
    l.enabled = true;
    for (const char* n : {"A", "B", "C"}) {
        FakeSpot s;
        s.name = n;
        l.spots.push_back(s);
    }
    l.selspot = 1;
    return l;
}

}

int main()
{
    using maskpult::Shape;
    const masklist::View view {2000, 1000, 1500, 250, 400, 140}; // image 2000×1000, preview centre (1500, 250), 400×140

    {
        FakeLocallab l;
        const int i = masklist::create(l, Shape::Radial, "Mask %1", view);
        check(i == 0 && l.spots.size() == 1 && l.selspot == 0, "first mask created and selected");
        check(l.enabled, "creating a mask turns local adjustments on");
        check(l.spots[0].name == "Mask 1" && l.spots[0].shape == "ELI", "named Mask 1, radial");
        check(l.spots[0].centerX == 500 && l.spots[0].centerY == -500, "radial centred on the preview");
        check(l.spots[0].loc[0] == 150 && l.spots[0].loc[2] == 130, "radial fits the preview, not larger than the default");
    }
    {
        FakeLocallab l = three();
        l.spots[1].name = "Mask 4";
        const int i = masklist::create(l, Shape::Whole, "Mask %1", view);
        check(i == 3 && l.selspot == 3, "new mask appended and selected");
        check(l.spots[3].name == "Mask 5", "number skips a name already taken");
        check(l.spots[3].spotMethod == "full" && l.spots[3].loc[0] == 3000, "whole image");
    }
    {
        FakeLocallab l;
        masklist::create(l, Shape::Linear, "Mask %1", view);
        masklist::applyLinear(l.spots[0], {100, -200, 30., 500, true});
        check(l.spots[0].shape == "LIN" && l.spots[0].centerX == 100 && l.spots[0].centerY == -200, "drawn linear: centre of the line");
        check(std::fabs(l.spots[0].gradAngle - 30.) < 1e-9 && l.spots[0].gradWidth == 500, "drawn linear: angle and width");
        FakeLocallab k;
        masklist::create(k, Shape::Linear, "Mask %1", view);
        masklist::applyLinear(k.spots[0], {-900, 900, 90., 300, false});
        check(k.spots[0].centerX == 500 && k.spots[0].centerY == -500, "clicked linear: centre of the preview, not the click");
        check(std::fabs(k.spots[0].gradAngle - 90.) < 1e-9 && k.spots[0].gradWidth == 300, "clicked linear: default angle and width");
    }
    {
        FakeLocallab l = three();
        l.spots[0].expcomp = 0.7;
        const int i = masklist::duplicate(l, 0, "%1 copy");
        check(i == 3 && l.selspot == 3 && l.spots.size() == 4, "duplicate appended and selected");
        check(l.spots[3].name == "A copy" && std::fabs(l.spots[3].expcomp - 0.7) < 1e-9, "duplicate keeps the tools, new name");
        check(masklist::duplicate(l, 7, "%1 copy") == -1 && l.spots.size() == 4, "duplicate of a missing mask does nothing");
    }
    {
        FakeLocallab l = three();
        check(masklist::remove(l, 0) && l.spots.size() == 2 && l.selspot == 0 && l.spots[l.selspot].name == "B", "removing before the selection keeps it");
        l = three();
        check(masklist::remove(l, 1) && l.selspot == 1 && l.spots[1].name == "C", "removing the selection selects the next");
        l = three();
        l.selspot = 2;
        check(masklist::remove(l, 2) && l.selspot == 1 && l.spots[1].name == "B", "removing the last selected selects the one before");
        l = three();
        check(masklist::remove(l, 2) && l.selspot == 1, "removing after the selection keeps it");
        FakeLocallab one;
        one.spots.push_back(FakeSpot());
        check(masklist::remove(one, 0) && one.spots.empty() && one.selspot == 0, "removing the only mask");
        check(!masklist::remove(one, 0), "nothing to remove");
    }
    {
        FakeLocallab l = three();
        check(masklist::rename(l, 2, "  Sky ") && l.spots[2].name == "Sky", "rename trims spaces");
        check(!masklist::rename(l, 2, "   ") && l.spots[2].name == "Sky", "empty name refused");
        check(!masklist::rename(l, 2, "Sky"), "same name: no change");
        check(!masklist::rename(l, 5, "X"), "missing mask");
        check(l.selspot == 1, "rename keeps the selection");
    }
    {
        FakeLocallab l = three();
        check(masklist::setActive(l, 0, false) && !l.spots[0].activ, "eye turns a mask off");
        check(!masklist::setActive(l, 0, false), "already off: no change");
        check(masklist::setActive(l, 0, true) && l.spots[0].activ && l.selspot == 1, "eye turns it on, selection kept");
    }

    if (failures) {
        std::printf("%d failures\n", failures);
        return 1;
    }

    std::printf("masklist: all OK\n");
    return 0;
}

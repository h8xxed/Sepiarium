// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <set>
#include <utility>
#include <vector>

#include <gtkmm.h>

#include "maskgeometry.h"
#include "masklistcard.h"
#include "maskpult.h"
#include "toolpanel.h"
#include "widgets/basic/adjuster.h"

class Locallab;
class MyExpander;

namespace rtengine
{
namespace procparams
{
class ProcParams;
}
}

// Sliders of the selected mask (local adjustment spot). Like BasicAdjustments,
// each slider is a remote control: a change goes through the local adjustments panel (write,
// change the spot's tool, read back), so that panel keeps writing the parameters and PP3 stays
// unchanged. The mapping onto the spot's tools is maskpult.h.
class MaskAdjustments final : public ToolPanel, public AdjusterListener
{
public:
    explicit MaskAdjustments(Locallab& locallab);
    ~MaskAdjustments() override;

    // The card (a tool card without a switch), placed above the local adjustments card.
    MyExpander* getExpander() override { return card; }

    void read(const rtengine::procparams::ProcParams* pp, const ParamsEdited* pedited = nullptr) override;
    // After a change of the mask list: the whole local adjustments of the list (Locallab::write
    // only writes the selected spot, and the number of spots changed).
    void write(rtengine::procparams::ProcParams* pp, ParamsEdited* pedited = nullptr) override;
    void adjusterChanged(Adjuster* a, double newval) override;

    // The mask list over the photo (EditorPanel places it).
    MaskListCard& listCard() { return *list; }
    // The list is shown while the Masks category is open and a photo is loaded.
    void setActive(bool active);
    // Leaves the drawing of a linear mask; false when none was being drawn.
    bool cancelDraw();

private:
    struct Row {
        maskpult::Slider slider;
        Adjuster* adjuster;
        rtengine::ProcEvent event;
    };

    void resetClicked();
    void advancedClicked();
    void updateAdvanced();
    // Applies change to the selected spot of scratch through the local adjustments panel and
    // turns off the tools the pult turned on that are now at zero.
    template<class Change>
    bool changeSpot(const Change& change);
    // Applies change to the spots of scratch (true: changed), reads the local adjustments panel
    // back and raises one history event; write() then hands the whole list to the parameters.
    template<class Change>
    void changeList(const Change& change, const rtengine::ProcEvent& event, const Glib::ustring& descr);
    void createMask(maskpult::Shape shape);
    void linearDrawn(const maskgeometry::LinearDraw& d);

    Locallab& locallab;
    MyExpander* card;
    Gtk::Box* contents;
    Gtk::Button* reset;
    Gtk::Button* advanced;
    std::vector<Row> rows;
    rtengine::ProcEvent resetEvent;
    // Copy of the last read parameters: the local adjustments panel writes into it and reads it back.
    std::unique_ptr<rtengine::procparams::ProcParams> scratch;
    // Tools the pult turned on in this session (spot name, tool): only those are turned off again
    // when their sliders return to zero.
    std::set<std::pair<Glib::ustring, int>> pultTools;
    std::unique_ptr<MaskListCard> list;
    bool listPending;
    bool active;
};

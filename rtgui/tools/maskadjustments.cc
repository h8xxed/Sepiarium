// SPDX-License-Identifier: GPL-3.0-or-later
#include "maskadjustments.h"

#include <algorithm>

#include "controlspotpanel.h"
#include "eventmapper.h"
#include "guiutils.h"
#include "locallab.h"
#include "masklist.h"
#include "multilangmgr.h"
#include "options.h"
#include "rtengine/procparams.h"
#include "rtengine/rtapp.h"

using rtengine::procparams::ProcParams;
using maskpult::Slider;

namespace
{

using Spot = rtengine::procparams::LocallabParams::LocallabSpot;

struct Group {
    const char* label;
    std::vector<Slider> sliders;
};

const Group groups[] = {
    {"MASKS_GROUP_LIGHT", {Slider::Exposure, Slider::Contrast, Slider::Highlights, Slider::Shadows, Slider::Whites, Slider::Blacks}},
    {"MASKS_GROUP_COLOR", {Slider::Warmth, Slider::Saturation}},
    {"MASKS_GROUP_PRESENCE", {Slider::Texture, Slider::Clarity, Slider::Dehaze, Slider::Feather}},
};

const char* historyKey(Slider s)
{
    switch (s) {
        case Slider::Exposure:
            return "HISTORY_MSG_MASK_EXPOSURE";

        case Slider::Contrast:
            return "HISTORY_MSG_MASK_CONTRAST";

        case Slider::Highlights:
            return "HISTORY_MSG_MASK_HIGHLIGHTS";

        case Slider::Shadows:
            return "HISTORY_MSG_MASK_SHADOWS";

        case Slider::Whites:
            return "HISTORY_MSG_MASK_WHITES";

        case Slider::Blacks:
            return "HISTORY_MSG_MASK_BLACKS";

        case Slider::Warmth:
            return "HISTORY_MSG_MASK_WARMTH";

        case Slider::Saturation:
            return "HISTORY_MSG_MASK_SATURATION";

        case Slider::Texture:
            return "HISTORY_MSG_MASK_TEXTURE";

        case Slider::Clarity:
            return "HISTORY_MSG_MASK_CLARITY";

        case Slider::Dehaze:
            return "HISTORY_MSG_MASK_DEHAZE";

        case Slider::Feather:
        default:
            return "HISTORY_MSG_MASK_FEATHER";
    }
}

Spot* selectedSpot(ProcParams& pp)
{
    auto& spots = pp.locallab.spots;
    const int sel = pp.locallab.selspot;
    return sel >= 0 && sel < (int)spots.size() ? &spots[sel] : nullptr;
}

const Spot* selectedSpot(const ProcParams& pp)
{
    return selectedSpot(const_cast<ProcParams&>(pp));
}

}

MaskAdjustments::MaskAdjustments(Locallab& locallab)
    : ToolPanel("maskadjustments"),
      locallab(locallab),
      card(Gtk::manage(new MyExpander(false, M("MASKS_NONE")))),
      contents(Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL))),
      reset(Gtk::manage(new Gtk::Button(M("MASKS_RESET")))),
      advanced(Gtk::manage(new Gtk::Button(M("MASKS_ADVANCED")))),
      scratch(new ProcParams()),
      list(new MaskListCard()),
      listPending(false),
      active(false)
{
    auto* const mapper = ProcEventMapper::getInstance();
    resetEvent = mapper->newEvent(AUTOEXP, "HISTORY_MSG_MASK_RESET");

    reset->set_name("MaskResetButton");
    reset->set_relief(Gtk::RELIEF_NONE);
    reset->set_halign(Gtk::ALIGN_END);
    reset->signal_clicked().connect(sigc::mem_fun(*this, &MaskAdjustments::resetClicked));
    contents->pack_start(*reset, Gtk::PACK_SHRINK);

    for (const Group& group : groups) {
        auto* const heading = Gtk::manage(new Gtk::Label(M(group.label)));
        heading->set_name("BasicGroupLabel");
        heading->set_halign(Gtk::ALIGN_START);
        contents->pack_start(*heading, Gtk::PACK_SHRINK);

        for (Slider s : group.sliders) {
            const maskpult::Info info = maskpult::info(s);
            const double def = s == Slider::Feather ? 60. : 0.;
            auto* const adjuster = Gtk::manage(new Adjuster(M(info.label), info.min, info.max, info.step, def));
            adjuster->setAdjusterListener(this);
            contents->pack_start(*adjuster, Gtk::PACK_SHRINK);
            rows.push_back({s, adjuster, mapper->newEvent(AUTOEXP, historyKey(s))});
        }
    }

    advanced->set_name("MaskAdvancedButton");
    advanced->set_relief(Gtk::RELIEF_NONE);
    advanced->set_halign(Gtk::ALIGN_START);
    advanced->signal_clicked().connect(sigc::mem_fun(*this, &MaskAdjustments::advancedClicked));
    contents->pack_start(*advanced, Gtk::PACK_SHRINK);

    card->add(*contents, false);
    card->set_expanded(true);
    card->show_all();
    updateAdvanced();

    // The mask list over the photo.
    ControlSpotPanel* const spots = locallab.getControlSpotPanel();
    list->onCreate = [this](maskpult::Shape shape) {
        createMask(shape);
    };
    list->onSelect = [spots](int i) {
        spots->selectSpot(i);
    };
    list->onRename = [this](int i, const Glib::ustring& name) {
        changeList([i, name](rtengine::procparams::LocallabParams& l) {
            return masklist::rename(l, i, name);
        }, rtengine::EvLocallabSpotName, name);
    };
    list->onActive = [this](int i, bool on) {
        const auto& spotsNow = scratch->locallab.spots;
        const Glib::ustring name = i >= 0 && i < (int)spotsNow.size() ? spotsNow[i].name : Glib::ustring();
        changeList([i, on](rtengine::procparams::LocallabParams& l) {
            return masklist::setActive(l, i, on);
        }, rtengine::Evlocallabactiv, M(on ? "GENERAL_ENABLED" : "GENERAL_DISABLED") + " (" + name + ")");
    };
    list->onDuplicate = [this](int i) {
        const auto& spotsNow = scratch->locallab.spots;
        const Glib::ustring name = i >= 0 && i < (int)spotsNow.size() ? spotsNow[i].name : Glib::ustring();
        changeList([i](rtengine::procparams::LocallabParams& l) {
            return masklist::duplicate(l, i, M("MASKS_COPY_PATTERN")) >= 0;
        }, rtengine::EvLocallabSpotCreated, M("TP_LOCALLAB_EV_DUPL") + " " + name);
    };
    list->onRemove = [this](int i) {
        const auto& spotsNow = scratch->locallab.spots;
        const Glib::ustring name = i >= 0 && i < (int)spotsNow.size() ? spotsNow[i].name : Glib::ustring();
        changeList([i](rtengine::procparams::LocallabParams& l) {
            return masklist::remove(l, i);
        }, rtengine::EvLocallabSpotDeleted, name);
    };
    list->onOverlay = [spots](bool shown) {
        App::get().mut_options().masksShowOverlay = shown;
        spots->setOverlayVisible(shown);
    };
    list->onCancelDraw = [this]() {
        cancelDraw();
    };
    list->setOverlayShown(App::get().options().masksShowOverlay);
    spots->setOverlayVisible(App::get().options().masksShowOverlay);
}

MaskAdjustments::~MaskAdjustments() = default;

void MaskAdjustments::read(const ProcParams* pp, const ParamsEdited*)
{
    *scratch = *pp;
    listPending = false;
    const Spot* const spot = selectedSpot(*pp);

    std::vector<MaskListCard::Row> rowsNow;

    for (const Spot& s : pp->locallab.spots) {
        rowsNow.push_back({s.name, maskpult::shapeOf(s), s.activ});
    }

    list->setRows(rowsNow, spot ? pp->locallab.selspot : -1);

    card->setLabel(spot ? Glib::ustring::compose(M("MASKS_TITLE"), spot->name) : M("MASKS_NONE"));
    reset->set_sensitive(spot && maskpult::shapeOf(*spot) != maskpult::Shape::Excluding);

    for (const Row& row : rows) {
        const bool available = spot && maskpult::available(*spot, row.slider);

        if (row.slider == Slider::Feather) {
            // Only radial and rectangular masks have a feather.
            row.adjuster->set_visible(available);
        }

        row.adjuster->setValue(spot ? maskpult::get(*spot, row.slider) : 0.);
        row.adjuster->set_sensitive(available);
        row.adjuster->set_tooltip_text(spot && !available ? M("MASKS_SLIDER_LOCKED") : Glib::ustring());
    }
}

template<class Change>
bool MaskAdjustments::changeSpot(const Change& change)
{
    // Round-trip through the local adjustments panel so that its widgets stay the single
    // source of truth for the spots.
    locallab.write(scratch.get());
    Spot* const spot = selectedSpot(*scratch);

    if (!spot) {
        return false;
    }

    change(*spot);

    // Tools the pult turned on, back at zero, are turned off again.
    for (int t = 0; t <= static_cast<int>(maskpult::Tool::Retinex); ++t) {
        const auto tool = static_cast<maskpult::Tool>(t);
        const auto key = std::make_pair(spot->name, t);

        if (pultTools.count(key) && maskpult::isOn(*spot, tool) && maskpult::toolAtZero(*spot, tool)) {
            maskpult::switchOff(*spot, tool);
            pultTools.erase(key);
        }
    }

    // A mask works only while local adjustments are on.
    scratch->locallab.enabled = true;
    locallab.read(scratch.get());
    return true;
}

void MaskAdjustments::write(ProcParams* pp, ParamsEdited*)
{
    // Runs after Locallab::write (toolPanels order), which wrote the panel's selected spot
    // into the old list.
    if (listPending) {
        pp->locallab = scratch->locallab;
        listPending = false;
    }
}

template<class Change>
void MaskAdjustments::changeList(const Change& change, const rtengine::ProcEvent& event, const Glib::ustring& descr)
{
    locallab.write(scratch.get());

    if (!change(scratch->locallab)) {
        return;
    }

    locallab.read(scratch.get());

    if (!scratch->locallab.spots.empty()) {
        locallab.setDefaults(scratch.get(), nullptr);
    }

    listPending = true;

    if (listener) {
        listener->panelChanged(event, descr);
    }
}

void MaskAdjustments::createMask(maskpult::Shape shape)
{
    if (shape == maskpult::Shape::Linear) {
        ControlSpotPanel* const spots = locallab.getControlSpotPanel();
        list->setDrawing(true);
        spots->beginLinearDraw([this](const maskgeometry::LinearDraw& d) {
            linearDrawn(d);
        });
        return;
    }

    masklist::View view {0, 0, 0, 0, 0, 0};
    EditDataProvider* const provider = locallab.getControlSpotPanel()->getEditProvider();

    if (provider) {
        provider->getImageSize(view.imW, view.imH);
        provider->getPreviewCenterPos(view.prX, view.prY);
        provider->getPreviewSize(view.prW, view.prH);
    }

    changeList([shape, view](rtengine::procparams::LocallabParams& l) {
        masklist::create(l, shape, M("MASKS_NAME_PATTERN"), view);
        return true;
    }, rtengine::EvLocallabSpotCreated, M(shape == maskpult::Shape::Whole ? "MASKS_CREATE_WHOLE" : "MASKS_CREATE_RADIAL"));
}

void MaskAdjustments::linearDrawn(const maskgeometry::LinearDraw& d)
{
    list->setDrawing(false);
    masklist::View view {0, 0, 0, 0, 0, 0};
    EditDataProvider* const provider = locallab.getControlSpotPanel()->getEditProvider();

    if (provider) {
        provider->getImageSize(view.imW, view.imH);
        provider->getPreviewCenterPos(view.prX, view.prY);
        provider->getPreviewSize(view.prW, view.prH);
    }

    changeList([view, d](rtengine::procparams::LocallabParams& l) {
        const int i = masklist::create(l, maskpult::Shape::Linear, M("MASKS_NAME_PATTERN"), view);
        masklist::applyLinear(l.spots[i], d);
        return true;
    }, rtengine::EvLocallabSpotCreated, M("MASKS_CREATE_LINEAR"));
}

void MaskAdjustments::setActive(bool on)
{
    active = on;
    list->set_visible(on);

    if (!on) {
        cancelDraw();
    }
}

bool MaskAdjustments::cancelDraw()
{
    ControlSpotPanel* const spots = locallab.getControlSpotPanel();
    const bool drawing = spots->isDrawingLinear();
    spots->cancelLinearDraw();
    list->setDrawing(false);
    return drawing;
}

void MaskAdjustments::adjusterChanged(Adjuster* a, double)
{
    const auto row = std::find_if(rows.begin(), rows.end(), [a](const Row& r) { return r.adjuster == a; });

    if (row == rows.end()) {
        return;
    }

    const Slider slider = row->slider;
    const double value = a->getValue();
    const bool changed = changeSpot([this, slider, value](Spot& spot) {
        const maskpult::Tool tool = maskpult::toolOf(slider);

        if (maskpult::available(spot, slider) && !maskpult::isOn(spot, tool)) {
            pultTools.insert(std::make_pair(spot.name, static_cast<int>(tool)));
        }

        maskpult::set(spot, slider, value);
    });

    if (changed && listener) {
        listener->panelChanged(row->event, a->getTextValue());
    }
}

void MaskAdjustments::resetClicked()
{
    // Only the pult's sliders: tools that are off stay off, other settings stay.
    const bool changed = changeSpot([](Spot& spot) {
        for (const Group& group : groups) {
            for (Slider s : group.sliders) {
                if (s != Slider::Feather && maskpult::available(spot, s) && maskpult::isOn(spot, maskpult::toolOf(s))) {
                    maskpult::set(spot, s, 0.);
                }
            }
        }
    });

    if (changed && listener) {
        listener->panelChanged(resetEvent, M("MASKS_RESET"));
    }
}

void MaskAdjustments::advancedClicked()
{
    Options& options = App::get().mut_options();
    options.masksAdvancedOpen = !options.masksAdvancedOpen;
    updateAdvanced();
}

void MaskAdjustments::updateAdvanced()
{
    const bool open = App::get().options().masksAdvancedOpen;
    advanced->set_label(M(open ? "MASKS_ADVANCED_HIDE" : "MASKS_ADVANCED"));

    // The card, not the widget: Locallab is also a Gtk::Box.
    FoldableToolPanel& panel = locallab;
    if (open) {
        panel.show();
    } else {
        panel.hide();
    }
}

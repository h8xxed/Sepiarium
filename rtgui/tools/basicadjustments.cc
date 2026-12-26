// SPDX-License-Identifier: GPL-3.0-or-later
#include "basicadjustments.h"

#include <algorithm>

#include "eventmapper.h"
#include "multilangmgr.h"
#include "rtengine/procparams.h"

using rtengine::procparams::ProcParams;

namespace
{

// Panel order of the tone equalizer bands that have a Basic slider.
constexpr int highlightsBand = 3;
constexpr int shadowsBand = 1;
constexpr int whitesBand = 4;
constexpr int blacksBand = 0;

}

BasicAdjustments::BasicAdjustments(
    const Glib::RefPtr<Gtk::SizeGroup>& labels,
    ToolPanel& toneEqualizer,
    ToolPanel& sharpenMicro,
    ToolPanel& localContrast,
    ToolPanel& dehaze,
    ToolPanel& vibrance)
    : tone(Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL))),
      presence(Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL))),
      scratch(new ProcParams())
{
    auto* const mapper = ProcEventMapper::getInstance();

    const auto add = [&](Gtk::Box& box, const char* label, const char* tooltip, double min, double max,
                         ToolPanel& tool, int action, const Getter& get, const Setter& set) {
        auto* const adjuster = Gtk::manage(new Adjuster(M(label), min, max, 1, 0, nullptr, nullptr, nullptr, nullptr, labels));
        adjuster->set_tooltip_text(M(tooltip));
        adjuster->setAdjusterListener(this);
        box.pack_start(*adjuster);
        rows.push_back({adjuster, &tool, mapper->newEvent(action, label), get, set});
    };

    // A tone equalizer band. Switching the equalizer on from here starts from neutral bands,
    // because the sliders showed zero while it was off.
    const auto band = [&](const char* label, int index) {
        add(*tone, label, "EDITOR_BASIC_TONE_TOOLTIP", -100, 100, toneEqualizer, AUTOEXP,
            [index](const ProcParams& pp) {
                return pp.toneEqualizer.enabled ? pp.toneEqualizer.bands[index] : 0.;
            },
            [index](ProcParams& pp, double value) {
                auto& params = pp.toneEqualizer;
                if (!params.enabled) {
                    params.bands.fill(0);
                }
                params.bands[index] = value;
                params.enabled = std::any_of(params.bands.begin(), params.bands.end(), [](int v) { return v != 0; });
            });
    };
    band("EDITOR_BASIC_HIGHLIGHTS", highlightsBand);
    band("EDITOR_BASIC_SHADOWS", shadowsBand);
    band("EDITOR_BASIC_WHITES", whitesBand);
    band("EDITOR_BASIC_BLACKS", blacksBand);

    auto* const heading = Gtk::manage(new Gtk::Label(M("EDITOR_BASIC_PRESENCE")));
    heading->set_name("BasicGroupLabel");
    heading->set_halign(Gtk::ALIGN_START);
    presence->pack_start(*heading, Gtk::PACK_SHRINK);

    add(*presence, "EDITOR_BASIC_TEXTURE", "EDITOR_BASIC_TEXTURE_TOOLTIP", 0, 100, sharpenMicro, SHARPENING,
        [](const ProcParams& pp) { return pp.sharpenMicro.enabled ? pp.sharpenMicro.amount : 0.; },
        [](ProcParams& pp, double value) {
            pp.sharpenMicro.amount = value;
            pp.sharpenMicro.enabled = value > 0;
        });
    add(*presence, "EDITOR_BASIC_CLARITY", "EDITOR_BASIC_CLARITY_TOOLTIP", 0, 100, localContrast, LUMINANCECURVE,
        [](const ProcParams& pp) { return pp.localContrast.enabled ? pp.localContrast.amount * 100. : 0.; },
        [](ProcParams& pp, double value) {
            pp.localContrast.amount = value / 100.;
            pp.localContrast.enabled = value > 0;
        });
    add(*presence, "EDITOR_BASIC_DEHAZE", "EDITOR_BASIC_DEHAZE_TOOLTIP", 0, 100, dehaze, HDR,
        [](const ProcParams& pp) { return pp.dehaze.enabled ? pp.dehaze.strength : 0.; },
        [](ProcParams& pp, double value) {
            pp.dehaze.strength = value;
            pp.dehaze.enabled = value > 0;
        });
    add(*presence, "EDITOR_BASIC_VIBRANCE", "EDITOR_BASIC_VIBRANCE_TOOLTIP", -100, 100, vibrance, AUTOEXP,
        [](const ProcParams& pp) { return pp.vibrance.enabled ? pp.vibrance.pastels : 0.; },
        [](ProcParams& pp, double value) {
            pp.vibrance.pastels = value;
            pp.vibrance.saturated = value;
            pp.vibrance.pastsattog = true;
            pp.vibrance.enabled = value != 0;
        });

    tone->show_all();
    presence->show_all();
}

BasicAdjustments::~BasicAdjustments() = default;

void BasicAdjustments::read(const ProcParams* pp, const ParamsEdited*)
{
    for (const auto& row : rows) {
        row.adjuster->setValue(row.get(*pp));
    }
}

void BasicAdjustments::adjusterChanged(Adjuster* a, double newval)
{
    const auto row = std::find_if(rows.begin(), rows.end(), [a](const Row& r) { return r.adjuster == a; });
    if (row == rows.end()) {
        return;
    }

    // Round-trip through the owning tool so that its widgets, its enabled switch and the
    // parameters it writes stay the single source of truth.
    row->tool->write(scratch.get());
    row->set(*scratch, a->getValue());
    row->tool->read(scratch.get());

    if (listener) {
        listener->panelChanged(row->event, a->getTextValue());
    }
}

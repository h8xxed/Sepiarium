// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <gtkmm.h>

#include "toolpanel.h"
#include "widgets/basic/adjuster.h"

namespace rtengine
{
namespace procparams
{
class ProcParams;
}
}

// Sliders of the Basic section (Highlights … Vibrance). Each slider is a
// remote control for a parameter that another tool owns: a change is applied to that tool's
// widgets, so the tool keeps writing its own parameters and PP3 stays unchanged. A slider at
// zero means that the controlled effect is off.
class BasicAdjustments final : public ToolPanel, public AdjusterListener
{
public:
    BasicAdjustments(
        const Glib::RefPtr<Gtk::SizeGroup>& labels,
        ToolPanel& toneEqualizer,
        ToolPanel& sharpenMicro,
        ToolPanel& localContrast,
        ToolPanel& dehaze,
        ToolPanel& vibrance);
    ~BasicAdjustments() override;

    // Highlights, Shadows, Whites, Blacks (placed after Contrast).
    Gtk::Box& getToneRows() const { return *tone; }
    // Presence heading, Texture, Clarity, Dehaze, Vibrance (placed before Saturation).
    Gtk::Box& getPresenceRows() const { return *presence; }

    void read(const rtengine::procparams::ProcParams* pp, const ParamsEdited* pedited = nullptr) override;
    void adjusterChanged(Adjuster* a, double newval) override;

private:
    using Getter = std::function<double(const rtengine::procparams::ProcParams&)>;
    using Setter = std::function<void(rtengine::procparams::ProcParams&, double)>;

    struct Row {
        Adjuster* adjuster;
        ToolPanel* tool;
        rtengine::ProcEvent event;
        Getter get;
        Setter set;
    };

    Gtk::Box* tone;
    Gtk::Box* presence;
    std::vector<Row> rows;
    // Holds the controlled tool's values while one of them is changed.
    std::unique_ptr<rtengine::procparams::ProcParams> scratch;
};

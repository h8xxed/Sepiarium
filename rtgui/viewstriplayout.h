// SPDX-License-Identifier: GPL-3.0-or-later
// Where the controls of the old rows above and below the photo in Develop live now:
// the folding view strip (in groups), the zoom capsule, a keyboard shortcut or the progress pill.
// No GTK here, so it is tested on its own (Scripts/test-viewstriplayout.sh).
#pragma once

#include <vector>

namespace viewstriplayout
{

enum class Control {
    HideLeft, HideRight, HideBoth, Filmstrip,
    PreviewModes, Info, ZoomFitCrop, NewDetailWindow, ClipIndicators,
    MonitorProfile, HistogramProfile,
    Orientation,
    NavPrev, NavSync, NavNext, ExternalEditor,
    ZoomAndCompare, Export, Queue, Status,
    FilmstripPlace // newer than the old rows: above or below the photo
};

enum class Place { Strip, Capsule, Shortcut, Pill };

struct Group {
    const char* titleKey; // language key of the group's caption
    std::vector<Control> controls;
};

inline std::vector<Control> allLegacyControls()
{
    return {
        Control::HideLeft, Control::HideRight, Control::HideBoth, Control::Filmstrip,
        Control::PreviewModes, Control::Info, Control::ZoomFitCrop, Control::NewDetailWindow, Control::ClipIndicators,
        Control::MonitorProfile, Control::HistogramProfile,
        Control::Orientation,
        Control::NavPrev, Control::NavSync, Control::NavNext, Control::ExternalEditor,
        Control::ZoomAndCompare, Control::Export, Control::Queue, Control::Status
    };
}

inline Place placeOf(Control c)
{
    switch (c) {
        case Control::ZoomAndCompare:
            return Place::Capsule;

        case Control::Export:
        case Control::Queue:
            return Place::Shortcut;

        case Control::Status:
            return Place::Pill;

        default:
            return Place::Strip;
    }
}

// The strip's groups in order. The filmstrip buttons and the browse arrows exist only with a catalog;
// a group left without controls is not returned.
inline std::vector<Group> groups(bool hasCatalog)
{
    std::vector<Group> all = {
        {"EDITOR_VIEWSTRIP_PANELS", {Control::HideLeft, Control::HideRight, Control::HideBoth}},
        {"EDITOR_VIEWSTRIP_VIEW", {Control::PreviewModes, Control::Info, Control::ZoomFitCrop, Control::NewDetailWindow, Control::ClipIndicators}},
        {"EDITOR_VIEWSTRIP_COLOR", {Control::MonitorProfile, Control::HistogramProfile}},
        {"EDITOR_VIEWSTRIP_ORIENT", {Control::Orientation}},
        {"EDITOR_VIEWSTRIP_BROWSE", {}}
    };
    if (hasCatalog) {
        all[0].controls.push_back(Control::Filmstrip);
        all[0].controls.push_back(Control::FilmstripPlace);
        all[4].controls = {Control::NavPrev, Control::NavSync, Control::NavNext};
    }
    all[4].controls.push_back(Control::ExternalEditor);

    std::vector<Group> result;
    for (auto& g : all) {
        if (!g.controls.empty()) {
            result.push_back(g);
        }
    }
    return result;
}

struct ClipState {
    bool highlights;
    bool shadows;
};

// The J key: both clipping indicators on when neither is on, otherwise both off.
inline ClipState toggleBoth(ClipState s)
{
    const bool on = !(s.highlights || s.shadows);
    return {on, on};
}

}

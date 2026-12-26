// SPDX-License-Identifier: GPL-3.0-or-later
#include "settingsclipboard.h"

#include <set>
#include <string>
#include <vector>

#include <gtkmm/button.h>
#include <gtkmm/window.h>

#include "clipboard.h"
#include "copysettings.h"
#include "multilangmgr.h"
#include "options.h"
#include "paramsedited.h"
#include "windows/partialpastedlg.h"
#include "rtengine/procparams.h"

using rtengine::procparams::PartialProfile;
using rtengine::procparams::ProcParams;

namespace settingsclipboard
{

bool copyChosen(Gtk::Window* parent, const ProcParams& source)
{
    auto& options = App::get().mut_options();

    PartialPasteDlg dialog(M("COPYSETTINGS_TITLE"), parent);
    dialog.updateSpotWidget(&source);

    std::vector<std::string> lastOff;
    for (const auto& name : options.copySettingsOff) {
        lastOff.push_back(name);
    }
    const std::set<std::string> off = copysettings::uncheckedOnOpen(options.copySettingsSet, lastOff);
    dialog.setUnchecked(off);
    dialog.setMasksChecked(off.count(copysettings::MASKS) == 0);
    dialog.addCheckAllButtons();
    if (auto* ok = dialog.get_widget_for_response(Gtk::RESPONSE_OK)) {
        static_cast<Gtk::Button*>(ok)->set_label(M("COPYSETTINGS_COPY"));
    }

    if (dialog.run() != Gtk::RESPONSE_OK) {
        return false;
    }
    dialog.hide();

    // The checked groups of source over default values; only they are marked edited, and never General
    // (rank, colour label, trash): applyPaste leaves it out.
    PartialProfile chosen(true);
    dialog.applyPaste(chosen.pparams, chosen.pedited, &source, nullptr);
    clipboard.setPartialProfile(chosen);
    chosen.deleteInstance();

    std::set<std::string> nowOff = dialog.unchecked();
    if (!dialog.masksChecked()) {
        nowOff.insert(copysettings::MASKS);
    }
    options.copySettingsOff.clear();
    for (const auto& name : nowOff) {
        options.copySettingsOff.push_back(name);
    }
    options.copySettingsSet = true;
    return true;
}

void copyAll(const ProcParams& source)
{
    clipboard.setProcParams(source);
}

bool filled()
{
    return clipboard.hasProcParams();
}

bool forEditor(PartialProfile& target)
{
    if (!clipboard.hasProcParams() || !target.pparams || !target.pedited) {
        return false;
    }
    const PartialProfile& copied = clipboard.getPartialProfile();
    *target.pparams = *copied.pparams;
    if (copied.pedited) {
        *target.pedited = *copied.pedited;
    } else {
        // Everything was copied: every value counts, every spot of the copy included.
        target.pedited->set(true);
        target.pedited->locallab.spots.clear();
        target.pedited->locallab.spots.resize(target.pparams->locallab.spots.size(),
                                              LocallabParamsEdited::LocallabSpotEdited(true));
    }
    target.clearGeneral();
    return true;
}

Glib::ustring copiedText(bool everything)
{
    return M(everything ? "COPYSETTINGS_TOAST_ALL" : "COPYSETTINGS_TOAST_CHOSEN");
}

}

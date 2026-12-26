// SPDX-License-Identifier: GPL-3.0-or-later
// The clipboard side of "Copy Settings" (the rules are in copysettings.h): the copy dialog with the
// setting groups, copying everything, and the clipboard as a partial profile for the photo of the editor.
// The photo grid, the filmstrip and the photo in Develop share it.
#pragma once

#include <glibmm/ustring.h>

namespace Gtk
{
class Window;
}

namespace rtengine
{
namespace procparams
{
class ProcParams;
class PartialProfile;
}
}

namespace settingsclipboard
{

// "Copy Settings…": the groups of the partial paste dialog with "Check All" and "Check None", the
// last choice checked. On "Copy" the clipboard holds the checked groups of source and the choice is kept
// in the options. False when the dialog was cancelled.
bool copyChosen(Gtk::Window* parent, const rtengine::procparams::ProcParams& source);

// "Copy All Settings": everything, as RawTherapee's own copy.
void copyAll(const rtengine::procparams::ProcParams& source);

// Something was copied.
bool filled();

// The clipboard for the photo of the editor: what was copied, never rank, colour label or trash.
// target must have its own instance (PartialProfile(true)); false when nothing was copied.
bool forEditor(rtengine::procparams::PartialProfile& target);

// The toast after a copy: everything, or how many groups were taken.
Glib::ustring copiedText(bool everything);

}

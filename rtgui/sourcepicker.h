// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>

#include <gtkmm.h>

#include "importdialog.h"

// Where photos are added from: the menu of «Add photos» and «Change…» and the two system dialogs behind it.
// A Windows dialog picks either files or folders, never both, hence the menu.
namespace sourcepicker
{

// «Choose photos…» and «Choose folder…». Each call shows the menu at the widget; the menu stays the caller's.
void fillMenu(Gtk::Menu& menu, const std::function<void()>& photos, const std::function<void()>& folder);
void popupMenu(Gtk::Menu& menu, Gtk::Widget& at);

// Several photos at once, the photo extensions only. False when cancelled; otherwise request.files holds the
// photos (empty when none of the chosen files is a photo) and request.otherFiles the rest.
bool choosePhotos(Gtk::Window& parent, const Glib::ustring& startFolder, ImportDialog::Request& request);

// A folder; empty when cancelled.
Glib::ustring chooseFolder(Gtk::Window& parent, const Glib::ustring& startFolder);

}

// SPDX-License-Identifier: GPL-3.0-or-later
// Where exported images go: a path template or a fixed folder. Shared by the queue tab and the export dialog;
// both read and write the same options (savePathTemplate, saveUsePathTemplate, savePathFolder).
#pragma once

#include <gtkmm.h>

class MyFileChooserButton;

class SaveDestinationPanel : public Gtk::Box
{
public:
    SaveDestinationPanel();

    // Shows the options' values; emits nothing.
    void loadFromOptions();
    // Writes the template and the template/folder choice back. The folder is written only when the user
    // picked one since the last store or load, so a folder set elsewhere meanwhile is not overwritten.
    void storeToOptions() const;

    // The template, the template/folder choice or the folder was changed by the user.
    sigc::signal<void> signalChanged();

    // The "?" next to the template; what it shows is up to the owner.
    Gtk::ToggleButton* helpButton();

private:
    void onChanged();
    void onFolderPicked();

    Gtk::RadioButton* useTemplate;
    Gtk::Entry* templateEntry;
    Gtk::ToggleButton* templateHelp;
    Gtk::RadioButton* useFolder;
    MyFileChooserButton* folderChooser;
    Glib::ustring folder;
    mutable bool folderPicked = false;
    bool loading = false;
    sigc::signal<void> changed;
};

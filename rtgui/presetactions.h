// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <string>
#include <vector>

#include <gtkmm.h>

#include "presetbrowser.h"

namespace rtengine
{
namespace procparams
{
class ProcParams;
}
}

class PartialPasteDlg;

// What the preset list does to files: create and update presets from the current settings, rename,
// move and delete presets and folders (to the Recycle Bin), add presets from files and export them.
// The references to a preset (default profiles, dynamic profile rules) follow a rename or a move.
// Every action that changed files ends with reparse(), which reads the profiles again.
class PresetActions final
{
public:
    PresetActions(Gtk::Window* parent,
                  std::function<bool(rtengine::procparams::ProcParams&)> currentParams,
                  std::function<void(const Glib::ustring&)> toast,
                  std::function<void()> reparse);

    void create(const Glib::ustring& suggestedFolderVirtual);
    void update(const PresetBrowser::Row& row);
    void rename(const PresetBrowser::Row& row);
    void remove(const PresetBrowser::Row& row);
    void moveTo(const PresetBrowser::Row& row, const Glib::ustring& folderVirtual);
    void newFolder(const Glib::ustring& parentVirtual);
    void importChosen(const Glib::ustring& folderVirtual);
    void importFiles(const std::vector<Glib::ustring>& paths, const Glib::ustring& folderVirtual);
    void exportRow(const PresetBrowser::Row& row);
    void copyToMine(const PresetBrowser::Row& row);

    // Folders of the user presets as virtual paths, "${U}" first.
    std::vector<Glib::ustring> userFolders() const;
    // How a folder is named in the lists: "My presets" for "${U}", else its path below it.
    static Glib::ustring folderLabel(const Glib::ustring& folderVirtual);

private:
    Gtk::Window* parent;
    std::function<bool(rtengine::procparams::ProcParams&)> currentParams;
    std::function<void(const Glib::ustring&)> toast;
    std::function<void()> reparse;

    Glib::ustring realOf(const PresetBrowser::Row& row) const;
    Glib::ustring realFolder(const Glib::ustring& folderVirtual) const;
    // Runs the section dialog and writes the preset to file; false when cancelled or failed.
    bool writePreset(PartialPasteDlg& dialog, const rtengine::procparams::ProcParams& params, const Glib::ustring& file);
    bool askName(const Glib::ustring& title, const Glib::ustring& okLabel, Glib::ustring& name);
    // Cancel or the action (okLabel); Cancel is the default.
    bool confirm(const Glib::ustring& text, const Glib::ustring& secondary, const Glib::ustring& okLabel);
    void showError(const Glib::ustring& text);
    void rewriteReferences(const Glib::ustring& oldVirtual, const Glib::ustring& newVirtual, bool folder);
};

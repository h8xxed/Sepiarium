/*
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2004-2010 Gabor Horvath <hgabor@rawtherapee.com>
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

#include "guiutils.h"
#include "pparamschangelistener.h"
#include "presetbrowser.h"
#include "profilechangelistener.h"
#include "windows/partialpastedlg.h"

#include "rtengine/noncopyable.h"
#include "rtengine/profilestore.h"

#include <gtkmm.h>

#include <functional>
#include <memory>
#include <vector>

class PresetActions;
class ProfileStoreComboBox;

namespace rtengine
{

class ProcEvent;

namespace procparams
{

class ProcParams;

class PartialProfile;

}

}
class RTImage;

class ProfilePanel final :
    public Gtk::Grid,
    public PParamsChangeListener,
    public ProfileStoreListener,
    public rtengine::NonCopyable
{

private:

    rtengine::procparams::PartialProfile* storedPProfile;
    Glib::ustring storedValue;
    Glib::ustring lastFilename;
    Glib::ustring imagePath;
    const Glib::ustring modeOn, modeOff;
    RTImage* const profileFillImage;
    Gtk::ToggleButton* fillMode;
    Gtk::TreeIter currRow;
    ProfileStoreEntry *lastSavedPSE;
    ProfileStoreEntry *customPSE;

    void          profileFillModeToggled ();
    bool          isCustomSelected ();
    bool          isLastSavedSelected ();
    Gtk::TreeIter getCustomRow ();
    Gtk::TreeIter getLastSavedRow ();
    Gtk::TreeIter addCustomRow ();
    Gtk::TreeIter addLastSavedRow ();

    PresetBrowser* browser;
    Gtk::Menu* moreMenu;
    Gtk::CheckMenuItem* fillItem = nullptr;
    // The tree of the preset list from the profile store and the folders on the disk.
    void updateBrowser ();
    // The row of the preset list that the hidden combobox has selected.
    PresetBrowser::Row activeRow ();
    // Selects the row in the hidden combobox, which applies it as a choice in the list did.
    void applyRow (const PresetBrowser::Row& row);
    void addMenuItem (const Glib::ustring& label, const std::function<void ()>& action);
    std::unique_ptr<PresetActions> actions;
    std::unique_ptr<Gtk::Menu> contextMenu;
    std::function<bool (rtengine::procparams::ProcParams&)> currentParams;
    sigc::signal<void, const rtengine::procparams::ProcParams*, Glib::ustring> previewSignal;
    // The photo's current settings with the row under the pointer applied, as choosing it would.
    void previewRow (const PresetBrowser::Row* row);
    // The right click menu of a row of the preset list.
    void showContextMenu (const PresetBrowser::Row& row, GdkEventButton* event);
    // The folder a new preset goes to: the one of the applied user preset, else the top level.
    Glib::ustring activeFolder ();
    // The profiles read again after a change of the files, without applying anything.
    void reparseProfiles ();

protected:

    static PartialPasteDlg* partialProfileDlg;
    Gtk::Button* save;
    Gtk::Button* load;
    Gtk::Button* copy;
    Gtk::Button* paste;
    ProfileStoreComboBox* profiles;
    rtengine::procparams::PartialProfile* custom;
    rtengine::procparams::PartialProfile* lastsaved;
    ProfileChangeListener* tpc;
    bool dontupdate;
    sigc::connection changeconn;
    static Gtk::Window* parent;
    void changeTo (const rtengine::procparams::PartialProfile* newpp, Glib::ustring profname);

public:

    explicit ProfilePanel ();
    ~ProfilePanel () override;

    // Gives the current settings of the photo (false when there is no photo): presets are made of them.
    void setCurrentParamsProvider (std::function<bool (rtengine::procparams::ProcParams&)> provider)
    {
        currentParams = std::move(provider);
    }

    // The settings a preset row under the pointer would give the photo, and the row's name;
    // nullptr when no preset is under the pointer any more.
    sigc::signal<void, const rtengine::procparams::ProcParams*, Glib::ustring>& signalPreview ()
    {
        return previewSignal;
    }

    // The preset list, for folding it from the editor.
    PresetBrowser* presetBrowser ()
    {
        return browser;
    }

    void setProfileChangeListener (ProfileChangeListener* ppl)
    {
        tpc = ppl;
    }

    static void init (Gtk::Window* parentWindow);
    static void cleanup ();
    void storeCurrentValue() override;
    void updateProfileList () override;
    void restoreValue() override;

    void initProfile (const Glib::ustring& profileFullPath, rtengine::procparams::ProcParams* lastSaved);
    void setInitialFileName (const Glib::ustring& filename);

    // PParamsChangeListener interface
    void procParamsChanged(
        const rtengine::procparams::ProcParams* params,
        const rtengine::ProcEvent& ev,
        const Glib::ustring& descr,
        const ParamsEdited* paramsEdited = nullptr
    ) override;
    void clearParamChanges() override;

    // gui callbacks
    void save_clicked (GdkEventButton* event);
    void load_clicked (GdkEventButton* event);
    void copy_clicked (GdkEventButton* event);
    void paste_clicked (GdkEventButton* event);
    // partial: first choose the parameters (Ctrl+click on the former buttons).
    void saveParams (bool partial);
    void loadParams (bool partial);
    void copyParams (bool partial);
    void pasteParams (bool partial);
    void selection_changed ();
    void writeOptions();
};

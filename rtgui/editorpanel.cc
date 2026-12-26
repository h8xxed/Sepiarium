/*
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2004-2010 Gabor Horvath <hgabor@rawtherapee.com>
 *  Copyright (c) 2010 Oliver Duis <www.oliverduis.de>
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
#include "editorpanel.h"

#include <cmath>
#include <iostream>
#include <map>
#include <memory>

#include "rtengine/array2D.h"
#include "rtengine/imagesource.h"
#include "rtengine/iccstore.h"
#include "aidenoise.h"
#include "widgets/basic/adjuster.h"
#include "batchqueue.h"
#include "batchqueueentry.h"
#include "comparezoom.h"
#include "copysettings.h"
#include "settingsclipboard.h"
#include "soundman.h"
#include "rtimage.h"
#include "filepanel.h"
#include "filmstripplace.h"
#include "guiutils.h"
#include "options.h"
#include "navigator.h"
#include "presetpreview.h"
#include "previewwindow.h"
#include "progressconnector.h"
#include "procparamchangers.h"
#include "placesbrowser.h"
#include "pathutils.h"
#include "thumbnail.h"
#include "toolpanelcoord.h"
#include "exportchoice.h"
#include "histogramstyle.h"
#include "historyfold.h"
#include "viewstrip.h"
#include "widgets/basic/popupbutton.h"
#include "windows/exportdlg.h"
#include "windows/rtappchooserdialog.h"
#include "windows/rtwindow.h"

#ifdef _WIN32
#include "rtengine/leanwindows.h"
#include "rtengine/winutils.h"
#endif

using namespace rtengine::procparams;

using ScopeType = Options::ScopeType;

namespace
{

constexpr int aiDenoiseFailed = -1;
constexpr int PILL_MARGIN = 12; // the progress pill from the top left corner of the photo, px

// The window sets "* { font-size }", which beats a theme rule, so the size of the shot line under the
// histogram is set here, one priority above the application's; its colour comes from the theme.
void setHistogramInfoFont(Gtk::Label& label)
{
    static Glib::RefPtr<Gtk::CssProvider> provider;

    if (!provider) {
        provider = Gtk::CssProvider::create();
        provider->load_from_data("label { font-size: 0.885em; font-feature-settings: \"tnum\"; }");
    }

    label.get_style_context()->add_provider(provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

// The status text in the progress pill over the photo; the thin bar beside it shows only while working.
void setprogressStrUI(double val, const Glib::ustring str, MyProgressBar* pProgress, Gtk::Label* pText)
{
    if (!str.empty()) {
        pText->set_text(M(str));
    }

    if (val >= 0.0) {
        pProgress->set_fraction(val);
        pProgress->set_visible(val > 0.0);
    }
}

#if !defined(__APPLE__) // monitor profile not supported on apple
bool find_default_monitor_profile (GdkWindow *rootwin, Glib::ustring &defprof, Glib::ustring &defprofname)
{
#ifdef _WIN32
    HDC hDC = GetDC (nullptr);

    if (hDC != nullptr) {
        if (SetICMMode (hDC, ICM_ON)) {
            char profileName[MAX_PATH + 1];
            DWORD profileLength = MAX_PATH;

            if (GetICMProfileA (hDC, &profileLength, profileName)) {
                defprof = Glib::ustring (profileName);
                defprofname = Glib::path_get_basename (defprof);
                size_t pos = defprofname.rfind (".");

                if (pos != Glib::ustring::npos) {
                    defprofname = defprofname.substr (0, pos);
                }

                defprof = Glib::ustring ("file:") + defprof;
                return true;
            }

            // might fail if e.g. the monitor has no profile
        }

        ReleaseDC (NULL, hDC);
    }

#else
    // taken from geeqie (image.c) and adapted
    // Originally licensed as GPL v2+, with the following copyright:
    // * Copyright (C) 2006 John Ellis
    // * Copyright (C) 2008 - 2016 The Geeqie Team
    //
    guchar *prof = nullptr;
    gint proflen;
    GdkAtom type = GDK_NONE;
    gint format = 0;

    if (gdk_property_get (rootwin, gdk_atom_intern ("_ICC_PROFILE", FALSE), GDK_NONE, 0, 64 * 1024 * 1024, FALSE, &type, &format, &proflen, &prof) && proflen > 0) {
        cmsHPROFILE p = cmsOpenProfileFromMem (prof, proflen);

        if (p) {
            defprofname = "from GDK";
            defprof = Glib::build_filename (Options::rtdir, "GDK_ICC_PROFILE.icc");

            if (cmsSaveProfileToFile (p, defprof.c_str())) {
                cmsCloseProfile (p);

                if (prof) {
                    g_free (prof);
                }

                defprof = Glib::ustring ("file:") + defprof;
                return true;
            }
        }
    }

    if (prof) {
        g_free (prof);
    }

#endif
    return false;
}
#endif

bool hasUserOnlyPermission(const Glib::ustring &dirname)
{
#if defined(__linux__) || defined(__APPLE__)
    const Glib::RefPtr<Gio::File> file = Gio::File::create_for_path(dirname);
    const Glib::RefPtr<Gio::FileInfo> file_info = file->query_info("owner::user,unix::mode");

    if (!file_info) {
        return false;
    }

    const Glib::ustring owner = file_info->get_attribute_string("owner::user");
    const guint32 mode = file_info->get_attribute_uint32("unix::mode");

    return (mode & 0777) == 0700 && owner == Glib::get_user_name();
#elif defined(_WIN32)
    const Glib::RefPtr<Gio::File> file = Gio::File::create_for_path(dirname);
    const Glib::RefPtr<Gio::FileInfo> file_info = file->query_info("owner::user");
    if (!file_info) {
        return false;
    }

    // Current user must be the owner.
    const Glib::ustring user_name = Glib::get_user_name();
    const Glib::ustring owner = file_info->get_attribute_string("owner::user");
    if (user_name != owner) {
        return false;
    }

    // Get security descriptor and discretionary access control list.
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR sec_desc_raw_ptr = nullptr;
    auto win_error = GetNamedSecurityInfo(
        dirname.c_str(),
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        &dacl,
        nullptr,
        &sec_desc_raw_ptr
    );
    const WinLocalPtr<PSECURITY_DESCRIPTOR> sec_desc_ptr(sec_desc_raw_ptr);
    if (win_error != ERROR_SUCCESS) {
        return false;
    }

    // Must not inherit permissions.
    SECURITY_DESCRIPTOR_CONTROL sec_desc_control;
    DWORD revision;
    if (!(
        GetSecurityDescriptorControl(sec_desc_ptr, &sec_desc_control, &revision)
        && sec_desc_control & SE_DACL_PROTECTED
    )) {
        return false;
    }

    // Check that there is one entry allowing full access.
    ULONG acl_entry_count;
    PEXPLICIT_ACCESS acl_entry_list_raw = nullptr;
    win_error = GetExplicitEntriesFromAcl(dacl, &acl_entry_count, &acl_entry_list_raw);
    const WinLocalPtr<PEXPLICIT_ACCESS> acl_entry_list(acl_entry_list_raw);
    if (win_error != ERROR_SUCCESS || acl_entry_count != 1) {
        return false;
    }
    const EXPLICIT_ACCESS &ace = acl_entry_list[0];
    if (
        ace.grfAccessMode != GRANT_ACCESS
        || (ace.grfAccessPermissions & FILE_ALL_ACCESS) != FILE_ALL_ACCESS
        || ace.Trustee.TrusteeForm != TRUSTEE_IS_SID // Should already be SID, but double check.
    ) {
        return false;
    }

    // ACE must be for the current user.
    HANDLE process_token_raw;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_READ, &process_token_raw)) {
        return false;
    }
    const WinHandle process_token(process_token_raw);
    DWORD actual_token_info_size = 0;
    GetTokenInformation(process_token, TokenUser, nullptr, 0, &actual_token_info_size);
    if (!actual_token_info_size) {
        return false;
    }
    const WinHeapPtr<PTOKEN_USER> user_token_ptr(actual_token_info_size);
    if (!user_token_ptr || !GetTokenInformation(
        process_token,
        TokenUser,
        user_token_ptr,
        actual_token_info_size,
        &actual_token_info_size
    )) {
        return false;
    }
    return EqualSid(ace.Trustee.ptstrName, user_token_ptr->User.Sid);
#endif
    return false;
}

/**
 * Sets read and write permissions, and optionally the execute permission, for
 * the user and no permissions for others.
 */
void setUserOnlyPermission(const Glib::RefPtr<Gio::File> file, bool execute)
{
#if defined(__linux__) || defined(__APPLE__)
    const Glib::RefPtr<Gio::FileInfo> file_info = file->query_info("unix::mode");
    if (!file_info) {
        return;
    }

    guint32 mode = file_info->get_attribute_uint32("unix::mode");
    mode = (mode & ~0777) | (execute ? 0700 : 0600);
    try {
        file->set_attribute_uint32("unix::mode", mode, Gio::FILE_QUERY_INFO_NONE);
    } catch (Gio::Error &) {
    }
#elif defined(_WIN32)
    // Get the current user's SID.
    HANDLE process_token_raw;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_READ, &process_token_raw)) {
        return;
    }
    const WinHandle process_token(process_token_raw);
    DWORD actual_token_info_size = 0;
    GetTokenInformation(process_token, TokenUser, nullptr, 0, &actual_token_info_size);
    if (!actual_token_info_size) {
        return;
    }
    const WinHeapPtr<PTOKEN_USER> user_token_ptr(actual_token_info_size);
    if (!user_token_ptr || !GetTokenInformation(
        process_token,
        TokenUser,
        user_token_ptr,
        actual_token_info_size,
        &actual_token_info_size
    )) {
        return;
    }
    const PSID user_sid = user_token_ptr->User.Sid;

    // Get a handle to the file.
    const Glib::ustring filename = file->get_path();
    const HANDLE file_handle_raw = CreateFile(
        filename.c_str(),
        READ_CONTROL | WRITE_DAC,
        0,
        nullptr,
        OPEN_EXISTING,
        execute ? FILE_FLAG_BACKUP_SEMANTICS : FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (file_handle_raw == INVALID_HANDLE_VALUE) {
        return;
    }
    const WinHandle file_handle(file_handle_raw);

    // Create the user-only permission and set it.
    EXPLICIT_ACCESS ea = {
        .grfAccessPermissions = FILE_ALL_ACCESS,
        .grfAccessMode = GRANT_ACCESS,
        .grfInheritance = NO_INHERITANCE,
        .Trustee = {},
    };
    BuildTrusteeWithSid(&(ea.Trustee), user_sid);
    PACL new_dacl_raw = nullptr;
    auto win_error = SetEntriesInAcl(1, &ea, nullptr, &new_dacl_raw);
    if (win_error != ERROR_SUCCESS) {
        return;
    }
    const WinLocalPtr<PACL> new_dacl(new_dacl_raw);
    SetSecurityInfo(
        file_handle,
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
        nullptr,
        nullptr,
        new_dacl,
        nullptr
    );
#endif
}

/**
 * Gets the path to the temp directory, creating it if necessary.
 */
Glib::ustring getTmpDirectory()
{
#if defined(__linux__) || defined(__APPLE__) || defined(_WIN32)
    static Glib::ustring recent_dir = "";
    const Glib::ustring tmp_dir_root = Glib::get_tmp_dir();
    const Glib::ustring subdir_base =
        Glib::ustring::compose("rawtherapee-%1", Glib::get_user_name());
    Glib::ustring dir = Glib::build_filename(tmp_dir_root, subdir_base);

    // Returns true if the directory doesn't exist or has the right permissions.
    auto is_usable_dir = [](const Glib::ustring &dir_path) {
        return !Glib::file_test(dir_path, Glib::FILE_TEST_EXISTS) || (Glib::file_test(dir_path, Glib::FILE_TEST_IS_DIR) && hasUserOnlyPermission(dir_path));
    };

    if (!(is_usable_dir(dir) || recent_dir.empty())) {
        // Try to reuse the random suffix directory.
        dir = recent_dir;
    }

    if (!is_usable_dir(dir)) {
        // Create new directory with random suffix.
        gchar *const rand_dir = g_dir_make_tmp((subdir_base + "-XXXXXX").c_str(), nullptr);
        if (!rand_dir) {
            return tmp_dir_root;
        }
        dir = recent_dir = rand_dir;
        g_free(rand_dir);
        Glib::RefPtr<Gio::File> file = Gio::File::create_for_path(dir);
        setUserOnlyPermission(file, true);
    } else if (!Glib::file_test(dir, Glib::FILE_TEST_EXISTS)) {
        // Create the directory.
        Glib::RefPtr<Gio::File> file = Gio::File::create_for_path(dir);
        bool dir_created = file->make_directory();
        if (!dir_created) {
            return tmp_dir_root;
        }
        setUserOnlyPermission(file, true);
    }

    return dir;
#else
    return Glib::get_tmp_dir();
#endif
}
}

class EditorPanel::ColorManagementToolbar
{
private:
#if !defined(__APPLE__) // monitor profile not supported on apple
    MyComboBoxText profileBox;
#endif
    PopUpButton intentBox;
    Gtk::ToggleButton softProof;
    Gtk::ToggleButton spGamutCheck;
    sigc::connection profileConn, intentConn, softproofConn;
    Glib::ustring defprof;

    rtengine::StagedImageProcessor* const& processor;

private:
#if !defined(__APPLE__) // monitor profile not supported on apple
    void prepareProfileBox ()
    {
        profileBox.setPreferredWidth (70, 200);
        setExpandAlignProperties (&profileBox, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);

        profileBox.append (M ("PREFERENCES_PROFILE_NONE"));
        Glib::ustring defprofname;

        if (find_default_monitor_profile (profileBox.get_root_window()->gobj(), defprof, defprofname)) {
            profileBox.append (M ("MONITOR_PROFILE_SYSTEM") + " (" + defprofname + ")");

            if (App::get().options().rtSettings.autoMonitorProfile) {
                rtengine::ICCStore::getInstance()->setDefaultMonitorProfileName (defprof);
                profileBox.set_active (1);
            } else {
                profileBox.set_active (0);
            }
        } else {
            profileBox.set_active (0);
        }

        const std::vector<Glib::ustring> profiles = rtengine::ICCStore::getInstance()->getProfiles (rtengine::ICCStore::ProfileType::MONITOR);

        for (const auto& profile : profiles) {
            profileBox.append (profile);
        }

        profileBox.set_tooltip_text (profileBox.get_active_text ());
    }
#endif

    void prepareIntentBox ()
    {
        // same order as the enum
        intentBox.addEntry ("intent-perceptual", M ("PREFERENCES_INTENT_PERCEPTUAL"));
        intentBox.addEntry ("intent-relative", M ("PREFERENCES_INTENT_RELATIVE"));
        intentBox.addEntry ("intent-absolute", M ("PREFERENCES_INTENT_ABSOLUTE"));
        setExpandAlignProperties (intentBox.buttonGroup, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);

        intentBox.setSelected (1);
        intentBox.show ();
    }

    void prepareSoftProofingBox ()
    {
        Gtk::Image *softProofImage = Gtk::manage (new RTImage ("gamut-softproof", Gtk::ICON_SIZE_LARGE_TOOLBAR));
        softProofImage->set_padding (0, 0);
        softProof.add (*softProofImage);
        softProof.set_relief (Gtk::RELIEF_NONE);
        softProof.set_tooltip_markup (M ("SOFTPROOF_TOOLTIP"));

        softProof.set_active (false);
        softProof.show ();

        Gtk::Image *spGamutCheckImage = Gtk::manage (new RTImage ("gamut-warning", Gtk::ICON_SIZE_LARGE_TOOLBAR));
        spGamutCheckImage->set_padding (0, 0);
        spGamutCheck.add (*spGamutCheckImage);
        spGamutCheck.set_relief (Gtk::RELIEF_NONE);
        spGamutCheck.set_tooltip_markup (M ("SOFTPROOF_GAMUTCHECK_TOOLTIP"));

        spGamutCheck.set_active (false);
        spGamutCheck.set_sensitive (true);
        spGamutCheck.show ();
    }

#if !defined(__APPLE__)
    void profileBoxChanged ()
    {
        updateParameters ();
    }
#endif

    void intentBoxChanged (int)
    {
        updateParameters ();
    }

    void softProofToggled ()
    {
        updateSoftProofParameters ();
    }

    void spGamutCheckToggled ()
    {
        updateSoftProofParameters ();
    }

    void updateParameters (bool noEvent = false)
    {
#if !defined(__APPLE__) // monitor profile not supported on apple
        ConnectionBlocker profileBlocker (profileConn);
#endif
        ConnectionBlocker intentBlocker (intentConn);

        Glib::ustring profile;
        const auto& options = App::get().options();

#if !defined(__APPLE__) // monitor profile not supported on apple

        if (!defprof.empty() && profileBox.get_active_row_number () == 1) {
            profile = defprof;

            if (profile.empty ()) {
                profile = options.rtSettings.monitorProfile;
            }

            if (profile.empty ()) {
                profile = "sRGB IEC61966-2.1";
            }
        } else if (profileBox.get_active_row_number () > 0) {
            profile = profileBox.get_active_text ();
        }

#else
        profile = options.rtSettings.srgb;
#endif

#if !defined(__APPLE__) // monitor profile not supported on apple

        if (profileBox.get_active_row_number () == 0) {

            profile.clear ();

            intentBox.set_sensitive (false);
            intentBox.setSelected (1);
            softProof.set_sensitive (false);
            spGamutCheck.set_sensitive (false);

            profileBox.set_tooltip_text ("");

        } else {
            const uint8_t supportedIntents = rtengine::ICCStore::getInstance()->getProofIntents (profile);
            const bool supportsRelativeColorimetric = supportedIntents & 1 << INTENT_RELATIVE_COLORIMETRIC;
            const bool supportsPerceptual = supportedIntents & 1 << INTENT_PERCEPTUAL;
            const bool supportsAbsoluteColorimetric = supportedIntents & 1 << INTENT_ABSOLUTE_COLORIMETRIC;

            if (supportsPerceptual || supportsRelativeColorimetric || supportsAbsoluteColorimetric) {
                intentBox.set_sensitive (true);
                intentBox.setItemSensitivity (0, supportsPerceptual);
                intentBox.setItemSensitivity (1, supportsRelativeColorimetric);
                intentBox.setItemSensitivity (2, supportsAbsoluteColorimetric);
                softProof.set_sensitive (true);
                spGamutCheck.set_sensitive (true);
            } else {
                intentBox.setItemSensitivity (0, true);
                intentBox.setItemSensitivity (1, true);
                intentBox.setItemSensitivity (2, true);
                intentBox.set_sensitive (false);
                intentBox.setSelected (1);
                softProof.set_sensitive (false);
                spGamutCheck.set_sensitive (true);
            }

            profileBox.set_tooltip_text (profileBox.get_active_text ());
        }

#endif
        rtengine::RenderingIntent intent;

        switch (intentBox.getSelected ()) {
            default:
            case 0:
                intent = rtengine::RI_PERCEPTUAL;
                break;

            case 1:
                intent = rtengine::RI_RELATIVE;
                break;

            case 2:
                intent = rtengine::RI_ABSOLUTE;
                break;
        }

        if (!processor) {
            return;
        }

        if (!noEvent) {
            processor->beginUpdateParams ();
        }

        processor->setMonitorProfile (profile, intent);
        processor->setSoftProofing (softProof.get_sensitive() && softProof.get_active(), spGamutCheck.get_sensitive() && spGamutCheck.get_active());

        if (!noEvent) {
            processor->endUpdateParams (rtengine::EvMonitorTransform);
        }
    }

    void updateSoftProofParameters (bool noEvent = false)
    {
#if !defined(__APPLE__) // monitor profile not supported on apple
        softProof.set_sensitive (profileBox.get_active_row_number () > 0);
        spGamutCheck.set_sensitive(profileBox.get_active_row_number () > 0);
#endif


#if !defined(__APPLE__) // monitor profile not supported on apple

        if (profileBox.get_active_row_number () > 0) {
#endif

            if (processor) {
                if (!noEvent) {
                    processor->beginUpdateParams ();
                }

                processor->setSoftProofing (softProof.get_sensitive() && softProof.get_active(), spGamutCheck.get_active());

                if (!noEvent) {
                    processor->endUpdateParams (rtengine::EvMonitorTransform);
                }
            }

#if !defined(__APPLE__) // monitor profile not supported on apple
        }

#endif
    }

public:
    explicit ColorManagementToolbar (rtengine::StagedImageProcessor* const& ipc) :
        intentBox (Glib::ustring (), true),
        processor (ipc)
    {
#if !defined(__APPLE__) // monitor profile not supported on apple
        prepareProfileBox ();
#endif
        prepareIntentBox ();
        prepareSoftProofingBox ();

        reset ();

        softproofConn = softProof.signal_toggled().connect (sigc::mem_fun (this, &ColorManagementToolbar::softProofToggled));
        spGamutCheck.signal_toggled().connect (sigc::mem_fun (this, &ColorManagementToolbar::spGamutCheckToggled));
#if !defined(__APPLE__) // monitor profile not supported on apple
        profileConn = profileBox.signal_changed ().connect (sigc::mem_fun (this, &ColorManagementToolbar::profileBoxChanged));
#endif
        intentConn = intentBox.signal_changed ().connect (sigc::mem_fun (this, &ColorManagementToolbar::intentBoxChanged));
    }

    void pack_into (Gtk::Box* box)
    {
#if !defined(__APPLE__) // monitor profile not supported on apple
        box->pack_start (profileBox, Gtk::PACK_SHRINK);
#endif
        box->pack_start (*intentBox.buttonGroup, Gtk::PACK_SHRINK);
        box->pack_start (softProof, Gtk::PACK_SHRINK);
        box->pack_start (spGamutCheck, Gtk::PACK_SHRINK);
    }

    void updateProcessor()
    {
        if (processor) {
            updateParameters (true);
        }
    }

    void reset ()
    {
        const auto& options = App::get().options();

        ConnectionBlocker intentBlocker (intentConn);
#if !defined(__APPLE__) // monitor profile not supported on apple
        ConnectionBlocker profileBlocker (profileConn);

        if (!defprof.empty() && options.rtSettings.autoMonitorProfile) {
            profileBox.set_active (1);
        } else {
            setActiveTextOrIndex (profileBox, options.rtSettings.monitorProfile, 0);
        }

#endif

        switch (options.rtSettings.monitorIntent) {
            default:
            case rtengine::RI_PERCEPTUAL:
                intentBox.setSelected (0);
                break;

            case rtengine::RI_RELATIVE:
                intentBox.setSelected (1);
                break;

            case rtengine::RI_ABSOLUTE:
                intentBox.setSelected (2);
                break;
        }

        updateParameters ();
    }

    void updateHistogram()
    {
      updateParameters();
    }


    void defaultMonitorProfileChanged (const Glib::ustring &profile_name, bool auto_monitor_profile)
    {
        ConnectionBlocker profileBlocker (profileConn);

        if (auto_monitor_profile && !defprof.empty()) {
            rtengine::ICCStore::getInstance()->setDefaultMonitorProfileName (defprof);
#ifndef __APPLE__
            profileBox.set_active (1);
#endif
        } else {
            rtengine::ICCStore::getInstance()->setDefaultMonitorProfileName (profile_name);
#ifndef __APPLE__
            setActiveTextOrIndex (profileBox, profile_name, 0);
#endif
        }
    }

};

EditorPanel::EditorPanel (FilePanel* filePanel)
    : catalogPane (nullptr), realized (false), tbBeforeLock (nullptr), iHistoryShow (nullptr), iHistoryHide (nullptr),
      iRightPanel_1_Show (nullptr), iRightPanel_1_Hide (nullptr),
      iBeforeLockON (nullptr), iBeforeLockOFF (nullptr),
      externalEditorChangedSignal (nullptr),
      previewHandler (nullptr), beforePreviewHandler (nullptr),
      beforeIarea (nullptr), beforeBox (nullptr), afterBox (nullptr), beforeLabel (nullptr), afterLabel (nullptr),
      beforeHeaderBox (nullptr), afterHeaderBox (nullptr), parent (nullptr), parentWindow (nullptr), openThm (nullptr),
      selectedFrame(0), isrc (nullptr), ipc (nullptr), beforeIpc (nullptr), err (0), isProcessing (false),
      histogram_observable(nullptr), histogram_scope_type(ScopeType::NONE)
{

    set_orientation(Gtk::ORIENTATION_VERTICAL);
    epih = new EditorPanelIdleHelper;
    epih->epanel = this;
    epih->destroyed = false;
    epih->pending = 0;
    //rtengine::befaf=true;
    processingStartedTime = 0;
    firstProcessingDone = false;
    presetPreviewImageSet = false;
    settledSent = false;

    // construct toolpanelcoordinator
    tpc = new ToolPanelCoordinator();
    tpc->setProgressListener(this);

    // build GUI

    // build left side panel
    leftbox = new Gtk::Paned (Gtk::ORIENTATION_VERTICAL);
    leftbox->set_name("DevelopLeftPanel");

    // Keep the navigator and presets above the resizable history.
    leftsubpaned = new Gtk::Paned(Gtk::ORIENTATION_VERTICAL);
    leftsubpaned->set_name("DevelopLeftSections");
    leftsubpaned->set_size_request(230, 250);

    histogramPanel = nullptr;

    profilep = Gtk::manage(new ProfilePanel());
    profilep->setCurrentParamsProvider([this](rtengine::procparams::ProcParams& params) {
        if (!ipc) {
            return false;
        }
        ipc->getParams(&params);
        return true;
    });
    ppframe = Gtk::manage(new Gtk::Frame());
    ppframe->set_name ("ProfilePanel");
    ppframe->add (*profilep);

    navigator = Gtk::manage(new Navigator());
    navigator->previewWindow->set_size_request(-1, RTScalable::scalePixelSize(120));
    presetPreview.reset(new PresetPreview(
        [this](const Glib::RefPtr<Gdk::Pixbuf>& image, const Glib::ustring& caption) {
            navigator->previewWindow->showOverride(image, caption);
        },
        [this]() { navigator->previewWindow->clearOverride(); }));
    profilep->signalPreview().connect([this](const rtengine::procparams::ProcParams* params, Glib::ustring caption) {
        if (params && ipc) {
            PreviewWindow* const window = navigator->previewWindow;
            presetPreview->request(*params, caption, window->get_allocated_height() * window->get_scale_factor());
        } else {
            presetPreview->cancel();
            navigator->previewWindow->clearOverride();
        }
    });
    auto* navigatorAndPresets = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 4));
    navigatorAndPresets->pack_start(*navigator, Gtk::PACK_SHRINK);
    // The sections are told apart by a hairline: this one under the navigator, the handle of
    // leftsubpaned between the presets and the history (both styled by the theme).
    auto* rule = Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_HORIZONTAL));
    rule->set_name("LeftSectionRule");
    navigatorAndPresets->pack_start(*rule, Gtk::PACK_SHRINK);
    navigatorAndPresets->pack_start(*ppframe, Gtk::PACK_EXPAND_WIDGET, 2);
    // Which side grows with the window follows the folds (applyLeftFolds() keeps it so).
    leftsubpaned->pack1(*navigatorAndPresets, historyfold::presetsResize(App::get().options().presetsCollapsed), false);

    history = Gtk::manage(new History());
    leftsubpaned->pack2(*history, historyfold::historyResize(App::get().options().presetsCollapsed), false);

    // The presets list grows with the panel: once the panel has its height, the history gets its
    // default height and the navigator and presets the rest (a folded history only its heading);
    // later the divider is the user's. The height is read when the divider is placed: at start-up
    // the panel is first laid out smaller and grows with the window before the idle handler runs.
    auto dividerPlaced = std::make_shared<bool>(false);
    leftsubpaned->signal_size_allocate().connect([this, dividerPlaced](Gtk::Allocation& allocation) {
        if (*dividerPlaced || allocation.get_height() < 100) {
            return;
        }
        *dividerPlaced = true;
        Glib::signal_idle().connect_once([this]() {
            const Options& options = App::get().options();
            leftsubpaned->set_position(historyfold::dividerPosition(options.presetsCollapsed, options.historyCollapsed,
                                                                    0, leftsubpaned->get_allocated_height(), defaultHistoryHeight()));
        });
    });
    leftsubpaned->show_all();

    leftbox->pack2(*leftsubpaned, true, true);
    leftbox->show_all();

    PresetBrowser* const presets = profilep->presetBrowser();
    presets->setFoldListener([this](bool folded) { foldLeftSection(true, folded); });
    history->setFoldListener([this](bool folded) { foldLeftSection(false, folded); });
    if (App::get().options().presetsCollapsed || App::get().options().historyCollapsed) {
        presets->setFolded(App::get().options().presetsCollapsed);
        history->setFolded(App::get().options().historyCollapsed);
        applyLeftFolds();
    }

    // build the middle of the screen
    Gtk::Box* editbox = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL));
    editbox->set_name("DevelopStage");

    info = Gtk::manage (new Gtk::ToggleButton ());
    Gtk::Image* infoimg = Gtk::manage (new RTImage ("info", Gtk::ICON_SIZE_LARGE_TOOLBAR));
    info->add (*infoimg);
    info->set_relief (Gtk::RELIEF_NONE);
    info->set_tooltip_markup (M ("MAIN_TOOLTIP_QINFO"));

    beforeAfter = Gtk::manage(new Gtk::ToggleButton());
    Gtk::Image* beforeAfterIcon = Gtk::manage (new RTImage ("beforeafter", Gtk::ICON_SIZE_LARGE_TOOLBAR));
    beforeAfter->set_image(*beforeAfterIcon);
    beforeAfter->set_always_show_image(true);
    beforeAfter->set_relief (Gtk::RELIEF_NONE);
    beforeAfter->set_tooltip_markup (M ("MAIN_TOOLTIP_TOGGLE"));

    iBeforeLockON = new RTImage ("padlock-locked-small", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    iBeforeLockOFF = new RTImage ("padlock-unlocked-small", Gtk::ICON_SIZE_LARGE_TOOLBAR);

    hidehp = Gtk::manage (new Gtk::ToggleButton ());

    iHistoryShow = new RTImage ("panel-to-right", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    iHistoryHide = new RTImage ("panel-to-left", Gtk::ICON_SIZE_LARGE_TOOLBAR);

    const auto& options = App::get().options();
    hidehp->set_relief (Gtk::RELIEF_NONE);
    hidehp->set_active (options.showHistory);
    hidehp->set_tooltip_markup (M ("MAIN_TOOLTIP_HIDEHP"));

    if (options.showHistory) {
        hidehp->set_image (*iHistoryHide);
    } else {
        hidehp->set_image (*iHistoryShow);
    }

    filmstripToggle = nullptr;
    filmstripPlace = nullptr;
    filmstripIcon = nullptr;
    filmstripPlaceIcon = nullptr;
    filmstripPane = nullptr;

    if (!App::get().isSimpleEditor() && filePanel) {
        filmstripToggle = new Gtk::ToggleButton ();
        filmstripIcon = Gtk::manage (new RTImage (filmstripplace::toggleIcon (options.editorFilmstripOnTop, true), Gtk::ICON_SIZE_LARGE_TOOLBAR));
        filmstripToggle->set_relief (Gtk::RELIEF_NONE);
        filmstripToggle->set_active (true);
        filmstripToggle->set_tooltip_markup (M ("EDITOR_FILMSTRIP_TOOLTIP"));
        filmstripToggle->set_image (*filmstripIcon);

        filmstripPlaceIcon = Gtk::manage (new RTImage (filmstripplace::moveIcon (options.editorFilmstripOnTop), Gtk::ICON_SIZE_LARGE_TOOLBAR));
        filmstripPlace = Gtk::manage (new Gtk::Button ());
        filmstripPlace->set_relief (Gtk::RELIEF_NONE);
        filmstripPlace->set_image (*filmstripPlaceIcon);
    }

    // Histogram profile toggle controls
    toggleHistogramProfile = Gtk::manage (new Gtk::ToggleButton ());
    Gtk::Image* histProfImg = Gtk::manage (new RTImage ("gamut-hist", Gtk::ICON_SIZE_LARGE_TOOLBAR));
    toggleHistogramProfile->add (*histProfImg);
    toggleHistogramProfile->set_relief (Gtk::RELIEF_NONE);
    toggleHistogramProfile->set_active (options.rtSettings.HistogramWorking);
    toggleHistogramProfile->set_tooltip_markup ( (M ("PREFERENCES_HISTOGRAM_TOOLTIP")));

    iareapanel = new ImageAreaPanel ();
    tpc->setEditProvider (iareapanel->imageArea);
    tpc->getToolBar()->setLockablePickerToolListener (iareapanel->imageArea);

    afterBox = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL));
    afterBox->pack_start (*iareapanel);

    beforeAfterBox = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL));
    beforeAfterBox->set_name ("BeforeAfterContainer");
    beforeAfterBox->pack_start (*afterBox);

    // Zoom and before/after float over the photo in a capsule; the photo does not move for it.
    imageOverlay = Gtk::manage(new Gtk::Overlay());
    imageOverlay->set_name("EditorImageOverlay");
    imageOverlay->add(*beforeAfterBox);
    viewCapsule = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 2));
    viewCapsule->set_name("ViewCapsule");
    viewCapsule->set_halign(Gtk::ALIGN_CENTER);
    viewCapsule->set_valign(Gtk::ALIGN_END);
    viewCapsule->set_margin_bottom(16);
    viewCapsule->pack_start(*beforeAfter, Gtk::PACK_SHRINK);
    viewCapsule->pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK, 2);
    iareapanel->imageArea->zoomPanel->setCapsuleMode();
    viewCapsule->pack_start(*iareapanel->imageArea->zoomPanel, Gtk::PACK_SHRINK);
    imageOverlay->add_overlay(*viewCapsule);
    imageOverlay->set_overlay_pass_through(*viewCapsule, false);

    // The mask list floats in the top right corner of the photo (Masks category).
    if (Gtk::Widget* const maskList = tpc->getMaskListCard()) {
        imageOverlay->add_overlay(*maskList);
        imageOverlay->set_overlay_pass_through(*maskList, false);
    }

    editbox->pack_start (*imageOverlay);

    // build right side panel
    vboxright = new Gtk::Paned (Gtk::ORIENTATION_VERTICAL);

    vsubboxright = new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 0);
//    int rightsize = options.fontSize * 44;
//    vsubboxright->set_size_request (rightsize, rightsize - 50);
    vsubboxright->set_size_request (300, 250);

    // The picking tools and the local adjustments button share the row evenly, like the categories below them.
    ToolBar* const developTools = tpc->getToolBar();
    developTools->set_homogeneous(true);
    developTools->set_hexpand(true);
    auto* localAdjustments = Gtk::manage(new Gtk::Button());
    localAdjustments->set_image(*Gtk::manage(new RTImage("rt-spot", Gtk::ICON_SIZE_LARGE_TOOLBAR)));
    localAdjustments->set_tooltip_text(M("EDITOR_SECTION_LOCAL"));
    localAdjustments->get_accessible()->set_name(M("EDITOR_SECTION_LOCAL"));
    localAdjustments->set_relief(Gtk::RELIEF_NONE);
    localAdjustments->signal_clicked().connect(sigc::mem_fun(*tpc, &ToolPanelCoordinator::showLocalAdjustments));
    developTools->pack_start(*localAdjustments, Gtk::PACK_SHRINK);
    // The histogram frame: a header that folds the histogram up, and the histogram
    // under it (added by updateHistogramPosition). Without a histogram the frame is hidden, so
    // show_all() of the paneds must not show it.
    histogramFrame = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0));
    histogramFrame->set_name("HistogramFrame");
    histogramFrame->set_no_show_all(true);
    auto* histogramHeader = Gtk::manage(new Gtk::Button());
    histogramHeader->set_name("HistogramHeader");
    histogramHeader->set_relief(Gtk::RELIEF_NONE);
    histogramHeader->set_tooltip_text(M("EDITOR_HISTOGRAM_TOOLTIP"));
    auto* histogramHeaderBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
    auto* histogramHeaderLabel = Gtk::manage(new Gtk::Label(M("EDITOR_HISTOGRAM")));
    histogramHeaderLabel->set_halign(Gtk::ALIGN_START);
    histogramHeaderArrow = Gtk::manage(new RTImage("expander-open-small"));
    histogramHeaderBox->pack_start(*histogramHeaderLabel, Gtk::PACK_EXPAND_WIDGET);
    histogramHeaderBox->pack_end(*histogramHeaderArrow, Gtk::PACK_SHRINK);
    histogramHeader->add(*histogramHeaderBox);
    histogramHeader->signal_clicked().connect([this] {
        setHistogramCollapsed(!App::get().options().histogramCollapsed);
    });
    // "..." opens the histogram's options. The grid between the popover and the items keeps them clear of
    // themes that pull the first box of a popover to its edges (TooWaBlue: "popover > box").
    histogramMenuButton = Gtk::manage(new Gtk::MenuButton());
    histogramMenuButton->set_name("HistogramMenuButton");
    histogramMenuButton->set_relief(Gtk::RELIEF_NONE);
    histogramMenuButton->set_image(*Gtk::manage(new RTImage("histogram-ellipsis-small")));
    histogramMenuButton->set_tooltip_text(M("EDITOR_HISTOGRAM_MENU_TOOLTIP"));
    histogramMenuButton->set_sensitive(false);
    auto* const histogramMenu = Gtk::manage(new Gtk::Popover());
    histogramMenu->set_name("HistogramMenu");
    histogramMenuFrame = Gtk::manage(new Gtk::Grid());
    histogramMenuFrame->set_margin_start(RTScalable::scalePixelSize(10));
    histogramMenuFrame->set_margin_end(RTScalable::scalePixelSize(10));
    histogramMenuFrame->set_margin_top(RTScalable::scalePixelSize(6));
    histogramMenuFrame->set_margin_bottom(RTScalable::scalePixelSize(10));
    histogramMenu->add(*histogramMenuFrame);
    histogramMenuFrame->show();
    histogramMenuButton->set_popover(*histogramMenu);
    auto* const histogramHeaderRow = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
    histogramHeaderRow->pack_start(*histogramHeader, Gtk::PACK_EXPAND_WIDGET);
    histogramHeaderRow->pack_start(*histogramMenuButton, Gtk::PACK_SHRINK);
    histogramFrame->pack_start(*histogramHeaderRow, Gtk::PACK_SHRINK);
    histogramHeaderRow->show_all();
    // ISO, shutter, aperture and focal length under the graph: the first field at the left edge, the
    // last one at the right, equal gaps. pack_end keeps it under the panel added later.
    histogramInfo = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
    histogramInfo->set_name("HistogramInfo");
    histogramInfo->set_no_show_all(true);

    for (size_t i = 0; i < histogramInfoFields.size(); ++i) {
        histogramInfoFields[i] = Gtk::manage(new Gtk::Label());
        histogramInfoFields[i]->set_no_show_all(true);
        setHistogramInfoFont(*histogramInfoFields[i]);
        histogramInfo->pack_start(*histogramInfoFields[i], Gtk::PACK_SHRINK);

        if (i < histogramInfoGaps.size()) {
            histogramInfoGaps[i] = Gtk::manage(new Gtk::Box());
            histogramInfoGaps[i]->set_no_show_all(true);
            histogramInfo->pack_start(*histogramInfoGaps[i], Gtk::PACK_EXPAND_WIDGET);
        }
    }

    histogramFrame->pack_end(*histogramInfo, Gtk::PACK_SHRINK);
    // The paned position is the height of the whole frame; it is remembered only while the histogram
    // is unfolded, so a folded frame does not overwrite it.
    histogramFrame->signal_size_allocate().connect([this](Gtk::Allocation& allocation) {
        if (histogramPanel && histogramPanel->get_visible()) {
            App::get().mut_options().histogramHeight = allocation.get_height();
        }
    });
    auto* toolStrip = Gtk::manage(new MyScrolledToolbar());
    toolStrip->set_name("DevelopToolStrip");
    toolStrip->add(*developTools);
    vsubboxright->pack_start(*toolStrip, Gtk::PACK_SHRINK);
    vsubboxright->pack_start(tpc->getEditorHeader(), Gtk::PACK_SHRINK);
    vsubboxright->pack_start(tpc->getEditorSidebar());

    vboxright->pack2 (*vsubboxright, true, true);

    // Saving (Ctrl+S) and the queue (Ctrl+B) have no buttons in Develop; the external editor is in the view strip.
    send_to_external = Gtk::manage(new PopUpButton("", false));
    send_to_external->set_tooltip_text(M("MAIN_BUTTON_SENDTOEDITOR_TOOLTIP"));
    send_to_external->setEmptyImage("palette-brush");
    setExpandAlignProperties(send_to_external->buttonGroup, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);
    updateExternalEditorWidget(
        options.externalEditorIndex >= 0 ? options.externalEditorIndex : options.externalEditors.size(),
        options.externalEditors
    );
    send_to_external->show();

    // Status box
    progressText = Gtk::manage (new Gtk::Label (M ("PROGRESSBAR_READY")));
    progressText->set_name ("EditorStatusText");
    setExpandAlignProperties (progressText, false, false, Gtk::ALIGN_START, Gtk::ALIGN_CENTER);
    progressLabel = Gtk::manage (new MyProgressBar (120));
    progressLabel->set_name ("EditorStatusBar");
    progressLabel->set_show_text (false);
    setExpandAlignProperties (progressLabel, false, false, Gtk::ALIGN_START, Gtk::ALIGN_CENTER);
    progressLabel->set_fraction (0.0);
    progressLabel->set_no_show_all (true);

    // tbRightPanel_1
    tbRightPanel_1 = Gtk::manage(new Gtk::ToggleButton());
    iRightPanel_1_Show = new RTImage ("panel-to-left", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    iRightPanel_1_Hide = new RTImage ("panel-to-right", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    tbRightPanel_1->set_relief (Gtk::RELIEF_NONE);
    tbRightPanel_1->set_active (true);
    tbRightPanel_1->set_tooltip_markup (M ("MAIN_TOOLTIP_SHOWHIDERP1"));
    tbRightPanel_1->set_image (*iRightPanel_1_Hide);
    setExpandAlignProperties (tbRightPanel_1, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);

    // ShowHideSidePanels
    tbShowHideSidePanels = Gtk::manage(new Gtk::ToggleButton());
    iShowHideSidePanels = new RTImage ("crossed-arrows-out", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    iShowHideSidePanels_exit = new RTImage ("crossed-arrows-in", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    tbShowHideSidePanels->set_relief (Gtk::RELIEF_NONE);
    tbShowHideSidePanels->set_active (false);
    tbShowHideSidePanels->set_tooltip_markup (M ("MAIN_BUTTON_SHOWHIDESIDEPANELS_TOOLTIP"));
    tbShowHideSidePanels->set_image (*iShowHideSidePanels);
    setExpandAlignProperties (tbShowHideSidePanels, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);

    navPrev = navNext = navSync = nullptr;

    if (!App::get().isSimpleEditor() && !options.tabbedUI) {
        // Navigation buttons
        Gtk::Image *navPrevImage = Gtk::manage (new RTImage ("arrow2-left", Gtk::ICON_SIZE_LARGE_TOOLBAR));
        navPrevImage->set_padding (0, 0);
        navPrev = Gtk::manage (new Gtk::Button ());
        navPrev->add (*navPrevImage);
        navPrev->set_relief (Gtk::RELIEF_NONE);
        navPrev->set_tooltip_markup (M ("MAIN_BUTTON_NAVPREV_TOOLTIP"));
        setExpandAlignProperties (navPrev, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);

        Gtk::Image *navNextImage = Gtk::manage (new RTImage ("arrow2-right", Gtk::ICON_SIZE_LARGE_TOOLBAR));
        navNextImage->set_padding (0, 0);
        navNext = Gtk::manage (new Gtk::Button ());
        navNext->add (*navNextImage);
        navNext->set_relief (Gtk::RELIEF_NONE);
        navNext->set_tooltip_markup (M ("MAIN_BUTTON_NAVNEXT_TOOLTIP"));
        setExpandAlignProperties (navNext, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);

        Gtk::Image *navSyncImage = Gtk::manage (new RTImage ("arrow-updown", Gtk::ICON_SIZE_LARGE_TOOLBAR));
        navSyncImage->set_padding (0, 0);
        navSync = Gtk::manage (new Gtk::Button ());
        navSync->add (*navSyncImage);
        navSync->set_relief (Gtk::RELIEF_NONE);
        navSync->set_tooltip_markup (M ("MAIN_BUTTON_NAVSYNC_TOOLTIP"));
        setExpandAlignProperties (navSync, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_FILL);
    }

    // Color management toolbar
    colorMgmtToolBar.reset (new ColorManagementToolbar (ipc));
    auto* monitorProfile = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 2));
    colorMgmtToolBar->pack_into (monitorProfile);

    // ==================  THE VIEW STRIP OVER THE PHOTO =================
    // Every control of the old rows above and below the photo, in one folding strip (T).
    auto makeZoomButton = [](const char* icon, const char* tooltip) {
        auto* button = Gtk::manage(new Gtk::Button());
        button->add(*Gtk::manage(new RTImage(icon, Gtk::ICON_SIZE_LARGE_TOOLBAR)));
        button->set_relief(Gtk::RELIEF_NONE);
        button->set_tooltip_markup(M(tooltip));
        return button;
    };
    Gtk::Button* zoomFitCrop = makeZoomButton("magnifier-crop", "ZOOMPANEL_ZOOMFITCROPSCREEN");
    zoomFitCrop->signal_clicked().connect([this]() { iareapanel->imageArea->zoomPanel->zoomFitCropClicked(); });
    Gtk::Button* newDetailWindow = makeZoomButton("window-add", "ZOOMPANEL_NEWCROPWINDOW");
    newDetailWindow->signal_clicked().connect([this]() { iareapanel->imageArea->zoomPanel->newCropClicked(); });

    using viewstriplayout::Control;
    const std::map<Control, Gtk::Widget*> stripWidgets = {
        {Control::HideLeft, hidehp},
        {Control::HideRight, tbRightPanel_1},
        {Control::HideBoth, tbShowHideSidePanels},
        {Control::Filmstrip, filmstripToggle},
        {Control::FilmstripPlace, filmstripPlace},
        {Control::PreviewModes, iareapanel->imageArea->previewModePanel},
        {Control::Info, info},
        {Control::ZoomFitCrop, zoomFitCrop},
        {Control::NewDetailWindow, newDetailWindow},
        {Control::ClipIndicators, iareapanel->imageArea->indClippedPanel},
        {Control::MonitorProfile, monitorProfile},
        {Control::HistogramProfile, toggleHistogramProfile},
        {Control::Orientation, tpc->coarse},
        {Control::NavPrev, navPrev},
        {Control::NavSync, navSync},
        {Control::NavNext, navNext},
        {Control::ExternalEditor, App::get().isGimpPlugin() ? nullptr : send_to_external->buttonGroup}
    };
    viewStrip = Gtk::manage(new ViewStrip(stripWidgets, !App::get().isSimpleEditor()));
    viewStrip->setOpen(options.editorViewStripOpen);
    viewStrip->signalOpenChanged().connect([](bool open) { App::get().mut_options().editorViewStripOpen = open; });
    imageOverlay->add_overlay(*viewStrip);
    // The thin band beside the tongue lets the photo under it take the mouse; the tongue and the
    // open strip take it with their own windows.
    imageOverlay->set_overlay_pass_through(*viewStrip, true);

    // The processing state: a small glass pill at the top left of the photo, only while working.
    // It moves below the view strip while the strip is open.
    progressPill = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));
    progressPill->set_name("EditorProgressPill");
    progressPill->set_halign(Gtk::ALIGN_START);
    progressPill->set_valign(Gtk::ALIGN_START);
    progressPill->set_margin_start(PILL_MARGIN);
    progressPill->set_margin_top(PILL_MARGIN);
    progressPill->pack_start(*progressText, Gtk::PACK_SHRINK);
    progressPill->pack_start(*progressLabel, Gtk::PACK_SHRINK);
    progressPill->show_all();
    progressPill->set_no_show_all(true);
    progressPill->hide();
    imageOverlay->add_overlay(*progressPill);
    imageOverlay->set_overlay_pass_through(*progressPill, true);
    const auto placePill = [this](bool stripOpen) {
        progressPill->set_margin_top(PILL_MARGIN + (stripOpen ? viewStrip->openHeight() : 0));
    };
    placePill(viewStrip->isOpen());
    viewStrip->signalOpenChanged().connect(placePill);

    editbox->show_all ();

    // build screen
    hpanedl = Gtk::manage (new Gtk::Paned (Gtk::ORIENTATION_HORIZONTAL));
    hpanedl->set_name ("EditorLeftPaned");
    hpanedr = Gtk::manage (new Gtk::Paned (Gtk::ORIENTATION_HORIZONTAL));
    hpanedr->set_name ("EditorRightPaned");
    leftbox->reference ();
    vboxright->reference ();
    vboxright->set_name ("EditorModules");

    if (options.showHistory) {
        hpanedl->pack1 (*leftbox, false, false);
        hpanedl->set_position (options.historyPanelWidth);
    }

    fPanel = filePanel;
    hpanedl->pack2 (*editbox, true, true);

    hpanedr->pack1 (*hpanedl, true, false);
    hpanedr->pack2 (*vboxright, false, false);
    hpanedl->signal_button_release_event().connect_notify ( sigc::mem_fun (*this, &EditorPanel::leftPaneButtonReleased) );
    hpanedr->signal_button_release_event().connect_notify ( sigc::mem_fun (*this, &EditorPanel::rightPaneButtonReleased) );

    workspace = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    workspace->pack_start(*hpanedr);

    if (filePanel) {
        filmstripPane = Gtk::manage(new Gtk::Paned(Gtk::ORIENTATION_VERTICAL));
        catalogPane = new Gtk::Paned();
        catalogPane->set_name("EditorFilmstrip");
        placeFilmstrip();
        pack_start(*filmstripPane);
    } else {
        pack_start(*workspace);
    }

    updateHistogramPosition (0, options.histogramPosition);

    show_all ();
    /*
        // save as dialog
        if (Glib::file_test (options.lastSaveAsPath, Glib::FILE_TEST_IS_DIR))
            saveAsDialog = new SaveAsDialog (options.lastSaveAsPath);
        else
            saveAsDialog = new SaveAsDialog (safe_get_user_picture_dir());

        saveAsDialog->set_default_size (options.saveAsDialogWidth, options.saveAsDialogHeight);
    */
    // connect listeners
    profilep->setProfileChangeListener (tpc);
    history->setProfileChangeListener (tpc);
    history->setHistoryBeforeLineListener (this);
    history->setDotProvider ([this](const rtengine::ProcEvent& ev) -> Glib::ustring { return tpc->historyDotOf (ev); });
    if (Gtk::ToggleButton* compare = history->compareButton()) {
        // The same "before / after" as the button above the photo. set_active does nothing (and
        // emits nothing) when the state is already the same, so the two cannot loop.
        compare->signal_toggled().connect ([this, compare]() {
            if (beforeAfter->get_active() != compare->get_active()) {
                beforeAfter->set_active (compare->get_active());
            }
        });
    }
    tpc->addPParamsChangeListener (profilep);
    tpc->addPParamsChangeListener (history);
    tpc->addPParamsChangeListener (this);
    iareapanel->imageArea->setCropGUIListener (tpc->getCropGUIListener());
    iareapanel->imageArea->setPointerMotionListener (navigator);
    iareapanel->imageArea->setImageAreaToolListener (tpc);

    // The menu of the photo: the right button with the hand tool.
    {
        auto* const chosen = Gtk::manage (new Gtk::MenuItem (M ("COPYSETTINGS_MENU_CHOSEN")));
        auto* const all = Gtk::manage (new Gtk::MenuItem (M ("COPYSETTINGS_MENU_ALL")));
        photoMenuPaste = Gtk::manage (new Gtk::MenuItem (M ("COPYSETTINGS_MENU_PASTE")));
        chosen->signal_activate().connect (sigc::bind (sigc::mem_fun (*this, &EditorPanel::copyPhotoSettings), true));
        all->signal_activate().connect (sigc::bind (sigc::mem_fun (*this, &EditorPanel::copyPhotoSettings), false));
        photoMenuPaste->signal_activate().connect (sigc::mem_fun (*this, &EditorPanel::pastePhotoSettings));
        photoMenu.append (*chosen);
        photoMenu.append (*all);
        photoMenu.append (*photoMenuPaste);
        // The keys shown beside the items (EditorPanel::handleShortcutKey does the work).
        photoMenu.set_accel_group (Gtk::AccelGroup::create ());
        chosen->add_accelerator ("activate", photoMenu.get_accel_group(), GDK_KEY_C, Gdk::CONTROL_MASK | Gdk::SHIFT_MASK, Gtk::ACCEL_VISIBLE);
        all->add_accelerator ("activate", photoMenu.get_accel_group(), GDK_KEY_C, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
        photoMenuPaste->add_accelerator ("activate", photoMenu.get_accel_group(), GDK_KEY_V, Gdk::CONTROL_MASK | Gdk::SHIFT_MASK, Gtk::ACCEL_VISIBLE);
        photoMenu.show_all ();
        photoMenu.attach_to_widget (*iareapanel);
        iareapanel->imageArea->signalPhotoMenu().connect (sigc::mem_fun (*this, &EditorPanel::showPhotoMenu));
    }

    // initialize components
    info->set_active (options.showInfo);
    tpc->readOptions ();

    // connect event handlers
    info->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::info_toggled) );
    beforeAfter->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::beforeAfterToggled) );
    hidehp->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::hideHistoryActivated) );
    navigator->signalHidePanel().connect([this]() { hidehp->set_active(false); });
    tbRightPanel_1->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::tbRightPanel_1_toggled) );
    send_to_external->signal_changed().connect(sigc::mem_fun(*this, &EditorPanel::sendToExternalChanged));
    send_to_external->signal_pressed().connect(sigc::mem_fun(*this, &EditorPanel::sendToExternalPressed));
    toggleHistogramProfile->signal_toggled().connect( sigc::mem_fun (*this, &EditorPanel::histogramProfile_toggled) );

    if (navPrev) {
        navPrev->signal_pressed().connect ( sigc::mem_fun (*this, &EditorPanel::openPreviousEditorImage) );
    }

    if (navNext) {
        navNext->signal_pressed().connect ( sigc::mem_fun (*this, &EditorPanel::openNextEditorImage) );
    }

    if (navSync) {
        navSync->signal_pressed().connect ( sigc::mem_fun (*this, &EditorPanel::syncFileBrowser) );
    }

    ShowHideSidePanelsconn = tbShowHideSidePanels->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::toggleSidePanels), true);

    if (filmstripToggle) {
        filmstripToggle->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::filmstripToggled) );
        filmstripPlace->signal_clicked().connect ( sigc::mem_fun (*this, &EditorPanel::moveFilmstrip) );
        fPanel->fileCatalog->fileBrowser->signalMoveFilmstrip().connect ( sigc::mem_fun (*this, &EditorPanel::moveFilmstrip) );
    }

    sliderDragGestureConn = Adjuster::signalDragGesture().connect(sigc::mem_fun(*this, &EditorPanel::sliderDragGesture));
}

void EditorPanel::sliderDragGesture(Gtk::Widget* slider, bool active)
{
    if (active) {
        // Only sliders inside this editor: the batch tools of the library and the dialogs
        // have their own adjusters.
        if (!draftSlider && slider->is_ancestor(*this)) {
            draftSlider = slider;
            iareapanel->imageArea->setDraftMode(true);
        }
    } else if (slider == draftSlider) {
        // Compared by pointer: a slider that is being destroyed may no longer have a parent.
        draftSlider = nullptr;
        iareapanel->imageArea->setDraftMode(false);
    }
}

EditorPanel::~EditorPanel ()
{
    sliderDragGestureConn.disconnect();
    idle_register.destroy();

    history->setHistoryBeforeLineListener (nullptr);
    // the order is important!
    iareapanel->setBeforeAfterViews (nullptr, iareapanel);
    delete iareapanel;
    iareapanel = nullptr;

    if (beforeIpc) {
        beforeIpc->stopProcessing ();
    }

    delete beforeIarea;
    beforeIarea = nullptr;

    if (beforeIpc) {
        beforeIpc->setPreviewImageListener (nullptr);
    }

    delete beforePreviewHandler;
    beforePreviewHandler = nullptr;

    if (beforeIpc) {
        rtengine::StagedImageProcessor::destroy (beforeIpc);
    }

    beforeIpc = nullptr;

    close ();
    presetPreview.reset();

    if (epih->pending) {
        epih->destroyed = true;
    } else {
        delete epih;
    }

    delete tpc;

    delete leftsubpaned;
    delete leftbox;
    delete vsubboxright;
    delete vboxright;

    //delete saveAsDialog;
    delete catalogPane;
    delete iHistoryShow;
    delete iHistoryHide;
    delete iBeforeLockON;
    delete iBeforeLockOFF;
    delete iRightPanel_1_Show;
    delete iRightPanel_1_Hide;
    delete iShowHideSidePanels_exit;
    delete iShowHideSidePanels;
}

void EditorPanel::leftPaneButtonReleased (GdkEventButton *event)
{
    if (event->button == 1) {
        // Button 1 released : it's a resize
        App::get().mut_options().historyPanelWidth = hpanedl->get_position();
    }

    /*else if (event->button == 3) {
    }*/
}

void EditorPanel::rightPaneButtonReleased (GdkEventButton *event)
{
    if (event->button == 1) {
        int winW, winH;
        parentWindow->get_size (winW, winH);
        // Button 1 released : it's a resize
        App::get().mut_options().toolPanelWidth = winW - hpanedr->get_position();
    }

    /*else if (event->button == 3) {
    }*/
}

void EditorPanel::writeOptions()
{
    if (profilep) {
        profilep->writeOptions();
    }

    if (tpc) {
        tpc->writeOptions();
    }
}


void EditorPanel::writeToolExpandedStatus (std::vector<int> &tpOpen)
{
    if (tpc) {
        tpc->writeToolExpandedStatus (tpOpen);
    }
}

void EditorPanel::updateShowtooltipVisibility (bool showtooltip)
{
    if (tpc) {
        tpc->updateShowtooltipVisibility (showtooltip);
    }
}

void EditorPanel::showFilmstrip (bool show)
{
    if (filmstripToggle->get_active() != show) {
        filmstripToggle->set_active (show);
    }
}

void EditorPanel::setAspect ()
{
    const auto& options = App::get().options();
    int winW, winH;
    parentWindow->get_size (winW, winH);
    hpanedl->set_position (options.historyPanelWidth);
    hpanedr->set_position (winW - options.toolPanelWidth);

    // initialize components
    if (info->get_active() != options.showInfo) {
        info->set_active (options.showInfo);
    }
}

void EditorPanel::on_realize ()
{
    realized = true;
    Gtk::Box::on_realize ();
    // This line is needed to avoid autoexpansion of the window :-/
    //vboxright->set_size_request (options.toolPanelWidth, -1);
    tpc->updateToolState();
}

void EditorPanel::open (Thumbnail* tmb, rtengine::InitialImage* isrc)
{

    close();

    isProcessing = true; // prevents closing-on-init

    // initialize everything
    openThm = tmb;

    fname = openThm->getFileName();
    if (fPanel && fPanel->fileCatalog) {
        fPanel->fileCatalog->saveResetState();
    }
    lastSaveAsFileName = removeExtension (Glib::path_get_basename (fname));
    navigator->setFileName (Glib::path_get_basename (fname));

    previewHandler = new PreviewHandler ();

    this->isrc = isrc;
    ipc = rtengine::StagedImageProcessor::create (isrc);
    ipc->setProgressListener (this);
    colorMgmtToolBar->updateProcessor();
    ipc->setPreviewImageListener (previewHandler);
    ipc->setPreviewScale (10);  // Important
    tpc->initImage (ipc, tmb->getType() == FT_Raw);
    ipc->setHistogramListener (this);
    iareapanel->imageArea->indClippedPanel->silentlyDisableSharpMask();

//    iarea->fitZoom ();   // tell to the editorPanel that the next image has to be fitted to the screen
    iareapanel->imageArea->setPreviewHandler (previewHandler);
    iareapanel->imageArea->setImProcCoordinator (ipc);
    navigator->previewWindow->setPreviewHandler (previewHandler);
    navigator->previewWindow->setImageArea (iareapanel->imageArea);

    rtengine::ImageSource* is = isrc->getImageSource();
    is->setProgressListener ( this );

    // try to load the last saved parameters from the cache or from the paramfile file
    ProcParams* ldprof = openThm->createProcParamsForUpdate (true, false); // will be freed by initProfile

    const auto& options = App::get().options();
    // initialize profile
    Glib::ustring defProf = openThm->getType() == FT_Raw ? options.defProfRaw : options.defProfImg;
    profilep->initProfile (defProf, ldprof);
    profilep->setInitialFileName (fname);

    openThm->addThumbnailListener (this);
    info_toggled ();
    updateHistogramInfo();

    if (beforeIarea) {
        beforeAfterToggled();
        beforeAfterToggled();
    }

    // If in single tab mode, the main crop window is not constructed the very first time
    // since there was no resize event
    if (iareapanel->imageArea->mainCropWindow) {
        iareapanel->imageArea->mainCropWindow->cropHandler.newImage (ipc, false);
    } else {
        Gtk::Allocation alloc;
        iareapanel->imageArea->on_resized (alloc);

        // When passing a photo as an argument to the RawTherapee executable, the user wants
        // this auto-loaded photo's thumbnail to be selected and visible in the Filmstrip.
        EditorPanel::syncFileBrowser();
    }

    history->resetSnapShotNumber();
    navigator->setInvalid(ipc->getFullWidth(),ipc->getFullHeight());
}

void EditorPanel::close ()
{
    if (presetPreview) {
        presetPreview->closeImage();
        navigator->previewWindow->clearOverride();
    }
    presetPreviewImageSet = false;
    settledSent = false;

    if (ipc) {
        saveProfile ();
        // close image processor and the current thumbnail
        tpc->closeImage ();    // this call stops image processing
        tpc->writeOptions ();
        rtengine::ImageSource* is = isrc->getImageSource();
        is->setProgressListener ( nullptr );

        if (ipc) {
            ipc->setPreviewImageListener (nullptr);
        }

        if (beforeIpc) {
            beforeIpc->setPreviewImageListener (nullptr);
        }

        delete previewHandler;
        previewHandler = nullptr;

        if (iareapanel) {
            iareapanel->imageArea->setPreviewHandler (nullptr);
            iareapanel->imageArea->setImProcCoordinator (nullptr);
            tpc->editModeSwitchedOff();
        }

        rtengine::StagedImageProcessor::destroy (ipc);
        ipc = nullptr;
        navigator->previewWindow->setPreviewHandler (nullptr);

        // If the file was deleted somewhere, the openThm.descreaseRef delete the object, but we don't know here
        if (Glib::file_test (fname, Glib::FILE_TEST_EXISTS)) {
            openThm->removeThumbnailListener (this);
            openThm->decreaseRef ();
        }
    }
}

void EditorPanel::saveProfile ()
{
    if (!ipc || !openThm) {
        return;
    }

    // If the file was deleted, do not generate ghost entries
    if (Glib::file_test (fname, Glib::FILE_TEST_EXISTS)) {
        ProcParams params;
        ipc->getParams (&params);

        // Will call updateCache, which will update both the cached and sidecar files if necessary
        openThm->setProcParams (params, nullptr, EDITOR);
    }
}

Glib::ustring EditorPanel::getShortName ()
{
    if (openThm) {
        return Glib::path_get_basename (openThm->getFileName ());
    } else {
        return "";
    }
}

Glib::ustring EditorPanel::getFileName () const
{
    if (openThm) {
        return openThm->getFileName ();
    } else {
        return "";
    }
}

// TODO!!!
void EditorPanel::procParamsChanged(
    const rtengine::procparams::ProcParams* params,
    const rtengine::ProcEvent& ev,
    const Glib::ustring& descr,
    const ParamsEdited* paramsEdited
)
{

//    if (ev!=EvPhotoLoaded)
//        saveLabel->set_markup (Glib::ustring("<span foreground=\"#AA0000\" weight=\"bold\">") + M("MAIN_BUTTON_SAVE") + "</span>");

    rtengine::eSensorType sensorType = isrc->getImageSource()->getSensorType();

    selectedFrame = 0;
    if (sensorType == rtengine::ST_BAYER) {
        selectedFrame = params->raw.bayersensor.imageNum;
    //} else if (sensorType == rtengine::ST_FUJI_XTRANS) {
    //    selectedFrame = params->raw.xtranssensor.imageNum;
    }
    selectedFrame = rtengine::LIM<int>(selectedFrame, 0, isrc->getImageSource()->getMetaData()->getFrameCount() - 1);

    info_toggled();
    updateHistogramInfo();
}

void EditorPanel::clearParamChanges()
{
}

void EditorPanel::setProgress(double p)
{
    MyProgressBar* const pl = progressLabel;
    Gtk::Label* const pt = progressText;

    idle_register.add(
        [p, pl, pt]() -> bool
        {
            setprogressStrUI(p, {}, pl, pt);
            return false;
        }
    );
}

void EditorPanel::setProgressStr(const Glib::ustring& str)
{
    MyProgressBar* const pl = progressLabel;
    Gtk::Label* const pt = progressText;

    idle_register.add(
        [str, pl, pt]() -> bool
        {
            setprogressStrUI(-1.0, str, pl, pt);
            return false;
        }
    );
}

void EditorPanel::setProgressState(bool inProcessing)
{
    epih->pending++;

    idle_register.add(
        [this, inProcessing]() -> bool
        {
            if (epih->destroyed)
            {
                if (epih->pending == 1) {
                    delete epih;
                } else {
                    --epih->pending;
                }

                return false;
            }

            epih->epanel->refreshProcessingState(inProcessing);
            --epih->pending;

            return false;
        }
    );
}

void EditorPanel::error(const Glib::ustring& descr)
{
    parent->error(descr);
}

void EditorPanel::error(const Glib::ustring& title, const Glib::ustring& descr)
{
    epih->pending++;

    idle_register.add(
        [this, descr, title]() -> bool
        {
            if (epih->destroyed) {
                if (epih->pending == 1) {
                    delete epih;
                } else {
                    --epih->pending;
                }

                return false;
            }

            epih->epanel->displayError(title, descr);
            --epih->pending;

            return false;
        }
    );
}

void EditorPanel::displayError(const Glib::ustring& title, const Glib::ustring& descr)
{
    GtkWidget* msgd = gtk_message_dialog_new_with_markup (nullptr,
                      GTK_DIALOG_DESTROY_WITH_PARENT,
                      GTK_MESSAGE_ERROR,
                      GTK_BUTTONS_OK,
                      "<b>%s</b>",
                      descr.data());
    gtk_window_set_title ((GtkWindow*)msgd, title.data());
    g_signal_connect_swapped (msgd, "response",
                              G_CALLBACK (gtk_widget_destroy),
                              msgd);
    gtk_widget_show_all (msgd);
}

// This is only called from the ThreadUI, so within the gtk thread
void EditorPanel::refreshProcessingState (bool inProcessingP)
{
    double val;
    Glib::ustring str;

    if (inProcessingP) {
        if (processingStartedTime == 0) {
            processingStartedTime = ::time (nullptr);
        }

        val = 1.0;
        str = "PROGRESSBAR_PROCESSING";
    } else {
        // Set proc params of thumbnail. It saves it into the cache and updates the file browser.
        if (ipc && openThm && tpc->getChangedState()) {
            rtengine::procparams::ProcParams pparams;
            ipc->getParams (&pparams);
            openThm->setProcParams (pparams, nullptr, EDITOR, false);
        }

        // Ring a sound if it was a long event
        if (processingStartedTime != 0) {
            time_t curTime = ::time (nullptr);

            const auto& options = App::get().options();
            if (::difftime (curTime, processingStartedTime) > options.sndLngEditProcDoneSecs) {
                SoundManager::playSoundAsync (options.sndLngEditProcDone);
            }

            processingStartedTime = 0;
        }

        // Set progress bar "done"
        val = 0.0;
        str = "PROGRESSBAR_READY";

#ifdef _WIN32

        // Maybe accessing "parent", which is a Gtk object, can justify to get the Gtk lock...
        if (!firstProcessingDone && static_cast<RTWindow*> (parent)->getIsFullscreen()) {
            parent->fullscreen();
        }

#endif
        firstProcessingDone = true;

        // The photo is shown: the single editor reads the next one ahead.
        if (!settledSent && fPanel && openThm) {
            settledSent = true;
            fPanel->editorSettled(openThm->getFileName());
        }

        if (!presetPreviewImageSet && presetPreview && ipc && openThm && openThm->getCacheImageData()) {
            presetPreviewImageSet = true;
            rtengine::procparams::ProcParams params;
            ipc->getParams(&params);
            presetPreview->setImage(openThm->getFileName(), openThm->getType() == FT_Raw, *openThm->getCacheImageData(), params);
        }
    }

    isProcessing = inProcessingP;
    previewWorking = inProcessingP;

    setprogressStrUI(val, str, progressLabel, progressText);
    updateProgressPill();
}

void EditorPanel::updateProgressPill()
{
    progressPill->set_visible(previewWorking || saving);
}

void EditorPanel::updateHistogramInfo()
{
    std::vector<std::string> fields;
    const rtengine::FramesMetaData* const idata = ipc && ipc->getInitialImage() ? ipc->getInitialImage()->getMetaData() : nullptr;

    if (idata && idata->hasExif()) {
        fields = histogramstyle::infoFields(idata->getISOSpeed(), idata->getShutterSpeed(), idata->getFNumber(), idata->getFocalLen(),
                                            M("HISTOGRAM_INFO_SECONDS"), M("HISTOGRAM_INFO_MM"));
    }

    const size_t count = std::min(fields.size(), histogramInfoFields.size());

    for (size_t i = 0; i < histogramInfoFields.size(); ++i) {
        histogramInfoFields[i]->set_text(i < count ? fields[i] : std::string());
        histogramInfoFields[i]->set_visible(i < count);

        if (i < histogramInfoGaps.size()) {
            histogramInfoGaps[i]->set_visible(i + 1 < count);
        }
    }

    histogramInfoFilled = count > 0;
    histogramInfo->set_visible(histogramInfoFilled && histogramPanel && !App::get().options().histogramCollapsed);
}

void EditorPanel::info_toggled ()
{

    Glib::ustring infoString;
    Glib::ustring expcomp;

    if (!ipc || !openThm) {
        return;
    }

    const rtengine::FramesMetaData* idata = ipc->getInitialImage()->getMetaData();

    if (idata && idata->hasExif()) {
        infoString = Glib::ustring::compose ("%1 + %2\n<span size=\"small\">f/</span><span size=\"large\">%3</span>  <span size=\"large\">%4</span><span size=\"small\">s</span>  <span size=\"small\">%5</span><span size=\"large\">%6</span>  <span size=\"large\">%7</span><span size=\"small\">mm</span>",
                                              escapeHtmlChars (idata->getMake() + " " + idata->getModel()),
                                              escapeHtmlChars (idata->getLens()),
                                              Glib::ustring (idata->apertureToString (idata->getFNumber())),
                                              Glib::ustring (idata->shutterToString (idata->getShutterSpeed())),
                                              M ("QINFO_ISO"), idata->getISOSpeed(),
                                              Glib::ustring::format (std::setw (3), std::fixed, std::setprecision (2), idata->getFocalLen()));

        expcomp = Glib::ustring (idata->expcompToString (idata->getExpComp(), true)); // maskZeroexpcomp

        if (!expcomp.empty ()) {
            infoString = Glib::ustring::compose ("%1  <span size=\"large\">%2</span><span size=\"small\">EV</span>",
                                                  infoString,
                                                  expcomp /*Glib::ustring(idata->expcompToString(idata->getExpComp()))*/);
        }

        infoString = Glib::ustring::compose ("%1\n<span size=\"small\">%2</span><span>%3</span>",
                                              infoString,
                                              escapeHtmlChars (Glib::path_get_dirname (openThm->getFileName())) + G_DIR_SEPARATOR_S,
                                              escapeHtmlChars (Glib::path_get_basename (openThm->getFileName()))  );

        int ww = -1, hh = -1;
        idata->getDimensions(ww, hh);
        if (ww <= 0) {
            ww = ipc->getFullWidth();
            hh = ipc->getFullHeight();
        }

        //megapixels
        infoString = Glib::ustring::compose ("%1\n<span size=\"small\">%2 MP (%3x%4)</span>",
                                             infoString,
                                             Glib::ustring::format (std::setw (4), std::fixed, std::setprecision (1), (float)ww * hh / 1000000),
                                             ww, hh);

        //adding special characteristics
        bool isHDR = idata->getHDR();
        bool isPixelShift = idata->getPixelShift();
        unsigned int numFrames = idata->getFrameCount();
        if (isHDR) {
            infoString = Glib::ustring::compose ("%1\n" + M("QINFO_HDR"), infoString, numFrames);
            if (numFrames == 1) {
                int sampleFormat = idata->getSampleFormat();
                infoString = Glib::ustring::compose ("%1 / %2", infoString, M(Glib::ustring::compose("SAMPLEFORMAT_%1", sampleFormat)));
            }
        } else if (isPixelShift) {
            infoString = Glib::ustring::compose ("%1\n" + M("QINFO_PIXELSHIFT"), infoString, numFrames);
        } else if (numFrames > 1) {
            infoString = Glib::ustring::compose ("%1\n" + M("QINFO_FRAMECOUNT"), infoString, numFrames);
        }
    } else {
        infoString = M ("QINFO_NOEXIF");
    }

    iareapanel->imageArea->setInfoText (std::move(infoString));
    iareapanel->imageArea->infoEnabled (info->get_active ());
}

void EditorPanel::hideHistoryActivated ()
{

    removeIfThere (hpanedl, leftbox, false);

    if (hidehp->get_active()) {
        hpanedl->pack1 (*leftbox, false, false);
    }

    auto& options = App::get().mut_options();
    options.showHistory = hidehp->get_active();

    if (options.showHistory) {
        hidehp->set_image (*iHistoryHide);
    } else {
        hidehp->set_image (*iHistoryShow);
    }

    tbShowHideSidePanels_managestate();
}


void EditorPanel::tbRightPanel_1_toggled ()
{
    /*
        removeIfThere (hpanedr, vboxright, false);
        if (tbRightPanel_1->get_active()){
            hpanedr->pack2(*vboxright, false, true);
            tbRightPanel_1->set_image (*iRightPanel_1_Hide);
        }
        else {
            tbRightPanel_1->set_image (*iRightPanel_1_Show);
        }
        tbShowHideSidePanels_managestate();
        */
    if (vboxright) {
        if (tbRightPanel_1->get_active()) {
            vboxright->show();
            tbRightPanel_1->set_image (*iRightPanel_1_Hide);
        } else {
            vboxright->hide();
            tbRightPanel_1->set_image (*iRightPanel_1_Show);
        }

        tbShowHideSidePanels_managestate();
    }
}

void EditorPanel::setFilmstripToggleVisible (bool visible)
{
    if (!filmstripToggle) {
        return;
    }

    if (visible) {
        filmstripToggle->show();
        filmstripPlace->show();
    } else {
        filmstripToggle->hide();
        filmstripPlace->hide();
    }
}

void EditorPanel::moveFilmstrip ()
{
    if (!catalogPane) {
        return;
    }

    auto& options = App::get().mut_options();
    options.editorFilmstripOnTop = !options.editorFilmstripOnTop;
    placeFilmstrip();
}

void EditorPanel::placeFilmstrip ()
{
    const bool onTop = App::get().options().editorFilmstripOnTop;
    const Gtk::Widget& first = onTop ? static_cast<const Gtk::Widget&>(*catalogPane) : *workspace;
    const int position = filmstripplace::dividerPosition(filmstripPane->property_position_set().get_value(), first.get_allocated_height());

    // The references keep both parts alive while they are out of the pane.
    for (Gtk::Widget* part : {static_cast<Gtk::Widget*>(workspace), static_cast<Gtk::Widget*>(catalogPane)}) {
        g_object_ref(part->gobj());

        if (part->get_parent()) {
            gtk_container_remove(GTK_CONTAINER(filmstripPane->gobj()), part->gobj());
        }
    }

    if (onTop) {
        filmstripPane->pack1(*catalogPane, false, true);
        filmstripPane->pack2(*workspace, true, true);
        catalogPane->get_style_context()->add_class("on-top");
    } else {
        filmstripPane->pack1(*workspace, true, true);
        filmstripPane->pack2(*catalogPane, false, true);
        catalogPane->get_style_context()->remove_class("on-top");
    }

    g_object_unref(workspace->gobj());
    g_object_unref(catalogPane->gobj());
    filmstripPane->set_position(position);

    if (!filmstripToggle) {
        return;
    }

    filmstripIcon->set_from_icon_name(filmstripplace::toggleIcon(onTop, filmstripToggle->get_active()), Gtk::ICON_SIZE_LARGE_TOOLBAR);
    filmstripPlaceIcon->set_from_icon_name(filmstripplace::moveIcon(onTop), Gtk::ICON_SIZE_LARGE_TOOLBAR);
    filmstripPlace->set_tooltip_text(M(filmstripplace::moveKey(onTop)));
}

void EditorPanel::filmstripToggled ()
{

    if (catalogPane) { // catalogPane does not exist in multitab mode

        auto& options = App::get().mut_options();
        if (filmstripToggle->get_active()) {
            catalogPane->show();
            options.editorFilmStripOpened = true;
        } else {
            catalogPane->hide();
            options.editorFilmStripOpened = false;
        }

        filmstripIcon->set_from_icon_name (filmstripplace::toggleIcon (options.editorFilmstripOnTop, filmstripToggle->get_active()), Gtk::ICON_SIZE_LARGE_TOOLBAR);

        tbShowHideSidePanels_managestate();
    }
}

/*
 * WARNING: Take care of the simpleEditor value when adding or modifying shortcut keys,
 *          since handleShortcutKey is now also triggered in simple editor mode
 */
bool EditorPanel::handleShortcutKey (GdkEventKey* event)
{

    bool ctrl = event->state & GDK_CONTROL_MASK;
    bool shift = event->state & GDK_SHIFT_MASK;
    bool alt = event->state & GDK_MOD1_MASK;
#ifdef __WIN32__
    bool altgr = event->state & GDK_MOD2_MASK;
#else
    bool altgr = event->state & GDK_MOD5_MASK;
#endif

    // Editor Layout
    switch (event->keyval) {
        case GDK_KEY_L:
            if (filmstripToggle) {
                filmstripToggle->set_active (!filmstripToggle->get_active());    // toggle filmstrip
            }

            if (ctrl) {
                hidehp->set_active (!hidehp->get_active());    // toggle History (left panel)
            }

            if (alt) {
                tbRightPanel_1->set_active (!tbRightPanel_1->get_active());    // toggle right panel
            }

            return true;
            break;

        case GDK_KEY_l:
            if (!shift && !alt /*&& !ctrl*/) {
                hidehp->set_active (!hidehp->get_active()); // toggle History (left panel)
                return true;
            }

            if (alt && !ctrl) { // toggle right panel
                tbRightPanel_1->set_active (!tbRightPanel_1->get_active());
                return true;
            }

            if (alt && ctrl) { // toggle left and right panels
                hidehp->set_active (!hidehp->get_active());
                tbRightPanel_1->set_active (!tbRightPanel_1->get_active());
                return true;
            }

            break;

        case GDK_KEY_m: // Maximize preview panel: hide top AND right AND history panels
            if (!ctrl && !alt) {
                toggleSidePanels();
                return true;
            }

            break;

        case GDK_KEY_M: // Maximize preview panel: hide top AND right AND history panels AND (fit image preview)
            if (!ctrl && !alt) {
                toggleSidePanelsZoomFit();
                return true;
            }

            break;
    }

    // Digits 6-9 are color labels (handled by the file browser), so the preview
    // background is changed with its button only.

    // Keys that must work in any keyboard layout.
    if (!alt && !altgr) {
        // [ and ] rotate with or without Ctrl (VK_OEM_4 / VK_OEM_6 on Windows).
        if (isLayoutKey(event, GDK_KEY_bracketright, 0xDD)) {
            tpc->coarse->rotateRight();
            return true;
        }

        if (isLayoutKey(event, GDK_KEY_bracketleft, 0xDB)) {
            tpc->coarse->rotateLeft();
            return true;
        }
    }

    if (!alt && !ctrl && !shift && !altgr) {
        if (isLayoutKey(event, GDK_KEY_backslash, 0xDC)) { // before / after
            beforeAfter->set_active (!beforeAfter->get_active());
            return true;
        }

        if (isLatinKey(event, 'J')) { // both clipping indicators on, or both off
            IndicateClippedPanel* clipped = iareapanel->imageArea->indClippedPanel;
            const viewstriplayout::ClipState now = {clipped->showClippedHighlights(), clipped->showClippedShadows()};
            const viewstriplayout::ClipState next = viewstriplayout::toggleBoth(now);
            if (next.highlights != now.highlights) {
                clipped->toggleClipped (true);
            }
            if (next.shadows != now.shadows) {
                clipped->toggleClipped (false);
            }
            return true;
        }

        if (isLatinKey(event, 'T')) { // the view strip over the photo
            viewStrip->toggle();
            return true;
        }

        if (isLatinKey(event, 'Z')) { // toggle fit / 100%
            if (std::fabs(iareapanel->imageArea->getZoom() - 1.0) < 1e-6) {
                iareapanel->imageArea->zoomPanel->zoomFitClicked();
            } else {
                iareapanel->imageArea->zoomPanel->zoom11Clicked();
            }
            return true;
        }

        if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
            if (event->keyval == GDK_KEY_Left) {
                EditorPanel::openPreviousEditorImage();
                return true;
            }

            if (event->keyval == GDK_KEY_Right) {
                EditorPanel::openNextEditorImage();
                return true;
            }
        }
    }

    if (!alt && ctrl && !altgr) {
        if (isLatinKey(event, 'F') && !shift) {
            tpc->focusToolSearch();
            return true;
        }

        if (isLatinKey(event, 'Z')) {
            if (shift) {
                history->redo ();
            } else {
                history->undo ();
            }
            return true;
        }

        if (isLatinKey(event, 'Y') && !shift) {
            history->redo ();
            return true;
        }

        if (isLatinKey(event, 'S')) {
            if (shift) {
                saveProfile();
                parent->showToast(M ("PROGRESSBAR_PROCESSING_PROFILESAVED"));
            } else if (!App::get().isGimpPlugin()) {
                saveAsPressed();
            }
            return true;
        }

        if (isLatinKey(event, 'E')) {
            if (!App::get().isGimpPlugin()) {
                if (shift) {
                    if (!App::get().isSimpleEditor()) {
                        exportPressed();
                    }
                } else {
                    sendToExternalPressed();
                }
            }
            return true;
        }

        if (isLatinKey(event, 'B') && !shift) {
            if (!App::get().isGimpPlugin() && !App::get().isSimpleEditor()) {
                queueImgPressed();
            }
            return true;
        }
    }

    if (!alt) {
        if (!ctrl) {
            // Normal
            switch (event->keyval) {
                case GDK_KEY_i:
                case GDK_KEY_I:
                    info->set_active (!info->get_active());
                    return true;

                case GDK_KEY_B:
                    beforeAfter->set_active (!beforeAfter->get_active());
                    return true;

                case GDK_KEY_plus:
                case GDK_KEY_equal:
                case GDK_KEY_KP_Add:
                    iareapanel->imageArea->zoomPanel->zoomInClicked();
                    return true;

                case GDK_KEY_minus:
                case GDK_KEY_underscore:
                case GDK_KEY_KP_Subtract:
                    iareapanel->imageArea->zoomPanel->zoomOutClicked();
                    return true;


                /*
                #ifndef __WIN32__
                                case GDK_KEY_9: // toggle background color of the preview
                                    iareapanel->imageArea->previewModePanel->togglebackColor();
                                    return true;
                #endif
                */
                // r is the crop key and g opens the catalog; the red and green
                // channel previews are available from their buttons.
                case GDK_KEY_b: //preview mode Blue
                    iareapanel->imageArea->previewModePanel->toggleB();
                    return true;

                case GDK_KEY_p: //preview mode Sharpening Contrast mask
                    iareapanel->imageArea->indClippedPanel->toggleSharpMask();
                    return true;

                case GDK_KEY_v: //preview mode Luminosity
                    iareapanel->imageArea->previewModePanel->toggleL();
                    return true;

                case GDK_KEY_F: //preview mode Focus Mask
                    iareapanel->imageArea->indClippedPanel->toggleFocusMask();
                    return true;

                case GDK_KEY_less:
                    iareapanel->imageArea->indClippedPanel->toggleClipped (false);
                    return true;

                case GDK_KEY_greater:
                    iareapanel->imageArea->indClippedPanel->toggleClipped (true);
                    return true;

                case GDK_KEY_f:
                    iareapanel->imageArea->zoomPanel->zoomFitCropClicked();
                    return true;

                case GDK_KEY_F5:
                    openThm->openDefaultViewer ((event->state & GDK_SHIFT_MASK) ? 2 : 1);
                    return true;

                case GDK_KEY_y: // synchronize filebrowser with image in Editor
                    if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
                        fPanel->fileCatalog->selectImage (fname, false);
                        return true;
                    }

                    break; // to avoid gcc complain

                // x is the reject key: the file browser moves the image to the trash.
            }
        } else {
            // With control
            // Ctrl+S, B, E, Z and Y are handled above in any keyboard layout.
            switch (event->keyval) {
                case GDK_KEY_F5:
                    openThm->openDefaultViewer (3);
                    return true;

                case GDK_KEY_f:
                case GDK_KEY_F:
                    // No action is performed to avoid Gtk-CRITICAL due to Locallab treeview when treeview isn't focused
                    return true;
            }
        } //if (!ctrl)
    } //if (!alt)

    if (alt) {
        switch (event->keyval) {
            case GDK_KEY_s:
                history->addBookmarkPressed ();
                setProgressStr (M ("PROGRESSBAR_SNAPSHOT_ADDED"));
                return true;

            case GDK_KEY_f:
                iareapanel->imageArea->zoomPanel->zoomFitClicked();
                return true;
        }
    }

    if (shift) {
        switch (event->keyval) {
            case GDK_KEY_F3: // open Previous image from Editor's perspective
                if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
                    EditorPanel::openPreviousEditorImage();
                    return true;
                }

                break; // to avoid gcc complain

            case GDK_KEY_F4: // open next image from Editor's perspective
                if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
                    EditorPanel::openNextEditorImage();
                    return true;
                }

                break; // to avoid gcc complain
        }
    }

    // Copy and paste of settings work on the photo of the editor, not on the filmstrip selection.
    {
        const char latin = isLatinKey(event, 'C') ? 'C' : (isLatinKey(event, 'V') ? 'V' : 0);
        switch (copysettings::keyAction(ctrl, shift, alt || altgr, latin, event->keyval == GDK_KEY_Insert)) {
            case copysettings::Key::CopyChosen:
                copyPhotoSettings (true);
                return true;

            case copysettings::Key::CopyAll:
                copyPhotoSettings (false);
                return true;

            case copysettings::Key::Paste:
                pastePhotoSettings ();
                return true;

            case copysettings::Key::None:
                break;
        }
    }

    if (tpc->getToolBar() && tpc->getToolBar()->handleShortcutKey (event)) {
        return true;
    }

    if (tpc->handleShortcutKey (event)) {
        return true;
    }

    if (!App::get().isSimpleEditor() && fPanel) {
        if (fPanel->handleShortcutKey (event)) {
            return true;
        }
    }

    return false;
}

void EditorPanel::showPhotoMenu ()
{
    photoMenuPaste->set_sensitive (settingsclipboard::filled() && ipc);
    photoMenu.popup_at_pointer (nullptr);
}

bool EditorPanel::photoSettings (rtengine::procparams::ProcParams& params)
{
    if (ipc) {
        // The editor's own settings: the photo's file is written only after the processing settles.
        ipc->getParams (&params);
        return true;
    }

    if (openThm) {
        params = openThm->getProcParams();
        return true;
    }

    return false;
}

void EditorPanel::copyPhotoSettings (bool choose)
{
    rtengine::procparams::ProcParams params;

    if (!photoSettings (params)) {
        return;
    }

    if (choose) {
        if (!settingsclipboard::copyChosen (parentWindow ? parentWindow : static_cast<Gtk::Window*> (get_toplevel()), params)) {
            return;
        }
    } else {
        settingsclipboard::copyAll (params);
    }

    if (parent) {
        parent->showToast (settingsclipboard::copiedText (!choose));
    }
}

void EditorPanel::pastePhotoSettings ()
{
    if (!ipc || !settingsclipboard::filled()) {
        return;
    }

    PartialProfile pp (true);

    if (settingsclipboard::forEditor (pp)) {
        // One step of the history, as the paste of the profile panel; the photo keeps its rating, label and trash.
        tpc->profileChange (&pp, rtengine::EvProfileChanged, M ("HISTORY_FROMCLIPBOARD"));
        if (parent) {
            parent->showToast (M ("COPYSETTINGS_TOAST_PASTED_ONE"));
        }
    }

    pp.deleteInstance();
}

void EditorPanel::procParamsChanged (Thumbnail* thm, int whoChangedIt, bool upgradeHint)
{

    if (whoChangedIt != EDITOR) {
        PartialProfile pp (true);
        pp.set (true);
        * (pp.pparams) = openThm->getProcParams();
        pp.pedited->locallab.spots.resize(pp.pparams->locallab.spots.size(), LocallabParamsEdited::LocallabSpotEdited(true));
        tpc->profileChange (&pp, rtengine::EvProfileChangeNotification, M ("PROGRESSDLG_PROFILECHANGEDINBROWSER"));
        pp.deleteInstance();
    }
}

int EditorPanel::saveRenderedImage(rtengine::IImagefloat* image, const Glib::ustring& filename, const SaveFormat& format, bool denoise)
{
    if (denoise) {
        if (!aidenoise::apply(*image, App::get().argv0(), this)) {
            return aiDenoiseFailed;
        }
        setProgressStr("GENERAL_SAVE");
    }

    if (format.format == "tif") {
        return image->saveAsTIFF(filename, format.tiffBits, format.tiffFloat, format.tiffUncompressed, format.bigTiff);
    }
    if (format.format == "png") {
        return image->saveAsPNG(filename, format.pngBits);
    }
    if (format.format == "jpg") {
        return image->saveAsJPEG(filename, format.jpegQuality, format.jpegSubSamp);
    }
    return 1;
}

bool EditorPanel::idle_saveImage (ProgressConnector<rtengine::IImagefloat*> *pc, Glib::ustring fname, SaveFormat sf, rtengine::procparams::ProcParams &pparams, bool denoise)
{
    rtengine::IImagefloat* img = pc->returnValue();
    delete pc;

    if ( img ) {
        setProgressStr (M ("GENERAL_SAVE"));
        setProgress (0.9f);

        ProgressConnector<int> *ld = new ProgressConnector<int>();
        img->setSaveProgressListener (parent->getProgressListener());

        ld->startFunc(sigc::bind(sigc::mem_fun(*this, &EditorPanel::saveRenderedImage), img, fname, sf, denoise),
                      sigc::bind(sigc::mem_fun(*this, &EditorPanel::idle_imageSaved), ld, img, fname, sf, pparams));
    } else {
        Glib::ustring msg_ = Glib::ustring ("<b>") + escapeHtmlChars(fname) + ": Error during image processing\n</b>";
        Gtk::MessageDialog msgd (*parent, msg_, true, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
        msgd.run ();

        send_to_external->set_sensitive(send_to_external->getEntryCount());
        isProcessing = false;
        saving = false;
        updateProgressPill();
    }

    rtengine::ImageSource* imgsrc = isrc->getImageSource ();
    imgsrc->setProgressListener (this);
    return false;
}

bool EditorPanel::idle_imageSaved (ProgressConnector<int> *pc, rtengine::IImagefloat* img, Glib::ustring fname, SaveFormat sf, rtengine::procparams::ProcParams &pparams)
{
    delete img;

    const int result = pc->returnValue();
    if (!result) {
        openThm->imageDeveloped ();
        parent->showToast(Glib::ustring::compose(M("MAIN_TOAST_SAVED"), Glib::path_get_basename(fname)));

        // save processing parameters, if needed
        if (sf.saveParams) {
            // We keep the extension to avoid overwriting the profile when we have
            // the same output filename with different extension
            pparams.save (fname + ".out" + App::PARAM_FILE_EXTENSION);
        }
    } else if (result == aiDenoiseFailed) {
        error(M("MAIN_MSG_AI_DENOISE_FAILED"), fname);
    } else {
        error (M ("MAIN_MSG_CANNOTSAVE"), fname);
    }

    send_to_external->set_sensitive(send_to_external->getEntryCount());

    parent->setProgressStr ("");
    parent->setProgress (0.);

    setProgressState (false);

    delete pc;
    SoundManager::playSoundAsync (App::get().options().sndBatchQueueDone);
    isProcessing = false;
    saving = false;
    updateProgressPill();
    return false;
}

BatchQueueEntry* EditorPanel::createBatchQueueEntry (bool aiDenoise)
{

    rtengine::procparams::ProcParams pparams;
    ipc->getParams (&pparams);
    exportchoice::applyAiDenoise(pparams, aiDenoise);
    //rtengine::ProcessingJob* job = rtengine::ProcessingJob::create (ipc->getInitialImage(), pparams);
    rtengine::ProcessingJob* job = rtengine::ProcessingJob::create (openThm->getFileName (), openThm->getType() == FT_Raw, pparams);
    int fullW = 0, fullH = 0;
    isrc->getImageSource()->getFullSize (fullW, fullH, pparams.coarse.rotate == 90 || pparams.coarse.rotate == 270 ? TR_R90 : TR_NONE);
    int prevh = BatchQueue::calcMaxThumbnailHeight();
    int prevw = int ((size_t)fullW * (size_t)prevh / (size_t)fullH);
    auto* entry = new BatchQueueEntry (job, pparams, openThm->getFileName(), prevw, prevh, openThm, App::get().options().overwriteOutputFile);
    entry->aiDenoise = aiDenoise;
    return entry;
}



void EditorPanel::saveAsPressed ()
{
    if (isProcessing || !ipc || !openThm) {
        return;
    }

    bool fnameOK = false;
    Glib::ustring fnameOut;

    SaveAsDialog* saveAsDialog;
    auto toplevel = static_cast<Gtk::Window*> (get_toplevel ());

    auto& options = App::get().mut_options();
    if (Glib::file_test (options.lastSaveAsPath, Glib::FILE_TEST_IS_DIR)) {
        saveAsDialog = new SaveAsDialog (options.lastSaveAsPath, toplevel);
    } else {
        saveAsDialog = new SaveAsDialog (PlacesBrowser::userPicturesDir (), toplevel);
    }

    saveAsDialog->set_default_size (options.saveAsDialogWidth, options.saveAsDialogHeight);
    saveAsDialog->setInitialFileName (lastSaveAsFileName);
    saveAsDialog->setImagePath (fname);

    do {
        int result = saveAsDialog->run ();

        // The SaveAsDialog ensure that a filename has been specified
        fnameOut = saveAsDialog->getFileName ();

        options.lastSaveAsPath = saveAsDialog->getDirectory ();
        saveAsDialog->get_size (options.saveAsDialogWidth, options.saveAsDialogHeight);
        options.autoSuffix = saveAsDialog->getAutoSuffix ();
        options.saveMethodNum = saveAsDialog->getSaveMethodNum ();
        lastSaveAsFileName = Glib::path_get_basename (removeExtension (fnameOut));
        SaveFormat sf = saveAsDialog->getFormat ();
        options.saveFormat = sf;
        options.forceFormatOpts = saveAsDialog->getForceFormatOpts ();

        if (result != Gtk::RESPONSE_OK) {
            break;
        }

        if (saveAsDialog->getImmediately ()) {
            // separate filename and the path to the destination directory
            Glib::ustring dstdir = Glib::path_get_dirname (fnameOut);
            Glib::ustring dstfname = Glib::path_get_basename (removeExtension (fnameOut));
            Glib::ustring dstext = getExtension (fnameOut);

            if (saveAsDialog->getAutoSuffix()) {

                Glib::ustring fnameTemp;

                for (int tries = 0; tries < 100; tries++) {
                    if (tries == 0) {
                        fnameTemp = Glib::ustring::compose ("%1.%2", Glib::build_filename (dstdir,  dstfname), dstext);
                    } else {
                        fnameTemp = Glib::ustring::compose ("%1-%2.%3", Glib::build_filename (dstdir,  dstfname), tries, dstext);
                    }

                    if (!Glib::file_test (fnameTemp, Glib::FILE_TEST_EXISTS)) {
                        fnameOut = fnameTemp;
                        fnameOK = true;
                        break;
                    }
                }
            }

            // check if it exists
            if (!fnameOK) {
                fnameOK = confirmOverwrite (*saveAsDialog, fnameOut);
            }

            if (fnameOK) {
                isProcessing = true;
                // The render reports to the window's bar; the pill then shows the AI and writing steps.
                saving = true;
                setprogressStrUI(0.0, "PROGRESSBAR_PROCESSING", progressLabel, progressText);
                updateProgressPill();
                // save image
                rtengine::procparams::ProcParams pparams;
                ipc->getParams (&pparams);
                const bool denoise = saveAsDialog->getAiDenoise();
                exportchoice::applyAiDenoise(pparams, denoise);
                rtengine::ProcessingJob* job = rtengine::ProcessingJob::create (ipc->getInitialImage(), pparams);

                ProgressConnector<rtengine::IImagefloat*> *ld = new ProgressConnector<rtengine::IImagefloat*>();
                ld->startFunc (sigc::bind (sigc::ptr_fun (&rtengine::processImage), job, err, parent->getProgressListener(), false ),
                               sigc::bind (sigc::mem_fun ( *this, &EditorPanel::idle_saveImage ), ld, fnameOut, sf, pparams, denoise));
                send_to_external->set_sensitive(false);
            }
        } else {
            BatchQueueEntry* bqe = createBatchQueueEntry (saveAsDialog->getAiDenoise());
            bqe->outFileName = fnameOut;
            bqe->saveFormat = saveAsDialog->getFormat ();
            bqe->overwriteFile = !saveAsDialog->getAutoSuffix();
            bqe->forceFormatOpts = saveAsDialog->getForceFormatOpts ();
            parent->addBatchQueueJob (bqe, saveAsDialog->getToHeadOfQueue ());
            parent->showToast(M("MAIN_TOAST_QUEUED"));
            fnameOK = true;
        }

        // ask parent to redraw file browser
        // ... or does it automatically when the tab is switched to it
    } while (!fnameOK);

    saveAsDialog->hide();

    delete saveAsDialog;
}

void EditorPanel::exportPressed ()
{
    if (!ipc || !openThm) {
        return;
    }

    ExportDialog dlg(getToplevelWindow(this), 1);
    if (dlg.run() != Gtk::RESPONSE_OK || !ipc || !openThm) {
        return;
    }
    dlg.store();
    dlg.hide();
    saveProfile ();
    parent->exportBatchQueueJobs (std::vector<BatchQueueEntry*>{createBatchQueueEntry (dlg.aiDenoise())});
}

void EditorPanel::queueImgPressed ()
{
    if (!ipc || !openThm) {
        return;
    }

    saveProfile ();
    parent->addBatchQueueJob (createBatchQueueEntry ());
    parent->showToast(M("MAIN_TOAST_QUEUED"));
}

void EditorPanel::sendToExternal()
{
    if (!ipc || !openThm) {
        return;
    }

    // develop image
    rtengine::procparams::ProcParams pparams;
    ipc->getParams (&pparams);
    if (App::get().options().editor_bypass_output_profile) {
        pparams.icm.outputProfile = rtengine::procparams::ColorManagementParams::NoProfileString;
    }

    if (!cached_exported_filename.empty() && cached_exported_image == ipc->getInitialImage() && pparams == cached_exported_pparams && Glib::file_test(cached_exported_filename, Glib::FILE_TEST_IS_REGULAR)) {
        idle_sentToGimp(nullptr, nullptr, cached_exported_filename);
        return;
    }

    cached_exported_image = ipc->getInitialImage();
    cached_exported_pparams = pparams;
    cached_exported_filename.clear();
    rtengine::ProcessingJob* job = rtengine::ProcessingJob::create (ipc->getInitialImage(), pparams);
    ProgressConnector<rtengine::IImagefloat*> *ld = new ProgressConnector<rtengine::IImagefloat*>();
    ld->startFunc (sigc::bind (sigc::ptr_fun (&rtengine::processImage), job, err, parent->getProgressListener(), false ),
                   sigc::bind (sigc::mem_fun ( *this, &EditorPanel::idle_sendToGimp ), ld, openThm->getFileName() ));
    send_to_external->set_sensitive(false);
}

void EditorPanel::sendToExternalChanged(int)
{
    int index = send_to_external->getSelected();
    auto& options = App::get().mut_options();
    if (index >= 0 && static_cast<unsigned>(index) == options.externalEditors.size()) {
        index = -1;
    }
    options.externalEditorIndex = index;
    if (externalEditorChangedSignal) {
        externalEditorChangedSignal->emit();
    }
}

void EditorPanel::sendToExternalPressed()
{
    const auto& options = App::get().options();
    if (options.externalEditorIndex == -1) {
        // "Other" external editor. Show app chooser dialog to let user pick.
        RTAppChooserDialog *dialog = getAppChooserDialog();
        dialog->show();
    } else {
        struct ExternalEditor editor = options.externalEditors.at(options.externalEditorIndex);
        external_editor_info = {
            editor.name,
            editor.command,
            editor.native_command};
        sendToExternal();
    }
}


bool EditorPanel::saveImmediately (const Glib::ustring &filename, const SaveFormat &sf)
{
    rtengine::procparams::ProcParams pparams;
    ipc->getParams (&pparams);

    rtengine::ProcessingJob *job = rtengine::ProcessingJob::create (ipc->getInitialImage(), pparams);

    // save immediately
    rtengine::IImagefloat *img = rtengine::processImage (job, err, nullptr, false);

    int err = 0;

    if (App::get().isGimpPlugin()) {
        err = img->saveAsTIFF (filename, 32, true, true);
    } else if (sf.format == "tif") {
        err = img->saveAsTIFF (filename, sf.tiffBits, sf.tiffFloat, sf.tiffUncompressed, sf.bigTiff);
    } else if (sf.format == "png") {
        err = img->saveAsPNG (filename, sf.pngBits);
    } else if (sf.format == "jpg") {
        err = img->saveAsJPEG (filename, sf.jpegQuality, sf.jpegSubSamp);
    } else {
        err = 1;
    }

    delete img;
    return !err;
}


void EditorPanel::openPreviousEditorImage()
{
    if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
        fPanel->fileCatalog->openNextPreviousEditorImage (fname, NAV_PREVIOUS);
    }
}

void EditorPanel::openNextEditorImage()
{
    if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
        fPanel->fileCatalog->openNextPreviousEditorImage (fname, NAV_NEXT);
    }
}

void EditorPanel::syncFileBrowser()   // synchronize filebrowser with image in Editor
{
    if (!App::get().isSimpleEditor() && fPanel && !fname.empty()) {
        fPanel->fileCatalog->selectImage (fname, false);
    }
}

ExternalEditorChangedSignal * EditorPanel::getExternalEditorChangedSignal()
{
    return externalEditorChangedSignal;
}

void EditorPanel::setExternalEditorChangedSignal(ExternalEditorChangedSignal *signal)
{
    if (externalEditorChangedSignal) {
        externalEditorChangedSignalConnection.disconnect();
    }
    externalEditorChangedSignal = signal;
    if (signal) {
        externalEditorChangedSignalConnection = signal->connect(
                sigc::mem_fun(*this, &EditorPanel::updateExternalEditorSelection));
    }
}

void EditorPanel::histogramProfile_toggled()
{
    auto& options = App::get().mut_options();
    options.rtSettings.HistogramWorking = toggleHistogramProfile->get_active();
    colorMgmtToolBar->updateHistogram();
}

bool EditorPanel::idle_sendToGimp ( ProgressConnector<rtengine::IImagefloat*> *pc, Glib::ustring fname)
{

    rtengine::IImagefloat* img = pc->returnValue();
    delete pc;

    const auto& options = App::get().options();
    if (img) {
        // get file name base
        Glib::ustring shortname = removeExtension(Glib::path_get_basename(fname));
        Glib::ustring dirname;
        switch (options.editor_out_dir) {
        case Options::EDITOR_OUT_DIR_CURRENT:
            dirname = Glib::path_get_dirname(fname);
            break;
        case Options::EDITOR_OUT_DIR_CUSTOM:
            dirname = options.editor_custom_out_dir;
            break;
        default: // Options::EDITOR_OUT_DIR_TEMP
            dirname = getTmpDirectory();
            break;
        }
        Glib::ustring fullFileName = Glib::build_filename(dirname, shortname);

        SaveFormat sf;
        sf.format = "tif";
        if (options.editor_float32) {
            sf.tiffBits = 32;
            sf.tiffFloat = true;
        } else {
            sf.tiffBits = 16;
            sf.tiffFloat = false;
        }

        sf.tiffUncompressed = true;
        sf.saveParams = true;

        Glib::ustring fileName = Glib::ustring::compose ("%1.%2", fullFileName, sf.format);

        // TODO: Just list all file with a suitable name instead of brute force...
        int tries = 1;
        while (Glib::file_test (fileName, Glib::FILE_TEST_EXISTS) && tries < 1000) {
            fileName = Glib::ustring::compose ("%1-%2.%3", fullFileName, tries, sf.format);
            tries++;
        }

        if (tries == 1000) {
            delete img;
            return false;
        }

        ProgressConnector<int> *ld = new ProgressConnector<int>();
        img->setSaveProgressListener (parent->getProgressListener());
        ld->startFunc (sigc::bind (sigc::mem_fun (img, &rtengine::IImagefloat::saveAsTIFF), fileName, sf.tiffBits, sf.tiffFloat, sf.tiffUncompressed, sf.bigTiff),
                       sigc::bind (sigc::mem_fun (*this, &EditorPanel::idle_sentToGimp), ld, img, fileName));
    } else {
        Glib::ustring msg_ = Glib::ustring ("<b> Error during image processing\n</b>");
        Gtk::MessageDialog msgd (*parent, msg_, true, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
        msgd.run ();
        send_to_external->set_sensitive(send_to_external->getEntryCount());
    }

    return false;
}

bool EditorPanel::idle_sentToGimp (ProgressConnector<int> *pc, rtengine::IImagefloat* img, Glib::ustring filename)
{
    if (img) {
        delete img;
        cached_exported_filename = filename;
    }
    int errore = 0;
    setProgressState(false);
    if (pc) {
        errore = pc->returnValue();
        delete pc;
    }

    if ((!img && Glib::file_test(filename, Glib::FILE_TEST_IS_REGULAR)) || (img && !errore)) {
        send_to_external->set_sensitive(send_to_external->getEntryCount());
        parent->setProgressStr ("");
        parent->setProgress (0.);
        bool success = false;

        setUserOnlyPermission(Gio::File::create_for_path(filename), false);

        success = ExtProgStore::openInExternalEditor(filename, external_editor_info);

        if (!success) {
            Gtk::MessageDialog msgd (*parent, M ("MAIN_MSG_CANNOTSTARTEDITOR"), false, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
            msgd.set_secondary_text (M ("MAIN_MSG_CANNOTSTARTEDITOR_SECONDARY"));
            msgd.set_title (M ("MAIN_BUTTON_SENDTOEDITOR"));
            msgd.run ();
        }
    }

    return false;
}

RTAppChooserDialog *EditorPanel::getAppChooserDialog()
{
    if (!app_chooser_dialog.get()) {
        app_chooser_dialog.reset(new RTAppChooserDialog("image/tiff"));
        app_chooser_dialog->signal_response().connect(
            sigc::mem_fun(*this, &EditorPanel::onAppChooserDialogResponse)
        );
        app_chooser_dialog->set_modal();
    }

    return app_chooser_dialog.get();
}

void EditorPanel::onAppChooserDialogResponse(int responseId)
{
    switch (responseId) {
        case Gtk::RESPONSE_OK: {
            getAppChooserDialog()->close();
            const auto app_info = getAppChooserDialog()->get_app_info();
            external_editor_info = {
                app_info->get_name(),
                app_info->get_commandline(),
                false};
            sendToExternal();
            break;
        }
        case Gtk::RESPONSE_CANCEL:
        case Gtk::RESPONSE_CLOSE:
            getAppChooserDialog()->close();
            break;
        default:
            break;
    }
}

void EditorPanel::updateExternalEditorSelection()
{
    const auto& options = App::get().options();
    int index = send_to_external->getSelected();
    if (index >= 0 && static_cast<unsigned>(index) == options.externalEditors.size()) {
        index = -1;
    }
    if (options.externalEditorIndex != index) {
        send_to_external->setSelected(
            options.externalEditorIndex >= 0 ? options.externalEditorIndex : options.externalEditors.size());
    }
}

void EditorPanel::historyBeforeLineChanged (const rtengine::procparams::ProcParams& params)
{

    if (beforeIpc) {
        ProcParams* pparams = beforeIpc->beginUpdateParams ();
        *pparams = params;
        beforeIpc->endUpdateParams (rtengine::EvProfileChanged);  // starts the IPC processing
    }
}

void EditorPanel::beforeAfterToggled ()
{
    if (Gtk::ToggleButton* compare = history->compareButton()) {
        if (compare->get_active() != beforeAfter->get_active()) {
            compare->set_active (beforeAfter->get_active());
        }
    }

    if (!ipc) {
        return;
    }

    // The view shrank the photo to half the width; leaving it gives the photo its room back,
    // unless the user zoomed in meanwhile.
    iareapanel->imageArea->setFitOnResize (beforeIarea && !beforeAfter->get_active() &&
        comparezoom::fitAgain (iareapanel->imageArea->getZoom(), beforeIarea->imageArea->getFitZoom(),
                               iareapanel->imageArea->getFitZoom()));

    removeIfThere (beforeAfterBox,  beforeBox, false);
    removeIfThere (afterBox,  afterHeaderBox, false);

    if (beforeIarea) {
        if (beforeIpc) {
            beforeIpc->stopProcessing ();
        }

        iareapanel->setBeforeAfterViews (nullptr, iareapanel);
        iareapanel->imageArea->iLinkedImageArea = nullptr;
        delete beforeIarea;
        beforeIarea = nullptr;

        if (beforeIpc) {
            beforeIpc->setPreviewImageListener (nullptr);
        }

        delete beforePreviewHandler;
        beforePreviewHandler = nullptr;

        if (beforeIpc) {
            rtengine::StagedImageProcessor::destroy (beforeIpc);
        }

        beforeIpc = nullptr;
    }

    if (beforeAfter->get_active ()) {

        int errorCode = 0;
        rtengine::InitialImage *beforeImg = rtengine::InitialImage::load ( isrc->getImageSource ()->getFileName(),  openThm->getType() == FT_Raw, &errorCode, nullptr);

        if ( !beforeImg || errorCode ) {
            return;
        }

        beforeIarea = new ImageAreaPanel ();

        int HeaderBoxHeight = 17;

        beforeLabel = Gtk::manage (new Gtk::Label ());
        beforeLabel->set_markup (Glib::ustring ("<b>") + M ("GENERAL_BEFORE") + "</b>");
        tbBeforeLock = Gtk::manage (new Gtk::ToggleButton ());
        tbBeforeLock->set_relief(Gtk::RELIEF_NONE);
        tbBeforeLock->set_tooltip_markup (M ("MAIN_TOOLTIP_BEFOREAFTERLOCK"));
        tbBeforeLock->signal_toggled().connect ( sigc::mem_fun (*this, &EditorPanel::tbBeforeLock_toggled) );
        beforeHeaderBox = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL));
        beforeHeaderBox->get_style_context()->add_class("smallbuttonbox");
        beforeHeaderBox->pack_end (*tbBeforeLock, Gtk::PACK_SHRINK, 2);
        beforeHeaderBox->pack_end (*beforeLabel, Gtk::PACK_SHRINK, 2);
        beforeHeaderBox->set_size_request (0, HeaderBoxHeight);

        history->blistenerLock ? tbBeforeLock->set_image (*iBeforeLockON) : tbBeforeLock->set_image (*iBeforeLockOFF);
        tbBeforeLock->set_active (history->blistenerLock);

        beforeBox = Gtk::manage (new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
        beforeBox->pack_start (*beforeHeaderBox, Gtk::PACK_SHRINK, 2);
        beforeBox->pack_start (*beforeIarea);

        afterLabel = Gtk::manage (new Gtk::Label ());
        afterLabel->set_markup (Glib::ustring ("<b>") + M ("GENERAL_AFTER") + "</b>");
        afterHeaderBox = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL));
        afterHeaderBox->set_size_request (0, HeaderBoxHeight);
        afterHeaderBox->pack_end (*afterLabel, Gtk::PACK_SHRINK, 2);
        afterBox->pack_start (*afterHeaderBox, Gtk::PACK_SHRINK, 2);
        afterBox->reorder_child (*afterHeaderBox, 0);

        beforeAfterBox->pack_start (*beforeBox);
        beforeAfterBox->reorder_child (*beforeBox, 0);
        beforeAfterBox->show_all ();

        beforePreviewHandler = new PreviewHandler ();

        beforeIpc = rtengine::StagedImageProcessor::create (beforeImg);
        beforeIpc->setPreviewScale (10);
        beforeIpc->setPreviewImageListener (beforePreviewHandler);
        Glib::ustring monitorProfile;
        rtengine::RenderingIntent intent;
        ipc->getMonitorProfile(monitorProfile, intent);
        beforeIpc->setMonitorProfile(monitorProfile, intent);

        beforeIarea->imageArea->setPreviewHandler (beforePreviewHandler);
        beforeIarea->imageArea->setImProcCoordinator (beforeIpc);

        beforeIarea->imageArea->setPreviewModePanel (iareapanel->imageArea->previewModePanel);
        beforeIarea->imageArea->setIndicateClippedPanel (iareapanel->imageArea->indClippedPanel);
        iareapanel->imageArea->iLinkedImageArea = beforeIarea->imageArea;

        iareapanel->setBeforeAfterViews (beforeIarea, iareapanel);
        beforeIarea->setBeforeAfterViews (beforeIarea, iareapanel);

        rtengine::procparams::ProcParams params;

        if (history->getBeforeLineParams (params)) {
            historyBeforeLineChanged (params);
        }
    }
}

void EditorPanel::tbBeforeLock_toggled ()
{
    history->blistenerLock = tbBeforeLock->get_active();
    tbBeforeLock->get_active() ? tbBeforeLock->set_image (*iBeforeLockON) : tbBeforeLock->set_image (*iBeforeLockOFF);
}

void EditorPanel::histogramChanged(
    const LUTu& histRed,
    const LUTu& histGreen,
    const LUTu& histBlue,
    const LUTu& histLuma,
    const LUTu& histToneCurve,
    const LUTu& histLCurve,
    const LUTu& histCCurve,
    const LUTu& histLCAM,
    const LUTu& histCCAM,
    const LUTu& histRedRaw,
    const LUTu& histGreenRaw,
    const LUTu& histBlueRaw,
    const LUTu& histChroma,
    const LUTu& histLRETI,
    int vectorscopeScale,
    const array2D<int>& vectorscopeHC,
    const array2D<int>& vectorscopeHS,
    int waveformScale,
    const array2D<int>& waveformRed,
    const array2D<int>& waveformGreen,
    const array2D<int>& waveformBlue,
    const array2D<int>& waveformLuma
)
{
    if (histogramPanel) {
        histogramPanel->histogramChanged(histRed, histGreen, histBlue, histLuma, histChroma, histRedRaw, histGreenRaw, histBlueRaw, vectorscopeScale, vectorscopeHC, vectorscopeHS, waveformScale, waveformRed, waveformGreen, waveformBlue, waveformLuma);
    }

    tpc->updateCurveBackgroundHistogram(histToneCurve, histLCurve, histCCurve, histLCAM, histCCAM, histRed, histGreen, histBlue, histLuma, histLRETI);
}

void EditorPanel::setObservable(rtengine::HistogramObservable* observable)
{
    histogram_observable = observable;
}

bool EditorPanel::updateHistogram(void) const
{
    return histogram_scope_type == ScopeType::HISTOGRAM
        || histogram_scope_type == ScopeType::NONE;
}

bool EditorPanel::updateHistogramRaw(void) const
{
    return histogram_scope_type == ScopeType::HISTOGRAM_RAW
        || histogram_scope_type == ScopeType::NONE;
}

bool EditorPanel::updateVectorscopeHC(void) const
{
    return
        histogram_scope_type == ScopeType::VECTORSCOPE_HC
        || histogram_scope_type == ScopeType::NONE;
}

bool EditorPanel::updateVectorscopeHS(void) const
{
    return
        histogram_scope_type == ScopeType::VECTORSCOPE_HS
        || histogram_scope_type == ScopeType::NONE;
}

bool EditorPanel::updateWaveform(void) const
{
    return histogram_scope_type == ScopeType::WAVEFORM
        || histogram_scope_type == ScopeType::PARADE
        || histogram_scope_type == ScopeType::NONE;
}

void EditorPanel::scopeTypeChanged(ScopeType new_type)
{
    histogram_scope_type = new_type;

    if (!histogram_observable) {
        return;
    }

    // Make sure the new scope is updated since we only actively update the
    // current scope.
    switch (new_type) {
        case ScopeType::HISTOGRAM:
            histogram_observable->requestUpdateHistogram();
            break;
        case ScopeType::HISTOGRAM_RAW:
            histogram_observable->requestUpdateHistogramRaw();
            break;
        case ScopeType::VECTORSCOPE_HC:
            histogram_observable->requestUpdateVectorscopeHC();
            break;
        case ScopeType::VECTORSCOPE_HS:
            histogram_observable->requestUpdateVectorscopeHS();
            break;
        case ScopeType::PARADE:
        case ScopeType::WAVEFORM:
            histogram_observable->requestUpdateWaveform();
            break;
        case ScopeType::NONE:
            break;
    }
}

bool EditorPanel::CheckSidePanelsVisibility()
{
    if (filmstripToggle) {
        return filmstripToggle->get_active() || tbRightPanel_1->get_active() || hidehp->get_active();
    }

    return tbRightPanel_1->get_active() || hidehp->get_active();
}

void EditorPanel::toggleSidePanels()
{
    // Maximize preview panel:
    // toggle top AND right AND history panels

    bool bAllSidePanelsVisible;
    bAllSidePanelsVisible = CheckSidePanelsVisibility();

    if (filmstripToggle) {
        filmstripToggle->set_active (!bAllSidePanelsVisible);
    }

    tbRightPanel_1->set_active (!bAllSidePanelsVisible);
    hidehp->set_active (!bAllSidePanelsVisible);

    if (!bAllSidePanelsVisible) {
        tbShowHideSidePanels->set_image (*iShowHideSidePanels);
    } else {
        tbShowHideSidePanels->set_image (*iShowHideSidePanels_exit);
    }
}

void EditorPanel::toggleSidePanelsZoomFit()
{
    toggleSidePanels();

    // fit image preview
    // !!! TODO this does not want to work... seems to have an effect on a subsequent key press
    // iarea->imageArea->zoomPanel->zoomFitClicked();
}

void EditorPanel::tbShowHideSidePanels_managestate()
{
    bool bAllSidePanelsVisible;
    bAllSidePanelsVisible = CheckSidePanelsVisibility();
    ShowHideSidePanelsconn.block (true);

    tbShowHideSidePanels->set_active (!bAllSidePanelsVisible);

    ShowHideSidePanelsconn.block (false);
}

void EditorPanel::updateExternalEditorWidget(int selectedIndex, const std::vector<ExternalEditor> &editors)
{
    // Remove the editors.
    while (send_to_external->getEntryCount()) {
        send_to_external->removeEntry(send_to_external->getEntryCount() - 1);
    }

    // Create new radio button group because they cannot be reused: https://developer-old.gnome.org/gtkmm/3.16/classGtk_1_1RadioButtonGroup.html#details.
    send_to_external_radio_group = Gtk::RadioButtonGroup();

    // Add the editors.
    for (unsigned i = 0; i < editors.size(); i++) {
        const auto & name = editors[i].name.empty() ? Glib::ustring(" ") : editors[i].name;
        if (!editors[i].icon_serialized.empty()) {
            Glib::RefPtr<Gio::Icon> gioIcon;
            GError *e = nullptr;
            GVariant *icon_variant = g_variant_parse(
                nullptr, editors[i].icon_serialized.c_str(), nullptr, nullptr, &e);

            if (e) {
                std::cerr
                    << "Error loading external editor icon from \""
                    << editors[i].icon_serialized << "\": " << e->message
                    << std::endl;
                gioIcon = Glib::RefPtr<Gio::Icon>();
            } else {
                gioIcon = Gio::Icon::deserialize(Glib::VariantBase(icon_variant));
            }

            send_to_external->insertEntry(i, gioIcon, name, &send_to_external_radio_group);
        } else {
            send_to_external->insertEntry(i, "palette-brush", name, &send_to_external_radio_group);
        }
    }

#ifndef __APPLE__
    send_to_external->addEntry("palette-brush", M("GENERAL_OTHER"), &send_to_external_radio_group);
#endif
    send_to_external->set_sensitive(send_to_external->getEntryCount());
    send_to_external->setSelected(selectedIndex);
    send_to_external->show();
}

void EditorPanel::updateProfiles (const Glib::ustring &printerProfile, rtengine::RenderingIntent printerIntent, bool printerBPC)
{
}

void EditorPanel::updateTPVScrollbar (bool hide)
{
    tpc->updateTPVScrollbar (hide);
}

void EditorPanel::updateHistogramPosition (int oldPosition, int newPosition)
{
    static_cast<void>(oldPosition);

    // The frame (header and histogram) sits at the top of the left or the right paned. Without a
    // histogram it stays in the right one, hidden, and the paned gives all room to the tools.
    Gtk::Paned* const target = newPosition == 1 ? leftbox : vboxright;

    if (histogramFrame->get_parent() != target) {
        histogramFrame->reference();
        removeIfThere (leftbox, histogramFrame, false);
        removeIfThere (vboxright, histogramFrame, false);
        target->pack1 (*histogramFrame, false, false);
        histogramFrame->unreference();
    }

    if (newPosition == 0) {
        if (histogramPanel) {
            // The menu's items belong to the panel: close the menu and let them go with it.
            histogramMenuButton->set_active(false);
            histogramMenuFrame->remove(histogramPanel->menuContent());
            histogramMenuButton->set_sensitive(false);
            delete histogramPanel;
            histogramPanel = nullptr;
        }

        histogramFrame->hide();
    } else {
        if (!histogramPanel) {
            histogramPanel = Gtk::manage (new HistogramPanel ());
            histogramFrame->pack_start (*histogramPanel, Gtk::PACK_EXPAND_WIDGET);
            histogramMenuFrame->add(histogramPanel->menuContent());
            histogramMenuButton->set_sensitive(true);
        }

        histogramPanel->reorder (newPosition == 1 ? Gtk::POS_LEFT : Gtk::POS_RIGHT);
        histogramPanel->setPanelListener(this);
        histogramPanel->set_no_show_all(true);
        histogramFrame->show();
        setHistogramCollapsed(App::get().options().histogramCollapsed);
    }

    iareapanel->imageArea->setPointerMotionHListener (histogramPanel);
}

void EditorPanel::setHistogramCollapsed(bool collapsed)
{
    App::get().mut_options().histogramCollapsed = collapsed;
    histogramHeaderArrow->set_from_icon_name(collapsed ? "expander-closed-small" : "expander-open-small");

    if (!histogramPanel) {
        return;
    }

    histogramPanel->set_visible(!collapsed);
    histogramInfo->set_visible(!collapsed && histogramInfoFilled);

    // The paned keeps its position when a child shrinks, so it is moved by hand: up to the header
    // when folding, back to the remembered height when unfolding.
    auto* const paned = dynamic_cast<Gtk::Paned*>(histogramFrame->get_parent());

    if (!paned) {
        return;
    }

    if (collapsed) {
        int minimum = 0;
        int natural = 0;
        histogramFrame->get_preferred_height(minimum, natural);
        paned->set_position(minimum);
    } else {
        paned->set_position(App::get().options().histogramHeight);
    }
}

void EditorPanel::foldLeftSection(bool presets, bool folded)
{
    Options& options = App::get().mut_options();

    // The divider the user placed is the one with both sections open.
    if (!options.presetsCollapsed && !options.historyCollapsed && leftsubpaned->get_allocated_height() >= 100) {
        historyDivider = leftsubpaned->get_position();
    }

    (presets ? options.presetsCollapsed : options.historyCollapsed) = folded;
    applyLeftFolds();
}

void EditorPanel::applyLeftFolds()
{
    const Options& options = App::get().options();

    // A folded section keeps its heading's height when the window grows: the other one takes the rest.
    leftsubpaned->child_property_resize(*leftsubpaned->get_child1()) = historyfold::presetsResize(options.presetsCollapsed);
    leftsubpaned->child_property_resize(*history) = historyfold::historyResize(options.presetsCollapsed);
    leftsubpaned->set_position(historyfold::dividerPosition(options.presetsCollapsed, options.historyCollapsed,
                                                            historyDivider, leftsubpaned->get_allocated_height(),
                                                            defaultHistoryHeight()));
}

int EditorPanel::defaultHistoryHeight() const
{
    // The heading, about six steps and the snapshots.
    return RTScalable::scalePixelSize(260);
}

void EditorPanel::updateToolPanelToolLocations(
    const std::vector<Glib::ustring> &favorites, bool cloneFavoriteTools)
{
    if (tpc) {
        tpc->updateToolLocations(favorites, cloneFavoriteTools);
    }
}

void EditorPanel::defaultMonitorProfileChanged (const Glib::ustring &profile_name, bool auto_monitor_profile)
{
    colorMgmtToolBar->defaultMonitorProfileChanged (profile_name, auto_monitor_profile);
}


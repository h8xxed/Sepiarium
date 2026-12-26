/*
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2004-2010 Gabor Horvath <hgabor@rawtherapee.com>
 *  Copyright (c) 2011 Michael Ezra <www.michaelezra.com>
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
#include "filecatalog.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <iterator>
#include <iostream>
#include <iomanip>
#include <mutex>

#include <glib/gstdio.h>

#include "rtengine/rt_math.h"
#include "rtengine/procparams.h"

#include "batchqueue.h"
#include "batchqueueentry.h"
#include "cachemanager.h"
#include "coarsepanel.h"
#include "filepanel.h"
#include "guiutils.h"
#include "idlebudget.h"
#include "inspector.h"
#include "libraryscan.h"
#include "librarysources.h"
#include "multilangmgr.h"
#include "options.h"
#include "pathutils.h"
#include "placesbrowser.h"
#include "rtimage.h"
#include "rtscalable.h"
#include "thumbimageupdater.h"
#include "thumbnail.h"
#include "toolbar.h"
#include "exportchoice.h"
#include "windows/exportdlg.h"
#include "windows/renamedlg.h"

using namespace std;

namespace {

const std::array<const char*, 6> selectionColorNames = {
    "FILEBROWSER_SELECTION_NOLABEL", "FILEBROWSER_SELECTION_RED", "FILEBROWSER_SELECTION_YELLOW",
    "FILEBROWSER_SELECTION_GREEN", "FILEBROWSER_SELECTION_BLUE", "FILEBROWSER_SELECTION_PURPLE"
};

// The menu of a button of the row above the grid: rows in a column. The grid between the popover and the column
// keeps it clear of themes that pull the first box of a popover to its edges (TooWaBlue: "popover > box").
Gtk::Box* addPopover(Gtk::MenuButton& button)
{
    auto* const popover = Gtk::manage(new Gtk::Popover());
    auto* const frame = Gtk::manage(new Gtk::Grid());
    auto* const rows = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, RTScalable::scalePixelSize(8)));
    rows->set_margin_start(RTScalable::scalePixelSize(10));
    rows->set_margin_end(RTScalable::scalePixelSize(10));
    rows->set_margin_top(RTScalable::scalePixelSize(10));
    rows->set_margin_bottom(RTScalable::scalePixelSize(10));
    frame->add(*rows);
    popover->add(*frame);
    button.set_popover(*popover);
    return rows;
}

Gtk::Box* addSlot(Gtk::Box& rows, Gtk::Orientation orientation, int spacing)
{
    auto* const slot = Gtk::manage(new Gtk::Box(orientation, RTScalable::scalePixelSize(spacing)));
    rows.pack_start(*slot, Gtk::PACK_SHRINK);
    return slot;
}

void addRowSeparator(Gtk::Box& rows)
{
    rows.pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_HORIZONTAL)), Gtk::PACK_SHRINK);
}

// Time one main loop iteration may spend handing files to the preview loader. Each hand-over wakes a loader thread
// and takes around 0.1 ms, so 5 000 of them at once held the window for half a second.
constexpr gint64 FEED_SLICE_US = 10000;

// Workers left behind on a walk that does not return (a disk spinning up, a network folder that does not answer).
// Each one exits when its call returns; above this many, a new job waits for the current worker instead.
constexpr int MAX_ABANDONED_WALKS = 4;
std::atomic<int> abandonedWalks{0};

bool sameRoot(const Glib::ustring& a, const Glib::ustring& b)
{
    return LibrarySources::normalize(a).casefold() == LibrarySources::normalize(b).casefold();
}

bool containsRoot(const std::vector<Glib::ustring>& roots, const Glib::ustring& root)
{
    for (const auto& other : roots) {
        if (sameRoot(other, root)) {
            return true;
        }
    }
    return false;
}

bool insideAny(const Glib::ustring& path, const std::vector<Glib::ustring>& roots)
{
    for (const auto& root : roots) {
        if (LibrarySources::isInside(path, root)) {
            return true;
        }
    }
    return false;
}

// Keeps the first spelling and order; drops empty roots, repeated roots and roots inside another root.
std::vector<Glib::ustring> disjointRoots(const std::vector<Glib::ustring>& roots)
{
    std::vector<Glib::ustring> disjoint;
    for (const auto& root : roots) {
        if (root.empty()) {
            continue;
        }
        bool covered = false;
        for (const auto& other : roots) {
            if (&other == &root || other.empty()) {
                continue;
            }
            const bool same = LibrarySources::isInside(root, other) && LibrarySources::isInside(other, root);
            if (same ? (&other < &root) : LibrarySources::isInside(root, other)) {
                covered = true;
                break;
            }
        }
        if (!covered) {
            disjoint.push_back(root);
        }
    }
    return disjoint;
}

} // namespace

struct FileCatalog::ListingJob {
    unsigned serial;
    int directoryId;                      // selectedDirectoryId when the job was made
    bool reparse;
    std::vector<Glib::ustring> roots;
    ScanOptions scan;                     // taken in the GUI thread
    std::vector<Glib::ustring> entries;   // reparse: the files of the grid, checked for existence
};

struct FileCatalog::ListingResult {
    std::vector<Glib::ustring> roots;     // the roots of the job
    std::vector<Glib::ustring> files;     // the image files, in the order of the walk
    std::vector<Glib::ustring> folders;   // every folder the walk listed
    std::vector<Glib::ustring> goneRoots; // reparse: roots that are not a folder now
    std::vector<Glib::ustring> goneFiles; // reparse: files of the grid that are not there now
};

struct FileCatalog::ListingState {
    std::mutex mutex;
    std::condition_variable wake;         // a job waits, or the catalog is going
    std::condition_variable returned;     // the thread has returned
    std::unique_ptr<ListingJob> next;     // the job waiting for the thread
    std::atomic<bool> cancel{false};      // the job the thread is on is not wanted any more
    bool stopping = false;
    bool alive = false;                   // the thread has not returned yet
    bool busy = false;                    // the thread is on a job (walking, or posting its result)
    bool abandoned = false;               // left behind by startListing: counted in abandonedWalks until it returns
    FileCatalog* owner = nullptr;         // nullptr once the catalog is gone: results are dropped
};

ScanOptions catalogScanOptions(bool recursive)
{
    const auto& options = App::get().options();
    return ScanOptions{
        options.browseRecursiveFollowLinks,
        options.fbShowHidden,
        options.parsedExtensionsSet,
        options.browseRecursiveDepth,
        recursive ? options.browseRecursiveMaxDirs : 0
    };
}

ScanOptions libraryScanOptions()
{
    const auto& options = App::get().options();
    return ScanOptions{
        options.browseRecursiveFollowLinks,
        options.fbShowHidden,
        options.parsedExtensionsSet,
        20,
        5000,
        exportSkipRule(options.savePathTemplate, options.saveUsePathTemplate, options.savePathFolder)
    };
}

FileCatalog::FileCatalog (CoarsePanel* cp, ToolBar* tb, FilePanel* filepanel) :
    filepanel(filepanel),
    selectedDirectoryId(1),
    actionNextPrevious(NAV_NONE),
    listener(nullptr),
    fslistener(nullptr),
    iatlistener(nullptr),
    hbToolBar1STB(nullptr),
    progressImage(nullptr),
    progressLabel(nullptr),
    hasValidCurrentEFS(false),
    filterPanel(nullptr),
    exportPanel(nullptr),
    previewsToLoad(0),
    previewsLoaded(0),
    modifierKey(0),
    listingState(std::make_shared<ListingState>()),
    coarsePanel(cp),
    toolBar(tb)
{
    listingState->owner = this;

    set_orientation(Gtk::ORIENTATION_VERTICAL);

    inTabMode = false;

    set_name ("FileBrowser");

    //  construct and initialize thumbnail browsers
    fileBrowser = Gtk::manage( new FileBrowser() );
    fileBrowser->setFileBrowserListener (this);
    fileBrowser->setArrangement (ThumbBrowserBase::TB_Vertical);
    // The grid of the library sections and of «Browse disks» is split into days when sorted by date;
    // the filmstrip of «Develop» is horizontal and keeps no headers.
    fileBrowser->setDayGroups (true);
    fileBrowser->show ();

    set_size_request(0, 250);
    // construct trash panel with the extra "empty trash" button
    trashButtonBox = Gtk::manage( new Gtk::Box(Gtk::ORIENTATION_VERTICAL) );
    Gtk::Button* emptyT = Gtk::manage( new Gtk::Button ());
    emptyT->set_tooltip_markup (M("FILEBROWSER_EMPTYTRASHHINT"));
    emptyT->set_image (*Gtk::manage(new RTImage ("trash-delete", Gtk::ICON_SIZE_LARGE_TOOLBAR)));
    emptyT->signal_pressed().connect (sigc::mem_fun(*this, &FileCatalog::emptyTrash));
    trashButtonBox->pack_start (*emptyT, Gtk::PACK_SHRINK, 4);
    emptyT->show ();
    trashButtonBox->show ();

    //initialize hbToolBar1
    hbToolBar1 = Gtk::manage(new Gtk::Box ());

    //setup BrowsePath
    iRefreshWhite = new RTImage("refresh-small", Gtk::ICON_SIZE_BUTTON);
    iRefreshRed = new RTImage("refresh-red-small", Gtk::ICON_SIZE_BUTTON);

    BrowsePath = Gtk::manage(new Gtk::Entry ());
    BrowsePath->set_width_chars (50);
    BrowsePath->set_tooltip_markup (M("FILEBROWSER_BROWSEPATHHINT"));
    hbBrowsePath = Gtk::manage(new Gtk::Box ());
    buttonBrowsePath = Gtk::manage(new Gtk::Button ());
    buttonBrowsePath->set_image (*iRefreshWhite);
    buttonBrowsePath->set_tooltip_markup (M("FILEBROWSER_BROWSEPATHBUTTONHINT"));
    buttonBrowsePath->set_relief (Gtk::RELIEF_NONE);
    buttonBrowsePath->signal_clicked().connect( sigc::mem_fun(*this, &FileCatalog::buttonBrowsePathPressed) );
    hbBrowsePath->pack_start (*BrowsePath, Gtk::PACK_EXPAND_WIDGET, 0);
    hbBrowsePath->pack_start (*buttonBrowsePath, Gtk::PACK_SHRINK, 0);
    hbToolBar1->pack_start (*hbBrowsePath, Gtk::PACK_EXPAND_WIDGET, 0);

    BrowsePath->signal_activate().connect (sigc::mem_fun(*this, &FileCatalog::buttonBrowsePathPressed)); //respond to the Enter key
    BrowsePath->signal_key_press_event().connect(sigc::mem_fun(*this, &FileCatalog::BrowsePath_key_pressed));

    //setup Query: «Search» in the row above the library grid, after the folder path in the filmstrip toolbar
    auto searchEntry = Gtk::manage(new Gtk::SearchEntry());
    Query = searchEntry;
    Query->set_width_chars (20); // TODO !!! add this value to options?
    Query->set_max_width_chars (20);
    Query->set_placeholder_text(M("LIBRARY_SEARCH"));
    Query->get_accessible()->set_name(M("LIBRARY_SEARCH"));
    Query->set_tooltip_markup (M("FILEBROWSER_QUERYHINT"));
    Query->set_valign(Gtk::ALIGN_CENTER);
    hbToolBar1->pack_start(*Query, Gtk::PACK_SHRINK, 0);

    searchEntry->signal_search_changed().connect(sigc::mem_fun(*this, &FileCatalog::filterChanged));
    Query->signal_activate().connect (sigc::mem_fun(*this, &FileCatalog::executeQuery)); //respond to the Enter key
    Query->signal_key_press_event().connect(sigc::mem_fun(*this, &FileCatalog::Query_key_pressed), false);

    const auto& options = App::get().options();

    // if NOT a single row toolbar
    if (!options.FileBrowserToolbarSingleRow) {
        hbToolBar1STB = Gtk::manage(new MyScrolledToolbar());
        hbToolBar1STB->set_name("FileBrowserQueryToolbar");
        hbToolBar1STB->add(*hbToolBar1);
        pack_start (*hbToolBar1STB, Gtk::PACK_SHRINK, 0);
    }

    // setup button bar
    buttonBar = Gtk::manage( new Gtk::Box () );
    buttonBar->set_name ("ToolBarPanelFileBrowser");
    buttonBarSTB = Gtk::manage(new MyScrolledToolbar());
    buttonBarSTB->set_name("FileBrowserIconToolbar");
    buttonBarSTB->add(*buttonBar);
    pack_start (*buttonBarSTB, Gtk::PACK_SHRINK);

    // The panel toggles live in the «…» menu of the library (the filmstrip hides them).
    tbLeftPanel_1 = new Gtk::ToggleButton ();
    iLeftPanel_1_Show = new RTImage("panel-to-right", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    iLeftPanel_1_Hide = new RTImage("panel-to-left", Gtk::ICON_SIZE_LARGE_TOOLBAR);

    tbLeftPanel_1->set_relief(Gtk::RELIEF_NONE);
    tbLeftPanel_1->set_active (true);
    tbLeftPanel_1->set_tooltip_markup (M("MAIN_TOOLTIP_SHOWHIDELP1"));
    tbLeftPanel_1->set_image (*iLeftPanel_1_Hide);
    tbLeftPanel_1->signal_toggled().connect( sigc::mem_fun(*this, &FileCatalog::tbLeftPanel_1_toggled) );

    vSepiLeftPanel = new Gtk::Separator(Gtk::ORIENTATION_VERTICAL);
    buttonBar->pack_start (*vSepiLeftPanel, Gtk::PACK_SHRINK);

    iFilterClear = new RTImage ("filter-clear", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    igFilterClear = new RTImage ("filter", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    bFilterClear = Gtk::manage(new Gtk::ToggleButton ());
    bFilterClear->set_active (true);
    bFilterClear->set_image(*iFilterClear);
    bFilterClear->set_relief (Gtk::RELIEF_NONE);
    bFilterClear->set_no_show_all(true);
    bFilterClear->set_tooltip_markup (M("FILEBROWSER_SHOWDIRHINT"));
    bCateg[0] = bFilterClear->signal_toggled().connect(sigc::mem_fun(*this, &FileCatalog::resetSelectionFilters));
    buttonBar->pack_start (*bFilterClear, Gtk::PACK_SHRINK);
    auto* const sepBeforeRating = Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL));
    buttonBar->pack_start (*sepBeforeRating, Gtk::PACK_SHRINK);

    fltrVbox1 = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 3));
    fltrRankbox = Gtk::manage (new Gtk::Box());
    fltrRankbox->get_style_context()->add_class("smallbuttonbox");
    fltrLabelbox = Gtk::manage (new Gtk::Box());
    fltrLabelbox->get_style_context()->add_class("smallbuttonbox");
    rankFilterLabel = Gtk::manage(new Gtk::Label(M("FILEBROWSER_SELECTION_RATING"), Gtk::ALIGN_START));
    colorFilterLabel = Gtk::manage(new Gtk::Label(M("FILEBROWSER_SELECTION_COLOR"), Gtk::ALIGN_START));
    auto filterLabelWidths = Gtk::SizeGroup::create(Gtk::SIZE_GROUP_HORIZONTAL);
    filterLabelWidths->add_widget(*rankFilterLabel);
    filterLabelWidths->add_widget(*colorFilterLabel);
    rankFilterLabel->set_margin_end(8);
    colorFilterLabel->set_margin_end(8);
    fltrRankbox->pack_start(*rankFilterLabel, Gtk::PACK_SHRINK);
    fltrLabelbox->pack_start(*colorFilterLabel, Gtk::PACK_SHRINK);

    iUnRanked = new RTImage ("star-gold-hollow-small", Gtk::ICON_SIZE_BUTTON);
    igUnRanked = new RTImage ("star-hollow-small", Gtk::ICON_SIZE_BUTTON);
    bUnRanked = Gtk::manage( new Gtk::ToggleButton () );
    bUnRanked->get_style_context()->add_class("smallbutton");
    bUnRanked->set_active (false);
    bUnRanked->set_image (*igUnRanked);
    bUnRanked->set_label(M("FILEBROWSER_SELECTION_UNRANKED"));
    bUnRanked->set_always_show_image(true);
    bUnRanked->get_accessible()->set_name(M("FILEBROWSER_SELECTION_UNRANKED"));
    bUnRanked->set_relief (Gtk::RELIEF_NONE);
    bUnRanked->set_tooltip_markup (M("FILEBROWSER_SHOWUNRANKHINT"));
    bCateg[1] = bUnRanked->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bUnRanked, true));
    fltrRankbox->pack_start (*bUnRanked, Gtk::PACK_SHRINK);
    bUnRanked->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);

    for (int i = 0; i < 5; i++) {
        iranked[i] = new RTImage ("star-gold-small", Gtk::ICON_SIZE_BUTTON);
        igranked[i] = new RTImage ("star-small", Gtk::ICON_SIZE_BUTTON);
        iranked[i]->show ();
        igranked[i]->show ();
        bRank[i] = Gtk::manage( new Gtk::ToggleButton () );
        bRank[i]->get_style_context()->add_class("smallbutton");
        bRank[i]->set_image (*igranked[i]);
        bRank[i]->set_label(Glib::ustring::format(i + 1));
        bRank[i]->set_image_position(Gtk::POS_RIGHT);
        bRank[i]->set_always_show_image(true);
        bRank[i]->get_accessible()->set_name(Glib::ustring::compose(M("FILEBROWSER_SELECTION_RANK_VALUE"), i + 1));
        bRank[i]->set_relief (Gtk::RELIEF_NONE);
        fltrRankbox->pack_start (*bRank[i], Gtk::PACK_SHRINK);
        bCateg[i + 2] = bRank[i]->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bRank[i], true));
        bRank[i]->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);
    }

    // Toolbar
    // Similar image arrays in filebrowser.cc
    std::array<std::string, 6> clabelActiveIcons = {"circle-gray-small", "circle-red-small", "circle-yellow-small", "circle-green-small", "circle-blue-small", "circle-purple-small"};
    std::array<std::string, 6> clabelInactiveIcons = {"circle-empty-gray-small", "circle-empty-red-small", "circle-empty-yellow-small", "circle-empty-green-small", "circle-empty-blue-small", "circle-empty-purple-small"};

    iUnCLabeled = new RTImage(clabelActiveIcons[0], Gtk::ICON_SIZE_BUTTON);
    igUnCLabeled = new RTImage(clabelInactiveIcons[0], Gtk::ICON_SIZE_BUTTON);
    bUnCLabeled = Gtk::manage(new Gtk::ToggleButton());
    bUnCLabeled->get_style_context()->add_class("smallbutton");
    bUnCLabeled->set_active(false);
    bUnCLabeled->set_image(*igUnCLabeled);
    bUnCLabeled->get_accessible()->set_name(M(selectionColorNames[0]));
    bUnCLabeled->set_relief(Gtk::RELIEF_NONE);
    bUnCLabeled->set_tooltip_markup(M("FILEBROWSER_SHOWUNCOLORHINT"));
    bCateg[7] = bUnCLabeled->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bUnCLabeled, true));
    fltrLabelbox->pack_start(*bUnCLabeled, Gtk::PACK_SHRINK);
    bUnCLabeled->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);

    for (int i = 0; i < 5; i++) {
        iCLabeled[i] = new RTImage(clabelActiveIcons[i+1], Gtk::ICON_SIZE_BUTTON);
        igCLabeled[i] = new RTImage(clabelInactiveIcons[i+1], Gtk::ICON_SIZE_BUTTON);
        iCLabeled[i]->show();
        igCLabeled[i]->show();
        bCLabel[i] = Gtk::manage(new Gtk::ToggleButton());
        bCLabel[i]->get_style_context()->add_class("smallbutton");
        bCLabel[i]->set_image(*igCLabeled[i]);
        bCLabel[i]->get_accessible()->set_name(M(selectionColorNames[i + 1]));
        bCLabel[i]->set_relief(Gtk::RELIEF_NONE);
        fltrLabelbox->pack_start(*bCLabel[i], Gtk::PACK_SHRINK);
        bCateg[i + 8] = bCLabel[i]->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bCLabel[i], true));
        bCLabel[i]->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);
    }

    fltrVbox1->pack_start (*fltrRankbox, Gtk::PACK_SHRINK, 0);
    fltrVbox1->pack_start (*fltrLabelbox, Gtk::PACK_SHRINK, 0);

    bRank[0]->set_tooltip_markup (M("FILEBROWSER_SHOWRANK1HINT"));
    bRank[1]->set_tooltip_markup (M("FILEBROWSER_SHOWRANK2HINT"));
    bRank[2]->set_tooltip_markup (M("FILEBROWSER_SHOWRANK3HINT"));
    bRank[3]->set_tooltip_markup (M("FILEBROWSER_SHOWRANK4HINT"));
    bRank[4]->set_tooltip_markup (M("FILEBROWSER_SHOWRANK5HINT"));

    bCLabel[0]->set_tooltip_markup (M("FILEBROWSER_SHOWCOLORLABEL1HINT"));
    bCLabel[1]->set_tooltip_markup (M("FILEBROWSER_SHOWCOLORLABEL2HINT"));
    bCLabel[2]->set_tooltip_markup (M("FILEBROWSER_SHOWCOLORLABEL3HINT"));
    bCLabel[3]->set_tooltip_markup (M("FILEBROWSER_SHOWCOLORLABEL4HINT"));
    bCLabel[4]->set_tooltip_markup (M("FILEBROWSER_SHOWCOLORLABEL5HINT"));

    auto* const sepBeforeOther = Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL));
    buttonBar->pack_start (*sepBeforeOther, Gtk::PACK_SHRINK);

    fltrVbox2 = Gtk::manage (new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    fltrEditedBox = Gtk::manage (new Gtk::Box());
    fltrEditedBox->get_style_context()->add_class("smallbuttonbox");
    fltrRecentlySavedBox = Gtk::manage (new Gtk::Box());
    fltrRecentlySavedBox->get_style_context()->add_class("smallbuttonbox");

    // bEdited
    // TODO The "g" variant was the more transparent variant of the icon, used
    // when the button was not toggled. Simplify this, change to ordinary
    // togglebutton, use CSS for opacity change.
    iEdited[0] = new RTImage ("tick-hollow-small", Gtk::ICON_SIZE_BUTTON);
    igEdited[0] = new RTImage ("tick-hollow-small", Gtk::ICON_SIZE_BUTTON);
    iEdited[1] = new RTImage ("tick-small", Gtk::ICON_SIZE_BUTTON);
    igEdited[1] = new RTImage ("tick-small", Gtk::ICON_SIZE_BUTTON);

    for (int i = 0; i < 2; i++) {
        iEdited[i]->show ();
        bEdited[i] = Gtk::manage(new Gtk::ToggleButton ());
        bEdited[i]->get_style_context()->add_class("smallbutton");
        bEdited[i]->set_active (false);
        bEdited[i]->set_image (*igEdited[i]);
        bEdited[i]->set_relief (Gtk::RELIEF_NONE);
        fltrEditedBox->pack_start (*bEdited[i], Gtk::PACK_SHRINK);
        //13, 14
        bCateg[i + 13] = bEdited[i]->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bEdited[i], true));
        bEdited[i]->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);
    }

    bEdited[0]->set_tooltip_markup (M("FILEBROWSER_SHOWEDITEDNOTHINT"));
    bEdited[1]->set_tooltip_markup (M("FILEBROWSER_SHOWEDITEDHINT"));

    // RecentlySaved
    // TODO The "g" variant was the more transparent variant of the icon, used
    // when the button was not toggled. Simplify this, change to ordinary
    // togglebutton, use CSS for opacity change.
    iRecentlySaved[0] = new RTImage ("saved-no-small", Gtk::ICON_SIZE_BUTTON);
    igRecentlySaved[0] = new RTImage ("saved-no-small", Gtk::ICON_SIZE_BUTTON);
    iRecentlySaved[1] = new RTImage ("saved-yes-small", Gtk::ICON_SIZE_BUTTON);
    igRecentlySaved[1] = new RTImage ("saved-yes-small", Gtk::ICON_SIZE_BUTTON);

    for (int i = 0; i < 2; i++) {
        iRecentlySaved[i]->show ();
        bRecentlySaved[i] = Gtk::manage(new Gtk::ToggleButton ());
        bRecentlySaved[i]->get_style_context()->add_class("smallbutton");
        bRecentlySaved[i]->set_active (false);
        bRecentlySaved[i]->set_image (*igRecentlySaved[i]);
        bRecentlySaved[i]->set_relief (Gtk::RELIEF_NONE);
        fltrRecentlySavedBox->pack_start (*bRecentlySaved[i], Gtk::PACK_SHRINK);
        //15, 16
        bCateg[i + 15] = bRecentlySaved[i]->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bRecentlySaved[i], true));
        bRecentlySaved[i]->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);
    }

    bRecentlySaved[0]->set_tooltip_markup (M("FILEBROWSER_SHOWRECENTLYSAVEDNOTHINT"));
    bRecentlySaved[1]->set_tooltip_markup (M("FILEBROWSER_SHOWRECENTLYSAVEDHINT"));

    fltrVbox2->pack_start (*fltrEditedBox, Gtk::PACK_SHRINK, 0);
    fltrVbox2->pack_start (*fltrRecentlySavedBox, Gtk::PACK_SHRINK, 0);

    auto* const sepBeforeTrash = Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL));
    buttonBar->pack_start (*sepBeforeTrash, Gtk::PACK_SHRINK);

    // Trash
    iTrashShowEmpty = new RTImage("trash-empty-show", Gtk::ICON_SIZE_LARGE_TOOLBAR) ;
    iTrashShowFull  = new RTImage("trash-full-show", Gtk::ICON_SIZE_LARGE_TOOLBAR) ;

    bTrash = Gtk::manage( new Gtk::ToggleButton () );
    bTrash->set_image (*iTrashShowEmpty);
    bTrash->set_relief (Gtk::RELIEF_NONE);
    bTrash->set_tooltip_markup (M("FILEBROWSER_SHOWTRASHHINT"));
    bCateg[17] = bTrash->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bTrash, true));
    bTrash->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);

    iNotTrash = new RTImage("trash-hide-deleted", Gtk::ICON_SIZE_LARGE_TOOLBAR) ;
    iOriginal = new RTImage("filter-original", Gtk::ICON_SIZE_LARGE_TOOLBAR);

    bNotTrash = Gtk::manage( new Gtk::ToggleButton () );
    bNotTrash->set_image (*iNotTrash);
    bNotTrash->set_relief (Gtk::RELIEF_NONE);
    bNotTrash->set_tooltip_markup (M("FILEBROWSER_SHOWNOTTRASHHINT"));
    bCateg[18] = bNotTrash->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bNotTrash, true));
    bNotTrash->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);

    bOriginal = Gtk::manage( new Gtk::ToggleButton () );
    bOriginal->set_image (*iOriginal);
    bOriginal->set_tooltip_markup (M("FILEBROWSER_SHOWORIGINALHINT"));
    bOriginal->set_relief (Gtk::RELIEF_NONE);
    bCateg[19] = bOriginal->signal_toggled().connect (sigc::bind(sigc::mem_fun(*this, &FileCatalog::categoryButtonToggled), bOriginal, true));
    bOriginal->signal_button_press_event().connect (sigc::mem_fun(*this, &FileCatalog::capture_event), false);

    bRecursive = Gtk::manage(new Gtk::ToggleButton());
    bRecursive->set_image(*Gtk::manage(new RTImage("folder-subfolder", Gtk::ICON_SIZE_LARGE_TOOLBAR)));
    bRecursive->set_tooltip_text(M("FILEBROWSER_SHOWRECURSIVE"));
    bRecursive->set_relief(Gtk::RELIEF_NONE);
    bRecursive->set_active(options.browseRecursive);
    bRecursive->signal_toggled().connect(sigc::mem_fun(*this, &FileCatalog::showRecursiveToggled));

    auto* const sepBeforeInfo = Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL));
    buttonBar->pack_start (*sepBeforeInfo, Gtk::PACK_SHRINK);
    fileBrowser->trash_changed().connect( sigc::mem_fun(*this, &FileCatalog::trashChanged) );

    // 0  - bFilterClear
    // 1  - bUnRanked
    // 2  - bRank[0]
    // 3  - bRank[1]
    // 4  - bRank[2]
    // 5  - bRank[3]
    // 6  - bRank[4]
    // 7  - bUnCLabeled
    // 8  - bCLabel[0]
    // 9  - bCLabel[1]
    // 10 - bCLabel[2]
    // 11 - bCLabel[3]
    // 12 - bCLabel[4]
    // 13 - bEdited[0]
    // 14 - bEdited[1]
    // 15 - bRecentlySaved[0]
    // 16 - bRecentlySaved[1]
    // 17 - bTrash
    // 18 - bNotTrash
    // 19 - bOriginal

    categoryButtons[0] = bFilterClear;
    categoryButtons[1] = bUnRanked;

    for (int i = 0; i < 5; i++) {
        categoryButtons[i + 2] = bRank[i];
    }

    categoryButtons[7] = bUnCLabeled;

    for (int i = 0; i < 5; i++) {
        categoryButtons[i + 8] = bCLabel[i];
    }

    for (int i = 0; i < 2; i++) {
        categoryButtons[i + 13] = bEdited[i];
    }

    for (int i = 0; i < 2; i++) {
        categoryButtons[i + 15] = bRecentlySaved[i];
    }

    categoryButtons[17] = bTrash;
    categoryButtons[18] = bNotTrash;
    categoryButtons[19] = bOriginal;

    exifInfo = Gtk::manage(new Gtk::ToggleButton ());
    exifInfo->set_image (*Gtk::manage(new RTImage ("info", Gtk::ICON_SIZE_LARGE_TOOLBAR)));
    exifInfo->set_relief (Gtk::RELIEF_NONE);
    exifInfo->set_tooltip_markup (M("FILEBROWSER_SHOWEXIFINFO"));
    exifInfo->set_active( options.showFileNames );
    exifInfo->set_always_show_image(true);
    exifInfo->signal_toggled().connect(sigc::mem_fun(*this, &FileCatalog::exifInfoButtonToggled));

    // thumbnail zoom
    Gtk::Box* zoomBox = Gtk::manage( new Gtk::Box () );
    zoomInButton  = Gtk::manage(  new Gtk::Button () );
    zoomInButton->set_image (*Gtk::manage(new RTImage ("magnifier-plus", Gtk::ICON_SIZE_LARGE_TOOLBAR)));
    zoomInButton->signal_pressed().connect (sigc::mem_fun(*this, &FileCatalog::zoomIn));
    zoomInButton->set_relief (Gtk::RELIEF_NONE);
    zoomInButton->set_tooltip_markup (M("FILEBROWSER_ZOOMINHINT"));
    zoomBox->pack_end (*zoomInButton, Gtk::PACK_SHRINK);
    zoomOutButton  = Gtk::manage( new Gtk::Button () );
    zoomOutButton->set_image (*Gtk::manage(new RTImage ("magnifier-minus", Gtk::ICON_SIZE_LARGE_TOOLBAR)));
    zoomOutButton->signal_pressed().connect (sigc::mem_fun(*this, &FileCatalog::zoomOut));
    zoomOutButton->set_relief (Gtk::RELIEF_NONE);
    zoomOutButton->set_tooltip_markup (M("FILEBROWSER_ZOOMOUTHINT"));
    zoomBox->pack_end (*zoomOutButton, Gtk::PACK_SHRINK);
    zoomBox->set_valign(Gtk::ALIGN_CENTER);
    zoomInButton->get_style_context()->add_class("library-tool");
    zoomOutButton->get_style_context()->add_class("library-tool");

    buttonBar->pack_start (*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK);

    // if it IS a single row toolbar
    if (options.FileBrowserToolbarSingleRow) {
        buttonBar->pack_start (*hbToolBar1, Gtk::PACK_EXPAND_WIDGET, 0);
    }

    tbRightPanel_1 = new Gtk::ToggleButton ();
    iRightPanel_1_Show = new RTImage("panel-to-left", Gtk::ICON_SIZE_LARGE_TOOLBAR);
    iRightPanel_1_Hide = new RTImage("panel-to-right", Gtk::ICON_SIZE_LARGE_TOOLBAR);

    tbRightPanel_1->set_relief(Gtk::RELIEF_NONE);
    tbRightPanel_1->set_active (true);
    tbRightPanel_1->set_tooltip_markup (M("MAIN_TOOLTIP_SHOWHIDERP1"));
    tbRightPanel_1->set_image (*iRightPanel_1_Hide);
    tbRightPanel_1->signal_toggled().connect( sigc::mem_fun(*this, &FileCatalog::tbRightPanel_1_toggled) );

    // In the filmstrip toolbar: ... | toolBar | coarsePanel at the end.
    auto* const sepTools = Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL));
    buttonBar->pack_end (*sepTools, Gtk::PACK_SHRINK, 4);
    buttonBar->pack_end (*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK, 4);

    // add default panel
    hBox = Gtk::manage( new Gtk::Box () );
    hBox->show ();
    hBox->pack_end (*fileBrowser);
    hBox->set_name ("FilmstripPanel");
    gridOverlay = Gtk::manage(new Gtk::Overlay());
    gridOverlay->add(*hBox);
    buildSelectionBar();
    contentStack = Gtk::manage(new Gtk::Stack());
    contentStack->set_name("LibraryContent");
    contentStack->set_hhomogeneous(false);
    contentStack->set_vhomogeneous(false);
    contentStack->add(*gridOverlay, "grid");
    contentStack->add(*buildEmptyLibraryPage(), "empty");
    contentStack->show();
    pack_start(*contentStack);

    // The row above the grid, first of all.
    const LibraryPlaces places = buildLibraryHeader();
    pack_start(*libraryHeader, Gtk::PACK_SHRINK);
    reorder_child(*libraryHeader, 0);

    // Each control: its place in the library, its old place in the filmstrip toolbar, its packing.
    movableControls = {
        {fltrVbox1, places.filterRating, buttonBar, sepBeforeRating, true, false, Gtk::PACK_SHRINK},
        {fltrVbox2, places.filterOther, buttonBar, sepBeforeOther, true, false, Gtk::PACK_SHRINK},
        {bTrash, places.filterOther, buttonBar, sepBeforeTrash, true, false, Gtk::PACK_SHRINK},
        {bNotTrash, places.filterOther, buttonBar, bTrash, true, false, Gtk::PACK_SHRINK},
        {bOriginal, places.filterOther, buttonBar, bNotTrash, true, false, Gtk::PACK_SHRINK},
        {bRecursive, places.filterOther, buttonBar, bOriginal, true, false, Gtk::PACK_SHRINK},
        {exifInfo, places.moreInfo, buttonBar, sepBeforeInfo, true, false, Gtk::PACK_SHRINK},
        {zoomBox, places.zoom, buttonBar, exifInfo, true, false, Gtk::PACK_SHRINK},
        {toolBar, places.tools, buttonBar, sepTools, true, true, Gtk::PACK_SHRINK},
        {coarsePanel, places.tools, buttonBar, sepTools, false, true, Gtk::PACK_SHRINK},
        {hbBrowsePath, places.moreBrowse, hbToolBar1, nullptr, false, false, Gtk::PACK_EXPAND_WIDGET},
        {Query, places.query, hbToolBar1, hbBrowsePath, true, false, Gtk::PACK_SHRINK}
    };

    // The old toolbars are shown only in the filmstrip of «Develop» (showToolBar), never by show_all.
    buttonBarSTB->show_all();
    buttonBarSTB->hide();
    buttonBarSTB->set_no_show_all(true);
    if (hbToolBar1STB) {
        hbToolBar1STB->show_all();
        hbToolBar1STB->hide();
        hbToolBar1STB->set_no_show_all(true);
    }

    setFilmstripLayout(false);

    // Popovers are not reached by show_all of the window: their rows are shown here, with the moved controls.
    libraryHeader->show_all();
    libraryHeader->set_no_show_all(true);
    filterButton->get_popover()->get_child()->show_all();
    moreButton->get_popover()->get_child()->show_all();
    addToLibraryButton->hide();
    addToLibraryButton->set_no_show_all(true);
    filterDot->set_opacity(0); // keeps its place: the search field does not move when a filter is set
    libraryCount->set_no_show_all(true);
    rankFilterLabel->set_no_show_all(true);
    colorFilterLabel->set_no_show_all(true);
    fileBrowser->applyFilter(getFilter());

    enabled = true;

    lastScrollPos = 0;

    for (int i = 0; i < 18; i++) {
        hScrollPos[i] = 0;
        vScrollPos[i] = 0;
    }
}

FileCatalog::~FileCatalog()
{
    reparseTimer.disconnect();

    // A folder listing cannot be cancelled while the system answers it, and a disk that spins up or a network folder
    // that does not answer keeps the walk there for seconds. Closing the program waits a second at most: the thread
    // is then left to finish alone. It touches only the shared state (kept alive by its own pointer) and posts
    // nothing once owner is null.
    bool returned = true;
    {
        std::unique_lock<std::mutex> lock(listingState->mutex);
        listingState->stopping = true;
        listingState->cancel = true;
        listingState->owner = nullptr;
        listingState->next.reset();
        listingState->wake.notify_all();
        const std::shared_ptr<ListingState> state = listingState;
        returned = state->returned.wait_for(lock, std::chrono::seconds(1), [&state]() { return !state->alive; });
    }
    if (listingThread.joinable()) {
        if (returned) {
            listingThread.join();
        } else {
            listingThread.detach();
        }
    }
    // The loader threads call previewReady of this catalog: none may be running once it is gone.
    previewLoader->removeAllJobs();

    idle_register.destroy();

    for (int i = 0; i < 5; i++) {
        delete iranked[i];
        delete igranked[i];
        delete iCLabeled[i];
        delete igCLabeled[i];
    }

    for (int i = 0; i < 2; i++) {
        delete iEdited[i];
        delete igEdited[i];
        delete iRecentlySaved[i];
        delete igRecentlySaved[i];
    }

    delete iFilterClear;
    delete igFilterClear;
    delete iUnRanked;
    delete igUnRanked;
    delete iUnCLabeled;
    delete igUnCLabeled;
    delete iTrashShowEmpty;
    delete iTrashShowFull;
    delete iNotTrash;
    delete iOriginal;
    delete iRefreshWhite;
    delete iRefreshRed;
    delete iLeftPanel_1_Show;
    delete iLeftPanel_1_Hide;
    delete iRightPanel_1_Show;
    delete iRightPanel_1_Hide;
}

Gtk::Widget* FileCatalog::buildEmptyLibraryPage()
{
    // Layout A of the mockup: a dashed frame with a picture, a title, a short text, the blue button and a hint.
    auto* const frame = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    frame->set_name("LibraryEmpty");
    frame->set_margin_start(RTScalable::scalePixelSize(18));
    frame->set_margin_end(RTScalable::scalePixelSize(18));
    frame->set_margin_top(RTScalable::scalePixelSize(6));
    frame->set_margin_bottom(RTScalable::scalePixelSize(18));

    auto* const content = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, RTScalable::scalePixelSize(10)));
    content->set_halign(Gtk::ALIGN_CENTER);
    content->set_valign(Gtk::ALIGN_CENTER);
    content->set_vexpand(true);
    content->set_margin_start(RTScalable::scalePixelSize(24));
    content->set_margin_end(RTScalable::scalePixelSize(24));

    auto* const icon = Gtk::manage(new Gtk::Box());
    icon->set_name("LibraryEmptyIcon");
    icon->set_size_request(RTScalable::scalePixelSize(84), RTScalable::scalePixelSize(84));
    icon->set_halign(Gtk::ALIGN_CENTER);
    icon->set_margin_bottom(RTScalable::scalePixelSize(8));
    icon->pack_start(*Gtk::manage(new RTImage("pe-library-empty", Gtk::ICON_SIZE_DIALOG)), Gtk::PACK_EXPAND_WIDGET);
    content->pack_start(*icon, Gtk::PACK_SHRINK);

    auto* const title = Gtk::manage(new Gtk::Label(M("LIBRARY_EMPTY_TITLE")));
    title->set_name("LibraryEmptyTitle");
    content->pack_start(*title, Gtk::PACK_SHRINK);

    auto* const text = Gtk::manage(new Gtk::Label(M("LIBRARY_EMPTY_TEXT")));
    text->set_name("LibraryEmptyText");
    text->set_line_wrap(true);
    text->set_justify(Gtk::JUSTIFY_CENTER);
    text->set_max_width_chars(46);
    content->pack_start(*text, Gtk::PACK_SHRINK);

    emptyAddButton = Gtk::manage(new Gtk::Button());
    emptyAddButton->set_name("LibraryAddButton");
    emptyAddButton->get_style_context()->add_class("suggested-action");
    auto* const buttonBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(8)));
    buttonBox->pack_start(*Gtk::manage(new RTImage("pe-library-add", Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_SHRINK);
    buttonBox->pack_start(*Gtk::manage(new Gtk::Label(M("LIBRARY_ADD_PHOTOS"))), Gtk::PACK_SHRINK);
    emptyAddButton->add(*buttonBox);
    emptyAddButton->set_size_request(-1, RTScalable::scalePixelSize(36));
    emptyAddButton->set_halign(Gtk::ALIGN_CENTER);
    emptyAddButton->set_margin_top(RTScalable::scalePixelSize(8));
    emptyAddButton->signal_clicked().connect([this]() { addPhotos.emit(*emptyAddButton); });
    content->pack_start(*emptyAddButton, Gtk::PACK_SHRINK);

    auto* const hint = Gtk::manage(new Gtk::Label(M("LIBRARY_EMPTY_HINT")));
    hint->set_name("LibraryEmptyHint");
    content->pack_start(*hint, Gtk::PACK_SHRINK);

    frame->pack_start(*content, Gtk::PACK_EXPAND_WIDGET);
    frame->show_all();
    return frame;
}

FileCatalog::LibraryPlaces FileCatalog::buildLibraryHeader()
{
    LibraryPlaces places;

    // As in the mockup: the title, the count, then the search, «Filter», the thumbnail size and «…» on the right.
    libraryHeader = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(10)));
    libraryHeader->set_name("LibraryHeader");
    libraryHeader->set_margin_start(RTScalable::scalePixelSize(18));
    libraryHeader->set_margin_end(RTScalable::scalePixelSize(18));
    libraryHeader->set_margin_top(RTScalable::scalePixelSize(16));
    libraryHeader->set_margin_bottom(RTScalable::scalePixelSize(12));

    libraryTitle = Gtk::manage(new Gtk::Label(M("LIBRARY_ALL_PHOTOS")));
    libraryTitle->set_name("LibraryTitle");
    libraryTitle->set_xalign(0);
    libraryTitle->set_ellipsize(Pango::ELLIPSIZE_END);
    libraryTitle->set_valign(Gtk::ALIGN_BASELINE);
    libraryHeader->pack_start(*libraryTitle, Gtk::PACK_SHRINK);

    libraryCount = Gtk::manage(new Gtk::Label());
    libraryCount->set_name("LibraryCount");
    libraryCount->get_style_context()->add_class("library-count");
    libraryCount->set_valign(Gtk::ALIGN_BASELINE);
    libraryHeader->pack_start(*libraryCount, Gtk::PACK_SHRINK);

    libraryHeader->pack_start(*Gtk::manage(new Gtk::Box()), Gtk::PACK_EXPAND_WIDGET);

    // A folder of «Browse disks» can join the library from here.
    addToLibraryButton = Gtk::manage(new Gtk::Button(M("LIBRARY_ADD_TO_LIBRARY")));
    addToLibraryButton->set_name("LibraryAddToLibrary");
    addToLibraryButton->get_style_context()->add_class("suggested-action");
    addToLibraryButton->set_valign(Gtk::ALIGN_CENTER);
    addToLibraryButton->signal_clicked().connect([this]() {
        const Glib::ustring folder = currentSection.folder;
        addToLibrary.emit(folder);
    });
    libraryHeader->pack_start(*addToLibraryButton, Gtk::PACK_SHRINK);

    places.query = Gtk::manage(new Gtk::Box());
    places.query->set_valign(Gtk::ALIGN_CENTER);
    libraryHeader->pack_start(*places.query, Gtk::PACK_SHRINK);

    // «Filter»: stars, colors, edited, saved, trash and the metadata filters; the dot tells that some are set.
    filterButton = Gtk::manage(new Gtk::MenuButton());
    filterButton->set_name("LibraryFilterButton");
    filterButton->get_style_context()->add_class("library-tool");
    filterButton->set_valign(Gtk::ALIGN_CENTER);
    auto* const filterFace = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(6)));
    filterFace->pack_start(*Gtk::manage(new RTImage("filter", Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_SHRINK);
    filterFace->pack_start(*Gtk::manage(new Gtk::Label(M("LIBRARY_FILTER"))), Gtk::PACK_SHRINK);
    auto* const dot = Gtk::manage(new Gtk::Box());
    dot->set_name("LibraryFilterDot");
    dot->set_size_request(RTScalable::scalePixelSize(6), RTScalable::scalePixelSize(6));
    dot->set_valign(Gtk::ALIGN_CENTER);
    filterFace->pack_start(*dot, Gtk::PACK_SHRINK);
    filterDot = dot;
    filterButton->add(*filterFace);
    libraryHeader->pack_start(*filterButton, Gtk::PACK_SHRINK);

    Gtk::Box* const filterRows = addPopover(*filterButton);
    places.filterRating = addSlot(*filterRows, Gtk::ORIENTATION_VERTICAL, 0);
    addRowSeparator(*filterRows);
    places.filterOther = addSlot(*filterRows, Gtk::ORIENTATION_HORIZONTAL, 4);
    addRowSeparator(*filterRows);
    auto* const filterActions = addSlot(*filterRows, Gtk::ORIENTATION_HORIZONTAL, 8);
    metadataFilterButton = Gtk::manage(new Gtk::ToggleButton(M("CATALOG_METADATA_FILTERS")));
    metadataFilterButton->set_name("CatalogMetadataFilters");
    metadataFilterButton->set_sensitive(false);
    metadataFilterButton->signal_toggled().connect([this] {
        if (filterPanel && metadataFilterButton->get_active() != filterPanel->isEnabled()) {
            if (metadataFilterButton->get_active()) {
                this->filepanel->showMetadataFilters();
            }
            filterPanel->setEnabled(metadataFilterButton->get_active());
        }
    });
    filterActions->pack_start(*metadataFilterButton, Gtk::PACK_SHRINK);
    resetSelectionButton = Gtk::manage(new Gtk::Button(M("FILEBROWSER_SELECTION_RESET")));
    resetSelectionButton->set_sensitive(false);
    resetSelectionButton->signal_clicked().connect(sigc::mem_fun(*this, &FileCatalog::resetSelectionFilters));
    filterActions->pack_end(*resetSelectionButton, Gtk::PACK_SHRINK);

    places.zoom = Gtk::manage(new Gtk::Box());
    places.zoom->set_valign(Gtk::ALIGN_CENTER);
    libraryHeader->pack_start(*places.zoom, Gtk::PACK_SHRINK);

    // «…»: what the old toolbars had besides the filters.
    moreButton = Gtk::manage(new Gtk::MenuButton());
    moreButton->set_name("LibraryMoreButton");
    moreButton->get_style_context()->add_class("library-tool");
    moreButton->set_valign(Gtk::ALIGN_CENTER);
    moreButton->set_tooltip_text(M("LIBRARY_MORE"));
    moreButton->get_accessible()->set_name(M("LIBRARY_MORE"));
    moreButton->add(*Gtk::manage(new Gtk::Label("\u2026")));
    libraryHeader->pack_start(*moreButton, Gtk::PACK_SHRINK);

    Gtk::Box* const moreRows = addPopover(*moreButton);
    auto* const browseDisksButton = Gtk::manage(new Gtk::Button());
    browseDisksButton->set_name("LibraryBrowseDisks");
    browseDisksButton->set_relief(Gtk::RELIEF_NONE);
    auto* const browseDisksFace = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(8)));
    browseDisksFace->pack_start(*Gtk::manage(new RTImage("pe-library-folder", Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_SHRINK);
    browseDisksFace->pack_start(*Gtk::manage(new Gtk::Label(M("LIBRARY_BROWSE_DISKS"))), Gtk::PACK_SHRINK);
    browseDisksButton->add(*browseDisksFace);
    browseDisksButton->signal_clicked().connect([this]() {
        moreButton->set_active(false);
        tbLeftPanel_1->set_active(true); // the folder tree is a page of the left panel
        browseDisks.emit();
    });
    moreRows->pack_start(*browseDisksButton, Gtk::PACK_SHRINK);
    places.moreBrowse = addSlot(*moreRows, Gtk::ORIENTATION_HORIZONTAL, 0);
    addRowSeparator(*moreRows);
    places.moreInfo = addSlot(*moreRows, Gtk::ORIENTATION_HORIZONTAL, 0);
    addRowSeparator(*moreRows);
    places.tools = addSlot(*moreRows, Gtk::ORIENTATION_HORIZONTAL, 4);
    addRowSeparator(*moreRows);
    auto* const panelToggles = addSlot(*moreRows, Gtk::ORIENTATION_HORIZONTAL, 4);
    panelToggles->pack_start(*tbLeftPanel_1, Gtk::PACK_SHRINK);
    panelToggles->pack_start(*tbRightPanel_1, Gtk::PACK_SHRINK);

    return places;
}

void FileCatalog::buildSelectionBar()
{
    // A pill at the bottom of the grid. Gtk::Overlay gives it its own window: placeSelectionBar keeps that window
    // the size of the pill, so a click beside it still reaches the photos.
    selectionBar = Gtk::manage(new Gtk::Box());
    selectionBar->set_name("SelectionBar");
    selectionBar->set_halign(Gtk::ALIGN_CENTER);
    selectionBar->set_valign(Gtk::ALIGN_END);
    selectionBar->set_hexpand(false);
    selectionBar->set_vexpand(false);

    auto* const content = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(8)));
    content->set_margin_start(RTScalable::scalePixelSize(16));
    content->set_margin_end(RTScalable::scalePixelSize(8));
    content->set_margin_top(RTScalable::scalePixelSize(7));
    content->set_margin_bottom(RTScalable::scalePixelSize(7));

    selectedPhotos = Gtk::manage(new Gtk::Label(Glib::ustring::compose(M("LIBRARY_SELECTED"), 0)));
    selectedPhotos->set_name("SelectionCount");
    selectedPhotos->set_margin_end(RTScalable::scalePixelSize(8));
    content->pack_start(*selectedPhotos, Gtk::PACK_SHRINK);

    developSelectionButton = Gtk::manage(new Gtk::Button(M("CATALOG_DEVELOP_SELECTION")));
    developSelectionButton->set_name("SelectionDevelop");
    developSelectionButton->get_style_context()->add_class("suggested-action");
    developSelectionButton->signal_clicked().connect(sigc::mem_fun(*fileBrowser, &FileBrowser::openSelection));
    content->pack_start(*developSelectionButton, Gtk::PACK_SHRINK);

    exportSelectionButton = Gtk::manage(new Gtk::Button(M("FILEBROWSER_POPUPEXPORT")));
    exportSelectionButton->get_style_context()->add_class("selection-action");
    exportSelectionButton->signal_clicked().connect(sigc::mem_fun(*fileBrowser, &FileBrowser::exportSelection));
    content->pack_start(*exportSelectionButton, Gtk::PACK_SHRINK);

    auto* const clearButton = Gtk::manage(new Gtk::Button("\u00d7"));
    clearButton->set_name("SelectionClear");
    clearButton->set_relief(Gtk::RELIEF_NONE);
    clearButton->get_style_context()->add_class("selection-action");
    clearButton->set_tooltip_text(M("LIBRARY_CLEAR_SELECTION"));
    clearButton->get_accessible()->set_name(M("LIBRARY_CLEAR_SELECTION"));
    clearButton->signal_clicked().connect([this]() { fileBrowser->selectNone(); });
    content->pack_start(*clearButton, Gtk::PACK_SHRINK);

    selectionBar->pack_start(*content, Gtk::PACK_SHRINK);
    gridOverlay->add_overlay(*selectionBar);
    gridOverlay->signal_get_child_position().connect(sigc::mem_fun(*this, &FileCatalog::placeSelectionBar), false);
    selectionBar->show_all();
    selectionBar->hide();
    selectionBar->set_no_show_all(true);
}

bool FileCatalog::placeSelectionBar(Gtk::Widget* widget, Gdk::Rectangle& allocation)
{
    if (widget != selectionBar) {
        return false;
    }

    // Centred, 18 px above the bottom of the grid; the window of the pill is the pill and nothing more.
    int minimumWidth = 0;
    int naturalWidth = 0;
    int minimumHeight = 0;
    int naturalHeight = 0;
    selectionBar->get_preferred_width(minimumWidth, naturalWidth);
    const int available = gridOverlay->get_allocated_width();
    const int width = std::max(minimumWidth, std::min(naturalWidth, available));
    selectionBar->get_preferred_height_for_width(width, minimumHeight, naturalHeight);
    allocation.set_x(std::max(0, (available - width) / 2));
    allocation.set_y(std::max(0, gridOverlay->get_allocated_height() - naturalHeight - RTScalable::scalePixelSize(18)));
    allocation.set_width(width);
    allocation.set_height(naturalHeight);
    return true;
}

void FileCatalog::updateContentPage()
{
    // The editor's filmstrip has neither the row above the grid, nor the selection bar, nor the page of an empty library.
    contentStack->set_visible_child(libraryEmpty && !inTabMode ? "empty" : "grid");
    libraryHeader->set_visible(!inTabMode);
    updateLibraryHeader();
    updateSelectionBar();
}

void FileCatalog::showSection(const LibrarySection& section, const std::vector<Glib::ustring>& roots, const Glib::ustring& title, const Glib::ustring& openfile)
{
    if (openfile.empty() && isOpenSection(section, roots)) {
        // The section on screen chosen again: its folders are read again and only the difference is applied, so the
        // scroll position and the selection stay. New photos appear, those that are gone leave.
        refreshSection(roots);
        return;
    }

    currentSection = section;
    libraryEmpty = false;
    sectionLoaded = false;
    libraryTitle->set_text(title);
    libraryTitle->set_tooltip_text(section.folder);
    addToLibraryButton->set_visible(section.kind == LibrarySection::Browse);
    updateContentPage();

    if (section.kind == LibrarySection::Browse) {
        dirSelected(section.folder, openfile);
    } else {
        openSources(roots, libraryScanOptions());
    }
    // Only Marked hides the photos without stars; the filters of «Filter» stay as they are.
    fileBrowser->applyFilter(getFilter());
    if (!listingOpen && previewsToLoad == 0) {
        sectionLoaded = true; // nothing to load: previewsFinished will not come
    }
    markedCountChanged.emit();
}

bool FileCatalog::isOpenSection(const LibrarySection& section, const std::vector<Glib::ustring>& roots) const
{
    // «Browse disks» opens as before; so does a section after the empty library page or after its last root left.
    if (libraryEmpty || selectedRoots.empty() || section.kind == LibrarySection::Browse || section.kind != currentSection.kind) {
        return false;
    }
    if (section.kind == LibrarySection::Folder && !sameRoot(section.folder, currentSection.folder)) {
        return false;
    }
    // The same kind with other folders is another list: «Last import» after a new import opens afresh, with
    // «Reading folders…» and the grid at the top. A folder that came back joins the ones on screen («All photos»).
    for (const auto& root : roots) {
        if (containsRoot(selectedRoots, root)) {
            return true;
        }
    }
    return false;
}

void FileCatalog::refreshSection(const std::vector<Glib::ustring>& requested)
{
    // The roots the section has now: one that came back (an external disk plugged in again) joins, one that left
    // goes with its photos. The new ones are added first, so removeRoot never finds the list empty while any remain.
    const std::vector<Glib::ustring> roots = disjointRoots(requested);
    for (const auto& root : roots) {
        if (!containsRoot(selectedRoots, root)) {
            selectedRoots.push_back(root);
        }
    }
    const std::vector<Glib::ustring> before = selectedRoots;
    for (const auto& root : before) {
        if (!containsRoot(roots, root)) {
            removeRoot(root);
        }
    }
    selectedDirectory = selectedRoots.size() == 1 ? selectedRoots[0] : Glib::ustring();
    BrowsePath->set_text(selectedDirectory);
    reparseDirectory();
}

void FileCatalog::showEmptyLibrary()
{
    closeDir();
    previewsToLoad = 0;
    previewsLoaded = 0;
    catalogBrowsing = false;
    bRecursive->set_sensitive(false);
    BrowsePath->set_text("");
    currentSection = LibrarySection{LibrarySection::All, Glib::ustring()};
    libraryEmpty = true;
    sectionLoaded = false;
    libraryTitle->set_text(M("LIBRARY_ALL_PHOTOS"));
    libraryTitle->set_tooltip_text("");
    addToLibraryButton->hide();
    updateContentPage();
    fileBrowser->applyFilter(getFilter());
    _refreshProgressBar();
    filepanel->loadingThumbs(M("PROGRESSBAR_NOIMAGES"), 0);
    markedCountChanged.emit();
}

int FileCatalog::markedCount() const
{
    if (libraryEmpty || !sectionLoaded || (currentSection.kind != LibrarySection::All && currentSection.kind != LibrarySection::Marked)) {
        return -1;
    }
    // Marked is what Thumbnail::isMarked says (stars, not in the trash); the Marked grid and header use it too.
    int count = 0;
    for (const auto* entry : fileBrowser->getEntries()) {
        if (entry->thumbnail && entry->thumbnail->isMarked()) {
            ++count;
        }
    }
    return count;
}

sigc::signal<void>& FileCatalog::signalMarkedCountChanged()
{
    return markedCountChanged;
}

sigc::signal<void, std::vector<Glib::ustring>>& FileCatalog::signalSectionReread()
{
    return sectionReread;
}

sigc::signal<void, Gtk::Widget&>& FileCatalog::signalAddPhotos()
{
    return addPhotos;
}

sigc::signal<void, Glib::ustring>& FileCatalog::signalAddToLibrary()
{
    return addToLibrary;
}

sigc::signal<void>& FileCatalog::signalBrowseDisks()
{
    return browseDisks;
}

void FileCatalog::setAddEnabled(bool enabled)
{
    emptyAddButton->set_sensitive(enabled);
    addToLibraryButton->set_sensitive(enabled);
}

bool FileCatalog::capture_event(GdkEventButton* event)
{
    // need to record modifiers on the button press, because signal_toggled does not pass the event.
    modifierKey = event->state;
    return false;
}

void FileCatalog::exifInfoButtonToggled()
{
    auto& options = App::get().mut_options();
    if (inTabMode) {
        options.filmStripShowFileNames =  exifInfo->get_active();
    } else {
        options.showFileNames =  exifInfo->get_active();
    }

    fileBrowser->refreshThumbImages ();
    refreshHeight();
}

void FileCatalog::on_realize()
{

    Gtk::Box::on_realize();
    Pango::FontDescription fontd = get_style_context()->get_font();
    fileBrowser->get_pango_context()->set_font_description (fontd);
//    batchQueue->get_pango_context()->set_font_description (fontd);
}

void FileCatalog::closeDir ()
{

    if (filterPanel) {
        filterPanel->set_sensitive (false);
        metadataFilterButton->set_sensitive(false);
    }

    if (exportPanel) {
        exportPanel->set_sensitive (false);
    }

    dirMonitors.clear();
    listedFolders.clear();
    reparseTimer.disconnect();

    // ignore old requests
    ++selectedDirectoryId;
    cancelListing();

    // terminate thumbnail preview loading
    previewQueue.clear();
    previewQueueNext = 0;
    previewsPending = false;
    previewLoader->removeAllJobs ();

    // terminate thumbnail updater
    thumbImageUpdater->removeAllJobs ();

    // remove entries
    selectedDirectory = "";
    selectedRoots.clear ();
    fileBrowser->close ();
    fileNameList.clear ();

    {
        MyMutex::MyLock lock(dirEFSMutex);
        dirEFS.clear ();
    }
    hasValidCurrentEFS = false;
    redrawAll ();
}

void FileCatalog::startListing(bool reparse)
{
    std::unique_ptr<ListingJob> job(new ListingJob());
    job->serial = ++listingSerial;
    job->directoryId = selectedDirectoryId;
    job->reparse = reparse;
    job->roots = selectedRoots;
    job->scan = scanOptions;
    if (reparse) {
        for (const auto* entry : fileBrowser->getEntries()) {
            job->entries.push_back(entry->filename);
        }
    }

    {
        // A walk can sit in one system call for seconds (a sleeping disk) or a minute (a network folder that does not
        // answer), and cancel is only seen between two entries. The new job does not queue behind it: the busy worker
        // is left to return alone, posting nothing, and a fresh one takes the job. Only when several are left
        // already does the job wait, so repeated clicks during a hang do not pile up threads.
        std::unique_lock<std::mutex> lock(listingState->mutex);
        if (listingState->busy && abandonedWalks.load() < MAX_ABANDONED_WALKS) {
            listingState->stopping = true;
            listingState->cancel = true;
            listingState->owner = nullptr;
            listingState->next.reset();
            listingState->abandoned = true;
            ++abandonedWalks;
            lock.unlock();
            listingThread.detach();
            listingState = std::make_shared<ListingState>();
            listingState->owner = this;
        }
    }
    {
        std::lock_guard<std::mutex> lock(listingState->mutex);
        listingState->cancel = true; // the job the thread is on, if any: this one replaces it
        listingState->next = std::move(job);
        if (!listingThread.joinable()) {
            listingState->alive = true;
            listingThread = std::thread(&FileCatalog::listingWork, listingState);
        }
    }
    listingState->wake.notify_one();
}

void FileCatalog::cancelListing()
{
    {
        std::lock_guard<std::mutex> lock(listingState->mutex);
        listingState->cancel = true;
        listingState->next.reset();
    }
    ++listingSerial; // a result posted already is dropped
    listingOpen = false;
    reparseWanted = false;
}

void FileCatalog::listingWork(std::shared_ptr<ListingState> state)
{
    // Worker thread: Glib, Gio and the shared state only. The result goes to the GUI thread through the owner's
    // idle_register, posted under the state's lock so that the destructor, which clears owner, never races it.
    std::unique_lock<std::mutex> lock(state->mutex);
    for (;;) {
        state->wake.wait(lock, [&state]() { return state->stopping || state->next; });
        if (state->stopping) {
            break;
        }
        const std::unique_ptr<ListingJob> job(std::move(state->next));
        state->cancel = false;
        state->busy = true;
        lock.unlock();

        const std::shared_ptr<ListingResult> result = std::make_shared<ListingResult>();
        walk(*job, state->cancel, *result);

        lock.lock();
        if (state->stopping) {
            break;
        }
        FileCatalog* const owner = state->owner;
        if (owner && !state->cancel) {
            const unsigned serial = job->serial;
            const int directoryId = job->directoryId;
            const bool reparse = job->reparse;
            owner->idle_register.add([owner, serial, directoryId, reparse, result]() -> bool {
                owner->applyListing(serial, directoryId, reparse, *result);
                return false;
            });
        }
        state->busy = false;
    }
    if (state->abandoned) {
        --abandonedWalks;
    }
    state->alive = false;
    state->returned.notify_all();
}

void FileCatalog::walk(const ListingJob& job, const std::atomic<bool>& cancel, ListingResult& result)
{
    // Worker thread. A root that goes away during the walk (a disk pulled out) lists what was read before; the
    // preview loader then skips the files that are not there, and the sidebar's checks make the folder pale.
    result.roots = job.roots;
    try {
        if (job.reparse) {
            for (const auto& root : job.roots) {
                if (cancel) {
                    return;
                }
                if (!Glib::file_test(root, Glib::FILE_TEST_IS_DIR)) {
                    result.goneRoots.push_back(root);
                }
            }
            std::vector<Glib::ustring> missing;
            for (const auto& name : job.entries) {
                if (cancel) {
                    return;
                }
                if (!Glib::file_test(name, Glib::FILE_TEST_EXISTS)) {
                    missing.push_back(name);
                }
            }
            // A disk pulled out during these checks makes every later file of it look deleted, and a deleted file
            // loses its thumbnail and the profile kept in the cache. So the root of each missing file is asked once
            // more: a root that is gone now goes with the gone roots (its files leave the grid, the cache stays).
            std::vector<Glib::ustring> askedAgain;
            for (const auto& name : missing) {
                for (const auto& root : job.roots) {
                    if (!LibrarySources::isInside(name, root) || containsRoot(askedAgain, root)) {
                        continue;
                    }
                    askedAgain.push_back(root);
                    if (!containsRoot(result.goneRoots, root) && !Glib::file_test(root, Glib::FILE_TEST_IS_DIR)) {
                        result.goneRoots.push_back(root);
                    }
                }
                if (!insideAny(name, result.goneRoots)) {
                    result.goneFiles.push_back(name);
                }
            }
        }

        std::vector<Glib::RefPtr<Gio::File>> folders;
        for (const auto& root : job.roots) {
            if (cancel) {
                return;
            }
            if (std::find(result.goneRoots.begin(), result.goneRoots.end(), root) == result.goneRoots.end()) {
                listImageFiles(root, job.scan, result.files, &folders, &cancel);
            }
        }
        for (const auto& folder : folders) {
            result.folders.push_back(folder->get_path());
        }
    } catch (const Glib::Exception& ex) {
        std::cerr << "Library: reading the folders failed: " << ex.what() << std::endl;
    } catch (const std::exception& ex) {
        std::cerr << "Library: reading the folders failed: " << ex.what() << std::endl;
    }
}

void FileCatalog::applyListing(unsigned serial, int directoryId, bool reparse, const ListingResult& result)
{
    if (serial != listingSerial || directoryId != selectedDirectoryId) {
        return; // a newer job, or another section opened meanwhile
    }
    if (reparse) {
        applyReparse(result);
    } else {
        listingOpen = false;
        applyOpenListing(result);
        if (reparseWanted) {
            reparseWanted = false;
            reparseDirectory();
        }
    }
}

std::vector<Glib::ustring> FileCatalog::rootsLeft(const std::vector<Glib::ustring>& jobRoots) const
{
    std::vector<Glib::ustring> left;
    for (const auto& root : jobRoots) {
        if (!containsRoot(selectedRoots, root)) {
            left.push_back(root);
        }
    }
    return left;
}

void FileCatalog::applyOpenListing(const ListingResult& result)
{
    const std::vector<Glib::ustring> left = rootsLeft(result.roots);

    fileNameList.clear();
    fileNameList.reserve(result.files.size());
    std::vector<Glib::ustring> toLoad;
    toLoad.reserve(result.files.size());
    for (const auto& name : result.files) {
        if (!left.empty() && insideAny(name, left)) {
            continue;
        }
        fileNameList.push_back(name);
        if (listingOpenFile.empty() || name != listingOpenFile) { // if we opened a file at the beginning don't add it again
            toLoad.push_back(name);
        }
    }
    raiseCacheLimit();

    queuePreviews(toLoad);

    _refreshProgressBar ();

    if (previewsToLoad == 0) {
        filepanel->loadingThumbs(M("PROGRESSBAR_NOIMAGES"), 0);
        sectionLoaded = true; // nothing to load: previewsFinished will not come
        markedCountChanged.emit();
    } else {
        filepanel->loadingThumbs(M("PROGRESSBAR_LOADINGTHUMBS"), 0);
    }
    updateLibraryHeader(); // the count instead of «…»

    std::vector<Glib::ustring> folders;
    for (const auto& folder : result.folders) {
        if (left.empty() || !insideAny(folder, left)) {
            folders.push_back(folder);
        }
    }
    refreshDirectoryMonitors(foldersToWatch(folders));
}

void FileCatalog::raiseCacheLimit()
{
    if (libraryEmpty || currentSection.kind != LibrarySection::All) {
        return;
    }
    // A multi-year library must fit in the thumbnail cache: past the limit the oldest entries are deleted and
    // rebuilt on the next visit. The limit follows the library by 25 % in steps of 10 000 and is never lowered
    // (Preferences keeps it too, see Preferences::okPressed).
    const std::size_t wanted = (fileNameList.size() * 5 / 4 + 9999) / 10000 * 10000;
    auto& cacheOptions = App::get().mut_options();
    if (wanted > cacheOptions.maxCacheEntries) {
        cacheOptions.maxCacheEntries = wanted;
        try {
            Options::save();
        } catch (const Options::Error& e) {
            std::cerr << "Library: options not saved: " << e.get_msg() << std::endl;
        }
    }
}

void FileCatalog::queuePreviews(const std::vector<Glib::ustring>& names)
{
    if (names.empty()) {
        return;
    }
    previewsToLoad += static_cast<int>(names.size());
    previewsPending = true;
    const bool feeding = previewQueueNext < previewQueue.size();
    previewQueue.insert(previewQueue.end(), names.begin(), names.end());
    if (!feeding) {
        const int directoryId = selectedDirectoryId;
        idle_register.add(
            [this, directoryId]() -> bool
            {
                return feedPreviewLoader(directoryId);
            },
            G_PRIORITY_DEFAULT_IDLE,
            true // shares the time slice with the previews that come back
        );
    }
}

bool FileCatalog::feedPreviewLoader(int directoryId)
{
    if (directoryId != selectedDirectoryId) {
        return false; // closeDir emptied the queue; a feeder of the new section is on its way
    }
    const gint64 start = g_get_monotonic_time();
    while (previewQueueNext < previewQueue.size()) {
        previewLoader->add(selectedDirectoryId, previewQueue[previewQueueNext++], this);
        if (g_get_monotonic_time() - start >= FEED_SLICE_US || !idlebudget::mayRun()) {
            break;
        }
    }
    if (previewQueueNext < previewQueue.size()) {
        return true;
    }
    previewQueue.clear();
    previewQueueNext = 0;
    if (previewsPending && previewLoader->isIdle()) {
        // Nothing was left to hand over (removeRoot took the rest) and the loader's last notice came between two
        // slices and was ignored: no other notice will come.
        previewsFinished(selectedDirectoryId);
    }
    return false;
}

void FileCatalog::dirSelected (const Glib::ustring& dirname, const Glib::ustring& openfile)
{

    try {
        const Glib::RefPtr<Gio::File> dir = Gio::File::create_for_path(dirname);

        if (!dir) {
            return;
        }

        openSourcesImpl({dir->get_parse_name()}, catalogScanOptions(App::get().options().browseRecursive), openfile, true);
    } catch (Glib::Exception& ex) {
        std::cout << ex.what();
    }
}

void FileCatalog::openSources(const std::vector<Glib::ustring>& roots, const ScanOptions& scan)
{
    try {
        openSourcesImpl(disjointRoots(roots), scan, "", false);
    } catch (Glib::Exception& ex) {
        std::cout << ex.what();
    }
}

void FileCatalog::openSourcesImpl(const std::vector<Glib::ustring>& roots, const ScanOptions& scan, const Glib::ustring& openfile, bool catalogMode)
{
    closeDir();
    previewsToLoad = 0;
    previewsLoaded = 0;

    // if openfile exists, we have to open it first (it is a command line argument)
    if (!openfile.empty()) {
        addAndOpenFile (openfile);
    }

    selectedRoots = roots;
    scanOptions = scan;
    catalogBrowsing = catalogMode;
    // Library sections always list subfolders: the toggle only acts on a folder of «Browse disks».
    bRecursive->set_sensitive(catalogMode);
    selectedDirectory = roots.size() == 1 ? roots[0] : Glib::ustring();

    BrowsePath->set_text(selectedDirectory);
    buttonBrowsePath->set_image(*iRefreshWhite);

    // The folders are read in the worker thread; applyOpenListing adds the files, starts the monitors and the
    // previews. Meanwhile the grid is empty, with «Reading folders…» in the status and no count in the header.
    listingOpen = true;
    listingOpenFile = openfile;
    filepanel->loadingThumbs(M("LIBRARY_LISTING"), 0);
    updateLibraryHeader();
    startListing(false);
}

void FileCatalog::removeRoot(const Glib::ustring& root)
{
    const auto rootPos = std::find_if(selectedRoots.begin(), selectedRoots.end(), [&root](const Glib::ustring& other) {
        return sameRoot(other, root);
    });
    if (rootPos == selectedRoots.end()) {
        return;
    }
    const Glib::ustring removed = *rootPos;
    selectedRoots.erase(rootPos);

    if (selectedRoots.empty()) {
        // The last root is gone: an empty grid, without the day headers and the count of the photos that left.
        closeDir();
        previewsToLoad = 0;
        previewsLoaded = 0;
        fileBrowser->redraw();
        _refreshProgressBar();
        filepanel->loadingThumbs(M("PROGRESSBAR_NOIMAGES"), 0);
        markedCountChanged.emit();
        return;
    }

    const auto underRoot = [&removed](const Glib::ustring& path) {
        return LibrarySources::isInside(path, removed);
    };

    std::vector<Glib::ustring> toRemove;
    for (const auto& entry : fileBrowser->getEntries()) {
        if (underRoot(entry->filename)) {
            toRemove.push_back(entry->filename);
        }
    }
    for (const auto& name : toRemove) {
        delete fileBrowser->delEntry(name);
        --previewsLoaded;
    }

    fileNameList.erase(
        std::remove_if(fileNameList.begin(), fileNameList.end(), underRoot),
        fileNameList.end());
    // Its files not yet handed to the preview loader are not loaded; those handed already are dropped on arrival
    // (previewReady). Should the root come back, the re-read then finds them neither in the grid nor queued.
    const auto queuedEnd = std::remove_if(previewQueue.begin() + previewQueueNext, previewQueue.end(), underRoot);
    previewsToLoad = std::max(0, previewsToLoad - static_cast<int>(previewQueue.end() - queuedEnd));
    previewQueue.erase(queuedEnd, previewQueue.end());
    dirMonitors.erase(
        std::remove_if(dirMonitors.begin(), dirMonitors.end(),
            [&underRoot](const FileMonitorInfo& info) { return underRoot(info.filePath); }),
        dirMonitors.end());

    if (!toRemove.empty()) {
        _refreshProgressBar();
    }
    markedCountChanged.emit();
}

std::vector<Glib::RefPtr<Gio::File>> FileCatalog::foldersToWatch(const std::vector<Glib::ustring>& listed)
{
    listedFolders.clear();
    listedFolders.insert(listed.begin(), listed.end());
    // A monitor keeps its folder open, and Windows will not rename, move or delete a folder while something inside
    // it is open: a library section watches only its roots, so the user can still reorganise the subfolders.
    // Changes deeper down show when the section opens again. A root that disappears is caught by its own monitor
    // (reparseDirectory drops it) and by the sidebar's checks (FilePanel::libraryFolderAvailabilityChanged).
    std::vector<Glib::RefPtr<Gio::File>> folders;
    for (const auto& folder : listed) {
        if (catalogBrowsing || containsRoot(selectedRoots, folder)) {
            folders.push_back(Gio::File::create_for_path(folder));
        }
    }
    return folders;
}

void FileCatalog::scheduleReparse()
{
    // A copy into an open folder sends an event for every file, and a rename sends two: the folders are read once,
    // a second after the last event. A section opened meanwhile (closeDir) drops the timer.
    reparseTimer.disconnect();
    const int directoryId = selectedDirectoryId;
    reparseTimer = Glib::signal_timeout().connect(
        [this, directoryId]() -> bool
        {
            if (directoryId == selectedDirectoryId) {
                reparseDirectory();
            }
            return false;
        },
        1000);
}

void FileCatalog::refreshDirectoryMonitors(const std::vector<Glib::RefPtr<Gio::File>> &dirs_to_monitor)
{
    std::vector<Glib::ustring> updated_dir_names;
    std::transform(
        dirs_to_monitor.cbegin(), dirs_to_monitor.cend(),
        std::back_inserter(updated_dir_names),
        [](const Glib::RefPtr<Gio::File> &updated_dir) { return updated_dir->get_path(); });

    // Remove monitors on directories that are no longer shown.
    dirMonitors.erase(
        std::remove_if(dirMonitors.begin(), dirMonitors.end(),
            [&updated_dir_names](const FileMonitorInfo &fileMonitorInfo) {
                return std::find(updated_dir_names.cbegin(), updated_dir_names.cend(), fileMonitorInfo.filePath) == updated_dir_names.cend();
            }),
        dirMonitors.end());

    // Add monitors that do not exist yet.
    std::vector<Glib::ustring> monitored_dir_names;
    std::transform(
        dirMonitors.cbegin(), dirMonitors.cend(),
        std::back_inserter(monitored_dir_names),
        [](const FileMonitorInfo &dir_monitor) { return dir_monitor.filePath; });
    for (const auto &dir_to_monitor : dirs_to_monitor) {
        const auto dir_path = dir_to_monitor->get_path();
        if (std::find(monitored_dir_names.cbegin(), monitored_dir_names.cend(), dir_path) != monitored_dir_names.cend()) {
            continue; // A monitor exists already.
        }
        auto dir_monitor = dir_to_monitor->monitor_directory();
        dir_monitor->signal_changed().connect(sigc::bind(sigc::mem_fun(*this, &FileCatalog::on_dir_changed), false));
        dirMonitors.emplace_back(dir_monitor, dir_path);
    }
}

void FileCatalog::enableTabMode(bool enable)
{
    if (inTabMode != enable) {
        setFilmstripLayout(enable);
    }
    inTabMode = enable;

    const auto& options = App::get().options();
    if (enable) {
        if (options.showFilmStripToolBar) {
            showToolBar();
        } else {
            hideToolBar();
        }

        exifInfo->set_active( options.filmStripShowFileNames );

    } else {
        hideToolBar(); // the library has the row above the grid instead
        exifInfo->set_active( options.showFileNames );
    }

    fileBrowser->enableTabMode(inTabMode);
    updateContentPage();

    redrawAll();
}

void FileCatalog::setFilmstripLayout(bool filmstrip)
{
    for (const auto& control : movableControls) {
        Gtk::Box* const destination = filmstrip ? control.filmstripBox : control.libraryBox;
        Gtk::Container* const oldParent = control.widget->get_parent();
        if (oldParent == destination) {
            continue;
        }
        control.widget->reference();
        if (oldParent) {
            oldParent->remove(*control.widget);
        }
        if (filmstrip && control.packEnd) {
            destination->pack_end(*control.widget, control.pack);
        } else {
            destination->pack_start(*control.widget, control.pack);
        }
        if (filmstrip) {
            // The library boxes hold only these controls, in the order of the list; the toolbars hold others too.
            const int position = control.anchor
                ? destination->child_property_position(*control.anchor).get_value() + (control.afterAnchor ? 1 : 0)
                : 0;
            destination->reorder_child(*control.widget, position);
        }
        control.widget->unreference();
    }

    // The filmstrip toolbar is one row of small icons; the «Filter» menu has room for words.
    rankFilterLabel->set_visible(!filmstrip);
    colorFilterLabel->set_visible(!filmstrip);
    bFilterClear->set_visible(filmstrip);
    bUnRanked->set_label(filmstrip ? Glib::ustring() : M("FILEBROWSER_SELECTION_UNRANKED"));
    fltrRankbox->set_spacing(filmstrip ? 0 : 3);
    fltrLabelbox->set_spacing(filmstrip ? 0 : 3);
    for (int i = 1; i < 13; ++i) {
        categoryButtons[i]->set_size_request(filmstrip ? -1 : 27, filmstrip ? -1 : 24);
    }
    for (int i = 0; i < 5; ++i) {
        bRank[i]->set_label(filmstrip ? Glib::ustring() : Glib::ustring::format(i + 1));
    }
    exifInfo->set_label(filmstrip ? Glib::ustring() : M("LIBRARY_THUMB_INFO"));

    // The selection bar floats over the bottom of the library grid: the last row can be scrolled above it.
    // A hidden widget asks for no room at all, so the bar is measured by its content and its own frame.
    int barHeight = 0;
    for (auto* const child : selectionBar->get_children()) {
        int minimumHeight = 0;
        int naturalHeight = 0;
        child->get_preferred_height(minimumHeight, naturalHeight);
        barHeight = std::max(barHeight, naturalHeight);
    }
    const auto style = selectionBar->get_style_context();
    const Gtk::Border padding = style->get_padding(style->get_state());
    const Gtk::Border border = style->get_border(style->get_state());
    barHeight += padding.get_top() + padding.get_bottom() + border.get_top() + border.get_bottom();
    fileBrowser->setBottomMargin(filmstrip ? 0 : barHeight + 2 * RTScalable::scalePixelSize(18));
}

void FileCatalog::updateLibraryHeader()
{
    const bool exifActive = filterPanel && filterPanel->isEnabled();
    const bool filterSet = !bFilterClear->get_active() || exifActive;
    filterDot->set_opacity(filterSet ? 1 : 0);
    resetSelectionButton->set_sensitive(filterSet || !Query->get_text().empty());

    if (inTabMode) {
        return;
    }

    libraryCount->set_visible(!libraryEmpty);
    if (listingOpen) {
        libraryCount->set_text("…"); // the folders are being read: the number is not known yet
        return;
    }

    // Marked lists only the photos with stars: the others are not "hidden by a filter".
    const bool markedOnly = currentSection.kind == LibrarySection::Marked;
    int total = 0;
    int shown = 0;
    for (const auto* entry : fileBrowser->getEntries()) {
        if (markedOnly && entry->thumbnail && !entry->thumbnail->isMarked()) {
            continue;
        }
        ++total;
        if (!entry->filtered) {
            ++shown;
        }
    }
    libraryCount->set_text(countText(shown, total, M("LIBRARY_COUNT"), M("LIBRARY_COUNT_FILTERED")));
}

void FileCatalog::updateSelectionBar()
{
    selectionBar->set_visible(!inTabMode && !libraryEmpty && selectedCount > 0);
}

void FileCatalog::_refreshProgressBar ()
{
    // In tab mode, no progress bar at all
    // Also mention that this progress bar only measures the FIRST pass (quick thumbnails)
    // The second, usually longer pass is done multithreaded down in the single entries and is NOT measured by this
    if (!inTabMode && (!previewsToLoad || std::floor(100.f * previewsLoaded / previewsToLoad) != std::floor(100.f * (previewsLoaded - 1) / previewsToLoad))) {

        const auto& options = App::get().options();
        if (!progressImage || !progressLabel) {
            // create tab label once
            Gtk::Notebook *nb = (Gtk::Notebook *)(filepanel->get_parent());
            Gtk::Grid* grid = Gtk::manage(new Gtk::Grid());
            setExpandAlignProperties (grid, false, false, Gtk::ALIGN_CENTER, Gtk::ALIGN_CENTER);
            progressImage = Gtk::manage(new RTImage("folder-closed", Gtk::ICON_SIZE_LARGE_TOOLBAR));
            progressLabel = Gtk::manage(new Gtk::Label(M("MAIN_FRAME_FILEBROWSER")));
            grid->attach_next_to(*progressImage, options.mainNBVertical ? Gtk::POS_TOP : Gtk::POS_RIGHT, 1, 1);
            grid->attach_next_to(*progressLabel, options.mainNBVertical ? Gtk::POS_TOP : Gtk::POS_RIGHT, 1, 1);
            grid->set_tooltip_markup(M("MAIN_FRAME_FILEBROWSER_TOOLTIP"));
            grid->show_all();
            if (options.mainNBVertical) {
                progressLabel->set_angle(90);
            }
            if (nb) {
                nb->set_tab_label(*filepanel, *grid);
            }
        }
        // The tab only names the library; the counts are in the library header. Loading shows in the icon.
        if (!previewsToLoad) {
            progressImage->set_from_icon_name("folder-closed", Gtk::ICON_SIZE_LARGE_TOOLBAR);
            updateLibraryHeader();
        } else {
            progressImage->set_from_icon_name("magnifier", Gtk::ICON_SIZE_LARGE_TOOLBAR);
            updateLibraryHeader();
            filepanel->loadingThumbs("", (double)previewsLoaded / previewsToLoad);
        }
        progressLabel->set_text(M("MAIN_FRAME_FILEBROWSER"));
    }
}

void FileCatalog::previewReady (int dir_id, FileBrowserEntry* fdn)
{
    idle_register.add(
        [this, dir_id, fdn]() -> bool
        {
            if ( dir_id != selectedDirectoryId ) {
                delete fdn;
                return false;
            }

            // the root of this preview may have been removed while it was loading
            bool inRoots = false;
            for (const auto& root : selectedRoots) {
                if (LibrarySources::isInside(fdn->filename, root)) {
                    inRoots = true;
                    break;
                }
            }
            if (!inRoots) {
                delete fdn;
                if (previewsToLoad > 0) {
                    --previewsToLoad;
                }
                _refreshProgressBar();
                return false;
            }

            // put it into the "full directory" browser
            fdn->setImageAreaToolListener (iatlistener);
            fileBrowser->addEntry_ (fdn);

            // update exif filter settings (minimal & maximal values of exif tags, cameras, lenses, etc...)
            const CacheImageData* cfs = fdn->thumbnail->getCacheImageData();

            {
                MyMutex::MyLock lock(dirEFSMutex);

                if (cfs->exifValid) {
                    if (cfs->fnumber < dirEFS.fnumberFrom) {
                        dirEFS.fnumberFrom = cfs->fnumber;
                    }

                    if (cfs->fnumber > dirEFS.fnumberTo) {
                        dirEFS.fnumberTo = cfs->fnumber;
                    }

                    if (cfs->shutter < dirEFS.shutterFrom) {
                        dirEFS.shutterFrom = cfs->shutter;
                    }

                    if (cfs->shutter > dirEFS.shutterTo) {
                        dirEFS.shutterTo = cfs->shutter;
                    }

                    if (cfs->iso > 0 && cfs->iso < dirEFS.isoFrom) {
                        dirEFS.isoFrom = cfs->iso;
                    }

                    if (cfs->iso > 0 && cfs->iso > dirEFS.isoTo) {
                        dirEFS.isoTo = cfs->iso;
                    }

                    if (cfs->focalLen < dirEFS.focalFrom) {
                        dirEFS.focalFrom = cfs->focalLen;
                    }

                    if (cfs->focalLen > dirEFS.focalTo) {
                        dirEFS.focalTo = cfs->focalLen;
                    }

                    //TODO: ass filters for HDR and PixelShift files
                }

                dirEFS.filetypes.insert (cfs->filetype);
                dirEFS.cameras.insert (cfs->getCamera());
                dirEFS.lenses.insert (cfs->lens);
                dirEFS.expcomp.insert (cfs->expcomp);
            }

            previewsLoaded++;

            _refreshProgressBar();
            return false;
        },
        G_PRIORITY_DEFAULT_IDLE,
        true // one per photo: a section of thousands must not hold up painting and clicks
    );
}

// Called within GTK UI thread
void FileCatalog::previewsFinishedUI(int dir_id)
{
    if ( dir_id != selectedDirectoryId ) {
        return;
    }
    // The files reach the loader a slice at a time (feedPreviewLoader), and it may run out of work between two slices:
    // such a notification comes too early. The previews are finished once every file has been handed over and the
    // loader has nothing left; the notification of its last job then finds nothing pending.
    if (!previewsPending || previewQueueNext < previewQueue.size() || !previewLoader->isIdle()) {
        return;
    }
    previewsPending = false;

    redrawAll();
    previewsToLoad = 0;

    if (filterPanel) {
        filterPanel->set_sensitive(true);
        metadataFilterButton->set_sensitive(true);
        if (!hasValidCurrentEFS) {
            MyMutex::MyLock lock(dirEFSMutex);
            filterPanel->setFilter(dirEFS, true);
        } else {
            filterPanel->setFilter(currentEFS, false);
        }
    }

    if (exportPanel) {
        exportPanel->set_sensitive(true);
    }

    // restart anything that might have been loaded low quality
    fileBrowser->refreshQuickThumbImages();
    fileBrowser->applyFilter(getFilter());  // refresh total image count
    _refreshProgressBar();
    sectionLoaded = true;
    markedCountChanged.emit();

    filepanel->loadingThumbs(M("PROGRESSBAR_READY"), 0);

    if (!imageToSelect_fname.empty()) {
        fileBrowser->selectImage(imageToSelect_fname);
        imageToSelect_fname = "";
    }

    if (!refImageForOpen_fname.empty() && actionNextPrevious != NAV_NONE) {
        fileBrowser->openNextPreviousEditorImage(refImageForOpen_fname, actionNextPrevious);
        refImageForOpen_fname = "";
        actionNextPrevious = NAV_NONE;
    }

    // newly added item might have been already trashed in a previous session
    trashChanged();
}

void FileCatalog::previewsFinished (int dir_id)
{
    idle_register.add(
        [this, dir_id]() -> bool
        {
            previewsFinishedUI(dir_id);
            return false;
        },
        // keep priority lower than on the other interface functions to make sure callbacks will not be executed out of order
        G_PRIORITY_DEFAULT_IDLE + 1
    );
}

void FileCatalog::setEnabled (bool e)
{
    enabled = e;
}

void FileCatalog::redrawAll ()
{
    fileBrowser->queue_draw ();
}

void FileCatalog::refreshThumbImages ()
{
    fileBrowser->refreshThumbImages ();
}

void FileCatalog::refreshHeight ()
{
    int newHeight = fileBrowser->getEffectiveHeight();

    if (newHeight < 5) {  // This may occur if there's no thumbnail.
        int w, h;
        get_size_request(w, h);
        newHeight = h;
    }

    // The toolbars may not have been allocated yet (they are hidden in the library): their natural heights count.
    int minimumHeight = 0;
    int naturalHeight = 0;
    if (hbToolBar1STB && hbToolBar1STB->is_visible()) {
        hbToolBar1STB->get_preferred_height(minimumHeight, naturalHeight);
        newHeight += naturalHeight;
    }

    if (buttonBarSTB->is_visible()) {
        buttonBarSTB->get_preferred_height(minimumHeight, naturalHeight);
        newHeight += naturalHeight;
    }

    set_size_request(0, newHeight + 2); // HOMBRE: yeah, +2, there's always 2 pixels missing... sorry for this dirty hack O:)
}

void FileCatalog::_openImage(const std::vector<Thumbnail*>& tmb)
{
    if (enabled && listener) {
        for (size_t i = 0; i < tmb.size(); i++) {
            // fileSelected does not complete with a fully loaded image, but it does do some preliminary checks
            if (!listener->fileSelected(tmb[i])) {
                tmb[i]->decreaseRef();
            } else if (!App::get().options().tabbedUI) {
                // allow only one image in single editor mode
                for (++i; i < tmb.size(); i++) {
                    tmb[i]->decreaseRef();
                }
                break;
            }
        }
    }
}

void FileCatalog::filterApplied()
{
    idle_register.add(
        [this]() -> bool
        {
            _refreshProgressBar();
            updateLibraryHeader(); // while loading, the progress bar skips most calls
            markedCountChanged.emit(); // a star given or taken changes the count of Marked
            return false;
        }
    );
}

void FileCatalog::openRequested(const std::vector<Thumbnail*>& tmb)
{
    for (const auto thumb : tmb) {
        thumb->increaseRef();
    }

    idle_register.add(
        [this, tmb]() -> bool
        {
            _openImage(tmb);
            return false;
        }
    );
}

void FileCatalog::deleteRequested(const std::vector<FileBrowserEntry*>& tbe, bool inclBatchProcessed, bool onlySelected)
{
    if (tbe.empty()) {
        return;
    }

    Gtk::MessageDialog msd (getToplevelWindow(this), M("FILEBROWSER_DELETEDIALOG_HEADER"), true, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_YES_NO, true);
    if (onlySelected) {
        msd.set_secondary_text(Glib::ustring::compose (inclBatchProcessed ? M("FILEBROWSER_DELETEDIALOG_SELECTEDINCLPROC") : M("FILEBROWSER_DELETEDIALOG_SELECTED"), tbe.size()), true);
    } else {
        msd.set_secondary_text(Glib::ustring::compose (M("FILEBROWSER_DELETEDIALOG_ALL"), tbe.size()), true);
    }

    if (msd.run() == Gtk::RESPONSE_YES) {
        for (unsigned int i = 0; i < tbe.size(); i++) {
            const auto fname = tbe[i]->filename;
            const auto md5 = tbe[i]->thumbnail->getMD5();
            // remove from browser
            delete fileBrowser->delEntry (fname);
            // remove from cache
            cacheMgr->clearFromCache (fname, md5, true);
            // delete from file system
            ::g_remove (fname.c_str ());
            // delete paramfile if found
            ::g_remove ((fname + App::PARAM_FILE_EXTENSION).c_str ());
            ::g_remove ((removeExtension(fname) + App::PARAM_FILE_EXTENSION).c_str ());
            // delete .thm file
            ::g_remove ((removeExtension(fname) + ".thm").c_str ());
            ::g_remove ((removeExtension(fname) + ".THM").c_str ());

            if (inclBatchProcessed) {
                const auto& options = App::get().options();
                Glib::ustring procfName = Glib::ustring::compose ("%1.%2", BatchQueue::calcAutoFileNameBase(fname), options.saveFormatBatch.format);
                ::g_remove (procfName.c_str ());

                Glib::ustring procfNameParamFile = Glib::ustring::compose ("%1.%2.out%3", BatchQueue::calcAutoFileNameBase(fname), options.saveFormatBatch.format, App::PARAM_FILE_EXTENSION);
                ::g_remove (procfNameParamFile.c_str ());
            }

            previewsLoaded--;
        }

        _refreshProgressBar();
        redrawAll ();
    }
}

void FileCatalog::copyMoveRequested(const std::vector<FileBrowserEntry*>& tbe, bool moveRequested)
{
    if (tbe.empty()) {
        return;
    }

    Glib::ustring fc_title;

    if (moveRequested) {
        fc_title = M("FILEBROWSER_POPUPMOVETO");
    } else {
        fc_title = M("FILEBROWSER_POPUPCOPYTO");
    }

    Gtk::FileChooserDialog fc (getToplevelWindow (this), fc_title, Gtk::FILE_CHOOSER_ACTION_SELECT_FOLDER );
    fc.add_button( M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
    fc.add_button( M("GENERAL_OK"), Gtk::RESPONSE_OK);
    auto& options = App::get().mut_options();
    if (!options.lastCopyMovePath.empty() && Glib::file_test(options.lastCopyMovePath, Glib::FILE_TEST_IS_DIR)) {
        fc.set_current_folder(options.lastCopyMovePath);
    } else {
        // open dialog at the 1-st file's path
        fc.set_current_folder(Glib::path_get_dirname(tbe[0]->filename));
    }
    //!!! TODO prevent dialog closing on "enter" key press

    if( fc.run() == Gtk::RESPONSE_OK ) {
        options.lastCopyMovePath = fc.get_current_folder();

        // iterate through selected files
        for (unsigned int i = 0; i < tbe.size(); i++) {
            Glib::ustring src_fPath = tbe[i]->filename;
            Glib::ustring src_Dir = Glib::path_get_dirname(src_fPath);
            Glib::RefPtr<Gio::File> src_file = Gio::File::create_for_path ( src_fPath );

            if( !src_file ) {
                continue;    // if file is missing - skip it
            }

            Glib::ustring fname = src_file->get_basename();
            Glib::ustring fname_noExt = removeExtension(fname);
            Glib::ustring fname_Ext = getExtension(fname);

            // construct  destination File Paths
            Glib::ustring dest_fPath = Glib::build_filename (options.lastCopyMovePath, fname);
            Glib::ustring dest_fPath_param = dest_fPath + App::PARAM_FILE_EXTENSION;

            if (moveRequested && (src_Dir == options.lastCopyMovePath)) {
                continue;
            }

            /* comparison of src_Dir and dest_Dir is done per image for compatibility with
            possible future use of Collections as source where each file's source path may be different.*/

            bool filecopymovecomplete = false;
            int i_copyindex = 1;

            while(!filecopymovecomplete) {
                // check for filename conflicts at destination - prevent overwriting (actually RT will crash on overwriting attempt)
                if (!Glib::file_test(dest_fPath, Glib::FILE_TEST_EXISTS) && !Glib::file_test(dest_fPath_param, Glib::FILE_TEST_EXISTS)) {
                    // copy/move file to destination
                    Glib::RefPtr<Gio::File> dest_file = Gio::File::create_for_path ( dest_fPath );

                    if (moveRequested) {
                        // move file
                        src_file->move(dest_file);
                        // re-attach cache files
                        cacheMgr->renameEntry (src_fPath, tbe[i]->thumbnail->getMD5(), dest_fPath);
                        // remove from browser
                        fileBrowser->delEntry (src_fPath);

                        previewsLoaded--;
                    } else {
                        src_file->copy(dest_file);
                    }


                    // attempt to copy/move paramFile only if it exist next to the src
                    Glib::RefPtr<Gio::File> scr_param = Gio::File::create_for_path (  src_fPath + App::PARAM_FILE_EXTENSION );

                    if (Glib::file_test( src_fPath + App::PARAM_FILE_EXTENSION, Glib::FILE_TEST_EXISTS)) {
                        Glib::RefPtr<Gio::File> dest_param = Gio::File::create_for_path ( dest_fPath_param);

                        // copy/move paramFile to destination
                        if (moveRequested) {
                            if (Glib::file_test( dest_fPath + App::PARAM_FILE_EXTENSION, Glib::FILE_TEST_EXISTS)) {
                                // profile already got copied to destination from cache after cacheMgr->renameEntry
                                // delete source profile as cleanup
                                ::g_remove ((src_fPath + App::PARAM_FILE_EXTENSION).c_str ());
                            } else {
                                scr_param->move(dest_param);
                            }
                        } else {
                            scr_param->copy(dest_param);
                        }
                    }

                    filecopymovecomplete = true;
                } else {
                    // adjust destination fname to avoid conflicts (append "_<index>", preserve extension)
                    Glib::ustring dest_fname = Glib::ustring::compose("%1%2%3%4%5", fname_noExt, "_", i_copyindex, ".", fname_Ext);
                    // re-construct  destination File Paths
                    dest_fPath = Glib::build_filename (options.lastCopyMovePath, dest_fname);
                    dest_fPath_param = dest_fPath + App::PARAM_FILE_EXTENSION;
                    i_copyindex++;
                }
            }//while
        } // i<tbe.size() loop

        redrawAll ();

        _refreshProgressBar();
    } // Gtk::RESPONSE_OK
}

void FileCatalog::developRequested(const std::vector<FileBrowserEntry*>& tbe, bool fastmode)
{
    queueJobs(tbe, fastmode, false, false);
}

void FileCatalog::exportRequested(const std::vector<FileBrowserEntry*>& tbe)
{
    if (!listener || tbe.empty()) {
        return;
    }

    ExportDialog dlg(getToplevelWindow(this), static_cast<int>(tbe.size()));
    if (dlg.run() != Gtk::RESPONSE_OK) {
        return;
    }
    dlg.store();
    dlg.hide();
    queueJobs(tbe, false, dlg.aiDenoise(), true);
}

void FileCatalog::queueJobs(const std::vector<FileBrowserEntry*>& tbe, bool fastmode, bool aiDenoise, bool start)
{
    if (listener) {
        std::vector<BatchQueueEntry*> entries;

        // TODO: (HOMBRE) should we still use parallelization here, now that thumbnails are processed asynchronously...?
        //#pragma omp parallel for ordered
        for (size_t i = 0; i < tbe.size(); i++) {
            FileBrowserEntry* fbe = tbe[i];
            Thumbnail* th = fbe->thumbnail;
            rtengine::procparams::ProcParams params = th->getProcParams();

            const auto& options = App::get().options();

            // if fast mode is selected, override (disable) params
            // controlling time and resource consuming tasks
            // and also those which effect is not pronounced after reducing the image size
            // TODO!!! could expose selections below via preferences
            if (fastmode) {
                if (!options.fastexport_use_fast_pipeline) {
                    if (options.fastexport_bypass_sharpening) {
                        params.sharpening.enabled = false;
                    }

                    if (options.fastexport_bypass_sharpenEdge) {
                        params.sharpenEdge.enabled = false;
                    }

                    if (options.fastexport_bypass_sharpenMicro) {
                        params.sharpenMicro.enabled = false;
                    }

                    //if (options.fastexport_bypass_lumaDenoise) params.lumaDenoise.enabled = false;
                    //if (options.fastexport_bypass_colorDenoise) params.colorDenoise.enabled = false;
                    if (options.fastexport_bypass_defringe) {
                        params.defringe.enabled = false;
                    }

                    if (options.fastexport_bypass_dirpyrDenoise) {
                        params.dirpyrDenoise.enabled = false;
                    }

                    if (options.fastexport_bypass_dirpyrequalizer) {
                        params.dirpyrequalizer.enabled = false;
                    }

                    if (options.fastexport_bypass_wavelet) {
                        params.wavelet.enabled = false;
                    }

                    //if (options.fastexport_bypass_raw_bayer_all_enhance) params.raw.bayersensor.all_enhance = false;
                    if (options.fastexport_bypass_raw_bayer_dcb_iterations) {
                        params.raw.bayersensor.dcb_iterations = 0;
                    }

                    if (options.fastexport_bypass_raw_bayer_dcb_enhance) {
                        params.raw.bayersensor.dcb_enhance = false;
                    }

                    if (options.fastexport_bypass_raw_bayer_lmmse_iterations) {
                        params.raw.bayersensor.lmmse_iterations = 0;
                    }

                    if (options.fastexport_bypass_raw_bayer_linenoise) {
                        params.raw.bayersensor.linenoise = 0;
                    }

                    if (options.fastexport_bypass_raw_bayer_greenthresh) {
                        params.raw.bayersensor.greenthresh = 0;
                    }

                    if (options.fastexport_bypass_raw_ccSteps) {
                        params.raw.bayersensor.ccSteps = params.raw.xtranssensor.ccSteps = 0;
                    }

                    if (options.fastexport_bypass_raw_ca) {
                        params.raw.ca_autocorrect = false;
                        params.raw.cared = 0;
                        params.raw.cablue = 0;
                    }

                    if (options.fastexport_bypass_raw_df) {
                        params.raw.df_autoselect = false;
                        params.raw.dark_frame = "";
                    }

                    if (options.fastexport_bypass_raw_ff) {
                        params.raw.ff_AutoSelect = false;
                        params.raw.ff_file = "";
                    }

                    params.raw.bayersensor.method = options.fastexport_raw_bayer_method;
                    params.raw.xtranssensor.method = options.fastexport_raw_xtrans_method;
                    params.icm.inputProfile = options.fastexport_icm_input_profile;
                    params.icm.workingProfile = options.fastexport_icm_working_profile;
                    params.icm.outputProfile = options.fastexport_icm_output_profile;
                    params.icm.outputIntent = rtengine::RenderingIntent(options.fastexport_icm_outputIntent);
                    params.icm.outputBPC = options.fastexport_icm_outputBPC;
                }

                if (params.resize.enabled) {
                    params.resize.width = rtengine::min(params.resize.width, options.fastexport_resize_width);
                    params.resize.height = rtengine::min(params.resize.height, options.fastexport_resize_height);
                    params.resize.longedge = rtengine::min(params.resize.longedge, options.fastexport_resize_longedge);
                    params.resize.shortedge = rtengine::min(params.resize.shortedge, options.fastexport_resize_shortedge);
                } else {
                    params.resize.width = options.fastexport_resize_width;
                    params.resize.height = options.fastexport_resize_height;
                    params.resize.longedge = options.fastexport_resize_longedge;
                    params.resize.shortedge = options.fastexport_resize_shortedge;
                }

                params.resize.enabled = options.fastexport_resize_enabled;
                params.resize.scale = options.fastexport_resize_scale;
                params.resize.appliesTo = options.fastexport_resize_appliesTo;
                params.resize.method = options.fastexport_resize_method;
                params.resize.dataspec = options.fastexport_resize_dataspec;
                params.resize.allowUpscaling = false;
            }

            exportchoice::applyAiDenoise(params, aiDenoise);
            rtengine::ProcessingJob* pjob = rtengine::ProcessingJob::create (fbe->filename, th->getType() == FT_Raw, params, fastmode && options.fastexport_use_fast_pipeline);

            int pw;
            int ph = BatchQueue::calcMaxThumbnailHeight();
            th->getThumbnailSize (pw, ph);

            // processThumbImage is the processing intensive part, but adding to queue must be ordered
            //#pragma omp ordered
            //{
            BatchQueueEntry* bqh = new BatchQueueEntry (pjob, params, fbe->filename, pw, ph, th, options.overwriteOutputFile);
            bqh->aiDenoise = aiDenoise;
            entries.push_back(bqh);
            //}
        }

        if (start) {
            listener->exportBatchQueueJobs(entries);
        } else {
            listener->addBatchQueueJobs(entries);
        }
    }
}

void FileCatalog::renameRequested(const std::vector<FileBrowserEntry*>& tbe)
{
    RenameDialog* renameDlg = new RenameDialog ((Gtk::Window*)get_toplevel());

    for (size_t i = 0; i < tbe.size(); i++) {
        renameDlg->initName (Glib::path_get_basename (tbe[i]->filename), tbe[i]->thumbnail->getCacheImageData());

        Glib::ustring ofname = tbe[i]->filename;
        Glib::ustring dirName = Glib::path_get_dirname (tbe[i]->filename);
        Glib::ustring baseName = Glib::path_get_basename (tbe[i]->filename);

        bool success = false;

        do {
            if (renameDlg->run () == Gtk::RESPONSE_OK) {
                Glib::ustring nBaseName = renameDlg->getNewName ();

                // if path has directory components, exit
                if (Glib::path_get_dirname (nBaseName) != ".") {
                    continue;
                }

                // if no extension is given, concatenate the extension of the original file
                Glib::ustring ext = getExtension (nBaseName);

                if (ext.empty()) {
                    nBaseName += "." + getExtension (baseName);
                }

                Glib::ustring nfname = Glib::build_filename (dirName, nBaseName);

                /* check if filename already exists*/
                if (Glib::file_test (nfname, Glib::FILE_TEST_EXISTS)) {
                    Glib::ustring msg_ = Glib::ustring("<b>") + escapeHtmlChars(nfname) + ": " + M("MAIN_MSG_ALREADYEXISTS") + "</b>";
                    Gtk::MessageDialog msgd (msg_, true, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
                    msgd.run ();
                } else {
                    success = true;

                    if (::g_rename (ofname.c_str (), nfname.c_str ()) == 0) {
                        cacheMgr->renameEntry (ofname, tbe[i]->thumbnail->getMD5(), nfname);
                        ::g_remove((ofname + App::PARAM_FILE_EXTENSION).c_str ());
                        reparseDirectory ();
                    }
                }
            } else {
                success = true;
            }
        } while (!success);

        renameDlg->hide ();
    }

    delete renameDlg;
}

void FileCatalog::selectionChanged(const std::vector<Thumbnail*>& tbe)
{
    selectedCount = tbe.size();
    developSelectionButton->set_sensitive(!tbe.empty());
    exportSelectionButton->set_sensitive(!tbe.empty());
    selectedPhotos->set_text(Glib::ustring::compose(M("LIBRARY_SELECTED"), tbe.size()));
    updateSelectionBar();
    if (fslistener) {
        fslistener->selectionChanged (tbe);
    }
}

void FileCatalog::clearFromCacheRequested(const std::vector<FileBrowserEntry*>& tbe, bool leavenotrace)
{
    if (tbe.empty()) {
        return;
    }

    for (unsigned int i = 0; i < tbe.size(); i++) {
        Glib::ustring fname = tbe[i]->filename;
        Glib::ustring md5 = tbe[i]->thumbnail->getMD5();
        // remove from cache
        cacheMgr->clearFromCache (fname, md5, leavenotrace);
    }
}

bool FileCatalog::isInTabMode() const
{
    return inTabMode;
}

void FileCatalog::categoryButtonToggled (Gtk::ToggleButton* b, bool isMouseClick)
{

    //was control key pressed (ignored if was not mouse click)
    bool control_down = modifierKey & GDK_CONTROL_MASK && isMouseClick;

    //was shift key pressed (ignored if was not mouse click)
    bool shift_down   = modifierKey & GDK_SHIFT_MASK && isMouseClick;

    // The event is process here, we can clear modifierKey now, it'll be set again on the next even
    modifierKey = 0;

    const int numCateg = sizeof(bCateg) / sizeof(bCateg[0]);
    const int numButtons = sizeof(categoryButtons) / sizeof(categoryButtons[0]);

    for (int i = 0; i < numCateg; i++) {
        bCateg[i].block (true);
    }

    // button already toggled when entering this function from a mouse click, so
    // we switch it back to its initial state.
    if (isMouseClick) {
        b->set_active(!b->get_active());
    }

    //if both control and shift keys were pressed, do nothing
    if (!(control_down && shift_down)) {

        fileBrowser->getScrollPosition (hScrollPos[lastScrollPos], vScrollPos[lastScrollPos]);

        //we look how many stars are already toggled on, if any
        int toggled_stars_count = 0, buttons = 0, start_star = 0, toggled_button = 0;

        for (int i = 0; i < numButtons; i++) {
            if (categoryButtons[i]->get_active()) {
                if (i > 0 && i < 17) {
                    toggled_stars_count ++;
                    start_star = i;
                }

                buttons |= (1 << i);
            }

            if (categoryButtons[i] == b) {
                toggled_button = i;
            }
        }

        // The full browser allows additive rating and color selection with ordinary clicks.
        control_down |= !inTabMode && isMouseClick && !shift_down && toggled_button > 0 && toggled_button < 13;

        // if no modifier key is pressed,
        if (!(control_down || shift_down)) {
            // if we're deselecting non-trashed or original
            if (toggled_button >= 18 && toggled_button <= 19 && (buttons & (1 << toggled_button))) {
                categoryButtons[0]->set_active (true);

                for (int i = 1; i < numButtons; i++) {
                    categoryButtons[i]->set_active (false);
                }
            }
            // if we're deselecting the only star still active
            else if (toggled_stars_count == 1 && (buttons & (1 << toggled_button))) {
                // activate clear-filters
                categoryButtons[0]->set_active (true);
                // deactivate the toggled filter
                categoryButtons[toggled_button]->set_active (false);
            }
            // if we're deselecting trash
            else if (toggled_button == 17 && (buttons & (1 << toggled_button))) {
                categoryButtons[0]->set_active (true);
                categoryButtons[17]->set_active (false);
            } else {
                // activate the toggled filter, deactivate the rest
                for (int i = 0; i < numButtons; i++) {
                    categoryButtons[i]->set_active (i == toggled_button);
                }
            }
        }
        //modifier key allowed only for stars and color labels...
        else if (toggled_button > 0 && toggled_button < 17) {
            if (control_down) {
                //control is pressed
                if (toggled_stars_count == 1 && (buttons & (1 << toggled_button))) {
                    //we're deselecting the only star still active, so we activate clear-filters
                    categoryButtons[0]->set_active(true);
                    //and we deselect the toggled star
                    categoryButtons[toggled_button]->set_active (false);
                } else if (toggled_stars_count >= 1) {
                    //we toggle the state of a star (eventually another one than the only one selected)
                    categoryButtons[toggled_button]->set_active(!categoryButtons[toggled_button]->get_active());
                } else {
                    //no star selected
                    //we deselect the 2 non star filters
                    if (buttons &  1    ) {
                        categoryButtons[0]->set_active(false);
                    }

                    if (buttons & (1 << 17)) {
                        categoryButtons[17]->set_active(false);
                    }

                    //and we toggle on the star
                    categoryButtons[toggled_button]->set_active (true);
                }
            } else {
                //shift is pressed, only allowed if 0 or 1 star & labels is selected
                if (!toggled_stars_count) {
                    //we deselect the 2 non star filters
                    if (buttons &  1      ) {
                        categoryButtons[0]->set_active(false);
                    }

                    if (buttons & (1 << 7)) {
                        categoryButtons[7]->set_active(false);
                    }

                    if (buttons & (1 << 13)) {
                        categoryButtons[13]->set_active(false);
                    }

                    if (buttons & (1 << 17)) {
                        categoryButtons[17]->set_active(false);
                    }

                    //and we set the start star to 1 (unrated images)
                    start_star = 1;
                    //we act as if one star were selected
                    toggled_stars_count = 1;
                }

                if (toggled_stars_count == 1) {
                    int current_star = min(start_star, toggled_button);
                    int last_star   = max(start_star, toggled_button);

                    //we permute the start and the end star for the next loop
                    for (; current_star <= last_star; current_star++) {
                        //we toggle on all the star in the range
                        if (!(buttons & (1 << current_star))) {
                            categoryButtons[current_star]->set_active(true);
                        }
                    }
                }

                //if more than one star & color label is selected, do nothing
            }
        }
        // ...or non-trashed or original with Control modifier
        else if (toggled_button >= 18 && toggled_button <= 19 && control_down) {
            Gtk::ToggleButton* categoryButton = categoryButtons[toggled_button];
            categoryButton->set_active (!categoryButton->get_active ());

            // If it was the first or last one, we reset the clear filter.
            if (buttons == 1 || buttons == (1 << toggled_button)) {
                bFilterClear->set_active (!categoryButton->get_active ());
            }
        }

        bool active_now, active_before;

        // FilterClear: set the right images
        // TODO: swapping FilterClear icon needs more work in categoryButtonToggled
        /*active_now = bFilterClear->get_active();
        active_before = buttons & (1 << (0)); // 0
        if      ( active_now && !active_before) bFilterClear->set_image (*iFilterClear);
        else if (!active_now &&  active_before) bFilterClear->set_image (*igFilterClear);*/

        // rank: set the right images
        for (int i = 0; i < 5; i++) {
            active_now = bRank[i]->get_active();
            active_before = buttons & (1 << (i + 2)); // 2,3,4,5,6

            if      ( active_now && !active_before) {
                bRank[i]->set_image (*iranked[i]);
            } else if (!active_now &&  active_before) {
                bRank[i]->set_image (*igranked[i]);
            }
        }

        active_now = bUnRanked->get_active();
        active_before = buttons & (1 << (1)); // 1

        if      ( active_now && !active_before) {
            bUnRanked->set_image (*iUnRanked);
        } else if (!active_now &&  active_before) {
            bUnRanked->set_image (*igUnRanked);
        }

        // color labels: set the right images
        for (int i = 0; i < 5; i++) {
            active_now = bCLabel[i]->get_active();
            active_before = buttons & (1 << (i + 8)); // 8,9,10,11,12

            if      ( active_now && !active_before) {
                bCLabel[i]->set_image (*iCLabeled[i]);
            } else if (!active_now &&  active_before) {
                bCLabel[i]->set_image (*igCLabeled[i]);
            }
        }

        active_now = bUnCLabeled->get_active();
        active_before = buttons & (1 << (7)); // 7

        if      ( active_now && !active_before) {
            bUnCLabeled->set_image (*iUnCLabeled);
        } else if (!active_now &&  active_before) {
            bUnCLabeled->set_image (*igUnCLabeled);
        }

        // Edited: set the right images
        for (int i = 0; i < 2; i++) {
            active_now = bEdited[i]->get_active();
            active_before = buttons & (1 << (i + 13)); //13,14

            if      ( active_now && !active_before) {
                bEdited[i]->set_image (*iEdited[i]);
            } else if (!active_now &&  active_before) {
                bEdited[i]->set_image (*igEdited[i]);
            }
        }

        // RecentlySaved: set the right images
        for (int i = 0; i < 2; i++) {
            active_now = bRecentlySaved[i]->get_active();
            active_before = buttons & (1 << (i + 15)); //15,16

            if      ( active_now && !active_before) {
                bRecentlySaved[i]->set_image (*iRecentlySaved[i]);
            } else if (!active_now &&  active_before) {
                bRecentlySaved[i]->set_image (*igRecentlySaved[i]);
            }
        }

        fileBrowser->applyFilter (getFilter ());
        _refreshProgressBar();

        //rearrange panels according to the selected filter
        removeIfThere (hBox, trashButtonBox);

        if (bTrash->get_active ()) {
            hBox->pack_start (*trashButtonBox, Gtk::PACK_SHRINK, 4);
        }

        hBox->queue_draw ();

        fileBrowser->setScrollPosition (hScrollPos[lastScrollPos], vScrollPos[lastScrollPos]);
    }

    for (int i = 0; i < numCateg; i++) {
        bCateg[i].block (false);
    }
}

void FileCatalog::showRecursiveToggled()
{
    bool state = bRecursive->get_active();

    if (state == App::get().options().browseRecursive) {
        // avoid unnecessary calls to dirSelected; this can happen when file catalog is reset to an older state
        return;
    }

    App::get().mut_options().browseRecursive = state;

    if (!catalogBrowsing || selectedDirectory.empty()) {
        // A library section lists its subfolders anyway: only the option is kept for «Browse disks».
        return;
    }

    // Killing background threads can sometimes block the UI for a long time,
    // This may be a spot where giving the user information is needed.
    previewLoader->removeAllJobs();
    thumbImageUpdater->removeAllJobs();

    const Glib::ustring dir = selectedDirectory;
    idle_register.add(
        [this, dir]() -> bool
        {
            if (catalogBrowsing && selectedDirectory == dir) {
                dirSelected(dir, "");
            }
            return false;
        }
    );
}

BrowserFilter FileCatalog::getFilter ()
{

    BrowserFilter filter;

    bool anyRankFilterActive = bUnRanked->get_active () || bRank[0]->get_active () || bRank[1]->get_active () || bRank[2]->get_active () || bRank[3]->get_active () || bRank[4]->get_active ();
    bool anyCLabelFilterActive = bUnCLabeled->get_active () || bCLabel[0]->get_active () || bCLabel[1]->get_active () || bCLabel[2]->get_active () || bCLabel[3]->get_active () || bCLabel[4]->get_active ();
    bool anyEditedFilterActive = bEdited[0]->get_active() || bEdited[1]->get_active();
    bool anyRecentlySavedFilterActive = bRecentlySaved[0]->get_active() || bRecentlySaved[1]->get_active();
    const bool anySupplementaryActive = bNotTrash->get_active() || bOriginal->get_active();
    /*
     * filter is setup in 2 steps
     * Step 1: handle individual filters
    */
    filter.showRanked[0] = bFilterClear->get_active() || bUnRanked->get_active () || bTrash->get_active () || anySupplementaryActive ||
                           anyCLabelFilterActive || anyEditedFilterActive || anyRecentlySavedFilterActive;

    filter.showCLabeled[0] = bFilterClear->get_active() || bUnCLabeled->get_active () || bTrash->get_active ()  || anySupplementaryActive ||
                             anyRankFilterActive || anyEditedFilterActive || anyRecentlySavedFilterActive;

    for (int i = 1; i <= 5; i++) {
        filter.showRanked[i] = bFilterClear->get_active() || bRank[i - 1]->get_active () || bTrash->get_active () || anySupplementaryActive ||
                               anyCLabelFilterActive || anyEditedFilterActive || anyRecentlySavedFilterActive;

        filter.showCLabeled[i] = bFilterClear->get_active() || bCLabel[i - 1]->get_active () || bTrash->get_active ()  || anySupplementaryActive ||
                                 anyRankFilterActive || anyEditedFilterActive || anyRecentlySavedFilterActive;
    }

    for (int i = 0; i < 2; i++) {
        filter.showEdited[i] = bFilterClear->get_active() || bEdited[i]->get_active () || bTrash->get_active ()  || anySupplementaryActive ||
                               anyRankFilterActive || anyCLabelFilterActive || anyRecentlySavedFilterActive;

        filter.showRecentlySaved[i] = bFilterClear->get_active() || bRecentlySaved[i]->get_active () || bTrash->get_active ()  || anySupplementaryActive ||
                                      anyRankFilterActive || anyCLabelFilterActive || anyEditedFilterActive;
    }


    /*
     * Step 2
     * handle the case when more than 1 filter is selected. This overrides values set in Step
     * if no filters in a group are active, filter.show for each member of that group will be set to true
     * otherwise they are set based on UI input
     */
    if ((anyRankFilterActive && anyCLabelFilterActive ) ||
            (anyRankFilterActive && anyEditedFilterActive ) ||
            (anyRankFilterActive && anyRecentlySavedFilterActive ) ||
            (anyCLabelFilterActive && anyEditedFilterActive ) ||
            (anyCLabelFilterActive && anyRecentlySavedFilterActive ) ||
            (anyEditedFilterActive && anyRecentlySavedFilterActive) ||
            (anySupplementaryActive && (anyRankFilterActive || anyCLabelFilterActive || anyEditedFilterActive || anyRecentlySavedFilterActive))) {

        filter.showRanked[0] = anyRankFilterActive ? bUnRanked->get_active () : true;
        filter.showCLabeled[0] = anyCLabelFilterActive ? bUnCLabeled->get_active () : true;

        for (int i = 1; i <= 5; i++) {
            filter.showRanked[i] = anyRankFilterActive ? bRank[i - 1]->get_active () : true;
            filter.showCLabeled[i] = anyCLabelFilterActive ? bCLabel[i - 1]->get_active () : true;
        }

        for (int i = 0; i < 2; i++) {
            filter.showEdited[i] = anyEditedFilterActive ? bEdited[i]->get_active() : true;
            filter.showRecentlySaved[i] = anyRecentlySavedFilterActive ? bRecentlySaved[i]->get_active() : true;
        }
    }


    filter.showTrash = bTrash->get_active () || !bNotTrash->get_active ();
    filter.showNotTrash = !bTrash->get_active ();
    filter.showOriginal = bOriginal->get_active();

    if (!filterPanel) {
        filter.exifFilterEnabled = false;
    } else {
        if (!hasValidCurrentEFS) {
            MyMutex::MyLock lock(dirEFSMutex);
            filter.exifFilter = dirEFS;
        } else {
            filter.exifFilter = currentEFS;
        }

        filter.exifFilterEnabled = filterPanel->isEnabled ();
    }

    //TODO add support for more query options. e.g by date, iso, f-number, etc
    //TODO could use date:<value>;iso:<value>  etc
    // default will be filename

    Glib::ustring decodedQueryFileName = Query->get_text(); // for now Query is only by file name

    // Determine the match mode - check if the first 2 characters are equal to "!="
    if (decodedQueryFileName.find("!=") == 0) {
        decodedQueryFileName = decodedQueryFileName.substr(2);
        filter.matchEqual = false;
    } else {
        filter.matchEqual = true;
    }

    // Consider that queryFileName consist of comma separated values (FilterString)
    // Evaluate if ANY of these FilterString are contained in the filename
    // This will construct OR filter within the queryFileName
    filter.vFilterStrings.clear();
    const std::vector<Glib::ustring> filterStrings = Glib::Regex::split_simple(",", decodedQueryFileName.uppercase());
    for (const auto& entry : filterStrings) {
        // ignore empty filterStrings. Otherwise filter will always return true if
        // e.g. queryFileName ends on "," and will stop being a filter
        if (!entry.empty()) {
            filter.vFilterStrings.push_back(entry);
        }
    }

    // The section Marked of the library: only photos with stars.
    filter.markedOnly = currentSection.kind == LibrarySection::Marked;
    return filter;
}

void FileCatalog::filterChanged ()
{
    //TODO !!! there is too many repetitive and unnecessary executions of
    // " fileBrowser->applyFilter (getFilter()); " throughout the code
    // this needs further analysis and cleanup
    fileBrowser->applyFilter (getFilter());
    _refreshProgressBar();
}

void FileCatalog::saveResetState ()
{
    resetData.directory = selectedDirectory;
    resetData.recursive = App::get().options().browseRecursive;
    resetData.catalog = catalogBrowsing;
}

bool FileCatalog::restoreResetState ()
{
    bool ret = false;

    if (!resetData.catalog) {
        // The image was opened from a library section; its photos are found there without browsing back.
        return ret;
    }

    if (resetData.recursive != App::get().options().browseRecursive) {
        // I think the program flow here needs to be explained:
        // The App::get().mut_options().browseRecursive is indeed set by the signal of the toggle button "showRecursiveToggled()"
        // However, the signal is handled only after the execution returns to the framework. The "buttonBrowsePathPressed()"
        // on the other hand instantly executes "DirBrowser::selectDir". If the recursive value is not set when this executes, the
        // directory might not contain the image of the "refImageForOpen_fname" variable or the one next to it that is supposed to
        // be opened.
        if (resetData.directory != selectedDirectory) {
            // this can be set only when "DirBrowser::selectDir" is called regardless of the recursive toggle or the toggle will get blocked
            App::get().mut_options().browseRecursive = resetData.recursive;
        }
        bRecursive->set_active(resetData.recursive);
        ret = true;
    }

    if (resetData.directory != selectedDirectory) {
        BrowsePath->set_text(resetData.directory);
        buttonBrowsePathPressed ();
        ret = true;
    }

    return ret;
}

void FileCatalog::reparseDirectory ()
{

    if (selectedRoots.empty()) {
        return;
    }
    if (listingOpen) {
        // The section is still being read: read it again once that list is in, so no change is missed.
        reparseWanted = true;
        return;
    }

    // The options of now, as a reopening would take them: the export folders to skip, the extensions, hidden files.
    scanOptions = catalogBrowsing ? catalogScanOptions(App::get().options().browseRecursive) : libraryScanOptions();
    // The roots, the files of the grid and the folders are read in the worker thread; applyReparse applies the
    // difference. A re-read asked for while one runs replaces it.
    startListing(true);
}

void FileCatalog::applyReparse(const ListingResult& result)
{
    // a root that is gone leaves the list; the other roots stay
    for (const auto& root : result.goneRoots) {
        removeRoot(root);
        if (selectedRoots.empty()) {
            return; // the last root: removeRoot closed the list
        }
    }
    const std::vector<Glib::ustring> left = rootsLeft(result.roots);

    // a thumbnailed file that has been deleted; one the walk listed after its check (a share that dropped out for a
    // moment) is there and stays
    std::set<std::string> listed;
    if (!result.goneFiles.empty()) {
        for (const auto& name : result.files) {
            listed.insert(name.raw());
        }
    }
    int removed = 0;
    for (const auto& name : result.goneFiles) {
        if (listed.count(name.raw())) {
            continue;
        }
        FileBrowserEntry* const entry = fileBrowser->delEntry(name);
        if (entry) {
            cacheMgr->clearFromCache(name, entry->thumbnail->getMD5(), true);
            delete entry;
            --previewsLoaded;
            ++removed;
        }
    }

    // a file that is not in a directory of interest
    if (selectedRoots.size() == 1 && (catalogBrowsing ? !App::get().options().browseRecursive : scanOptions.maxFolders == 0)) {
        std::vector<Glib::ustring> outside;
        for (const auto* entry : fileBrowser->getEntries()) {
            if (Glib::path_get_dirname(entry->filename) != selectedRoots[0]) {
                outside.push_back(entry->filename);
            }
        }
        for (const auto& name : outside) {
            delete fileBrowser->delEntry(name);
            --previewsLoaded;
            ++removed;
        }
    }

    if (removed > 0) {
        _refreshProgressBar();
    }

    // check if a new file has been added
    // The names are compared as they are: both lists come from the same scan, so a file has the same spelling in
    // each. A collate key depends on the locale, which the preview threads switch (setlocale), and now and then it
    // made a photo already in the grid look new, so it was added twice.
    // A file counts as known when it is in the last list, in the grid (a list cut short by a read error misses
    // some) or still waiting to be handed to the preview loader: the grid does not refuse a second entry.
    std::set<std::string> oldNames;
    for (const auto& oldName : fileNameList) {
        oldNames.insert(oldName.raw());
    }
    for (const auto* entry : fileBrowser->getEntries()) {
        oldNames.insert(entry->filename.raw());
    }
    for (std::size_t i = previewQueueNext; i < previewQueue.size(); ++i) {
        oldNames.insert(previewQueue[i].raw());
    }

    std::vector<Glib::ustring> names;
    names.reserve(result.files.size());
    std::vector<Glib::ustring> newNames;
    for (const auto& name : result.files) {
        if (!left.empty() && insideAny(name, left)) {
            continue;
        }
        names.push_back(name);
        if (oldNames.find(name.raw()) == oldNames.end()) {
            newNames.push_back(name);
        }
    }
    fileNameList = std::move(names);
    raiseCacheLimit(); // the library grew while All photos was open
    queuePreviews(newNames);
    if (!newNames.empty()) {
        _refreshProgressBar();
    }

    std::vector<Glib::ustring> folders;
    for (const auto& folder : result.folders) {
        if (left.empty() || !insideAny(folder, left)) {
            folders.push_back(folder);
        }
    }
    refreshDirectoryMonitors(foldersToWatch(folders));
    markedCountChanged.emit();
    // The header counts the new list; the sidebar counts its folders again, so the two agree
    sectionReread.emit(selectedRoots);
}

void FileCatalog::on_dir_changed (const Glib::RefPtr<Gio::File>& file, const Glib::RefPtr<Gio::File>& other_file, Gio::FileMonitorEvent event_type, bool internal)
{

    if ((App::get().options().has_retained_extention(file->get_parse_name())
            && (event_type == Gio::FILE_MONITOR_EVENT_CREATED || event_type == Gio::FILE_MONITOR_EVENT_DELETED || event_type == Gio::FILE_MONITOR_EVENT_CHANGED))
             || (event_type == Gio::FILE_MONITOR_EVENT_CREATED && Glib::file_test(file->get_path(), Glib::FileTest::FILE_TEST_IS_DIR))
             // a listed folder that is gone: in the library its monitor may be the one of the root above it
             || (event_type == Gio::FILE_MONITOR_EVENT_DELETED && listedFolders.count(file->get_path())))
    {
        scheduleReparse ();
    }
}

void FileCatalog::addAndOpenFile (const Glib::ustring& fname)
{
    auto file = Gio::File::create_for_path(fname);

    if (!file ) {
        return;
    }

    if (!file->query_exists()) {
        return;
    }

    try {

        const auto info = file->query_info();

        if (!info) {
            return;
        }

        const auto lastdot = info->get_name().find_last_of('.');
        if (lastdot != Glib::ustring::npos) {
            if (!App::get().options().is_extention_enabled(info->get_name().substr(lastdot + 1))) {
                return;
            }
        } else {
            return;
        }


        // if supported, load thumbnail first
        const auto tmb = cacheMgr->getEntry(file->get_parse_name());

        if (!tmb) {
            return;
        }

        FileBrowserEntry* entry = new FileBrowserEntry(tmb, file->get_parse_name());
        previewReady(selectedDirectoryId, entry);
        // open the file
        tmb->increaseRef();
        idle_register.add(
            [this, tmb]() -> bool
            {
                _openImage({tmb});
                return false;
            }
        );

    } catch(Gio::Error&) {}
}

void FileCatalog::emptyTrash ()
{

    const auto& t = fileBrowser->getEntries();
    std::vector<FileBrowserEntry*> toDel;

    for (const auto entry : t) {
        if ((static_cast<FileBrowserEntry*>(entry))->thumbnail->getTrashed()) {
            toDel.push_back(static_cast<FileBrowserEntry*>(entry));
        }
    }
    if (toDel.size() > 0) {
        deleteRequested(toDel, false, false);
        trashChanged();
    }
}

bool FileCatalog::trashIsEmpty ()
{

    const auto& t = fileBrowser->getEntries();

    for (const auto entry : t) {
        if ((static_cast<FileBrowserEntry*>(entry))->thumbnail->getTrashed()) {
            return false;
        }
    }
    return true;
}

void FileCatalog::zoomIn ()
{

    fileBrowser->zoomIn ();
    refreshHeight();

}
void FileCatalog::zoomOut ()
{

    fileBrowser->zoomOut ();
    refreshHeight();

}
void FileCatalog::refreshEditedState (const std::set<Glib::ustring>& efiles)
{

    editedFiles = efiles;
    fileBrowser->refreshEditedState (efiles);
}

void FileCatalog::exportRequested()
{
}

// Called within GTK UI thread
void FileCatalog::exifFilterChanged ()
{
    const bool isActive = filterPanel->isEnabled();
    metadataFilterButton->set_active(isActive);
    if (!isActive && filepanel->isShowingMetadataFilters() && filepanel->rightBox->get_visible()) {
        setRightPanelVisible(false);
        metadataFilterButton->grab_focus();
    }
    currentEFS = filterPanel->getFilter ();
    hasValidCurrentEFS = true;
    fileBrowser->applyFilter (getFilter ());
    _refreshProgressBar();
}

void FileCatalog::setFilterPanel (FilterPanel* fpanel)
{

    filterPanel = fpanel;
    filterPanel->set_sensitive (false);
    filterPanel->setFilterPanelListener (this);
}

void FileCatalog::setExportPanel(ExportPanel* expanel)
{
    exportPanel = expanel;
    exportPanel->set_sensitive (false);
    exportPanel->setExportPanelListener (this);
    fileBrowser->setExportPanel(expanel);
}

void FileCatalog::trashChanged ()
{
    if (trashIsEmpty()) {
        bTrash->set_image(*iTrashShowEmpty);
    } else {
        bTrash->set_image(*iTrashShowFull);
    }
}

// Called within GTK UI thread
void FileCatalog::buttonQueryClearPressed ()
{
    Query->set_text("");
    FileCatalog::executeQuery ();
}

void FileCatalog::resetSelectionFilters()
{
    Query->set_text("");
    categoryButtonToggled(bFilterClear, false);
    if (filterPanel && filterPanel->isEnabled()) {
        filterPanel->setEnabled(false);
    }
}

// Called within GTK UI thread
void FileCatalog::executeQuery()
{
    // if BrowsePath text was changed, do a full browse;
    // otherwise filter only

    if (BrowsePath->get_text() != selectedDirectory) {
        buttonBrowsePathPressed ();
    } else {
        FileCatalog::filterChanged ();
    }
}

bool FileCatalog::Query_key_pressed (GdkEventKey *event)
{

    bool shift = event->state & GDK_SHIFT_MASK;

    switch (event->keyval) {
    case GDK_KEY_Escape:

        // Clear Query if the Escape character is pressed within it
        if (!shift) {
            FileCatalog::buttonQueryClearPressed ();
            return true;
        }

        break;

    default:
        break;
    }

    return false;
}

void FileCatalog::updateFBQueryTB (bool singleRow)
{
    // Only the filmstrip toolbar follows this setting: the library has its search in the row above the grid.
    hbToolBar1->reference();

    if (singleRow) {
        if (hbToolBar1STB) {
            hbToolBar1STB->remove_with_viewport();
            removeIfThere(this, hbToolBar1STB, false);
            buttonBar->pack_start(*hbToolBar1, Gtk::PACK_EXPAND_WIDGET, 0);
            hbToolBar1STB = nullptr;
        }
    } else {
        if (!hbToolBar1STB) {
            removeIfThere(buttonBar, hbToolBar1, false);
            hbToolBar1STB = Gtk::manage(new MyScrolledToolbar());
            hbToolBar1STB->set_name("FileBrowserQueryToolbar");
            hbToolBar1STB->add(*hbToolBar1);
            hbToolBar1STB->show_all();
            hbToolBar1STB->set_no_show_all(true);
            hbToolBar1STB->set_visible(inTabMode && buttonBarSTB->get_visible());
            pack_start (*hbToolBar1STB, Gtk::PACK_SHRINK, 0);
            reorder_child(*hbToolBar1STB, 1); // under the row above the grid
        }
    }

    hbToolBar1->unreference();
}

void FileCatalog::updateFBToolBarVisibility (bool showFilmStripToolBar)
{
    if (showFilmStripToolBar) {
        showToolBar();
    } else {
        hideToolBar();
    }

    refreshHeight();
}

void FileCatalog::buttonBrowsePathPressed ()
{
    if (!catalogBrowsing && BrowsePath->get_text() == selectedDirectory) {
        // A library section: the button reads its folders again instead of turning it into «Browse disks».
        reparseDirectory();
        return;
    }

    Glib::ustring BrowsePathValue = BrowsePath->get_text();
    Glib::ustring DecodedPathPrefix = "";
    Glib::ustring FirstChar;

    // handle shortcuts in the BrowsePath -- START
    // read the 1-st character from the path
    FirstChar = BrowsePathValue.substr (0, 1);

    if (FirstChar == "~") { // home directory
        DecodedPathPrefix = PlacesBrowser::userHomeDir ();
    } else if (FirstChar == "!") { // user's pictures directory
        DecodedPathPrefix = PlacesBrowser::userPicturesDir ();
    }

    if (!DecodedPathPrefix.empty()) {
        BrowsePathValue = Glib::ustring::compose ("%1%2", DecodedPathPrefix, BrowsePathValue.substr (1, BrowsePath->get_text_length() - 1));
        BrowsePath->set_text(BrowsePathValue);
    }

    // handle shortcuts in the BrowsePath -- END

    // validate the path
    if (Glib::file_test(BrowsePathValue, Glib::FILE_TEST_IS_DIR) && selectDir) {
        selectDir (BrowsePathValue);
        if (!inTabMode) {
            moreButton->set_active(false); // the folder is open: the «…» menu has done its job
        }
    } else
        // error, likely path not found: show red arrow
    {
        buttonBrowsePath->set_image (*iRefreshRed);
    }
}

bool FileCatalog::BrowsePath_key_pressed (GdkEventKey *event)
{

    bool shift = event->state & GDK_SHIFT_MASK;

    switch (event->keyval) {
    case GDK_KEY_Escape:

        // On Escape character Reset BrowsePath to selectedDirectory
        if (!shift) {
            BrowsePath->set_text(selectedDirectory);
            // place cursor at the end
            BrowsePath->select_region(BrowsePath->get_text_length(), BrowsePath->get_text_length());
            return true;
        }

        break;

    default:
        break;
    }

    return false;
}

void FileCatalog::tbLeftPanel_1_visible (bool visible)
{
    if (visible) {
        tbLeftPanel_1->show();
        vSepiLeftPanel->show();
    } else {
        tbLeftPanel_1->hide();
        vSepiLeftPanel->hide();
    }
}
void FileCatalog::tbRightPanel_1_visible (bool visible)
{
    if (visible) {
        tbRightPanel_1->show();
    } else {
        tbRightPanel_1->hide();
    }
}
void FileCatalog::tbLeftPanel_1_toggled ()
{
    removeIfThere (filepanel->dirpaned, filepanel->libraryPanel, false);

    auto& options = App::get().mut_options();
    if (tbLeftPanel_1->get_active()) {
        filepanel->dirpaned->pack1 (*filepanel->libraryPanel, false, true);
        tbLeftPanel_1->set_image (*iLeftPanel_1_Hide);
        options.browserDirPanelOpened = true;
    } else {
        tbLeftPanel_1->set_image (*iLeftPanel_1_Show);
        options.browserDirPanelOpened = false;
    }
}

void FileCatalog::tbRightPanel_1_toggled ()
{
    auto& options = App::get().mut_options();
    if (tbRightPanel_1->get_active()) {
        filepanel->rightBox->show();
        tbRightPanel_1->set_image (*iRightPanel_1_Hide);
        options.browserToolPanelOpened = true;
    } else {
        filepanel->rightBox->hide();
        tbRightPanel_1->set_image (*iRightPanel_1_Show);
        options.browserToolPanelOpened = false;
    }
}

bool FileCatalog::CheckSidePanelsVisibility()
{
    return tbLeftPanel_1->get_active() || tbRightPanel_1->get_active();
}

void FileCatalog::toggleSidePanels()
{
    // toggle left AND right panels

    bool bAllSidePanelsVisible;
    bAllSidePanelsVisible = CheckSidePanelsVisibility();

    tbLeftPanel_1->set_active (!bAllSidePanelsVisible);
    tbRightPanel_1->set_active (!bAllSidePanelsVisible);
}

void FileCatalog::toggleLeftPanel()
{
    tbLeftPanel_1->set_active (!tbLeftPanel_1->get_active());
}

void FileCatalog::toggleRightPanel()
{
    tbRightPanel_1->set_active (!tbRightPanel_1->get_active());
}

void FileCatalog::setRightPanelVisible(bool visible)
{
    tbRightPanel_1->set_active(visible);
}


void FileCatalog::selectImage (Glib::ustring fname, bool clearFilters)
{
    if (clearFilters) { // clear all filters
        resetSelectionFilters();
    }

    if (restoreResetState()) {
        // Directory was changed -
        // If the user has traversed around directories in the File Browser and now wants to
        // reset the file catalog to the directory of the opened image with X or Y key
        //
        // the actual selection of image will be handled asynchronously at the end of FileCatalog::previewsFinishedUI
        imageToSelect_fname = fname;
    } else {
        fileBrowser->selectImage(fname);
        imageToSelect_fname = "";
    }
}


void FileCatalog::openNextPreviousEditorImage (Glib::ustring fname, eRTNav nextPrevious)
{
    if (restoreResetState()) {
        // Directory was changed -
        // If the user has traversed around directories in the File Browser and now wants to
        // continue from the image opened in the editor with SHIFT+F3/F4 keys
        refImageForOpen_fname = fname;
        actionNextPrevious = nextPrevious;
    } else {
        fileBrowser->openNextPreviousEditorImage(fname, nextPrevious);
        refImageForOpen_fname = "";
        actionNextPrevious = NAV_NONE;
    }
}

bool FileCatalog::handleShortcutKey (GdkEventKey* event)
{

    bool ctrl = event->state & GDK_CONTROL_MASK;
    bool shift = event->state & GDK_SHIFT_MASK;
    bool alt = event->state & GDK_MOD1_MASK;
#ifdef __WIN32__
    bool altgr = event->state & GDK_MOD2_MASK;
#else
    bool altgr = event->state & GDK_MOD5_MASK;
#endif
    modifierKey = event->state;

    // GUI Layout
    switch(event->keyval) {
    case GDK_KEY_l:
        if (!alt) {
            tbLeftPanel_1->set_active (!tbLeftPanel_1->get_active());    // toggle left panel
        }

        if (alt && !ctrl) {
            tbRightPanel_1->set_active (!tbRightPanel_1->get_active());    // toggle right panel
        }

        if (alt && ctrl) {
            tbLeftPanel_1->set_active (!tbLeftPanel_1->get_active()); // toggle left panel
            tbRightPanel_1->set_active (!tbRightPanel_1->get_active()); // toggle right panel
        }

        return true;

    case GDK_KEY_m:
        if (!ctrl && !alt) {
            toggleSidePanels();
        }

        return true;
    }

    if (shift) {
        switch(event->keyval) {
        case GDK_KEY_Escape:
            BrowsePath->set_text(selectedDirectory);
            // set focus on something neutral, this is useful to remove focus from BrowsePath and Query
            // when need to execute a shortcut, which otherwise will be typed into those fields
            filepanel->grab_focus();
            return true;
        }
    }

#ifdef __WIN32__

    if (!alt && shift && !altgr) {
        switch(event->hardware_keycode) {
        case 0x30:
            categoryButtonToggled(bUnRanked, false);
            return true;

        case 0x31:
            categoryButtonToggled(bRank[0], false);
            return true;

        case 0x32:
            categoryButtonToggled(bRank[1], false);
            return true;

        case 0x33:
            categoryButtonToggled(bRank[2], false);
            return true;

        case 0x34:
            categoryButtonToggled(bRank[3], false);
            return true;

        case 0x35:
            categoryButtonToggled(bRank[4], false);
            return true;

        case 0x36:
            categoryButtonToggled(bEdited[0], false);
            return true;

        case 0x37:
            categoryButtonToggled(bEdited[1], false);
            return true;
        }
    }

    if (!alt && !shift) {
        switch(event->keyval) {

        case GDK_KEY_Return:
        case GDK_KEY_KP_Enter:
            if (BrowsePath->is_focus()) {
                FileCatalog::buttonBrowsePathPressed ();
                return true;
            }

            break;
        }
    }

    if (alt && !shift) { // shift is reserved for color labeling
        switch(event->hardware_keycode) {
        case 0x30:
            categoryButtonToggled(bUnCLabeled, false);
            return true;

        case 0x31:
            categoryButtonToggled(bCLabel[0], false);
            return true;

        case 0x32:
            categoryButtonToggled(bCLabel[1], false);
            return true;

        case 0x33:
            categoryButtonToggled(bCLabel[2], false);
            return true;

        case 0x34:
            categoryButtonToggled(bCLabel[3], false);
            return true;

        case 0x35:
            categoryButtonToggled(bCLabel[4], false);
            return true;

        case 0x36:
            categoryButtonToggled(bRecentlySaved[0], false);
            return true;

        case 0x37:
            categoryButtonToggled(bRecentlySaved[1], false);
            return true;
        }
    }

#else

    if (!alt && shift && !altgr) {
        switch(event->hardware_keycode) {
        case 0x13:
            categoryButtonToggled(bUnRanked, false);
            return true;

        case 0x0a:
            categoryButtonToggled(bRank[0], false);
            return true;

        case 0x0b:
            categoryButtonToggled(bRank[1], false);
            return true;

        case 0x0c:
            categoryButtonToggled(bRank[2], false);
            return true;

        case 0x0d:
            categoryButtonToggled(bRank[3], false);
            return true;

        case 0x0e:
            categoryButtonToggled(bRank[4], false);
            return true;

        case 0x0f:
            categoryButtonToggled(bEdited[0], false);
            return true;

        case 0x10:
            categoryButtonToggled(bEdited[1], false);
            return true;
        }
    }

    if (!alt && !shift) {
        switch(event->keyval) {

        case GDK_KEY_Return:
        case GDK_KEY_KP_Enter:
            if (BrowsePath->is_focus()) {
                FileCatalog::buttonBrowsePathPressed ();
                return true;
            }

            break;
        }
    }

    if (alt && !shift) { // shift is reserved for color labeling
        switch(event->hardware_keycode) {
        case 0x13:
            categoryButtonToggled(bUnCLabeled, false);
            return true;

        case 0x0a:
            categoryButtonToggled(bCLabel[0], false);
            return true;

        case 0x0b:
            categoryButtonToggled(bCLabel[1], false);
            return true;

        case 0x0c:
            categoryButtonToggled(bCLabel[2], false);
            return true;

        case 0x0d:
            categoryButtonToggled(bCLabel[3], false);
            return true;

        case 0x0e:
            categoryButtonToggled(bCLabel[4], false);
            return true;

        case 0x0f:
            categoryButtonToggled(bRecentlySaved[0], false);
            return true;

        case 0x10:
            categoryButtonToggled(bRecentlySaved[1], false);
            return true;
        }
    }

#endif

    auto& options = App::get().mut_options();
    if (!ctrl || (alt && !options.tabbedUI)) {
        switch(event->keyval) {

        case GDK_KEY_bracketright:
            coarsePanel->rotateRight();
            return true;

        case GDK_KEY_bracketleft:
            coarsePanel->rotateLeft();
            return true;

        case GDK_KEY_i:
        case GDK_KEY_I:
            exifInfo->set_active (!exifInfo->get_active());
            return true;

        case GDK_KEY_plus:
        case GDK_KEY_equal:
            zoomIn();
            return true;

        case GDK_KEY_minus:
        case GDK_KEY_underscore:
            zoomOut();
            return true;
        default: // do nothing, avoids a cppcheck false positive
            break;
        }
    }

    if (ctrl && !alt) {
        bool findKey = gdk_keyval_to_lower(event->keyval) == GDK_KEY_f;
#ifdef __WIN32__
        // GDK on Windows stores the virtual key in hardware_keycode.
        findKey = findKey || event->hardware_keycode == 'F';
#endif
        if (findKey && !shift && !altgr) {
            Query->grab_focus();
            Query->select_region(0, -1);
            return true;
        }

        switch (event->keyval) {
        case GDK_KEY_o:
            if (!inTabMode) {
                moreButton->set_active(true); // the folder path is in the «…» menu of the library
            }
            BrowsePath->select_region(0, BrowsePath->get_text_length());
            BrowsePath->grab_focus();
            return true;

        case GDK_KEY_t:
        case GDK_KEY_T:
            modifierKey = 0; // HOMBRE: yet another hack.... otherwise the shortcut won't work
            categoryButtonToggled(bTrash, false);
            return true;
        }
    }

    if (!ctrl && !alt && shift) {
        switch (event->keyval) {
        case GDK_KEY_t:
        case GDK_KEY_T:
            if (inTabMode) {
                if (options.showFilmStripToolBar) {
                    hideToolBar();
                } else {
                    showToolBar();
                }

                options.showFilmStripToolBar = !options.showFilmStripToolBar;
            }

            return true;
        }
    }

    if (!ctrl && !alt && !shift) {
        switch (event->keyval) {
        case GDK_KEY_t:
        case GDK_KEY_T:
            if (inTabMode) {
                if (options.showFilmStripToolBar) {
                    hideToolBar();
                } else {
                    showToolBar();
                }

                options.showFilmStripToolBar = !options.showFilmStripToolBar;
            }

            refreshHeight();
            return true;
        }
    }

    if (!ctrl && !alt) {
        switch (event->keyval) {
        case GDK_KEY_f:
            fileBrowser->getInspector()->showWindow(false, true);
            return true;
        case GDK_KEY_F:
            fileBrowser->getInspector()->showWindow(false, false);
            return true;
        }
    }

    return fileBrowser->keyPressed(event);
}

bool FileCatalog::handleShortcutKeyRelease(GdkEventKey* event)
{
    bool ctrl = event->state & GDK_CONTROL_MASK;
    bool alt = event->state & GDK_MOD1_MASK;

    if (!ctrl && !alt) {
        switch (event->keyval) {
        case GDK_KEY_f:
        case GDK_KEY_F:
            fileBrowser->getInspector()->hideWindow();
            return true;
        }
    }

    return false;
}

void FileCatalog::showToolBar()
{
    // The old toolbars belong to the filmstrip of «Develop»; the library has the row above the grid.
    if (!inTabMode) {
        return;
    }

    if (hbToolBar1STB) {
        hbToolBar1STB->show();
    }

    buttonBarSTB->show();
}

void FileCatalog::hideToolBar()
{
    if (hbToolBar1STB) {
        hbToolBar1STB->hide();
    }

    buttonBarSTB->hide();
}

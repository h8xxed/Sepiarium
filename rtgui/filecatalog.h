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

#include <atomic>
#include <memory>
#include <set>
#include <thread>

#include <giomm.h>

#include "exiffiltersettings.h"
#include "exportpanel.h"
#include "filebrowser.h"
#include "fileselectionchangelistener.h"
#include "fileselectionlistener.h"
#include "libraryscan.h"
#include "librarysection.h"
#include "filterpanel.h"
#include "previewloader.h"
#include "threadutils.h"

#include "rtengine/noncopyable.h"

// How the catalog lists folders: the old single-folder browsing (from the browse options) and the library.
ScanOptions catalogScanOptions(bool recursive);
ScanOptions libraryScanOptions();

class FilePanel;
class CoarsePanel;
class ToolBar;

/*
 * Class:
 *   - handling the list of file (add/remove them)
 *   - handling the thumbnail toolbar,
 *   - monitoring the directory (for any change)
 */
class FileCatalog final : public Gtk::Box,
    public PreviewLoaderListener,
    public FilterPanelListener,
    public FileBrowserListener,
    public ExportPanelListener,
    public rtengine::NonCopyable
{
public:
    typedef sigc::slot<void, const Glib::ustring&> DirSelectionSlot;

private:
    struct FileMonitorInfo {
        FileMonitorInfo(const Glib::RefPtr<Gio::FileMonitor> &file_monitor, const Glib::ustring &file_path) :
            fileMonitor(file_monitor), filePath(file_path) {}
        Glib::RefPtr<Gio::FileMonitor> fileMonitor;
        Glib::ustring filePath;
    };

    /**
     * @brief Data that is used to reset the file catalog contents if user presses Y,X or SHIFT+F3/F4
     */
    struct DirectoryResetInfo {
        DirectoryResetInfo() :
            recursive(false), catalog(false) {}
        bool          recursive;
        bool          catalog;    // a folder of «Browse disks»; library sections are not reset
        Glib::ustring directory;
    };

    // A control of the old two toolbars: in the library it lives in the row above the grid or in one of its menus,
    // in the filmstrip of «Develop» it goes back to its old place (after or before anchor, or first).
    struct MovableControl {
        Gtk::Widget* widget;
        Gtk::Box* libraryBox;
        Gtk::Box* filmstripBox;
        Gtk::Widget* anchor;
        bool afterAnchor;
        bool packEnd;
        Gtk::PackOptions pack;
    };

    // The boxes of the row above the grid and of its menus that receive the controls of the old toolbars.
    struct LibraryPlaces {
        Gtk::Box* query;
        Gtk::Box* zoom;
        Gtk::Box* filterRating;
        Gtk::Box* filterOther;
        Gtk::Box* moreBrowse;
        Gtk::Box* moreInfo;
        Gtk::Box* tools;
    };

    FilePanel* filepanel;
    Gtk::Box* hBox;
    Gtk::Overlay* gridOverlay;            // the grid with the selection bar floating above it
    Gtk::Stack* contentStack;             // "grid": the photos, "empty": the page of an empty library
    Gtk::Box* libraryHeader;
    Gtk::Label* libraryTitle;
    Gtk::Label* libraryCount;             // "128 photos", or "12 of 128 photos" while a filter hides some
    Gtk::Button* addToLibraryButton;      // only for a folder of «Browse disks»
    Gtk::MenuButton* filterButton;
    Gtk::Widget* filterDot;               // on «Filter» while a filter is set
    Gtk::MenuButton* moreButton;          // «…»
    Gtk::Box* selectionBar;               // «Selected: N · Develop · To export queue · ×» while photos are selected
    int selectedCount = 0;
    std::vector<MovableControl> movableControls;
    sigc::signal<void> browseDisks;
    Gtk::Button* emptyAddButton = nullptr; // «Add photos» of the empty library page
    LibrarySection currentSection{LibrarySection::All, Glib::ustring()};
    bool libraryEmpty = false;
    bool sectionLoaded = false;           // all previews of the open section are in the grid
    sigc::signal<void> markedCountChanged;
    sigc::signal<void, std::vector<Glib::ustring>> sectionReread;
    sigc::signal<void, Gtk::Widget&> addPhotos;
    sigc::signal<void, Glib::ustring> addToLibrary;
    Glib::ustring selectedDirectory;      // the only root, or empty when several roots are open
    std::vector<Glib::ustring> selectedRoots;
    ScanOptions scanOptions{false, false, {}, 0, 0};
    bool catalogBrowsing = false;          // opened through dirSelected: options are read live on every reparse
    DirectoryResetInfo resetData;
    int selectedDirectoryId;
    bool enabled;
    bool inTabMode;  // Tab mode has e.g. different progress bar handling
    Glib::ustring imageToSelect_fname;
    Glib::ustring refImageForOpen_fname; // Next/previous for Editor's perspective
    eRTNav actionNextPrevious;

    FileSelectionListener* listener;
    FileSelectionChangeListener* fslistener;
    ImageAreaToolListener* iatlistener;
    DirSelectionSlot selectDir;

    // The two old toolbars, shown only in the filmstrip of «Develop» (T key); the library has the row above the grid.
    Gtk::Box* buttonBar;
    MyScrolledToolbar* buttonBarSTB;
    Gtk::Box* hbToolBar1;
    MyScrolledToolbar* hbToolBar1STB;

    Gtk::Box* fltrRankbox;
    Gtk::Box* fltrLabelbox;
    Gtk::Box* fltrVbox1;
    Gtk::Label* rankFilterLabel;
    Gtk::Label* colorFilterLabel;
    Gtk::Button* resetSelectionButton;
    Gtk::Label* selectedPhotos;
    Gtk::ToggleButton* metadataFilterButton;
    Gtk::Button* developSelectionButton;
    Gtk::Button* exportSelectionButton;

    Gtk::Box* fltrEditedBox;
    Gtk::Box* fltrRecentlySavedBox;
    Gtk::Box* fltrVbox2;

    Gtk::Separator* vSepiLeftPanel;

    Gtk::ToggleButton* tbLeftPanel_1;
    Gtk::ToggleButton* tbRightPanel_1;
    Gtk::ToggleButton* bFilterClear;
    Gtk::ToggleButton* bUnRanked;
    Gtk::ToggleButton* bRank[5];
    Gtk::ToggleButton* bUnCLabeled;
    Gtk::ToggleButton* bCLabel[5];//color label
    Gtk::ToggleButton* bEdited[2];
    Gtk::ToggleButton* bRecentlySaved[2];
    Gtk::ToggleButton* bTrash;
    Gtk::ToggleButton* bNotTrash;
    Gtk::ToggleButton* bOriginal;
    Gtk::ToggleButton* bRecursive;
    Gtk::ToggleButton* categoryButtons[20];
    Gtk::ToggleButton* exifInfo;
    sigc::connection bCateg[20];
    Gtk::Image* iFilterClear, *igFilterClear;
    Gtk::Image* iranked[5], *igranked[5], *iUnRanked, *igUnRanked;
    Gtk::Image* iCLabeled[5], *igCLabeled[5], *iUnCLabeled, *igUnCLabeled;
    Gtk::Image* iEdited[2], *igEdited[2];
    Gtk::Image* iRecentlySaved[2], *igRecentlySaved[2];
    Gtk::Image *iTrashShowEmpty, *iTrashShowFull;
    Gtk::Image *iNotTrash, *iOriginal;
    Gtk::Image *iRefreshWhite, *iRefreshRed;
    Gtk::Image *iLeftPanel_1_Show, *iLeftPanel_1_Hide, *iRightPanel_1_Show, *iRightPanel_1_Hide;

    Gtk::Box* hbBrowsePath;
    Gtk::Entry* BrowsePath;
    Gtk::Button* buttonBrowsePath;

    Gtk::Entry* Query;

    double hScrollPos[18];
    double vScrollPos[18];
    int lastScrollPos;

    Gtk::Box* trashButtonBox;

    Gtk::Button* zoomInButton;
    Gtk::Button* zoomOutButton;

    RTImage* progressImage;
    Gtk::Label* progressLabel;

    MyMutex dirEFSMutex;
    ExifFilterSettings dirEFS;
    ExifFilterSettings currentEFS;
    bool hasValidCurrentEFS;

    FilterPanel* filterPanel;
    ExportPanel* exportPanel;

    int previewsToLoad;
    int previewsLoaded;


    std::vector<Glib::ustring> fileNameList;
    std::set<Glib::ustring> editedFiles;
    guint modifierKey; // any modifiers held when rank button was pressed

    std::vector<FileMonitorInfo> dirMonitors;
    std::set<Glib::ustring> listedFolders; // every folder the last walk listed, watched or not
    sigc::connection reparseTimer;        // the folders are read again once file events stop for a second

    // The folders of the open section are read in a worker thread: an external disk that sleeps would otherwise hold
    // the window for seconds. A newer job cancels the running one. Cancel is seen only between two entries, so a
    // worker that is busy when a new job comes (walking or posting) is left behind to return alone, posting nothing,
    // and a fresh thread takes the job; once MAX_ABANDONED_WALKS are left behind, the job waits instead (startListing).
    // The thread touches no widget and no option, and of the catalog only idle_register: it posts its result there
    // under the shared state's lock while owner is set, and the destructor clears owner under that lock (the thread may
    // outlive the catalog at exit). The result is applied in the GUI thread (applyListing).
    struct ListingJob;
    struct ListingResult;
    struct ListingState;
    std::shared_ptr<ListingState> listingState;
    std::thread listingThread;
    unsigned listingSerial = 0;           // the job whose result is wanted; a result of another one is dropped
    bool listingOpen = false;             // the open section waits for its list: «Reading folders…», no count yet
    bool reparseWanted = false;           // a re-read asked for while the open section was still being read
    Glib::ustring listingOpenFile;        // the file from the command line: in the grid already
    // Files waiting to be handed to the preview loader: a slice of them per main loop iteration (feedPreviewLoader).
    std::vector<Glib::ustring> previewQueue;
    std::size_t previewQueueNext = 0;
    bool previewsPending = false;         // files were handed over and the section has not finished loading them

    IdleRegister idle_register;

    void addAndOpenFile (const Glib::ustring& fname);
    void openSourcesImpl(const std::vector<Glib::ustring>& roots, const ScanOptions& scan, const Glib::ustring& openfile, bool catalogMode);
    // Reads the folders of selectedRoots in the worker thread. reparse: also checks the roots and the files of the
    // grid, and applies only the difference.
    void startListing(bool reparse);
    void cancelListing();
    static void listingWork(std::shared_ptr<ListingState> state);
    static void walk(const ListingJob& job, const std::atomic<bool>& cancel, ListingResult& result);
    void applyListing(unsigned serial, int directoryId, bool reparse, const ListingResult& result);
    void applyOpenListing(const ListingResult& result);
    void applyReparse(const ListingResult& result);
    // The roots of a job that left the section while it ran (removeRoot): their files and folders are not taken.
    std::vector<Glib::ustring> rootsLeft(const std::vector<Glib::ustring>& jobRoots) const;
    // All photos listed (open or refresh): the thumbnail cache limit rises with the library, saved once per rise.
    void raiseCacheLimit();
    void queuePreviews(const std::vector<Glib::ustring>& names);
    bool feedPreviewLoader(int directoryId);
    // The section on screen chosen again: the roots it has now, then the reparse path.
    bool isOpenSection(const LibrarySection& section, const std::vector<Glib::ustring>& roots) const;
    void refreshSection(const std::vector<Glib::ustring>& roots);
    BrowserFilter getFilter ();
    // Puts the controls of the old toolbars in the row above the grid (library) or back into the toolbars (filmstrip).
    void setFilmstripLayout(bool filmstrip);
    Gtk::Widget* buildEmptyLibraryPage();
    LibraryPlaces buildLibraryHeader();
    void buildSelectionBar();
    bool placeSelectionBar(Gtk::Widget* widget, Gdk::Rectangle& allocation);
    void updateContentPage();
    // The count next to the title, the dot on «Filter» and «Reset».
    void updateLibraryHeader();
    void updateSelectionBar();
    void resetSelectionFilters();
    void refreshDirectoryMonitors(const std::vector<Glib::RefPtr<Gio::File>> &dirs_to_monitor);
    // The folders to watch of those a walk listed (kept in listedFolders): all of them in «Browse disks», only
    // the roots in the library.
    std::vector<Glib::RefPtr<Gio::File>> foldersToWatch(const std::vector<Glib::ustring>& listed);
    // Many events (a copy or an export into an open folder, a rename is two) make one reading of the folders.
    void scheduleReparse();
    void trashChanged ();

public:
    // thumbnail browsers
    FileBrowser* fileBrowser;

    CoarsePanel* coarsePanel;
    ToolBar* toolBar;

    FileCatalog (CoarsePanel* cp, ToolBar* tb, FilePanel* filepanel);
    ~FileCatalog() override;
    void dirSelected (const Glib::ustring& dirname, const Glib::ustring& openfile);
    // Closes the open list and shows the files of all roots, watching every folder visited. Returns at once: the
    // folders are read in the worker thread and the files appear when the list arrives.
    void openSources(const std::vector<Glib::ustring>& roots, const ScanOptions& scan);
    // Drops the pictures and folder watches of one root; the other roots stay. Safe for a root gone from disk.
    void removeRoot(const Glib::ustring& root);
    void closeDir    ();
    // Opens a section of the library sidebar under its title. Browse lists one folder as the old catalog did
    // (openfile: a file from the command line); the other kinds list all their roots with the library scan.
    // The library section already on screen is read again instead: scroll position and selection stay.
    void showSection(const LibrarySection& section, const std::vector<Glib::ustring>& roots, const Glib::ustring& title, const Glib::ustring& openfile = Glib::ustring());
    // The library has no folders: the page with «Add photos» instead of the grid.
    void showEmptyLibrary();
    // Photos with stars among the loaded ones of All photos or Marked; -1 in other sections or while loading.
    int markedCount() const;
    sigc::signal<void>& signalMarkedCountChanged();
    // The open section was read again (a click on it, files changed in its folders): the roots it has now.
    sigc::signal<void, std::vector<Glib::ustring>>& signalSectionReread();
    sigc::signal<void, Gtk::Widget&>& signalAddPhotos(); // the button of the empty library page
    sigc::signal<void, Glib::ustring>& signalAddToLibrary(); // the folder of «Browse disks» shown now
    sigc::signal<void>& signalBrowseDisks();         // «Browse disks» of the «…» menu
    // Both buttons wait while a copy into the library runs.
    void setAddEnabled(bool enabled);
    void refreshEditedState (const std::set<Glib::ustring>& efiles);

    // previewloaderlistener interface
    void previewReady (int dir_id, FileBrowserEntry* fdn) override;
    void previewsFinished (int dir_id) override;
    // called asynchronously from the main event loop
    void previewsFinishedUI(int dir_id);

    void _refreshProgressBar();

    void setInspector(Inspector* inspector)
    {
        if (fileBrowser) {
            fileBrowser->setInspector(inspector);
        }
    }
    void disableInspector()
    {
        if (fileBrowser) {
            fileBrowser->disableInspector();
        }
    }
    void enableInspector()
    {
        if (fileBrowser) {
            fileBrowser->enableInspector();
        }
    }

    // filterpanel interface
    void exifFilterChanged () override;

    // exportpanel interface
    void exportRequested() override;

    Glib::ustring lastSelectedDir ()
    {
        return selectedDirectory;
    }
    void setEnabled (bool e);   // if not enabled, it does not open image
    void enableTabMode(bool enable);  // sets progress bar

    // accessors for FileBrowser
    void redrawAll ();
    void refreshThumbImages ();
    void refreshHeight ();

    void filterApplied() override;
    void openRequested(const std::vector<Thumbnail*>& tbe) override;
    void deleteRequested(const std::vector<FileBrowserEntry*>& tbe, bool inclBatchProcessed, bool onlySelected) override;
    void copyMoveRequested(const std::vector<FileBrowserEntry*>& tbe, bool moveRequested) override;
    void developRequested(const std::vector<FileBrowserEntry*>& tbe, bool fastmode) override;
    void exportRequested(const std::vector<FileBrowserEntry*>& tbe) override;
    // Queues the photos with their parameters (fast export: the lighter ones; AI: the sRGB output profile and
    // the job's AI flag); start: and starts the queue.
    void queueJobs(const std::vector<FileBrowserEntry*>& tbe, bool fastmode, bool aiDenoise, bool start);
    void renameRequested(const std::vector<FileBrowserEntry*>& tbe) override;
    void selectionChanged(const std::vector<Thumbnail*>& tbe) override;
    void clearFromCacheRequested(const std::vector<FileBrowserEntry*>& tbe, bool leavenotrace) override;
    bool isInTabMode() const override;

    void emptyTrash ();
    bool trashIsEmpty ();

    void setFileSelectionListener (FileSelectionListener* l)
    {
        listener = l;
    }
    void setFileSelectionChangeListener (FileSelectionChangeListener* l)
    {
        fslistener = l;
    }
    void setImageAreaToolListener (ImageAreaToolListener* l)
    {
        iatlistener = l;
    }
    void setDirSelector (const DirSelectionSlot& selectDir);

    void setFilterPanel (FilterPanel* fpanel);
    void setExportPanel (ExportPanel* expanel);
    void exifInfoButtonToggled();
    void categoryButtonToggled (Gtk::ToggleButton* b, bool isMouseClick);
    void showRecursiveToggled();
    bool capture_event(GdkEventButton* event);
    void filterChanged ();

    void saveResetState ();
    bool restoreResetState ();

    void on_realize() override;
    void reparseDirectory ();
    void _openImage (const std::vector<Thumbnail*>& tmb);

    void zoomIn ();
    void zoomOut ();

    void buttonBrowsePathPressed ();
    bool BrowsePath_key_pressed (GdkEventKey *event);
    void buttonQueryClearPressed ();
    void executeQuery ();
    bool Query_key_pressed(GdkEventKey *event);
    void updateFBQueryTB (bool singleRow);
    void updateFBToolBarVisibility (bool showFilmStripToolBar);

    void tbLeftPanel_1_toggled ();
    void tbLeftPanel_1_visible (bool visible);
    void tbRightPanel_1_toggled ();
    void tbRightPanel_1_visible (bool visible);

    void openNextImage ()
    {
        fileBrowser->openNextImage();
    }
    void openPrevImage ()
    {
        fileBrowser->openPrevImage();
    }
    void selectImage (Glib::ustring fname, bool clearFilters);
    void openNextPreviousEditorImage (Glib::ustring fname, eRTNav nextPrevious);

    bool handleShortcutKey (GdkEventKey* event);
    bool handleShortcutKeyRelease(GdkEventKey *event);

    bool CheckSidePanelsVisibility();
    void toggleSidePanels();
    void toggleLeftPanel();
    void toggleRightPanel();
    void setRightPanelVisible(bool visible);

    void showToolBar();
    void hideToolBar();

    void on_dir_changed (const Glib::RefPtr<Gio::File>& file, const Glib::RefPtr<Gio::File>& other_file, Gio::FileMonitorEvent event_type, bool internal);

};

inline void FileCatalog::setDirSelector (const FileCatalog::DirSelectionSlot& selectDir)
{
    this->selectDir = selectDir;
}

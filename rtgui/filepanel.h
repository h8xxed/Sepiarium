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

#include <memory>
#include <thread>

#include <gtkmm.h>

#include "exportpanel.h"
#include "filecatalog.h"
#include "fileselectionlistener.h"
#include "filterpanel.h"
#include "history.h"
#include "importdialog.h"
#include "librarypanel.h"
#include "librarysources.h"
#include "placesbrowser.h"
#include "prefetchslot.h"
#include "pparamschangelistener.h"
#include "progressconnector.h"
#include "recentbrowser.h"

#include "rtengine/noncopyable.h"

class BatchToolPanelCoordinator;
class RTWindow;
class DirBrowser;

class FilePanel final :
    public Gtk::Paned,
    public FileSelectionListener,
    public rtengine::NonCopyable
{
public:
    FilePanel ();
    ~FilePanel () override;

    Gtk::Paned* placespaned;              // Places, Recent Folders and the folder tree: the «Browse disks» page
    Gtk::Paned* dirpaned;
    LibraryPanel* libraryPanel;           // the left panel of the catalog
    LibrarySources librarySources;        // the folders of the library, as in options.librarySources

    Gtk::Box* rightBox;

    DirBrowser* dirBrowser;
    FilterPanel* filterPanel;
    ExportPanel* exportPanel;
    FileCatalog* fileCatalog;
    Gtk::Paned *ribbonPane;

    void setParent (RTWindow* p);
    void init (); // don't call it directly, the constructor calls it as idle source
    void on_realize () override;
    void on_map () override;
    void on_unmap () override;
    void setAspect();
    void showMetadataFilters();
    bool isShowingMetadataFilters() const;
    void open (const Glib::ustring& d); // open a file or a directory
    // Opens a section of the library in the grid and highlights it in the sidebar; an empty library shows its page.
    void openLibrarySection(const LibrarySection& section);
    // Opens the «Add photos» window for a folder or for dropped photos, then adds the folder in place or copies
    // the photos in the background. While a copy runs, nothing else is added.
    void addPhotos(const ImportDialog::Request& request);
    bool importRunning() const;
    // «Stop» next to the copy progress: the copy ends after the file being copied (its unfinished part is
    // removed), what is copied joins the library and a window tells what was not copied.
    void cancelImport();
    // Closing the program: stops the copy and waits for it at most 5 s; what is in the destination by then
    // joins the library.
    void stopImport();
    void refreshEditedState (const std::set<Glib::ustring>& efiles)
    {
        fileCatalog->refreshEditedState (efiles);
    }
    void loadingThumbs(Glib::ustring str, double rate);

    // call this before closing RT: it saves file browser's related things into options
    void saveOptions ();

    // interface fileselectionlistener
    bool fileSelected(Thumbnail* thm) override;
    bool addBatchQueueJobs(const std::vector<BatchQueueEntry*>& entries) override;
    bool exportBatchQueueJobs(const std::vector<BatchQueueEntry*>& entries) override;

    void optionsChanged         ();
    bool imageLoaded( Thumbnail* thm, ProgressConnector<rtengine::InitialImage*> * );
    // The single editor shows fname: read ahead the photo it would step to next, on the way the user went.
    void editorSettled(const Glib::ustring& fname);

    bool handleShortcutKey (GdkEventKey* event);
    bool handleShortcutKeyRelease(GdkEventKey *event);
    void updateTPVScrollbar (bool hide);
    void updateToolPanelToolLocations(
        const std::vector<Glib::ustring> &favorites, bool cloneFavoriteTools);

private:
    void on_NB_switch_page(Gtk::Widget* page, guint page_num);
    void browseFolderSelected(const Glib::ustring& dirname, const Glib::ustring& openfile);
    // «Add photos»: a menu of photos or a folder (one Windows dialog cannot pick both).
    void showAddMenu(Gtk::Widget& button);
    void choosePhotosToAdd();
    void chooseFolderToAdd();
    // Adds the folder (or finds the library folder that already holds it) and shows the library in the sidebar;
    // returns that library folder, empty for an empty path.
    Glib::ustring addFolderToLibrary(const Glib::ustring& folder);

    // The copy of an import: one worker thread; see startCopy and stopImport.
    struct ImportJob;
    void startCopy(const ImportDialog::Choice& choice);
    static void runCopy(std::shared_ptr<ImportJob> job);
    void showCopyProgress();
    void copyFinished();
    // Cancels the copy and waits for its thread at most 5 s; true if it has returned (and is joined).
    bool endCopyThread();
    // The library and «Last import» in options and in the sidebar after a copy; false if nothing is in the
    // destination nor already in the library.
    bool recordCopy(const ImportJob& job);
    // A copy that failed for some file or was stopped: a window that stays until it is closed.
    void showImportResult(const ImportJob& job);
    // Library folders, «Last import» and the import root are written at once, not only when the program closes.
    void saveLibraryOptions();
    Glib::ustring copyProgressText() const;
    void setAddEnabled(bool enabled);
    void removeFolderFromLibrary(const Glib::ustring& folder);
    void libraryFolderAvailabilityChanged(const Glib::ustring& folder, bool available);
    void updateMarkedCount();
    bool checkLibraryFolders();

    LibrarySection currentSection{LibrarySection::All, Glib::ustring()};
    std::vector<Glib::ustring> currentRoots;   // the roots the grid lists now
    // Startup: library sections wait until the library folders have answered (at most 2 s), see init.
    bool foldersChecked = false;
    bool sectionWaiting = false;   // sectionAfterCheck opens when the check is over
    LibrarySection sectionAfterCheck{LibrarySection::All, Glib::ustring()};
    sigc::connection focusConnection;
    sigc::connection availabilityTimer;        // every 5 s while the catalog is shown

    PlacesBrowser* placesBrowser;
    RecentBrowser* recentBrowser;

    Inspector* inspectorPanel;
    Gtk::Paned* tpcPaned;
    BatchToolPanelCoordinator* tpc;
    History* history;
    RTWindow* parent;
    Gtk::Notebook* rightNotebook;
    sigc::connection rightNotebookSwitchConn;

    struct pendingLoad {
        bool complete;
        ProgressConnector<rtengine::InitialImage*> *pc;
        Thumbnail *thm;
    };
    MyMutex pendingLoadMutex;
    std::vector<struct pendingLoad*> pendingLoads;

    int error;

    // Reads the photo to open, or takes it from the read-ahead slot. Runs on the loading thread.
    rtengine::InitialImage* loadImage(const Glib::ustring& fname, bool raw);
    // The next photo of the single editor, read ahead (only the single editor: empty in the tabbed one).
    std::unique_ptr<PrefetchSlot<rtengine::InitialImage>> prefetch;
    Glib::ustring lastSettled;  // the photo shown before, for the way the user goes

    bool importDialogOpen = false;
    Gtk::Menu addMenu;
    std::shared_ptr<ImportJob> importJob;      // set while a copy runs
    std::thread importThread;
    std::unique_ptr<Gtk::MessageDialog> importResult; // the last result window, hidden once closed

    IdleRegister idle_register;
};

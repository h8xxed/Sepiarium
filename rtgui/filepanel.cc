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
#include "filepanel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>

#include "batchtoolpanelcoord.h"
#include "dirbrowser.h"
#include "editorpanel.h"
#include "filmstripclick.h"
#include "inspector.h"
#include "multilangmgr.h"
#include "placesbrowser.h"
#include "rtengine/imagesource.h"
#include "sourcepicker.h"
#include "thumbnail.h"
#include "windows/rtwindow.h"

#ifdef _WIN32
#include "rtengine/leanwindows.h"
#endif // _WIN32

namespace
{

// The read-ahead slot names a photo by its file and whether it is raw, which the load needs.
std::string prefetchKey(const Glib::ustring& fname, bool raw)
{
    return (raw ? "raw:" : "img:") + fname.raw();
}

bool prefetchRaw(const std::string& key)
{
    return key.compare(0, 4, "raw:") == 0;
}

Glib::ustring prefetchFile(const std::string& key)
{
    return Glib::ustring(key.substr(4));
}

// Size and modification time: a photo read ahead is used only while its file stays the same.
std::string prefetchStamp(const std::string& key)
{
    try {
        const Glib::RefPtr<Gio::FileInfo> info = Gio::File::create_for_path(prefetchFile(key))->query_info(
            G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_TIME_MODIFIED "," G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC);
        return std::to_string(info->get_size()) + ':' + std::to_string(info->get_attribute_uint64(G_FILE_ATTRIBUTE_TIME_MODIFIED))
            + '.' + std::to_string(info->get_attribute_uint32(G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC));
    } catch (const Glib::Exception&) {
        return std::string();
    }
}

rtengine::InitialImage* prefetchLoad(const std::string& key)
{
#ifdef _WIN32
    // Reading ahead gives way to the editor's own work.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
    int error = 0;
    return rtengine::InitialImage::load(prefetchFile(key), prefetchRaw(key), &error, nullptr);
}

void prefetchRelease(rtengine::InitialImage* image)
{
    image->decreaseRef();
}

} // namespace

FilePanel::FilePanel () : libraryPanel(nullptr), parent(nullptr), error(0)
{
    const auto& options = App::get().options();

    if (!options.tabbedUI) {
        prefetch.reset(new PrefetchSlot<rtengine::InitialImage>(prefetchLoad, prefetchRelease, prefetchStamp));
    }

    // Contains everything except for the batch Tool Panel and tabs (Fast Export, Inspect, etc)
    dirpaned = Gtk::manage ( new Gtk::Paned () );
    dirpaned->set_position (options.dirBrowserWidth);

    // The directory tree
    dirBrowser = Gtk::manage ( new DirBrowser () );
    // Places
    placesBrowser = Gtk::manage ( new PlacesBrowser () );
    // Recent Folders
    recentBrowser = Gtk::manage ( new RecentBrowser () );

    // The whole left panel. Contains Places, Recent Folders and Folders.
    placespaned = Gtk::manage ( new Gtk::Paned (Gtk::ORIENTATION_VERTICAL) );
    placespaned->set_name ("PlacesPaned");
    placespaned->set_size_request(250, 100);
    placespaned->set_position (options.dirBrowserHeight);

    Gtk::Box* obox = Gtk::manage (new Gtk::Box(Gtk::ORIENTATION_VERTICAL));
    obox->get_style_context()->add_class ("plainback");
    obox->pack_start (*recentBrowser, Gtk::PACK_SHRINK, 4);
    obox->pack_start (*dirBrowser);

    placespaned->pack1 (*placesBrowser, false, true);
    placespaned->pack2 (*obox, true, true);

    // The library sidebar. Its second page, «Browse disks», holds the old Places, Recent Folders and folder tree.
    libraryPanel = Gtk::manage(new LibraryPanel());
    libraryPanel->browsePage()->pack_start(*placespaned, Gtk::PACK_EXPAND_WIDGET);
    dirpaned->pack1 (*libraryPanel, false, false);

    tpc = new BatchToolPanelCoordinator (this);
    // Location bar
    fileCatalog = Gtk::manage ( new FileCatalog (tpc->coarse, tpc->getToolBar(), this) );
    // Holds the location bar and thumbnails
    ribbonPane = Gtk::manage ( new Gtk::Paned() );
    ribbonPane->set_name("CatalogBrowserPane");
    ribbonPane->add(*fileCatalog);
    ribbonPane->set_size_request(50, 150);
    dirpaned->pack2 (*ribbonPane, true, true);

    DirBrowser::DirSelectionSignal dirSelected = dirBrowser->dirSelected ();
    dirSelected.connect (sigc::mem_fun (*this, &FilePanel::browseFolderSelected));
    dirSelected.connect (sigc::mem_fun (recentBrowser, &RecentBrowser::dirSelected));
    dirSelected.connect (sigc::mem_fun (placesBrowser, &PlacesBrowser::dirSelected));
    dirSelected.connect (sigc::mem_fun (tpc, &BatchToolPanelCoordinator::dirSelected));
    fileCatalog->setDirSelector (sigc::mem_fun (dirBrowser, &DirBrowser::selectDir));
    placesBrowser->setDirSelector (sigc::mem_fun (dirBrowser, &DirBrowser::selectDir));
    recentBrowser->setDirSelector (sigc::mem_fun (dirBrowser, &DirBrowser::selectDir));
    fileCatalog->setFileSelectionListener (this);

    libraryPanel->signalSectionSelected().connect(sigc::mem_fun(*this, &FilePanel::openLibrarySection));
    sourcepicker::fillMenu(addMenu, [this]() { choosePhotosToAdd(); }, [this]() { chooseFolderToAdd(); });
    libraryPanel->signalAddPhotos().connect(sigc::mem_fun(*this, &FilePanel::showAddMenu));
    libraryPanel->signalRemoveFolder().connect(sigc::mem_fun(*this, &FilePanel::removeFolderFromLibrary));
    libraryPanel->signalAvailabilityChanged().connect(sigc::mem_fun(*this, &FilePanel::libraryFolderAvailabilityChanged));
    fileCatalog->signalMarkedCountChanged().connect(sigc::mem_fun(*this, &FilePanel::updateMarkedCount));
    fileCatalog->signalSectionReread().connect([this](const std::vector<Glib::ustring>& roots) {
        libraryPanel->refreshCounts(roots);
    });
    fileCatalog->signalAddPhotos().connect(sigc::mem_fun(*this, &FilePanel::showAddMenu));
    // A folder of «Browse disks» (a memory card, say) gets the same choice of keeping or copying.
    fileCatalog->signalAddToLibrary().connect([this](const Glib::ustring& folder) {
        addPhotos(ImportDialog::Request{folder, {}});
    });
    fileCatalog->signalBrowseDisks().connect(sigc::mem_fun(*libraryPanel, &LibraryPanel::showBrowsePage));

    rightBox = Gtk::manage ( new Gtk::Box () );
    rightBox->set_name("CatalogRightPanel");
    rightBox->set_size_request(350, 100);
    rightNotebook = Gtk::manage ( new Gtk::Notebook () );
    rightNotebookSwitchConn = rightNotebook->signal_switch_page().connect_notify( sigc::mem_fun(*this, &FilePanel::on_NB_switch_page) );
    //Gtk::Box* taggingBox = Gtk::manage ( new Gtk::Box(Gtk::ORIENTATION_VERTICAL) );

    history = Gtk::manage ( new History (false) );

    tpc->addPParamsChangeListener (history);
    history->setProfileChangeListener (tpc);
    history->set_size_request(-1, 50);

    Gtk::ScrolledWindow* sFilterPanel = Gtk::manage ( new Gtk::ScrolledWindow() );
    sFilterPanel->set_name("CatalogMetadataPanel");
    filterPanel = Gtk::manage ( new FilterPanel () );
    sFilterPanel->add (*filterPanel);

    inspectorPanel = new Inspector();
    fileCatalog->setInspector(inspectorPanel);

    Gtk::ScrolledWindow* sExportPanel = Gtk::manage ( new Gtk::ScrolledWindow() );
    exportPanel = Gtk::manage ( new ExportPanel () );
    sExportPanel->add (*exportPanel);
    sExportPanel->set_policy(Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);

    fileCatalog->setFilterPanel (filterPanel);
    fileCatalog->setExportPanel (exportPanel);
    fileCatalog->setImageAreaToolListener (tpc);
    fileCatalog->fileBrowser->setBatchPParamsChangeListener (tpc);

    //------------------

    rightNotebook->set_tab_pos (Gtk::POS_LEFT);

    Gtk::Label* devLab = Gtk::manage ( new Gtk::Label (M("MAIN_TAB_DEVELOP")) );
    devLab->set_name ("LabelRightNotebook");
    devLab->set_angle (90);
    Gtk::Label* inspectLab = nullptr;
    if (!options.inspectorWindow) {
        inspectLab = Gtk::manage ( new Gtk::Label (M("MAIN_TAB_INSPECT")) );
        inspectLab->set_name ("LabelRightNotebook");
        inspectLab->set_angle (90);
    }
    Gtk::Label* filtLab = Gtk::manage ( new Gtk::Label (M("MAIN_TAB_FILTER")) );
    filtLab->set_name ("LabelRightNotebook");
    filtLab->set_angle (90);
    //Gtk::Label* tagLab = Gtk::manage ( new Gtk::Label (M("MAIN_TAB_TAGGING")) );
    //tagLab->set_angle (90);
    Gtk::Label* exportLab = Gtk::manage ( new Gtk::Label (M("MAIN_TAB_EXPORT")) );
    exportLab->set_name ("LabelRightNotebook");
    exportLab->set_angle (90);

    tpcPaned = Gtk::manage ( new Gtk::Paned (Gtk::ORIENTATION_VERTICAL) );
    tpcPaned->pack1 (*tpc->toolPanelNotebook, false, true);
    tpcPaned->pack2 (*history, true, false);

    rightNotebook->append_page (*sFilterPanel, *filtLab);
    if (!options.inspectorWindow)
        rightNotebook->append_page (*inspectorPanel, *inspectLab);
    rightNotebook->append_page (*tpcPaned, *devLab);
    //rightNotebook->append_page (*taggingBox, *tagLab); commented out: currently the tab is empty ...
    rightNotebook->append_page (*sExportPanel, *exportLab);
    rightNotebook->set_name ("RightNotebook");

    rightBox->pack_start (*rightNotebook);

    pack1(*dirpaned, true, true);
    pack2(*rightBox, false, false);

    fileCatalog->setFileSelectionChangeListener (tpc);

    fileCatalog->setFileSelectionListener (this);

    idle_register.add(
        [this]() -> bool
        {
            init();
            return false;
        }
    );

    show_all ();
}

FilePanel::~FilePanel ()
{
    if (importJob) {
        // RTWindow stops the copy when the program closes; this is the last resort if it has not.
        endCopyThread();
        importJob.reset();
    }
    importResult.reset();
    idle_register.destroy();
    focusConnection.disconnect();
    availabilityTimer.disconnect();

    rightNotebookSwitchConn.disconnect();

    if (inspectorPanel) {
        delete inspectorPanel;
    }

    delete tpc;
}

void FilePanel::setParent (RTWindow* p)
{
    parent = p;
    focusConnection.disconnect();
    if (parent) {
        // A card put back while the program was in the background shows up at once. A folder whose last check
        // was slow (a network path that does not answer) is asked again only every 30 s.
        focusConnection = parent->signal_focus_in_event().connect([this](GdkEventFocus*) -> bool {
            libraryPanel->refreshAvailability();
            return false;
        });
    }
}

void FilePanel::on_realize ()
{
    Gtk::Paned::on_realize ();
    tpc->closeAllTools();
}

void FilePanel::on_map ()
{
    Gtk::Paned::on_map ();
    libraryPanel->refreshAvailability();
    availabilityTimer.disconnect();
    availabilityTimer = Glib::signal_timeout().connect_seconds(sigc::mem_fun(*this, &FilePanel::checkLibraryFolders), 5);
}

void FilePanel::on_unmap ()
{
    availabilityTimer.disconnect();
    Gtk::Paned::on_unmap ();
}

bool FilePanel::checkLibraryFolders ()
{
    libraryPanel->refreshAvailability();
    return true;
}


void FilePanel::setAspect ()
{
    int winW, winH;
    parent->get_size(winW, winH);
    const auto& options = App::get().options();
    placespaned->set_position(options.dirBrowserHeight);
    dirpaned->set_position(options.dirBrowserWidth);
    tpcPaned->set_position(options.browserToolPanelHeight);
    set_position(winW - options.browserToolPanelWidth);

    if (!options.browserDirPanelOpened) {
        fileCatalog->toggleLeftPanel();
    }

    if (!options.browserToolPanelOpened || (isShowingMetadataFilters() && !filterPanel->isEnabled())) {
        fileCatalog->setRightPanelVisible(false);
    }
}

void FilePanel::showMetadataFilters()
{
    rightNotebook->set_current_page(0);
    fileCatalog->setRightPanelVisible(true);
}

bool FilePanel::isShowingMetadataFilters() const
{
    return rightNotebook->get_current_page() == 0;
}

void FilePanel::init ()
{

    dirBrowser->fillDirTree ();
    placesBrowser->refreshPlacesList ();

    const auto& options = App::get().options();
    librarySources.fromList(options.librarySources);
    libraryPanel->setSources(librarySources, options.libraryLastImport);

    // A library section opens only after the first check of the library folders, at most 2 s: a network folder
    // that does not answer is then pale and is not walked in the GUI thread. This holds on both routes below,
    // also when "‹ Library" is pressed soon after a start with a folder path.
    const bool startWithPath = !App::get().argv1().empty() && Glib::file_test(App::get().argv1(), Glib::FILE_TEST_EXISTS);
    // startupDir and startupPath are still read and saved, but without a path the catalog starts with the library.
    sectionWaiting = !startWithPath;
    sectionAfterCheck = parseSectionKey(options.libraryLastSection);
    libraryPanel->whenChecked([this]() {
        foldersChecked = true;
        if (sectionWaiting) {
            sectionWaiting = false;
            openLibrarySection(sectionAfterCheck);
        }
    });

    if (startWithPath) {
        // A path from the command line opens in «Browse disks», as the folder tree opened it before.
        Glib::ustring d(App::get().argv1());
        if (!Glib::file_test(d, Glib::FILE_TEST_IS_DIR)) {
            d = Glib::path_get_dirname(d);
        }
        dirBrowser->open(d);
    }
}

void FilePanel::openLibrarySection(const LibrarySection& requested)
{
    LibrarySection section = requested;
    if (section.kind == LibrarySection::Folder && librarySources.coveringFolder(section.folder).empty()) {
        section = LibrarySection{LibrarySection::All, Glib::ustring()}; // the folder has left the library
    }
    if (section.kind == LibrarySection::Browse) {
        browseFolderSelected(section.folder, "");
        return;
    }
    if (!foldersChecked) {
        // A section chosen during the first check at startup opens when it is over.
        sectionAfterCheck = section;
        sectionWaiting = true;
        libraryPanel->selectSection(section);
        return;
    }

    currentSection = section;
    libraryPanel->selectSection(section);

    if (librarySources.folders().empty()) {
        currentRoots.clear();
        libraryPanel->setMarkedCount(-1);
        fileCatalog->showEmptyLibrary();
        return;
    }

    App::get().mut_options().libraryLastSection = sectionKey(section);
    currentRoots = sectionRoots(section, librarySources, App::get().options().libraryLastImport,
        [this](const Glib::ustring& folder) { return libraryPanel->isAvailable(folder); });
    if (section.kind == LibrarySection::Folder && !libraryPanel->isAvailable(section.folder)) {
        // A folder that is not there (the last section at startup) is not walked: the grid stays empty.
        currentRoots.clear();
    }

    Glib::ustring title;
    switch (section.kind) {
        case LibrarySection::LastImport:
            title = M("LIBRARY_LAST_IMPORT");
            break;

        case LibrarySection::Marked:
            title = M("LIBRARY_MARKED");
            break;

        case LibrarySection::Folder:
            title = LibraryPanel::folderName(section.folder);
            break;

        case LibrarySection::All:
        case LibrarySection::Browse:
            title = M("LIBRARY_ALL_PHOTOS");
            break;
    }
    fileCatalog->showSection(section, currentRoots, title);
    if (currentRoots.size() == 1) {
        tpc->dirSelected(currentRoots[0], "");
    }
    libraryPanel->refreshAvailability();
}

void FilePanel::browseFolderSelected(const Glib::ustring& dirname, const Glib::ustring& openfile)
{
    // A folder chosen in «Browse disks» (or given on the command line): not part of the library.
    sectionWaiting = false; // it wins over a library section still waiting for the first check
    currentSection = LibrarySection{LibrarySection::Browse, dirname};
    currentRoots = {dirname};
    libraryPanel->selectSection(currentSection);
    fileCatalog->showSection(currentSection, currentRoots, LibraryPanel::folderName(dirname), openfile);
}

Glib::ustring FilePanel::addFolderToLibrary(const Glib::ustring& folder)
{
    if (folder.empty()) {
        return Glib::ustring();
    }
    // Every result of add is fine here: an added folder, a folder already inside the library, or one that
    // replaces the library folders inside it. The photos are in the library in each case.
    const LibrarySources::AddOutcome outcome = librarySources.add(folder);
    if (outcome.folder.empty()) {
        return Glib::ustring();
    }
    App::get().mut_options().librarySources = librarySources.toList();
    libraryPanel->setSources(librarySources, App::get().options().libraryLastImport);
    // The count of Marked is known again once All photos is open.
    libraryPanel->setMarkedCount(-1);
    return outcome.folder;
}

void FilePanel::showAddMenu(Gtk::Widget& button)
{
    if (!parent || importRunning()) {
        return;
    }
    sourcepicker::popupMenu(addMenu, button);
}

void FilePanel::choosePhotosToAdd()
{
    if (!parent || importRunning()) {
        return;
    }
    ImportDialog::Request request;
    if (!sourcepicker::choosePhotos(*parent, Glib::ustring(), request)) {
        return;
    }
    if (request.files.empty()) {
        parent->showToast(M("LIBRARY_ADD_NO_PHOTOS"));
        return;
    }
    addPhotos(request);
}

void FilePanel::chooseFolderToAdd()
{
    if (!parent || importRunning()) {
        return;
    }
    const Glib::ustring folder = sourcepicker::chooseFolder(*parent, Glib::ustring());
    if (!folder.empty()) {
        addPhotos(ImportDialog::Request{folder, {}});
    }
}

struct FilePanel::ImportJob {
    std::vector<Glib::ustring> files;
    Glib::ustring source;
    Glib::ustring destination;  // the dated folder
    Glib::ustring root;         // the folder that holds the dated folders
    bool card = false;          // the source is a memory card (the import window decided)
    LibrarySection startSection{LibrarySection::All, Glib::ustring()}; // the open section when the copy began
    bool startOnCatalog = true; // the catalog was the current tab then
    ScanOptions scan;           // how the library lists root, to find the photos it holds already
    std::atomic<bool> cancel{false};

    std::mutex mutex;
    std::condition_variable finishedCondition;
    bool finished = false;      // result is set and the thread posts nothing more
    bool progressPosted = false; // a progress update waits in the idle queue
    int done = 0;
    int total = 0;
    libraryimport::CopyResult result;
    FilePanel* owner = nullptr; // nullptr once the panel takes no more updates
};

void FilePanel::addPhotos(const ImportDialog::Request& request)
{
    if (!parent || importDialogOpen || (request.folder.empty() && request.files.empty())) {
        return;
    }
    if (importRunning()) {
        // A second import waits for the copy: the buttons are off, and a drop on the window only shows how far it is.
        parent->showToast(copyProgressText());
        return;
    }

    ImportDialog::Choice choice;
    bool accepted = false;
    importDialogOpen = true;
    {
        ImportDialog dialog(*parent, request, App::get().options().libraryImportRoot);
        accepted = dialog.run(choice);
    }
    importDialogOpen = false;
    if (!accepted) {
        return;
    }
    if (choice.copy) {
        startCopy(choice);
        return;
    }

    // Kept in place: the folder joins the library (or is already inside it) and is the last import.
    const Glib::ustring folder = LibrarySources::normalize(choice.source);
    App::get().mut_options().libraryLastImport = folder;
    const bool added = !addFolderToLibrary(folder).empty();
    saveLibraryOptions();
    if (!added) {
        return;
    }
    libraryPanel->recount(folder);
    openLibrarySection(LibrarySection{LibrarySection::LastImport, Glib::ustring()});
}

bool FilePanel::importRunning() const
{
    return static_cast<bool>(importJob);
}

void FilePanel::startCopy(const ImportDialog::Choice& choice)
{
    importJob = std::make_shared<ImportJob>();
    importJob->files = choice.files;
    importJob->source = choice.source;
    importJob->destination = choice.destination;
    importJob->root = choice.root;
    importJob->card = choice.card;
    importJob->startSection = currentSection;
    importJob->startOnCatalog = !parent || parent->isCatalogCurrent();
    importJob->scan = libraryScanOptions();
    importJob->total = static_cast<int>(choice.files.size());
    importJob->owner = this;

    setAddEnabled(false);
    if (parent) {
        parent->showImportStop(true);
    }
    showCopyProgress();
    importThread = std::thread(&FilePanel::runCopy, importJob);
}

void FilePanel::runCopy(std::shared_ptr<ImportJob> job)
{
    // Worker thread: libraryimport and the job only. Updates go to the GUI thread through the owner's
    // idle_register, posted under the job's lock so that stopImport and the destructor, which clear owner, never
    // race them.
    const auto progress = [&job](int done, int total, guint64) {
        std::lock_guard<std::mutex> lock(job->mutex);
        if (done == job->done && total == job->total) {
            return; // bytes of the current file: the status line counts files
        }
        job->done = done;
        job->total = total;
        FilePanel* const owner = job->owner;
        if (owner && !job->progressPosted) {
            job->progressPosted = true;
            owner->idle_register.add([owner]() -> bool {
                owner->showCopyProgress();
                return false;
            });
        }
    };
    // Every photo already under the root (an earlier import of the same card, on another day or from another of
    // its folders) is skipped. The walk stops with the copy.
    libraryimport::LibraryIndex library;
    library.build(job->root, job->scan, &job->cancel);
    const libraryimport::CopyResult result =
        libraryimport::copyFiles(job->files, job->source, job->destination, progress, job->cancel, &library);

    {
        std::lock_guard<std::mutex> lock(job->mutex);
        job->result = result;
        job->finished = true;
        FilePanel* const owner = job->owner;
        if (owner) {
            owner->idle_register.add([owner]() -> bool {
                owner->copyFinished();
                return false;
            });
        }
    }
    job->finishedCondition.notify_all();
}

Glib::ustring FilePanel::copyProgressText() const
{
    if (!importJob) {
        return Glib::ustring();
    }
    int done = 0;
    int total = 0;
    {
        std::lock_guard<std::mutex> lock(importJob->mutex);
        done = importJob->done;
        total = importJob->total;
    }
    if (importJob->cancel) {
        return M("LIBRARY_IMPORT_STOPPING");
    }
    // "Copying: 3 of 10" names the file being copied now.
    return Glib::ustring::compose(M("LIBRARY_IMPORT_PROGRESS"), std::min(done + 1, total), total);
}

void FilePanel::showCopyProgress()
{
    if (!importJob || !parent) {
        return; // stopped: the program is closing
    }
    int done = 0;
    int total = 0;
    {
        std::lock_guard<std::mutex> lock(importJob->mutex);
        importJob->progressPosted = false;
        done = importJob->done;
        total = importJob->total;
    }
    parent->setProgress(total > 0 ? static_cast<double>(done) / total : 0.);
    parent->setProgressStr(copyProgressText());
}

void FilePanel::copyFinished()
{
    if (!importJob) {
        return; // stopped: the program is closing
    }
    importThread.join();
    const std::shared_ptr<ImportJob> job = importJob;
    importJob.reset();
    setAddEnabled(true);
    if (parent) {
        parent->showImportStop(false);
        parent->setProgress(0.);
        parent->setProgressStr("");
    }

    const libraryimport::CopyResult& result = job->result;
    const int copied = result.copied + result.renamed;
    if (recordCopy(*job)) {
        saveLibraryOptions();
        libraryPanel->recount(job->destination);
        // With nothing copied the dated folder was not made: «Last import» stays the previous one. The view changes
        // only for a user who is still where the copy began: on the same section of the catalog.
        const bool hasFolder = currentSection.kind == LibrarySection::Folder || currentSection.kind == LibrarySection::Browse;
        const bool sameView = job->startOnCatalog && (!parent || parent->isCatalogCurrent())
            && currentSection.kind == job->startSection.kind
            && (!hasFolder
                || LibrarySources::normalize(currentSection.folder) == LibrarySources::normalize(job->startSection.folder));
        if (copied > 0 && sameView) {
            openLibrarySection(LibrarySection{LibrarySection::LastImport, Glib::ustring()});
        }
    }

    if (result.cancelled || result.failed > 0 || !result.errors.empty()) {
        showImportResult(*job);
    } else if (parent) {
        parent->showToast(Glib::ustring::compose(M("LIBRARY_IMPORT_DONE"), copied, result.skipped));
    }
}

void FilePanel::showImportResult(const ImportJob& job)
{
    if (!parent) {
        return;
    }
    const libraryimport::CopyResult& result = job.result;
    const int copied = result.copied + result.renamed;
    const int total = static_cast<int>(job.files.size());
    const Glib::ustring title = Glib::ustring::compose(
        M(result.cancelled ? "LIBRARY_IMPORT_RESULT_STOPPED" : "LIBRARY_IMPORT_RESULT_INCOMPLETE"), copied, total);

    Glib::ustring text;
    const auto addLine = [&text](const Glib::ustring& line) {
        text += (text.empty() ? "" : "\n") + line;
    };
    if (result.skipped > 0) {
        addLine(Glib::ustring::compose(M("LIBRARY_IMPORT_ALREADY"), result.skipped));
    }
    if (result.failed > 0) {
        addLine(Glib::ustring::compose(M("LIBRARY_IMPORT_FAILED"), result.failed));
    }
    const int notReached = total - copied - result.skipped - result.failed;
    if (result.cancelled && notReached > 0) {
        addLine(Glib::ustring::compose(M("LIBRARY_IMPORT_RESULT_NOT_COPIED"), notReached));
    }
    if (!result.errors.empty()) {
        text += (text.empty() ? "" : "\n\n") + M("LIBRARY_IMPORT_RESULT_ERRORS");
        constexpr std::size_t ERRORS_SHOWN = 5;
        for (std::size_t i = 0; i < result.errors.size() && i < ERRORS_SHOWN; ++i) {
            // "<path>: <message>" -> "<file name>: <message>"; the drive's colon is followed by a backslash.
            Glib::ustring error = result.errors[i];
            const Glib::ustring::size_type colon = error.find(": ");
            if (colon != Glib::ustring::npos) {
                error = Glib::path_get_basename(error.substr(0, colon)) + error.substr(colon);
            }
            text += "\n" + error;
        }
        if (result.errors.size() > ERRORS_SHOWN) {
            text += "\n(+" + Glib::ustring::format(result.errors.size() - ERRORS_SHOWN) + ")";
        }
    }
    if (job.card) {
        text += (text.empty() ? "" : "\n\n") + M("LIBRARY_IMPORT_RESULT_CARD");
    }

    // Shown without a nested main loop: it stays until it is closed, and the grid behind it is already updated.
    importResult.reset(new Gtk::MessageDialog(*parent, title, false, Gtk::MESSAGE_WARNING, Gtk::BUTTONS_OK, true));
    importResult->set_title(M("LIBRARY_ADD_PHOTOS"));
    if (!text.empty()) {
        importResult->set_secondary_text(text, false);
    }
    importResult->signal_response().connect([this](int) {
        importResult->hide();
    });
    importResult->show();
}

void FilePanel::saveLibraryOptions()
{
    // After a crash the folders added in this session, «Last import» and the import root would be lost, and the
    // copied photos would seem to have left the library.
    try {
        Options::save();
    } catch (const Options::Error& e) {
        std::cerr << "Library: options not saved: " << e.get_msg() << std::endl;
    }
}

bool FilePanel::recordCopy(const ImportJob& job)
{
    const libraryimport::CopyResult& result = job.result;
    if (result.copied + result.renamed + result.skipped == 0) {
        return false; // nothing reached the destination: the library stays as it was
    }
    auto& options = App::get().mut_options();
    if (result.copied + result.renamed > 0) {
        options.libraryLastImport = LibrarySources::normalize(job.destination);
    }
    options.libraryImportRoot = job.root;
    // The root joins the library, not each dated folder: the next imports land inside it. Photos found there
    // already are in the library through it too.
    return !addFolderToLibrary(job.root).empty();
}

bool FilePanel::endCopyThread()
{
    importJob->cancel = true;
    bool finished = false;
    {
        std::unique_lock<std::mutex> lock(importJob->mutex);
        const std::shared_ptr<ImportJob> job = importJob;
        finished = job->finishedCondition.wait_for(lock, std::chrono::seconds(5), [&job]() { return job->finished; });
        job->owner = nullptr;
    }
    if (finished) {
        importThread.join();
    } else {
        // A file that does not answer (a card pulled out mid-copy): the thread keeps only the job alive, posts
        // nothing, and its unfinished .part file is removed by copyFiles when the read fails.
        importThread.detach();
    }
    return finished;
}

void FilePanel::cancelImport()
{
    if (!importJob) {
        return;
    }
    // The same flag the closing program sets; the copy thread then finishes the usual way (copyFinished).
    importJob->cancel = true;
    if (parent) {
        parent->setProgressStr(copyProgressText());
    }
}

void FilePanel::stopImport()
{
    if (!importJob) {
        return;
    }
    if (endCopyThread()) {
        recordCopy(*importJob);
    }
    importJob.reset();
    if (parent) {
        parent->showImportStop(false);
    }
}

void FilePanel::setAddEnabled(bool enabled)
{
    libraryPanel->setAddEnabled(enabled);
    fileCatalog->setAddEnabled(enabled);
}

void FilePanel::removeFolderFromLibrary(const Glib::ustring& folder)
{
    if (!librarySources.remove(folder)) {
        return;
    }
    App::get().mut_options().librarySources = librarySources.toList();
    saveLibraryOptions();
    libraryPanel->setSources(librarySources, App::get().options().libraryLastImport);

    const bool sectionInside = currentSection.kind == LibrarySection::Folder && LibrarySources::isInside(currentSection.folder, folder);
    if (librarySources.folders().empty() || sectionInside) {
        openLibrarySection(LibrarySection{LibrarySection::All, Glib::ustring()});
    } else if (currentSection.kind == LibrarySection::All || currentSection.kind == LibrarySection::Marked) {
        // The other folders stay in the grid as they are.
        fileCatalog->removeRoot(folder);
        currentRoots.erase(std::remove_if(currentRoots.begin(), currentRoots.end(), [&folder](const Glib::ustring& root) {
            return LibrarySources::isInside(root, folder);
        }), currentRoots.end());
    } else {
        libraryPanel->setMarkedCount(-1);
        libraryPanel->selectSection(currentSection);
    }
}

void FilePanel::libraryFolderAvailabilityChanged(const Glib::ustring& folder, bool available)
{
    if (available || currentSection.kind == LibrarySection::Browse) {
        // A folder that came back shows its photos the next time its section opens: the grid does not jump.
        return;
    }
    const std::vector<Glib::ustring> roots = currentRoots;
    for (const auto& root : roots) {
        if (LibrarySources::isInside(root, folder)) {
            fileCatalog->removeRoot(root);
            currentRoots.erase(std::find(currentRoots.begin(), currentRoots.end(), root));
        }
    }
}

void FilePanel::updateMarkedCount()
{
    // Known only while All photos or Marked is open; the last known number stays in the other sections.
    const int count = fileCatalog->markedCount();
    if (count >= 0) {
        libraryPanel->setMarkedCount(count);
    }
}

void FilePanel::on_NB_switch_page(Gtk::Widget* page, guint page_num)
{
    if (page_num == 1) {
        // switching the inspector "on"
        fileCatalog->enableInspector();
    } else {
        // switching the inspector "off"
        fileCatalog->disableInspector();
    }
    if (page == tpcPaned) {
        // Batch Edit
        tpc->enableAutoUpdate();
    } else {
        tpc->disableAutoUpdate();
    }
}

bool FilePanel::fileSelected (Thumbnail* thm)
{
    if (!parent) {
        return false;
    }

    // Check if it's already open BEFORE loading the file
    if (App::get().options().tabbedUI && parent->selectEditorPanel(thm->getFileName())) {
        thm->decreaseRef();
        return true;
    }
    // The single editor shows it already (a click in the filmstrip on the current photo): no second load.
    if (!App::get().options().tabbedUI && parent->epanel
        && filmstripclick::alreadyOpen(parent->epanel->getFileName().raw(), thm->getFileName().raw())) {
        parent->SetEditorCurrent();
        thm->decreaseRef();
        return true;
    }

    // Check if the image is already being opened and set the image loading status if it is not
    bool loading = thm->imageLoad( true );

    if( !loading ) {
        return false;
    }

    pendingLoadMutex.lock();
    pendingLoad *pl = new pendingLoad();
    pl->complete = false;
    pl->pc = nullptr;
    pl->thm = thm;
    pendingLoads.push_back(pl);
    pendingLoadMutex.unlock();

    ProgressConnector<rtengine::InitialImage*> *ld = new ProgressConnector<rtengine::InitialImage*>();
    ld->startFunc (sigc::bind(sigc::mem_fun(*this, &FilePanel::loadImage), thm->getFileName (), thm->getType() == FT_Raw),
                   sigc::bind(sigc::mem_fun(*this, &FilePanel::imageLoaded), thm, ld) );
    return true;
}

rtengine::InitialImage* FilePanel::loadImage(const Glib::ustring& fname, bool raw)
{
    if (prefetch) {
        if (rtengine::InitialImage* const ready = prefetch->take(prefetchKey(fname, raw))) {
            ready->getImageSource()->setProgressListener(parent->getProgressListener());
            return ready;
        }
    }

    return rtengine::InitialImage::load(fname, raw, &error, parent->getProgressListener());
}

void FilePanel::editorSettled(const Glib::ustring& fname)
{
    if (!prefetch || !fileCatalog || !fileCatalog->fileBrowser) {
        return;
    }

    // Backward when the photo shown before is the next one, otherwise forward.
    const bool backward = !lastSettled.empty() && fileCatalog->fileBrowser->neighbour(fname, true).name == lastSettled;
    lastSettled = fname;
    const FileBrowser::Neighbour next = fileCatalog->fileBrowser->neighbour(fname, !backward);

    if (!next.name.empty()) {
        prefetch->request(prefetchKey(next.name, next.raw));
    }
}

bool FilePanel::addBatchQueueJobs(const std::vector<BatchQueueEntry*>& entries)
{
    if (parent) {
        parent->addBatchQueueJobs (entries);
    }

    return true;
}

bool FilePanel::exportBatchQueueJobs(const std::vector<BatchQueueEntry*>& entries)
{
    if (parent) {
        parent->exportBatchQueueJobs (entries);
    }

    return true;
}

bool FilePanel::imageLoaded( Thumbnail* thm, ProgressConnector<rtengine::InitialImage*> *pc )
{

    pendingLoadMutex.lock();

    // find our place in the array and mark the entry as complete
    for (unsigned int i = 0; i < pendingLoads.size(); i++) {
        if (pendingLoads[i]->thm == thm) {
            pendingLoads[i]->pc = pc;
            pendingLoads[i]->complete = true;
            break;
        }
    }

    const auto& options = App::get().options();
    bool decThumbRef = false;

    // The purpose of the pendingLoads vector is to open tabs in the same order as the loads where initiated. It has no effect on single editor mode.
    while (pendingLoads.size() > 0 && pendingLoads.front()->complete) {
        pendingLoad *pl = pendingLoads.front();

        if (pl->pc->returnValue()) {
            if (options.tabbedUI) {
                EditorPanel* epanel;
                {
#ifdef _WIN32
                    int winGdiHandles = GetGuiResources( GetCurrentProcess(), GR_GDIOBJECTS);
                    if(winGdiHandles > 0 && winGdiHandles <= 6500) //(old settings 8500) 0 means we don't have the rights to access the function, 8500 because the limit is 10000 and we need about 1500 free handles
                    //J.Desmis october 2021 I change 8500 to 6500..Why ? because without while increasing size GUI system crash in multieditor
#endif
                    {
                    GThreadLock lock; // Acquiring the GUI... not sure that it's necessary, but it shouldn't harm
                    epanel = Gtk::manage (new EditorPanel ());
                    parent->addEditorPanel (epanel, pl->thm->getFileName());
                    }
#ifdef _WIN32
                    else {
                        Glib::ustring msg_ = Glib::ustring("<b>") + M("MAIN_MSG_CANNOTLOAD") + " \"" + escapeHtmlChars(thm->getFileName()) + "\" .\n" + M("MAIN_MSG_TOOMANYOPENEDITORS") + "</b>";
                        Gtk::MessageDialog msgd (*parent, msg_, true, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
                        msgd.run ();
                        decThumbRef = true;
                        goto MAXGDIHANDLESREACHED;
                    }
#endif
                }
                epanel->open(pl->thm, pl->pc->returnValue() );

                if (!(options.multiDisplayMode > 0)) {
                    parent->set_title_decorated(pl->thm->getFileName());
                }
            } else {
                {
                    GThreadLock lock; // Acquiring the GUI... not sure that it's necessary, but it shouldn't harm
                    parent->SetEditorCurrent();
                }
                parent->epanel->open(pl->thm, pl->pc->returnValue() );
                parent->set_title_decorated(pl->thm->getFileName());
            }
        } else {
            Glib::ustring msg_ = Glib::ustring("<b>") + M("MAIN_MSG_CANNOTLOAD") + " \"" + escapeHtmlChars(thm->getFileName()) + "\" .\n</b>";
            Gtk::MessageDialog msgd (*parent, msg_, true, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
            msgd.run ();
            decThumbRef = true;
        }
#ifdef _WIN32
MAXGDIHANDLESREACHED:
#endif
        delete pl->pc;

        {
            GThreadLock lock; // Acquiring the GUI... not sure that it's necessary, but it shouldn't harm
            parent->setProgress(0.);
            parent->setProgressStr("");
        }

        pendingLoads.erase(pendingLoads.begin());
        delete pl;
    }

    pendingLoadMutex.unlock();

    thm->imageLoad( false );
    if (decThumbRef) {
        thm->decreaseRef();
    }

    return false; // MUST return false from idle function
}

void FilePanel::saveOptions ()
{
    auto& options = App::get().mut_options();

    int winW, winH;
    parent->get_size(winW, winH);
    options.dirBrowserWidth = dirpaned->get_position ();
    options.dirBrowserHeight = placespaned->get_position ();
    options.browserToolPanelWidth = winW - get_position();
    options.browserToolPanelHeight = tpcPaned->get_position ();

    if (options.startupDir == STARTUPDIR_LAST && !fileCatalog->lastSelectedDir().empty()) {
        options.startupPath = fileCatalog->lastSelectedDir ();
    }

    fileCatalog->closeDir ();
}

void FilePanel::open (const Glib::ustring& d)
{

    if (Glib::file_test (d, Glib::FILE_TEST_IS_DIR)) {
        dirBrowser->open (d.c_str());
    } else if (Glib::file_test (d, Glib::FILE_TEST_EXISTS)) {
        dirBrowser->open (Glib::path_get_dirname(d), Glib::path_get_basename(d));
    }
}

void FilePanel::optionsChanged ()
{

    tpc->optionsChanged ();
    fileCatalog->refreshThumbImages ();
}

bool FilePanel::handleShortcutKey (GdkEventKey* event)
{

    if(tpc->getToolBar() && tpc->getToolBar()->handleShortcutKey(event)) {
        return true;
    }

    if(tpc->handleShortcutKey(event)) {
        return true;
    }

    if(fileCatalog->handleShortcutKey(event)) {
        return true;
    }

    return false;
}

bool FilePanel::handleShortcutKeyRelease(GdkEventKey *event)
{
    if(fileCatalog->handleShortcutKeyRelease(event)) {
        return true;
    }

    return false;
}

void FilePanel::loadingThumbs(Glib::ustring str, double rate)
{
    GThreadLock lock; // All GUI access from idle_add callbacks or separate thread HAVE to be protected

    if( !str.empty()) {
        parent->setProgressStr(str);
    }

    parent->setProgress( rate );
}

void FilePanel::updateTPVScrollbar (bool hide)
{
    tpc->updateTPVScrollbar (hide);
}

void FilePanel::updateToolPanelToolLocations(
        const std::vector<Glib::ustring> &favorites, bool cloneFavoriteTools)
{
    if (tpc) {
        tpc->updateToolLocations(favorites, cloneFavoriteTools);
    }
}

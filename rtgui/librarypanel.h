// SPDX-License-Identifier: GPL-3.0-or-later
// The library sidebar of the catalog: the «Add photos» button, the sections All photos, Last import
// and Marked, the library folders with their subfolders, and a second page with the old folder browsers.
// Folder checks (is it there, how many photos) and subfolder listings run in worker threads.
#pragma once

#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include <gtkmm.h>

#include "guiutils.h"
#include "libraryscan.h"
#include "librarysection.h"

class LibraryPanel final : public Gtk::Box
{
public:
    LibraryPanel();
    ~LibraryPanel() override;

    // Shows the folders of the library and the last import; counts the photos of the new ones in the background.
    void setSources(const LibrarySources& sources, const Glib::ustring& lastImport);
    // Highlights the section. Browse shows the page with the folder browsers, the other kinds the library page.
    void selectSection(const LibrarySection& section);
    // -1 means "not known": no number is shown.
    void setMarkedCount(int count);
    // Photos were added under folder: the library folders that hold it and the last import, if it is folder or
    // inside it, are counted again; open folders list their subfolders again.
    void recount(const Glib::ustring& folder);
    // The open section was read again: every folder row that holds one of roots or lies inside one, and the last import,
    // is counted again. The numbers stay on screen until the new ones come, and no subfolders are listed again.
    void refreshCounts(const std::vector<Glib::ustring>& roots);
    // «Add photos» waits while a copy runs.
    void setAddEnabled(bool enabled);
    // Checks in the background whether the folders are there; a folder that is there and has no count is then
    // counted. A folder whose check took more than 2 s (a network path that does not answer) is asked again at
    // most every 30 s; the others every time, so a card put back shows up with the next call.
    void refreshAvailability();
    // Calls ready once every library folder and the last import have answered their first check, or after 2 s.
    // The folders that have not answered by then count as not there (pale) until their check says otherwise.
    void whenChecked(const std::function<void()>& ready);
    // What the last check said (a folder inside a library folder that is not there is not there either);
    // true while the folder has not been checked yet.
    bool isAvailable(const Glib::ustring& folder) const;
    void showBrowsePage();

    // The second page of the panel: FilePanel puts the old Places, Recent Folders and folder tree here.
    Gtk::Box* browsePage();

    sigc::signal<void, LibrarySection>& signalSectionSelected();
    sigc::signal<void, Gtk::Widget&>& signalAddPhotos(); // the button, for the menu of photos or a folder
    sigc::signal<void, Glib::ustring>& signalRemoveFolder();
    // A checked folder (a library folder, a subfolder of one or the last import) went away or came back.
    sigc::signal<void, Glib::ustring, bool>& signalAvailabilityChanged();

    // The name shown for a folder: its last component, or the whole path for a drive ("E:\").
    static Glib::ustring folderName(const Glib::ustring& folder);

private:
    class FolderColumns : public Gtk::TreeModel::ColumnRecord
    {
    public:
        Gtk::TreeModelColumn<Glib::ustring> name;
        Gtk::TreeModelColumn<Glib::ustring> path;
        Gtk::TreeModelColumn<int> count;         // -1: not counted
        Gtk::TreeModelColumn<bool> available;
        Gtk::TreeModelColumn<bool> checked;      // a check has answered for this row
        Gtk::TreeModelColumn<gint64> nextCheck;  // monotonic time before which the timer does not ask again
        Gtk::TreeModelColumn<bool> placeholder;  // the empty child that shows the arrow until the subfolders are read
        Gtk::TreeModelColumn<bool> listing;      // the subfolders were asked for
        Gtk::TreeModelColumn<unsigned> id;       // results for an older row with the same path are dropped

        FolderColumns()
        {
            add(name);
            add(path);
            add(count);
            add(available);
            add(checked);
            add(nextCheck);
            add(placeholder);
            add(listing);
            add(id);
        }
    };

    struct Job {
        // Probe: is the folder there. Count: how many photos (the whole walk). Subfolders: one level of them.
        enum Kind { Probe, Count, Subfolders };
        Kind kind;
        Glib::ustring folder;
        unsigned id;
        ScanOptions scan;  // taken in the GUI thread
    };
    struct WorkerState;    // the job queue, shared with the worker threads

    Gtk::ListBoxRow* addSectionRow(const Glib::ustring& iconName, const Glib::ustring& text, Gtk::Label*& count);
    Gtk::Label* addHeading(Gtk::Box& box, const Glib::ustring& text);
    void buildFolderView();
    void installFontSizes();

    void onSectionActivated(Gtk::ListBoxRow* row);
    void onFolderActivated(const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn* column);
    bool onFolderTestExpand(const Gtk::TreeModel::iterator& iter, const Gtk::TreeModel::Path& path);
    bool onFolderButtonPress(GdkEventButton* event);
    void onBackClicked();
    void showInExplorer(const Glib::ustring& folder);

    void folderIconData(Gtk::CellRenderer* renderer, const Gtk::TreeModel::iterator& iter);
    void folderNameData(Gtk::CellRenderer* renderer, const Gtk::TreeModel::iterator& iter);
    void folderCountData(Gtk::CellRenderer* renderer, const Gtk::TreeModel::iterator& iter);

    Gtk::TreeModel::iterator findRow(const Glib::ustring& folder, unsigned id) const;
    Gtk::TreeModel::iterator findTopRow(const Glib::ustring& folder) const;
    // parent: an empty iterator for a folder of the library itself.
    Gtk::TreeModel::iterator appendFolderRow(const Gtk::TreeModel::iterator& parent, const Glib::ustring& folder);
    void appendPlaceholder(const Gtk::TreeModel::iterator& parent);
    void resetSubfolders(const Gtk::TreeModel::iterator& row);
    void updateSectionCounts();
    bool allChecked() const;
    void finishFirstCheck();

    // Order of the queue: urgent jobs first (subfolders of an opened row, a pale folder that was clicked),
    // then the probes, then the counts, so that a long count never holds up the answer "is it there".
    void enqueue(Job job, bool urgent = false);
    static void work(std::shared_ptr<WorkerState> state);
    void applyCheck(const Glib::ustring& folder, unsigned id, bool available, bool slow);
    void applyCount(const Glib::ustring& folder, unsigned id, int count);
    void applySubfolders(const Glib::ustring& folder, unsigned id, const std::vector<Glib::ustring>& names);

    Gtk::Stack* stack;
    Gtk::Box* libraryPage;
    Gtk::Button* addButton;
    Gtk::Box* browseBox;
    Gtk::Box* browseContent;
    Gtk::ListBox* sectionList;
    Gtk::ListBoxRow* allRow;
    Gtk::ListBoxRow* importRow;
    Gtk::ListBoxRow* markedRow;
    Gtk::Label* allCount;
    Gtk::Label* importCount;
    Gtk::Label* markedCount;

    FolderColumns columns;
    Glib::RefPtr<Gtk::TreeStore> folderModel;
    Gtk::TreeView* folderView;
    Gtk::TreeViewColumn folderColumn;
    Gtk::CellRendererPixbuf iconRenderer;
    Gtk::CellRendererText nameRenderer;
    Gtk::CellRendererText countRenderer;

    Gtk::Menu folderMenu;
    Gtk::MenuItem* showItem;
    Gtk::MenuItem* removeItem;
    Glib::ustring menuFolder;

    LibrarySection current{LibrarySection::All, Glib::ustring()};
    LibrarySection lastLibrarySection{LibrarySection::All, Glib::ustring()};
    Glib::ustring lastImport;
    unsigned lastImportId = 0;
    bool lastImportAvailable = true;
    bool lastImportChecked = false;
    gint64 lastImportNextCheck = 0;
    int lastImportCount = -1;
    unsigned nextId = 1;

    // A pale folder that was clicked: it opens if its new check says it is there (pendingOpenId 0: none).
    Glib::ustring pendingOpen;
    unsigned pendingOpenId = 0;
    std::function<void()> checkedReady;  // whenChecked
    sigc::connection checkedTimeout;

    sigc::signal<void, LibrarySection> sectionSelected;
    sigc::signal<void, Gtk::Widget&> addPhotos;
    sigc::signal<void, Glib::ustring> removeFolder;
    sigc::signal<void, Glib::ustring, bool> availabilityChanged;

    // Workers: a few threads for the folder jobs, started when jobs wait and none is free, so a network folder
    // that does not answer holds up one thread, not the others. See the destructor for how they end.
    std::shared_ptr<WorkerState> workerState;
    std::vector<std::thread> workers;
    IdleRegister idleRegister;
};

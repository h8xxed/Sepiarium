// SPDX-License-Identifier: GPL-3.0-or-later
// The «Add photos» window: the source with its summary and six previews, keep in place or copy, and where to.
// The summary and the previews are built in a worker thread; the window only shows them.
#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include <gtkmm.h>

#include "guiutils.h"
#include "libraryimport.h"
#include "libraryscan.h"

class ImportDialog final : public Gtk::Dialog
{
public:
    struct Request {
        Glib::ustring folder;
        std::vector<Glib::ustring> files; // not empty when single photos were dropped on the window
        std::vector<Glib::ustring> otherFiles; // dropped with them, not photos: counted as «will not be added»
    };

    struct Choice {
        bool copy;
        bool recursive;
        Glib::ustring source;             // the folder that is added in place, or the root of the copied files
        Glib::ustring destination;        // copy: the dated folder the photos go to
        std::vector<Glib::ustring> files; // copy: the photos to copy
        Glib::ustring root;               // copy: the folder that holds the dated folders (libraryImportRoot)
        bool card = false;                // the source is a memory card (a removable drive or one with DCIM)
    };

    ImportDialog(Gtk::Window& parent, const Request& request, const Glib::ustring& importRoot);
    ~ImportDialog() override;

    // false if the window was closed or «Cancel» was pressed.
    bool run(Choice& choice);

private:
    class PreviewTile;

    struct Summary {
        bool ready = false;
        libraryimport::SourceSummary data;
    };

    // The newest request of each kind waits here; the worker takes it and drops the older one.
    struct SummaryJob {
        unsigned generation;
        Glib::ustring folder;
        bool recursive;
        std::vector<Glib::ustring> files; // dropped photos: summarized first, for the copy
        std::vector<Glib::ustring> others; // dropped files that are not photos
        bool checkCard;                   // the worker asks looksLikeCard(folder) first (the disk may be asleep)
        unsigned sourceGeneration;
        bool walkFolder;                  // the folder is walked too (always for a folder, for dropped photos only to keep)
        Glib::ustring exclude;            // the import root: photos already in it are not copied again
        ScanOptions scan;
    };
    struct PreviewJob {
        unsigned generation;
        std::vector<Glib::ustring> files;
        int height;
    };
    // The photos of a copy that are already under the import root (an earlier import of the same card).
    struct HeldJob {
        unsigned generation;
        std::vector<Glib::ustring> files;
        Glib::ustring root;
        ScanOptions scan;
    };

    Gtk::Box* addRow(Gtk::Box& sheet, const Glib::ustring& title, Gtk::Label*& hint, Gtk::Widget& control);
    void setSource(const Request& newRequest);
    // «Change…»: photos or a folder, as «Add photos».
    void chooseSourcePhotos();
    void chooseSourceFolder();
    void chooseRoot();
    void onModeChanged();
    void onSubfoldersChanged();
    void syncSwitch();

    bool copying() const;
    // Keeping in place adds the whole folder, and the library always shows subfolders: the switch is for copies.
    bool effectiveRecursive() const;
    const Summary& currentSummary() const;
    void requestSummary();
    void requestPreviews();
    // Counts the photos of the copy that the library root holds already; after the previews, only when copying.
    void requestHeld();
    void updateTexts();
    Glib::ustring destinationFolder() const;

    void work();
    void applySummary(unsigned generation, bool keepReady, const libraryimport::SourceSummary& keep,
                      bool copyReady, const libraryimport::SourceSummary& copy);
    void applyPreview(unsigned generation, int index, const std::vector<guint8>& rgb, int width, int height);
    void applyHeld(unsigned generation, int count);
    // The verdict of looksLikeCard for the source: a card is copied by default unless the user chose already.
    void applyCard(unsigned generation, bool card);

    Gtk::Menu sourceMenu;
    Request request;
    Glib::ustring commonFolder;           // the folder of the dropped photos, or the requested folder
    Glib::ustring root;
    ScanOptions scan;
    bool removable = false;               // GetDriveType said removable (no disk access), set by setSource
    bool card = false;                    // removable, or DCIM found by the worker
    bool cardPending = false;             // the worker has not answered for sourceGeneration yet
    unsigned sourceGeneration = 0;
    bool modeTouched = false;             // the user chose keep or copy in this window
    bool applyingDefault = false;
    bool userRecursive = true;            // the switch as the user left it while copying
    bool ignoreSignals = false;

    Summary folderSummary;                // kept in place: the folder, with subfolders as summaryRecursive says
    Summary copySummary;                  // copied: the folder's or the dropped photos, without those inside root
    bool summaryRecursive = true;
    bool folderWalkRequested = false;     // the request of summaryGeneration walks the folder
    unsigned summaryGeneration = 0;
    unsigned previewGeneration = 0;
    std::vector<Glib::ustring> previewFiles;
    int heldCount = -1;                   // photos of copySummary already in the library; -1 until counted
    unsigned heldRequested = 0;           // the summaryGeneration heldCount was asked for

    Gtk::Label* pathLabel;
    Gtk::Label* summaryLabel;
    Gtk::Label* heldLabel;                // «Already in the library: N» (copy)
    Gtk::Label* leftOutLabel;             // «Will not be added: N (videos and other files)» (copy)
    std::vector<PreviewTile*> tiles;
    Gtk::Box* subfoldersRow;
    Gtk::Switch* subfoldersSwitch;
    Gtk::Label* cardHint;
    Gtk::RadioButton* keepButton;
    Gtk::RadioButton* copyButton;
    Gtk::Box* destinationRow;
    Gtk::Label* destinationLabel;
    Gtk::Label* folderNote;
    Gtk::Button* addButton;

    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    bool summaryWanted = false;
    SummaryJob summaryJob;
    bool previewsWanted = false;
    PreviewJob previewJob;
    bool heldWanted = false;
    HeldJob heldJob;
    // Stops the summary or the count of held photos being made (a new request, or the window closing); set and
    // cleared under mutex.
    std::atomic<bool> summaryCancel{false};
    std::thread worker;
    IdleRegister idleRegister;
};

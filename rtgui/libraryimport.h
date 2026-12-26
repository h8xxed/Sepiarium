// SPDX-License-Identifier: GPL-3.0-or-later
// Planning and copying of imported photos: destination names, duplicates, sidecars. No App, Options or rtengine here.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <giomm.h>
#include <glibmm/ustring.h>

#include "libraryscan.h"

namespace libraryimport
{

// <root>\YYYY\MM-DD <name of the source folder>; for a drive root or an empty name fallbackName is used.
Glib::ustring destinationFolder(
    const Glib::ustring& root,
    int year,
    int month,
    int day,
    const Glib::ustring& sourceFolder,
    const Glib::ustring& fallbackName);

// Two files are the same photo when their size is the same and their modification times are at most 2 s apart
// (FAT keeps times to 2 s; a copy keeps the time of its source), or one hour and at most 2 s apart (FAT keeps local
// time, so a card read across the daylight-saving change shows its photos shifted by an hour). Their names are
// compared by the caller.
bool sameFile(guint64 sizeA, guint64 modifiedA, guint64 sizeB, guint64 modifiedB);

enum class CopyPlan {
    Copy,        // the destination does not exist
    Skip,        // the same name, size and time: already there
    CopyRenamed  // the same name, another size or time: another photo, copied as "name (2).ext"
};

// Times are seconds (time::modified).
CopyPlan planCopy(bool destinationExists, guint64 sourceSize, guint64 sourceModified,
                  guint64 destinationSize, guint64 destinationModified);

// The first of "IMG_1 (2).CR2", "IMG_1 (3).CR2", ... that does not exist in folder (nor do its sidecars).
Glib::ustring freeName(const Glib::ustring& folder, const Glib::ustring& name);

struct SourceSummary {
    std::vector<Glib::ustring> files;   // full paths, sorted
    guint64 bytes;                      // size of the image files
    int subfolders;                     // folders other than the source itself that contain images
    std::vector<Glib::ustring> leftOut; // other files a copy leaves behind: videos, camera files, stray sidecars
};

// recursive == false lists the top level only (scan.maxFolders = 0).
// A set cancel ends the walk and the size queries early; the summary is then incomplete and meant to be dropped.
SourceSummary summarize(const Glib::ustring& folder, bool recursive, const ScanOptions& scan,
                        const std::atomic<bool>* cancel = nullptr);

// Existing <image>.pp3, <image>.xmp and <image without extension>.xmp.
std::vector<Glib::ustring> sidecarsOf(const Glib::ustring& image);

// The files of others that are not a sidecar of one of images in its folder (names in any case), in their order.
std::vector<Glib::ustring> leftOutFiles(const std::vector<Glib::ustring>& images, const std::vector<Glib::ustring>& others);

// The photos under a folder tree (the import root), to find the ones a card brings again: a photo is there when a
// file of the same name in any case, or the "name (N).ext" an earlier import gave it, has its size and time.
// Only the names are listed; sizes and times are read for the files whose name matches.
class LibraryIndex
{
public:
    // Lists folder with the scan of the library; a set cancel leaves the index incomplete.
    void build(const Glib::ustring& folder, const ScanOptions& scan, const std::atomic<bool>* cancel = nullptr);
    // False for a source that cannot be read.
    bool holds(const Glib::ustring& source) const;
    bool holds(const Glib::ustring& source, guint64 size, guint64 modified) const;

private:
    std::multimap<std::string, std::string> byName; // folded name -> full path
};

// How many of files the index holds; a set cancel stops early.
int countHeld(const LibraryIndex& index, const std::vector<Glib::ustring>& files, const std::atomic<bool>* cancel = nullptr);

struct CopyResult {
    int copied;
    int skipped;
    int renamed;
    int failed;
    bool cancelled;
    std::vector<Glib::ustring> errors;
};

// Copies the files (and their sidecars) under destination, keeping their place relative to sourceRoot.
// A photo the library index holds is skipped with its sidecars (counted in skipped), and so is one that is in its
// destination folder already; folders are made only for the photos that are copied.
// Synchronous: meant for a worker thread. Never overwrites, never touches the sources.
CopyResult copyFiles(
    const std::vector<Glib::ustring>& files,
    const Glib::ustring& sourceRoot,
    const Glib::ustring& destination,
    const std::function<void(int doneFiles, int totalFiles, guint64 currentFileBytes)>& progress,
    const std::atomic<bool>& cancel,
    const LibraryIndex* library = nullptr);

// True for a drive of removable type (a card reader, a USB stick).
bool isRemovable(const Glib::ustring& path);

// True when the folder driveRoot holds a folder called DCIM (any case): a camera card that Windows shows as a fixed
// drive (some readers and USB disks). Reads the disk: not for the GUI thread.
bool hasCameraFolder(const Glib::ustring& driveRoot);

// isRemovable(path) or a DCIM folder at the root of the drive of path; a network path only by its type.
// Reads the disk: not for the GUI thread.
bool looksLikeCard(const Glib::ustring& path);

// "50 MB" below 1000 MB, otherwise "3.1 GB" (one decimal, none when it is 0); mb and gb hold %1 for the number.
Glib::ustring formatSize(guint64 bytes, const Glib::ustring& mb, const Glib::ustring& gb, const Glib::ustring& separator);

}

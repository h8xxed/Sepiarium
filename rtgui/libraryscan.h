// SPDX-License-Identifier: GPL-3.0-or-later
// Listing the image files of a folder tree. No App, Options or rtengine here, so it can be tested alone.
#pragma once

#include <atomic>
#include <set>
#include <string>
#include <vector>

#include <giomm.h>
#include <glibmm/ustring.h>

// Folders a library walk leaves out because exported photos land there.
struct ExportSkip {
    std::set<std::string> folderNames;  // casefolded names of folders skipped anywhere in a library walk
    std::vector<Glib::ustring> folders; // absolute folders skipped with everything inside
};

// What the export path settings say about where exports land: the first folder below %pN, or a fixed absolute folder.
// Pure function of its arguments (no Options here).
ExportSkip exportSkipRule(const Glib::ustring& pathTemplate, bool useTemplate, const Glib::ustring& fixedFolder);

// Whether a library walk leaves out the folder name at path (a subfolder it meets): its name is one of
// skip.folderNames (any case), or path is one of skip.folders (any case and separator, a trailing one or not).
bool skipsFolder(const ExportSkip& skip, const Glib::ustring& name, const Glib::ustring& path);

struct ScanOptions {
    bool followLinks;                 // follow symbolic links
    bool showHidden;                  // list hidden files and folders
    std::set<std::string> extensions; // lowercase, without the dot
    int maxDepth;                     // how many levels of subfolders may be entered
    int maxFolders;                   // how many subfolders may be entered in total (shared by the whole walk)
    ExportSkip skip;                  // left empty: nothing is skipped. No default initializer, so brace-init keeps working in C++11
};

// Appends the full paths of the image files in folder and its subfolders to files.
// Every folder whose listing was started (the root included) goes to foldersExplored, if given.
// A set cancel (looked at before each entry) ends the walk early; files then holds what was found so far.
// otherFiles, if given, receives the other files the walk meets (not hidden ones unless options.showHidden), and every
// file in the folders options.skip leaves out, images too (those folders are then listed, but not for foldersExplored).
void listImageFiles(
    const Glib::ustring& folder,
    const ScanOptions& options,
    std::vector<Glib::ustring>& files,
    std::vector<Glib::RefPtr<Gio::File>>* foldersExplored,
    const std::atomic<bool>* cancel = nullptr,
    std::vector<Glib::ustring>* otherFiles = nullptr);

// The subfolders of folder, one level, sorted by name without case: the folders the library sidebar shows under it.
// Hidden ones only with options.showHidden, and none that options.skip leaves out. A folder that cannot be read has none.
std::vector<Glib::ustring> listSubfolders(const Glib::ustring& folder, const ScanOptions& options);

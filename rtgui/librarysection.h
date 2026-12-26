// SPDX-License-Identifier: GPL-3.0-or-later
// Sections of the library sidebar: which folders each one opens and how it is kept in options.
// Header only, without GTK widgets, so it can be tested alone with librarysources.cc.
#pragma once

#include <functional>
#include <vector>

#include <glibmm/ustring.h>

#include "librarysources.h"

struct LibrarySection {
    // Browse: a folder opened through «Browse disks» or from the command line, not part of the library.
    enum Kind { All, LastImport, Marked, Folder, Browse };
    Kind kind;
    Glib::ustring folder; // Folder and Browse only
};

// The root folders a section lists. All and Marked: the library folders that are available now;
// LastImport: the folder of the last import, if it is available; Folder and Browse: their folder.
inline std::vector<Glib::ustring> sectionRoots(
    const LibrarySection& section,
    const LibrarySources& sources,
    const Glib::ustring& lastImport,
    const std::function<bool(const Glib::ustring&)>& available)
{
    std::vector<Glib::ustring> roots;
    switch (section.kind) {
        case LibrarySection::All:
        case LibrarySection::Marked:
            for (const auto& folder : sources.folders()) {
                if (available(folder)) {
                    roots.push_back(folder);
                }
            }
            break;

        case LibrarySection::LastImport:
            if (!lastImport.empty() && available(lastImport)) {
                roots.push_back(lastImport);
            }
            break;

        case LibrarySection::Folder:
        case LibrarySection::Browse:
            if (!section.folder.empty()) {
                roots.push_back(section.folder);
            }
            break;
    }
    return roots;
}

// "all", "import", "marked" or "folder:<path>". Browse is not kept: it gives "all".
inline Glib::ustring sectionKey(const LibrarySection& section)
{
    switch (section.kind) {
        case LibrarySection::LastImport:
            return "import";

        case LibrarySection::Marked:
            return "marked";

        case LibrarySection::Folder:
            return section.folder.empty() ? Glib::ustring("all") : "folder:" + section.folder;

        case LibrarySection::All:
        case LibrarySection::Browse:
            break;
    }
    return "all";
}

// The count next to the section title: one ("%1 photos") with all of them, filtered ("%1 of %2 photos") while
// a filter or the search hides some.
inline Glib::ustring countText(int shown, int total, const Glib::ustring& one, const Glib::ustring& filtered)
{
    if (shown >= total) {
        return Glib::ustring::compose(one, total);
    }
    return Glib::ustring::compose(filtered, shown, total);
}

// The reverse of sectionKey; an unknown key gives All.
inline LibrarySection parseSectionKey(const Glib::ustring& key)
{
    const Glib::ustring folderPrefix = "folder:";
    if (key == "import") {
        return {LibrarySection::LastImport, Glib::ustring()};
    }
    if (key == "marked") {
        return {LibrarySection::Marked, Glib::ustring()};
    }
    if (key.size() > folderPrefix.size() && key.substr(0, folderPrefix.size()) == folderPrefix) {
        return {LibrarySection::Folder, key.substr(folderPrefix.size())};
    }
    return {LibrarySection::All, Glib::ustring()};
}

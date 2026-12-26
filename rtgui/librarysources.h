// SPDX-License-Identifier: GPL-3.0-or-later
// The list of photo folders that make up the library. Paths are compared by whole components,
// ignoring case and the kind of separator. No GTK widgets here, so it can be tested alone.
#pragma once

#include <vector>

#include <glibmm/ustring.h>

class LibrarySources
{
public:
    enum class AddResult {
        Added,
        AlreadyCovered,
        ReplacedNested
    };

    struct AddOutcome {
        AddResult result;
        Glib::ustring folder; // the folder to open: the added one or the one that already covers it
        int replaced;         // nested folders removed because the new one contains them
    };

    AddOutcome add(const Glib::ustring& folder);
    bool remove(const Glib::ustring& folder);
    const std::vector<Glib::ustring>& folders() const;

    // The library folder that contains path (or equals it), otherwise an empty string.
    Glib::ustring coveringFolder(const Glib::ustring& path) const;

    // Separator '\' on Windows, no trailing separator except for a drive root ("C:\").
    static Glib::ustring normalize(const Glib::ustring& path);
    // Whole path components only: "C:\Foto2" is not inside "C:\Foto".
    static bool isInside(const Glib::ustring& path, const Glib::ustring& folder);

    std::vector<Glib::ustring> toList() const;
    void fromList(const std::vector<Glib::ustring>& list);

private:
    std::vector<Glib::ustring> folders_;
};

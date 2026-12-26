// SPDX-License-Identifier: GPL-3.0-or-later
// Files of the presets: user presets are .pp3 files under the user profile folder, folders are its
// subfolders. Paths of the profile store are virtual: ${U} stands for the user folder, ${G} for the
// bundled one. No App, Options, ProfileStore or rtengine here.
#pragma once

#include <functional>
#include <vector>

#include <giomm.h>
#include <glibmm/ustring.h>

namespace presetfiles
{

// ${U} or ${G} at the start replaced by its folder; / and \ are the same.
Glib::ustring realPath(const Glib::ustring& virtualPath, const Glib::ustring& userRoot, const Glib::ustring& globalRoot);
// ${U}\... for a path inside userRoot (the root itself gives ${U}), otherwise "".
Glib::ustring virtualPath(const Glib::ustring& realPath, const Glib::ustring& userRoot);
// The same path, ignoring case and the kind of separator.
bool samePath(const Glib::ustring& a, const Glib::ustring& b);

// A file or folder name Windows accepts: not empty, no \ / : * ? " < > | or control characters, no dot
// or space at the end, not a device name (CON, PRN, AUX, NUL, COM1..9, LPT1..9, with any extension).
bool validName(const Glib::ustring& name);
// stem, then "stem (2)", "stem (3)"... while folder has a file or folder of that name (with ext).
Glib::ustring uniqueName(const Glib::ustring& folder, const Glib::ustring& stem, const Glib::ustring& ext);

// Every subfolder at any depth, empty ones too, depth first, names sorted ignoring case; not the root.
std::vector<Glib::ustring> listFolders(const Glib::ustring& root);

// The file loads as a key file and has a [Version] group.
bool isPp3(const Glib::ustring& file);

struct ImportResult {
    int added = 0;
    int skipped = 0;
};

// A .pp3 file is copied into destFolder under a free name; a folder brings all .pp3 files in it and
// its subfolders, keeping its structure under destFolder\<folder name>. Other files are skipped.
ImportResult importFiles(const std::vector<Glib::ustring>& sources, const Glib::ustring& destFolder);
// Export: a file or a whole folder copied into destFolder under a free name.
bool copyTree(const Glib::ustring& source, const Glib::ustring& destFolder, Glib::ustring& error);

// A name is taken in a folder when a folder or a preset of that name is there: "Warm" and
// "Warm.pp3" take each other (a reference cannot tell a preset from a folder of the same name).
// name may carry the .pp3 extension.
bool nameTaken(const Glib::ustring& folder, const Glib::ustring& name);

// Renames a file (keeping its extension) or a folder. A taken or invalid name gives false and the
// name in error; the file is not touched.
bool rename(const Glib::ustring& path, const Glib::ustring& newStem, Glib::ustring& newPath, Glib::ustring& error);
// Moves a file or folder into destFolder; a taken name gives false and the name in error.
bool move(const Glib::ustring& path, const Glib::ustring& destFolder, Glib::ustring& newPath, Glib::ustring& error);
bool makeFolder(const Glib::ustring& parent, const Glib::ustring& name, Glib::ustring& newPath, Glib::ustring& error);

using Remover = std::function<bool(const Glib::RefPtr<Gio::File>&)>;
// Moves to the Recycle Bin.
Remover trashRemover();
bool remove(const Glib::ustring& path, const Remover& remover, Glib::ustring& error);

// .pp3 files in a folder at any depth.
int countPresets(const Glib::ustring& folder);

// A reference is a virtual path without the extension (${U}\Weddings\Warm). The preset (folder
// false) or folder oldVirtual is now newVirtual: a reference to the preset, or into the folder,
// follows; others are unchanged. A folder is never referred to itself, a preset has no inside.
Glib::ustring rewriteReference(const Glib::ustring& reference, const Glib::ustring& oldVirtual, const Glib::ustring& newVirtual, bool folder);
// The reference is the preset virtualPath (folder false) or lies inside the folder virtualPath.
bool refersTo(const Glib::ustring& reference, const Glib::ustring& virtualPath, bool folder);

}

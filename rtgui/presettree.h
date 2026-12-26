// SPDX-License-Identifier: GPL-3.0-or-later
// The tree of the preset list, built from the entries of the profile store. The user presets (${U})
// are at the top level without a wrapper folder, the bundled ones (${G}) in one folder at the end,
// and folders of the user that hold no preset yet are added from the disk. Knows nothing of
// ProfileStore: the caller gives the entries and how to read them.
#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include <glibmm/ustring.h>

namespace presettree
{

template<typename Entry>
struct Node {
    Glib::ustring label;          // name of the folder or preset
    Glib::ustring virtualPath;    // folder: its path; preset: path of its folder + "\" + label
    bool folder = false;
    bool readOnly = false;        // everything under ${G}
    bool bundledRoot = false;     // the ${G} folder itself
    const Entry* entry = nullptr; // nullptr for a folder known only from the disk
    std::vector<Node> children;
};

namespace detail
{

inline Glib::ustring normalized(const Glib::ustring& path)
{
    std::string s = path.raw();
    std::replace(s.begin(), s.end(), '/', '\\');
    while (s.size() > 1 && s.back() == '\\') {
        s.pop_back();
    }
    return s;
}

inline std::string key(const Glib::ustring& path)
{
    return normalized(path).casefold().raw();
}

inline Glib::ustring parentOf(const Glib::ustring& path)
{
    const auto separator = path.rfind('\\');
    return separator == Glib::ustring::npos ? Glib::ustring() : path.substr(0, separator);
}

inline Glib::ustring lastPart(const Glib::ustring& path)
{
    const auto separator = path.rfind('\\');
    return separator == Glib::ustring::npos ? path : path.substr(separator + 1);
}

inline bool under(const std::string& pathKey, const std::string& rootKey)
{
    return pathKey == rootKey || pathKey.compare(0, rootKey.size() + 1, rootKey + "\\") == 0;
}

const char* const userKey = "${u}";
const char* const bundledKey = "${g}";

template<typename Entry>
struct Folder {
    Glib::ustring label;
    Glib::ustring path;
    const Entry* entry;
};

template<typename Entry>
struct File {
    Glib::ustring label;
    Glib::ustring folderPath;
    const Entry* entry;
};

template<typename Entry>
void addWithAncestors(std::map<std::string, Folder<Entry>>& folders, const Glib::ustring& path)
{
    for (Glib::ustring p = path; !p.empty(); p = parentOf(p)) {
        const std::string k = key(p);
        if (k == userKey || folders.count(k)) {
            return;
        }
        if (!under(k, userKey) && !under(k, bundledKey)) {
            return;
        }
        folders[k] = Folder<Entry>{lastPart(p), p, nullptr};
    }
}

template<typename Entry>
bool before(const Node<Entry>& a, const Node<Entry>& b)
{
    if (a.bundledRoot != b.bundledRoot) {
        return b.bundledRoot;
    }
    if (a.folder != b.folder) {
        return a.folder;
    }
    return a.label.casefold().raw() < b.label.casefold().raw();
}

template<typename Entry>
std::vector<Node<Entry>> assemble(const std::string& parentKey, const std::map<std::string, Folder<Entry>>& folders,
                                  const std::vector<File<Entry>>& files)
{
    std::vector<Node<Entry>> level;
    for (const auto& item : folders) {
        const Folder<Entry>& folder = item.second;
        // The bundled folder hangs at the top level, next to the user presets.
        const bool atThisLevel = item.first == bundledKey ? parentKey == userKey : key(parentOf(folder.path)) == parentKey;
        if (!atThisLevel) {
            continue;
        }
        Node<Entry> node;
        node.label = folder.label;
        node.virtualPath = folder.path;
        node.folder = true;
        node.readOnly = under(item.first, bundledKey);
        node.bundledRoot = item.first == bundledKey;
        node.entry = folder.entry;
        node.children = assemble(item.first, folders, files);
        level.push_back(std::move(node));
    }
    for (const auto& file : files) {
        const std::string folderKey = key(file.folderPath);
        if (folderKey != parentKey) {
            continue;
        }
        Node<Entry> node;
        node.label = file.label;
        node.virtualPath = file.folderPath + "\\" + file.label;
        node.readOnly = under(folderKey, bundledKey);
        node.entry = file.entry;
        level.push_back(std::move(node));
    }
    std::sort(level.begin(), level.end(), before<Entry>);
    return level;
}

}

// entries: what ProfileStore::getFileList gives; folderPath(id): the virtual path of a folder id
// (ProfileStore::getPathFromId); isFolder(entry): entry->type == PSET_FOLDER; extraUserFolders:
// virtual paths (${U}\...) of folders on the disk, which the store leaves out while they are empty.
// Files at the fake root (the internal default) are left to the caller.
template<typename Entry, typename FolderPath, typename IsFolder>
std::vector<Node<Entry>> build(const std::vector<const Entry*>& entries, FolderPath folderPath, IsFolder isFolder,
                               const std::vector<Glib::ustring>& extraUserFolders)
{
    std::map<std::string, detail::Folder<Entry>> folders;
    std::vector<detail::File<Entry>> files;

    for (const Entry* entry : entries) {
        if (isFolder(entry)) {
            const Glib::ustring path = detail::normalized(folderPath(entry->folderId));
            const std::string k = detail::key(path);
            if (k != detail::userKey) {
                folders[k] = detail::Folder<Entry>{entry->label, path, entry};
            }
        } else if (entry->parentFolderId != 0) {
            files.push_back(detail::File<Entry>{entry->label, detail::normalized(folderPath(entry->parentFolderId)), entry});
        }
    }
    for (const auto& file : files) {
        detail::addWithAncestors(folders, file.folderPath);
    }
    for (const auto& path : extraUserFolders) {
        detail::addWithAncestors(folders, detail::normalized(path));
    }
    return detail::assemble(detail::userKey, folders, files);
}

// The folder "+" offers for a new preset while a preset of the folder folderPath (a virtual path,
// ProfileStore::getPathFromId) is applied: that folder when it is the user's, otherwise ${U}.
inline Glib::ustring newPresetFolder(const Glib::ustring& folderPath)
{
    const Glib::ustring path = detail::normalized(folderPath);
    return detail::under(detail::key(path), detail::userKey) ? path : Glib::ustring("${U}");
}

// The presets whose name contains query (ignoring case) and the folders that hold them; an empty
// query keeps the whole tree.
template<typename Entry>
std::vector<Node<Entry>> filter(const std::vector<Node<Entry>>& tree, const Glib::ustring& query)
{
    if (query.empty()) {
        return tree;
    }
    const std::string needle = query.casefold().raw();
    std::vector<Node<Entry>> result;
    for (const auto& node : tree) {
        if (node.folder) {
            Node<Entry> copy = node;
            copy.children = filter(node.children, query);
            if (!copy.children.empty()) {
                result.push_back(std::move(copy));
            }
        } else if (node.label.casefold().raw().find(needle) != std::string::npos) {
            result.push_back(node);
        }
    }
    return result;
}

template<typename Entry>
int countPresets(const std::vector<Node<Entry>>& tree)
{
    int count = 0;
    for (const auto& node : tree) {
        count += node.folder ? countPresets(node.children) : 1;
    }
    return count;
}

// Tree paths of the folders to show open after a fill (all of them, or those isOpen names), offset
// rows standing before the tree. Parents come before their children, and a folder under a closed
// one is left out: GTK opens a row only while its parent is open.
template<typename Entry, typename IsOpen>
std::vector<std::vector<int>> openFolderPaths(const std::vector<Node<Entry>>& nodes, IsOpen isOpen, bool all, int offset,
                                              const std::vector<int>& parent = std::vector<int>())
{
    std::vector<std::vector<int>> result;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].folder || !(all || isOpen(nodes[i].virtualPath))) {
            continue;
        }
        std::vector<int> path = parent;
        path.push_back(static_cast<int>(i) + (parent.empty() ? offset : 0));
        result.push_back(path);
        const auto inner = openFolderPaths(nodes[i].children, isOpen, all, offset, path);
        result.insert(result.end(), inner.begin(), inner.end());
    }
    return result;
}

}

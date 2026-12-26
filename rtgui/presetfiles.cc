// SPDX-License-Identifier: GPL-3.0-or-later
#include "presetfiles.h"

#include <algorithm>

#include <glibmm.h>
#include <glib/gstdio.h>

namespace presetfiles
{

namespace
{

const char SEP = '\\';

std::string normalized(const Glib::ustring& path)
{
    std::string s = path.raw();
    std::replace(s.begin(), s.end(), '/', SEP);
    while (s.size() > 1 && s.back() == SEP) {
        s.pop_back();
    }
    return s;
}

std::string folded(const Glib::ustring& path)
{
    return Glib::ustring(normalized(path)).casefold().raw();
}

bool startsWith(const std::string& s, const std::string& prefix)
{
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

std::string join(const std::string& a, const std::string& b)
{
    return a.empty() ? b : b.empty() ? a : a + SEP + b;
}

bool exists(const std::string& path)
{
    return Glib::file_test(path, Glib::FILE_TEST_EXISTS);
}

bool isDir(const std::string& path)
{
    return Glib::file_test(path, Glib::FILE_TEST_IS_DIR);
}

std::string extensionOf(const std::string& name)
{
    const auto dot = name.rfind('.');
    return dot == std::string::npos || dot == 0 ? std::string() : name.substr(dot);
}

bool isPp3Name(const std::string& name)
{
    return Glib::ustring(extensionOf(name)).casefold() == ".pp3";
}

// Entries of a folder, folders and files apart, each sorted ignoring case.
void listDir(const std::string& folder, std::vector<std::string>& folders, std::vector<std::string>& files)
{
    try {
        Glib::Dir dir(folder);
        for (const std::string& name : dir) {
            (isDir(join(folder, name)) ? folders : files).push_back(name);
        }
    } catch (const Glib::Error&) {
    }
    auto byFoldedName = [](const std::string& a, const std::string& b) {
        return Glib::ustring(a).casefold().raw() < Glib::ustring(b).casefold().raw();
    };
    std::sort(folders.begin(), folders.end(), byFoldedName);
    std::sort(files.begin(), files.end(), byFoldedName);
}

bool copyFile(const std::string& from, const std::string& to)
{
    try {
        return Gio::File::create_for_path(from)->copy(Gio::File::create_for_path(to), Gio::FILE_COPY_NONE);
    } catch (const Glib::Error&) {
        return false;
    }
}

bool makeDir(const std::string& path)
{
    return g_mkdir_with_parents(path.c_str(), 0755) == 0;
}

void importFolder(const std::string& folder, const std::string& dest, ImportResult& result)
{
    std::vector<std::string> folders, files;
    listDir(folder, folders, files);
    for (const auto& name : files) {
        const std::string from = join(folder, name);
        if (isPp3Name(name) && isPp3(from)) {
            const std::string ext = extensionOf(name);
            const std::string stem = name.substr(0, name.size() - ext.size());
            if (makeDir(dest) && copyFile(from, join(dest, uniqueName(dest, stem, ext) + ext))) {
                ++result.added;
                continue;
            }
        }
        ++result.skipped;
    }
    for (const auto& name : folders) {
        importFolder(join(folder, name), join(dest, name), result);
    }
}

bool copyRecursive(const std::string& from, const std::string& to)
{
    if (!isDir(from)) {
        return copyFile(from, to);
    }
    if (!makeDir(to)) {
        return false;
    }
    std::vector<std::string> folders, files;
    listDir(from, folders, files);
    for (const auto& name : files) {
        if (!copyFile(join(from, name), join(to, name))) {
            return false;
        }
    }
    for (const auto& name : folders) {
        if (!copyRecursive(join(from, name), join(to, name))) {
            return false;
        }
    }
    return true;
}

bool renamePath(const std::string& from, const std::string& to, Glib::ustring& error)
{
    if (g_rename(from.c_str(), to.c_str()) != 0) {
        error = Glib::path_get_basename(to);
        return false;
    }
    return true;
}

// Path with a virtual prefix rest after it ("" when the path is not inside prefix).
bool splitPrefix(const std::string& path, const std::string& prefix, std::string& rest)
{
    const std::string fp = Glib::ustring(path).casefold().raw();
    const std::string fx = Glib::ustring(prefix).casefold().raw();
    if (fp == fx) {
        rest.clear();
        return true;
    }
    if (startsWith(fp, fx + SEP)) {
        // casefold keeps the byte length of the prefix for the ASCII ${U}/${G} and for most names; take
        // the tail by counting characters of the original to stay safe.
        const Glib::ustring original(path);
        rest = original.substr(Glib::ustring(prefix).size() + 1).raw();
        return true;
    }
    return false;
}

}

Glib::ustring realPath(const Glib::ustring& virtualPath, const Glib::ustring& userRoot, const Glib::ustring& globalRoot)
{
    const std::string path = normalized(virtualPath);
    std::string rest;
    if (splitPrefix(path, "${U}", rest)) {
        return join(normalized(userRoot), rest);
    }
    if (splitPrefix(path, "${G}", rest)) {
        return join(normalized(globalRoot), rest);
    }
    return virtualPath;
}

Glib::ustring virtualPath(const Glib::ustring& realPath, const Glib::ustring& userRoot)
{
    std::string rest;
    if (splitPrefix(normalized(realPath), normalized(userRoot), rest)) {
        return join("${U}", rest);
    }
    return "";
}

bool samePath(const Glib::ustring& a, const Glib::ustring& b)
{
    return folded(a) == folded(b);
}

bool validName(const Glib::ustring& name)
{
    if (name.empty()) {
        return false;
    }
    for (const gunichar c : name) {
        if (c < 32 || Glib::ustring("\\/:*?\"<>|").find(c) != Glib::ustring::npos) {
            return false;
        }
    }
    const gunichar last = name[name.size() - 1];
    if (last == '.' || last == ' ') {
        return false;
    }
    Glib::ustring base = name.uppercase();
    const auto dot = base.find('.');
    if (dot != Glib::ustring::npos) {
        base = base.substr(0, dot);
    }
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL") {
        return false;
    }
    if (base.size() == 4 && (base.substr(0, 3) == "COM" || base.substr(0, 3) == "LPT") && base[3] >= '1' && base[3] <= '9') {
        return false;
    }
    return true;
}

bool nameTaken(const Glib::ustring& folder, const Glib::ustring& name)
{
    std::string stem = name.raw();
    if (isPp3Name(stem)) {
        stem.resize(stem.size() - 4);
    }
    const std::string dir = normalized(folder);
    return exists(join(dir, stem)) || exists(join(dir, stem + ".pp3"));
}

Glib::ustring uniqueName(const Glib::ustring& folder, const Glib::ustring& stem, const Glib::ustring& ext)
{
    const std::string dir = normalized(folder);
    Glib::ustring name = stem;
    for (int n = 2; exists(join(dir, (name + ext).raw())) || nameTaken(folder, name); ++n) {
        name = Glib::ustring::compose("%1 (%2)", stem, n);
    }
    return name;
}

std::vector<Glib::ustring> listFolders(const Glib::ustring& root)
{
    std::vector<Glib::ustring> result;
    std::function<void(const std::string&)> walk = [&](const std::string& folder) {
        std::vector<std::string> folders, files;
        listDir(folder, folders, files);
        for (const auto& name : folders) {
            const std::string path = join(folder, name);
            result.push_back(path);
            walk(path);
        }
    };
    walk(normalized(root));
    return result;
}

bool isPp3(const Glib::ustring& file)
{
    try {
        Glib::KeyFile keyFile;
        return keyFile.load_from_file(file) && keyFile.has_group("Version");
    } catch (const Glib::Error&) {
        return false;
    }
}

ImportResult importFiles(const std::vector<Glib::ustring>& sources, const Glib::ustring& destFolder)
{
    ImportResult result;
    const std::string dest = normalized(destFolder);
    for (const auto& source : sources) {
        const std::string path = normalized(source);
        if (isDir(path)) {
            importFolder(path, join(dest, Glib::path_get_basename(path)), result);
            continue;
        }
        const std::string name = Glib::path_get_basename(path);
        if (isPp3Name(name) && isPp3(path)) {
            const std::string ext = extensionOf(name);
            const std::string stem = name.substr(0, name.size() - ext.size());
            if (copyFile(path, join(dest, uniqueName(dest, stem, ext) + ext))) {
                ++result.added;
                continue;
            }
        }
        ++result.skipped;
    }
    return result;
}

bool copyTree(const Glib::ustring& source, const Glib::ustring& destFolder, Glib::ustring& error)
{
    const std::string path = normalized(source);
    const std::string dest = normalized(destFolder);
    const std::string name = Glib::path_get_basename(path);
    const std::string ext = isDir(path) ? std::string() : extensionOf(name);
    const std::string stem = name.substr(0, name.size() - ext.size());
    const std::string target = join(dest, uniqueName(dest, stem, ext) + ext);
    if (!copyRecursive(path, target)) {
        error = name;
        return false;
    }
    return true;
}

bool rename(const Glib::ustring& path, const Glib::ustring& newStem, Glib::ustring& newPath, Glib::ustring& error)
{
    const std::string from = normalized(path);
    const std::string name = Glib::path_get_basename(from);
    const std::string ext = isDir(from) ? std::string() : extensionOf(name);
    const std::string dir = Glib::path_get_dirname(from);
    const std::string to = join(dir, newStem + ext);
    auto takenByOther = [&](const std::string& candidate) {
        return exists(candidate) && !samePath(candidate, from);
    };
    if (!validName(newStem) || takenByOther(join(dir, newStem.raw())) || takenByOther(join(dir, newStem + ".pp3"))) {
        error = newStem;
        return false;
    }
    if (!renamePath(from, to, error)) {
        return false;
    }
    newPath = to;
    return true;
}

bool move(const Glib::ustring& path, const Glib::ustring& destFolder, Glib::ustring& newPath, Glib::ustring& error)
{
    const std::string from = normalized(path);
    const std::string name = Glib::path_get_basename(from);
    const std::string to = join(normalized(destFolder), name);
    if (nameTaken(destFolder, name)) {
        error = name;
        return false;
    }
    if (!renamePath(from, to, error)) {
        return false;
    }
    newPath = to;
    return true;
}

bool makeFolder(const Glib::ustring& parent, const Glib::ustring& name, Glib::ustring& newPath, Glib::ustring& error)
{
    const std::string path = join(normalized(parent), name);
    if (!validName(name) || nameTaken(parent, name) || !makeDir(path)) {
        error = name;
        return false;
    }
    newPath = path;
    return true;
}

Remover trashRemover()
{
    return [](const Glib::RefPtr<Gio::File>& file) {
        return file->trash();
    };
}

bool remove(const Glib::ustring& path, const Remover& remover, Glib::ustring& error)
{
    try {
        if (remover(Gio::File::create_for_path(normalized(path)))) {
            return true;
        }
        error = Glib::path_get_basename(path);
    } catch (const Glib::Error& e) {
        error = e.what();
    }
    return false;
}

int countPresets(const Glib::ustring& folder)
{
    std::vector<std::string> folders, files;
    const std::string dir = normalized(folder);
    listDir(dir, folders, files);
    int count = std::count_if(files.begin(), files.end(), isPp3Name);
    for (const auto& name : folders) {
        count += countPresets(join(dir, name));
    }
    return count;
}

Glib::ustring rewriteReference(const Glib::ustring& reference, const Glib::ustring& oldVirtual, const Glib::ustring& newVirtual, bool folder)
{
    if (!refersTo(reference, oldVirtual, folder)) {
        return reference;
    }
    if (!folder) {
        return newVirtual;
    }
    std::string rest;
    splitPrefix(normalized(reference), normalized(oldVirtual), rest);
    const bool slashes = newVirtual.find('/') != Glib::ustring::npos && newVirtual.find('\\') == Glib::ustring::npos;
    if (slashes) {
        std::replace(rest.begin(), rest.end(), SEP, '/');
    }
    return newVirtual + (slashes ? "/" : "\\") + rest;
}

bool refersTo(const Glib::ustring& reference, const Glib::ustring& virtualPath, bool folder)
{
    std::string rest;
    return splitPrefix(normalized(reference), normalized(virtualPath), rest) && rest.empty() != folder;
}

}

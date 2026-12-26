// SPDX-License-Identifier: GPL-3.0-or-later
#include "libraryscan.h"

#include <algorithm>

#include <glibmm.h>

namespace
{

// Path for comparison: forward slashes, no trailing separator, casefolded.
std::string normalizedPath(const Glib::ustring& path)
{
    std::string s = path.casefold().raw();
    for (auto& c : s) {
        if (c == '\\') {
            c = '/';
        }
    }
    while (s.size() > 1 && s.back() == '/') {
        s.pop_back();
    }
    return s;
}

void scanFolder(
    const Glib::ustring& dirPath,
    const ScanOptions& options,
    int maxDepth,
    int& folderQuota,
    std::vector<Glib::ustring>& files,
    std::vector<Glib::RefPtr<Gio::File>>* foldersExplored,
    const std::atomic<bool>* cancel,
    std::vector<Glib::ustring>* otherFiles)
{
    try {
        const auto dir = Gio::File::create_for_path(dirPath);

        static const auto enumerateAttrs =
            std::string(G_FILE_ATTRIBUTE_STANDARD_NAME) + "," +
            G_FILE_ATTRIBUTE_STANDARD_TYPE + "," +
            G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN + "," +
            G_FILE_ATTRIBUTE_STANDARD_SYMLINK_TARGET;
        auto enumerator = dir->enumerate_children(
            enumerateAttrs,
            options.followLinks
                ? Gio::FileQueryInfoFlags::FILE_QUERY_INFO_NONE
                : Gio::FileQueryInfoFlags::FILE_QUERY_INFO_NOFOLLOW_SYMLINKS);

        if (foldersExplored) {
            foldersExplored->push_back(dir);
        }

        while (!(cancel && cancel->load())) {
            try {
                const auto file = enumerator->next_file();
                if (!file) {
                    break;
                }
#ifdef _WIN32
                if (!file->has_attribute("standard::type")) {
                    continue;
                }
#endif
                if (!options.showHidden && file->is_hidden()) {
                    continue;
                }

                if (file->get_file_type() == Gio::FILE_TYPE_DIRECTORY) {
                    if (maxDepth > 0 && folderQuota > 0) {
                        const Glib::ustring childPath = Glib::build_filename(dirPath, file->get_name());
                        if (skipsFolder(options.skip, file->get_name(), childPath)) {
                            if (otherFiles) {
                                // Not taken, but a caller that asks for the other files hears of everything in it
                                // (the import summary counts what a copy leaves behind)
                                std::vector<Glib::ustring> skippedImages;
                                scanFolder(childPath, options, maxDepth - 1, --folderQuota, skippedImages, nullptr, cancel, otherFiles);
                                otherFiles->insert(otherFiles->end(), skippedImages.begin(), skippedImages.end());
                            }
                            continue;
                        }
                        scanFolder(childPath, options, maxDepth - 1, --folderQuota, files, foldersExplored, cancel, otherFiles);
                    }
                    continue;
                }

                const Glib::ustring fname = file->get_name();
                const auto lastdot = fname.find_last_of('.');

                if (lastdot == Glib::ustring::npos || lastdot >= fname.length() - 1
                        || options.extensions.find(fname.substr(lastdot + 1).lowercase()) == options.extensions.end()) {
                    if (otherFiles) {
                        otherFiles->emplace_back(Glib::build_filename(dirPath, fname));
                    }
                    continue;
                }

                files.emplace_back(Glib::build_filename(dirPath, fname));
            } catch (const Glib::Exception&) {
                // A file that cannot be read is skipped.
            }
        }
    } catch (const Glib::Exception&) {
        // A folder that cannot be listed is skipped.
    }
}

}

bool skipsFolder(const ExportSkip& skip, const Glib::ustring& name, const Glib::ustring& path)
{
    if (!skip.folderNames.empty() && skip.folderNames.count(name.casefold().raw())) {
        return true;
    }
    if (!skip.folders.empty()) {
        const std::string norm = normalizedPath(path);
        for (const auto& f : skip.folders) {
            if (normalizedPath(f) == norm) {
                return true;
            }
        }
    }
    return false;
}

void listImageFiles(
    const Glib::ustring& folder,
    const ScanOptions& options,
    std::vector<Glib::ustring>& files,
    std::vector<Glib::RefPtr<Gio::File>>* foldersExplored,
    const std::atomic<bool>* cancel,
    std::vector<Glib::ustring>* otherFiles)
{
    int quota = options.maxFolders;
    scanFolder(folder, options, options.maxDepth, quota, files, foldersExplored, cancel, otherFiles);
}

std::vector<Glib::ustring> listSubfolders(const Glib::ustring& folder, const ScanOptions& options)
{
    std::vector<Glib::ustring> names;
    try {
        const Glib::RefPtr<Gio::File> dir = Gio::File::create_for_path(folder);
        const Glib::RefPtr<Gio::FileEnumerator> entries = dir->enumerate_children("standard::name,standard::type,standard::is-hidden");
        for (Glib::RefPtr<Gio::FileInfo> info = entries->next_file(); info; info = entries->next_file()) {
            if (info->get_file_type() != Gio::FILE_TYPE_DIRECTORY || (!options.showHidden && info->is_hidden())) {
                continue;
            }
            // An export folder is not part of the library: the walk does not enter it, so the sidebar does not show it
            const Glib::ustring name = info->get_name();
            if (!skipsFolder(options.skip, name, Glib::build_filename(folder, name))) {
                names.push_back(name);
            }
        }
    } catch (const Glib::Exception&) {
        // a folder that cannot be read shows no subfolders
    }
    std::sort(names.begin(), names.end(), [](const Glib::ustring& a, const Glib::ustring& b) {
        return a.casefold() < b.casefold();
    });
    return names;
}

ExportSkip exportSkipRule(const Glib::ustring& pathTemplate, bool useTemplate, const Glib::ustring& fixedFolder)
{
    ExportSkip skip;

    if (!useTemplate) {
        if (!fixedFolder.empty()) {
            skip.folders.push_back(fixedFolder);
        }
        return skip;
    }

    // Split by / and \; the last part is the file name and takes no part in the rule.
    std::vector<Glib::ustring> parts;
    Glib::ustring current;
    for (const auto c : pathTemplate) {
        if (c == '/' || c == '\\') {
            parts.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }

    if (parts.empty()) {
        return skip;
    }

    const Glib::ustring& first = parts[0];
    bool isParent = first.size() >= 3 && first[0] == '%' && first[1] == 'p';
    for (size_t i = 2; isParent && i < first.size(); ++i) {
        isParent = first[i] >= '0' && first[i] <= '9';
    }

    if (isParent) {
        if (parts.size() >= 2 && !parts[1].empty() && parts[1].find('%') == Glib::ustring::npos) {
            skip.folderNames.insert(parts[1].casefold().raw());
        }
        return skip;
    }

    Glib::ustring folder;
    for (size_t i = 0; i < parts.size() && parts[i].find('%') == Glib::ustring::npos; ++i) {
        if (i > 0) {
            folder += '/';
        }
        folder += parts[i];
    }
    if (!folder.empty() && Glib::path_is_absolute(folder)) {
        skip.folders.push_back(folder);
    }
    return skip;
}

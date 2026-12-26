// SPDX-License-Identifier: GPL-3.0-or-later
#include "libraryimport.h"

#include <algorithm>
#include <cstdio>
#include <set>

#include <glibmm.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace libraryimport
{

namespace
{

const char SEP = '\\';

std::string normalized(const Glib::ustring& path)
{
    std::string s = path.raw();
    std::replace(s.begin(), s.end(), '/', SEP);
    return s;
}

std::string stripTrailingSeparators(std::string s)
{
    while (!s.empty() && s.back() == SEP) {
        s.pop_back();
    }
    return s;
}

std::string asciiLower(std::string s)
{
    for (auto& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = c - 'A' + 'a';
        }
    }
    return s;
}

// "name.ext" -> "name", ".ext"; no dot (or only a leading one) -> the whole name and an empty extension.
void splitExtension(const std::string& name, std::string& stem, std::string& ext)
{
    const auto dot = name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) {
        stem = name;
        ext.clear();
    } else {
        stem = name.substr(0, dot);
        ext = name.substr(dot);
    }
}

// The three sidecar names of an image name: <name>.pp3, <name>.xmp, <stem>.xmp.
std::vector<std::string> sidecarNames(const std::string& imageName)
{
    std::string stem, ext;
    splitExtension(imageName, stem, ext);
    return {imageName + ".pp3", imageName + ".xmp", stem + ".xmp"};
}

bool pathExists(const std::string& path)
{
    return Glib::file_test(path, Glib::FILE_TEST_EXISTS);
}

std::string join(const std::string& folder, const std::string& name)
{
    return stripTrailingSeparators(folder) + SEP + name;
}

std::string dirOf(const std::string& path)
{
    const auto pos = path.find_last_of(SEP);
    return pos == std::string::npos ? std::string() : path.substr(0, pos);
}

std::string nameOf(const std::string& path)
{
    const auto pos = path.find_last_of(SEP);
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

guint64 sizeOf(const std::string& path)
{
    return Gio::File::create_for_path(path)->query_info(G_FILE_ATTRIBUTE_STANDARD_SIZE)->get_size();
}

// Size and modification time (seconds) of a file; throws Glib::Error when it cannot be read.
struct Facts {
    guint64 size;
    guint64 modified;
};

Facts factsOf(const std::string& path)
{
    const auto info = Gio::File::create_for_path(path)->query_info(
        G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_TIME_MODIFIED);
    return Facts{static_cast<guint64>(info->get_size()), info->get_attribute_uint64(G_FILE_ATTRIBUTE_TIME_MODIFIED)};
}

// Names compared in any case, as Windows compares them.
std::string folded(const std::string& name)
{
    return Glib::ustring(name).casefold().raw();
}

// "IMG_1 (2).CR2" -> "IMG_1.CR2": the name a copy renamed by an earlier import had at its source; empty otherwise.
std::string nameBeforeRenaming(const std::string& name)
{
    std::string stem, ext;
    splitExtension(name, stem, ext);
    if (stem.size() < 4 || stem.back() != ')') {
        return std::string();
    }
    const auto open = stem.rfind(" (");
    if (open == std::string::npos || open == 0 || open + 3 >= stem.size()) {
        return std::string();
    }
    const std::string number = stem.substr(open + 2, stem.size() - open - 3);
    if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos || number == "0" || number == "1"
            || number[0] == '0') {
        return std::string();
    }
    return stem.substr(0, open) + ext;
}

bool isFileCancelled(const Glib::Error& e)
{
    const auto* ge = dynamic_cast<const Gio::Error*>(&e);
    return ge && ge->code() == Gio::Error::CANCELLED;
}

// Copies source to target through target.part and a rename. target must not exist.
void copyViaPart(const std::string& source, const std::string& target, const std::function<void(goffset)>& onBytes,
                 const std::atomic<bool>& cancel)
{
    const std::string part = target + ".part";
    const auto src = Gio::File::create_for_path(source);
    const auto tmp = Gio::File::create_for_path(part);
    const auto cancellable = Gio::Cancellable::create();

    try {
        src->copy(
            tmp,
            [&](goffset current, goffset) {
                if (onBytes) {
                    onBytes(current);
                }
                if (cancel.load()) {
                    cancellable->cancel();
                }
            },
            cancellable,
            Gio::FILE_COPY_OVERWRITE | Gio::FILE_COPY_ALL_METADATA); // .part is ours: a leftover may be replaced

        // GLib on Windows may not keep the modification time: set it from the source.
        const auto si = src->query_info("time::modified,time::modified-usec");
        const auto ti = tmp->query_info("time::modified,time::modified-usec");
        if (si->get_attribute_uint64("time::modified") != ti->get_attribute_uint64("time::modified")) {
            tmp->set_attribute_uint64("time::modified", si->get_attribute_uint64("time::modified"), Gio::FILE_QUERY_INFO_NONE);
            tmp->set_attribute_uint32("time::modified-usec", si->get_attribute_uint32("time::modified-usec"), Gio::FILE_QUERY_INFO_NONE);
        }

        tmp->move(Gio::File::create_for_path(target), Gio::FILE_COPY_NONE); // no overwrite: target was free
    } catch (...) {
        try {
            tmp->remove();
        } catch (const Glib::Error&) {
        }
        throw;
    }
}


// True if "stem (N)ext" (N = 2, 3, ... while they exist) of the given size and time is in folder.
bool hasRenamedCopy(const std::string& folder, const std::string& name, const Facts& source)
{
    std::string stem, ext;
    splitExtension(name, stem, ext);
    for (int n = 2;; ++n) {
        const std::string candidate = join(folder, stem + " (" + std::to_string(n) + ")" + ext);
        if (!pathExists(candidate)) {
            return false;
        }
        try {
            const Facts there = factsOf(candidate);
            if (sameFile(source.size, source.modified, there.size, there.modified)) {
                return true;
            }
        } catch (const Glib::Error&) {
        }
    }
}

}

Glib::ustring destinationFolder(
    const Glib::ustring& root,
    int year,
    int month,
    int day,
    const Glib::ustring& sourceFolder,
    const Glib::ustring& fallbackName)
{
    std::string name = nameOf(stripTrailingSeparators(normalized(sourceFolder)));
    if (name.empty() || (name.size() == 2 && name[1] == ':')) {
        name = fallbackName.raw();
    }

    char date[32];
    std::snprintf(date, sizeof(date), "%04d%c%02d-%02d ", year, SEP, month, day);
    return Glib::ustring(stripTrailingSeparators(normalized(root)) + SEP + date + name);
}

bool sameFile(guint64 sizeA, guint64 modifiedA, guint64 sizeB, guint64 modifiedB)
{
    const guint64 apart = modifiedA > modifiedB ? modifiedA - modifiedB : modifiedB - modifiedA;
    if (sizeA != sizeB) {
        return false;
    }
    const guint64 hour = 3600;
    const guint64 offHour = apart > hour ? apart - hour : hour - apart;
    return apart <= 2 || offHour <= 2;
}

CopyPlan planCopy(bool destinationExists, guint64 sourceSize, guint64 sourceModified,
                  guint64 destinationSize, guint64 destinationModified)
{
    if (!destinationExists) {
        return CopyPlan::Copy;
    }
    // A wrong "same" would leave a photo only on a card that is about to be formatted: anything else is copied.
    return sameFile(sourceSize, sourceModified, destinationSize, destinationModified) ? CopyPlan::Skip : CopyPlan::CopyRenamed;
}

std::vector<Glib::ustring> leftOutFiles(const std::vector<Glib::ustring>& images, const std::vector<Glib::ustring>& others)
{
    std::set<std::string> sidecars; // folded full paths of every sidecar name the images may have
    for (const auto& image : images) {
        const std::string path = normalized(image);
        const std::string dir = dirOf(path);
        for (const auto& name : sidecarNames(nameOf(path))) {
            sidecars.insert(folded(join(dir, name)));
        }
    }
    std::vector<Glib::ustring> left;
    for (const auto& other : others) {
        if (sidecars.find(folded(normalized(other))) == sidecars.end()) {
            left.push_back(other);
        }
    }
    return left;
}

void LibraryIndex::build(const Glib::ustring& folder, const ScanOptions& scan, const std::atomic<bool>* cancel)
{
    byName.clear();
    std::vector<Glib::ustring> files;
    listImageFiles(folder, scan, files, nullptr, cancel);
    for (const auto& file : files) {
        const std::string path = normalized(file);
        const std::string name = nameOf(path);
        byName.emplace(folded(name), path);
        const std::string original = nameBeforeRenaming(name);
        if (!original.empty()) {
            byName.emplace(folded(original), path);
        }
    }
}

bool LibraryIndex::holds(const Glib::ustring& source) const
{
    const std::string path = normalized(source);
    if (byName.find(folded(nameOf(path))) == byName.end()) {
        return false; // no file of that name: the size and time are not read
    }
    try {
        const Facts facts = factsOf(path);
        return holds(source, facts.size, facts.modified);
    } catch (const Glib::Error&) {
        return false;
    }
}

bool LibraryIndex::holds(const Glib::ustring& source, guint64 size, guint64 modified) const
{
    const auto range = byName.equal_range(folded(nameOf(normalized(source))));
    for (auto it = range.first; it != range.second; ++it) {
        try {
            const Facts there = factsOf(it->second);
            if (sameFile(size, modified, there.size, there.modified)) {
                return true;
            }
        } catch (const Glib::Error&) {
            // gone since the walk
        }
    }
    return false;
}

int countHeld(const LibraryIndex& index, const std::vector<Glib::ustring>& files, const std::atomic<bool>* cancel)
{
    int count = 0;
    for (const auto& file : files) {
        if (cancel && cancel->load()) {
            break;
        }
        if (index.holds(file)) {
            ++count;
        }
    }
    return count;
}

Glib::ustring freeName(const Glib::ustring& folder, const Glib::ustring& name)
{
    std::string stem, ext;
    splitExtension(name.raw(), stem, ext);

    for (int n = 2;; ++n) {
        const std::string candidate = stem + " (" + std::to_string(n) + ")" + ext;
        bool free = !pathExists(join(folder.raw(), candidate));
        for (const auto& sc : sidecarNames(candidate)) {
            free = free && !pathExists(join(folder.raw(), sc));
        }
        if (free) {
            return Glib::ustring(candidate);
        }
    }
}

SourceSummary summarize(const Glib::ustring& folder, bool recursive, const ScanOptions& scan, const std::atomic<bool>* cancel)
{
    ScanOptions options = scan;
    if (!recursive) {
        options.maxFolders = 0;
    }

    SourceSummary result;
    result.bytes = 0;
    result.subfolders = 0;
    std::vector<Glib::ustring> others;
    listImageFiles(folder, options, result.files, nullptr, cancel, &others);
    std::sort(result.files.begin(), result.files.end(), [](const Glib::ustring& a, const Glib::ustring& b) {
        return a.raw() < b.raw();
    });
    result.leftOut = leftOutFiles(result.files, others);

    const std::string rootDir = stripTrailingSeparators(normalized(folder));
    std::set<std::string> dirs;
    for (const auto& f : result.files) {
        if (cancel && cancel->load()) {
            break;
        }
        try {
            result.bytes += sizeOf(f);
        } catch (const Glib::Error&) {
        }
        const std::string dir = dirOf(normalized(f));
        if (dir != rootDir) {
            dirs.insert(dir);
        }
    }
    result.subfolders = static_cast<int>(dirs.size());
    return result;
}

std::vector<Glib::ustring> sidecarsOf(const Glib::ustring& image)
{
    const std::string path = image.raw();
    const std::string dir = dirOf(path);
    std::vector<Glib::ustring> found;
    for (const auto& sc : sidecarNames(nameOf(path))) {
        const std::string p = dir.empty() ? sc : dir + SEP + sc;
        if (pathExists(p)) {
            found.push_back(p);
        }
    }
    return found;
}

CopyResult copyFiles(
    const std::vector<Glib::ustring>& files,
    const Glib::ustring& sourceRoot,
    const Glib::ustring& destination,
    const std::function<void(int doneFiles, int totalFiles, guint64 currentFileBytes)>& progress,
    const std::atomic<bool>& cancel,
    const LibraryIndex* library)
{
    CopyResult result;
    result.copied = result.skipped = result.renamed = result.failed = 0;
    result.cancelled = false;

    const int total = static_cast<int>(files.size());
    const std::string rootPrefix = asciiLower(stripTrailingSeparators(normalized(sourceRoot))) + SEP;
    const std::string destRoot = stripTrailingSeparators(normalized(destination));
    int done = 0;

    for (const auto& file : files) {
        if (cancel.load()) {
            result.cancelled = true;
            break;
        }

        const std::string source = normalized(file);
        const std::string sourceName = nameOf(source);

        // The place under destination: relative to sourceRoot, or the top for files outside it.
        std::string targetDir = destRoot;
        if (asciiLower(source).compare(0, rootPrefix.size(), rootPrefix) == 0) {
            const std::string relDir = dirOf(source.substr(rootPrefix.size() - 1)); // keeps the leading separator
            if (!relDir.empty()) {
                targetDir += relDir;
            }
        }

        try {
            const Facts sourceFacts = factsOf(source);
            const guint64 sourceSize = sourceFacts.size;
            CopyPlan plan = CopyPlan::Skip; // already in the library, anywhere under its root
            if (!library || !library->holds(file, sourceFacts.size, sourceFacts.modified)) {
                const std::string plainTarget = join(targetDir, sourceName);
                const bool targetExists = pathExists(plainTarget);
                Facts targetFacts{0, 0};
                if (targetExists) {
                    targetFacts = factsOf(plainTarget);
                }
                plan = planCopy(targetExists, sourceFacts.size, sourceFacts.modified, targetFacts.size, targetFacts.modified);
                if (plan == CopyPlan::CopyRenamed && hasRenamedCopy(targetDir, sourceName, sourceFacts)) {
                    plan = CopyPlan::Skip; // an earlier import already left "name (N).ext" of this photo
                }
            }

            if (plan == CopyPlan::Skip) {
                ++result.skipped;
            } else {
                g_mkdir_with_parents(targetDir.c_str(), 0755);
                const std::string finalName = plan == CopyPlan::Copy ? sourceName : std::string(freeName(targetDir, sourceName));
                const std::string target = join(targetDir, finalName);

                copyViaPart(source, target, [&](goffset current) {
                    if (progress) {
                        progress(done, total, static_cast<guint64>(current));
                    }
                }, cancel);

                if (progress) {
                    progress(done, total, sourceSize); // the image is in place; its sidecars follow
                }

                if (plan == CopyPlan::Copy) {
                    ++result.copied;
                } else {
                    ++result.renamed;
                }

                // Sidecars follow the image under its final name and never replace anything.
                static const std::atomic<bool> noCancel(false);
                const auto sourceSidecars = sidecarNames(sourceName);
                const auto targetSidecars = sidecarNames(finalName);
                for (size_t i = 0; i < sourceSidecars.size(); ++i) {
                    const std::string from = join(dirOf(source), sourceSidecars[i]);
                    const std::string to = join(targetDir, targetSidecars[i]);
                    if (!pathExists(from) || pathExists(to)) {
                        continue;
                    }
                    try {
                        copyViaPart(from, to, nullptr, noCancel); // finished even when cancelled: a few KB of stars and edits
                    } catch (const Glib::Error& e) {
                        result.errors.push_back(Glib::ustring(from + ": " + e.what().raw()));
                    }
                }
            }
        } catch (const Glib::Error& e) {
            if (isFileCancelled(e) || cancel.load()) {
                result.cancelled = true;
                break;
            }
            ++result.failed;
            result.errors.push_back(Glib::ustring(source + ": " + e.what().raw()));
        }

        ++done;
        if (progress) {
            progress(done, total, 0);
        }
    }

    return result;
}

bool isRemovable(const Glib::ustring& path)
{
#ifdef _WIN32
    const std::string p = path.raw();
    if (p.size() < 2 || p[1] != ':') {
        return false; // a network path or no drive
    }
    const std::string root = p.substr(0, 2) + SEP;
    gunichar2* wide = g_utf8_to_utf16(root.c_str(), -1, nullptr, nullptr, nullptr);
    if (!wide) {
        return false;
    }
    const UINT type = GetDriveTypeW(reinterpret_cast<const wchar_t*>(wide));
    g_free(wide);
    return type == DRIVE_REMOVABLE;
#else
    (void)path;
    return false;
#endif
}

bool hasCameraFolder(const Glib::ustring& driveRoot)
{
    const std::string root = stripTrailingSeparators(normalized(driveRoot));
    if (root.empty()) {
        return false;
    }
    try {
        Glib::Dir dir(root + SEP);
        for (const std::string& name : dir) {
            if (folded(name) == "dcim" && Glib::file_test(join(root, name), Glib::FILE_TEST_IS_DIR)) {
                return true;
            }
        }
    } catch (const Glib::Error&) {
        // no such folder, or the disk does not answer
    }
    return false;
}

bool looksLikeCard(const Glib::ustring& path)
{
    if (isRemovable(path)) {
        return true;
    }
    const std::string p = normalized(path);
    if (p.size() < 2 || p[1] != ':') {
        return false; // a network path or no drive
    }
    return hasCameraFolder(Glib::ustring(p.substr(0, 2) + SEP));
}

Glib::ustring formatSize(guint64 bytes, const Glib::ustring& mb, const Glib::ustring& gb, const Glib::ustring& separator)
{
    // Binary units, as Explorer counts them. The numbers are built here, not by a stream that follows the locale.
    const double megabytes = static_cast<double>(bytes) / (1024.0 * 1024.0);
    const unsigned long long wholeMegabytes = static_cast<unsigned long long>(megabytes + 0.5);
    if (wholeMegabytes < 1000) {
        return Glib::ustring::compose(mb, Glib::ustring(std::to_string(wholeMegabytes)));
    }
    const unsigned long long tenths = static_cast<unsigned long long>(megabytes / 1024.0 * 10.0 + 0.5);
    std::string number = std::to_string(tenths / 10);
    if (tenths % 10 != 0) {
        number += separator.raw() + std::to_string(tenths % 10);
    }
    return Glib::ustring::compose(gb, Glib::ustring(number));
}

}

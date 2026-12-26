// SPDX-License-Identifier: GPL-3.0-or-later
#include "librarysources.h"

#include <string>

namespace
{

#ifdef _WIN32
const char SEP = '\\';
#else
const char SEP = '/';
#endif

bool sameFolder(const Glib::ustring& a, const Glib::ustring& b)
{
    return LibrarySources::normalize(a).casefold() == LibrarySources::normalize(b).casefold();
}

}

Glib::ustring LibrarySources::normalize(const Glib::ustring& path)
{
    std::string p = path.raw();
#ifdef _WIN32
    for (char& c : p) {
        if (c == '/') {
            c = '\\';
        }
    }
#endif
    const bool hadSeparator = !p.empty() && p.back() == SEP;
    while (p.size() > 1 && p.back() == SEP) {
        p.pop_back();
    }
#ifdef _WIN32
    if (p.size() == 2 && p[1] == ':') {
        p += SEP; // "E:" and "E:/" are the drive root
    }
#endif
    if (p.size() == 1 && p[0] == SEP && !hadSeparator) {
        return Glib::ustring();
    }
    return Glib::ustring(p);
}

bool LibrarySources::isInside(const Glib::ustring& path, const Glib::ustring& folder)
{
    const std::string f = normalize(folder).casefold().raw();
    const std::string p = normalize(path).casefold().raw();
    if (f.empty() || p.size() < f.size() || p.compare(0, f.size(), f) != 0) {
        return false;
    }
    if (p.size() == f.size() || f.back() == SEP) {
        return true; // equal, or the folder is a root that ends with a separator
    }
    return p[f.size()] == SEP;
}

LibrarySources::AddOutcome LibrarySources::add(const Glib::ustring& folder)
{
    const Glib::ustring n = normalize(folder);
    if (n.empty()) {
        return AddOutcome{AddResult::AlreadyCovered, Glib::ustring(), 0};
    }
    for (const Glib::ustring& f : folders_) {
        if (isInside(n, f)) {
            return AddOutcome{AddResult::AlreadyCovered, f, 0};
        }
    }
    int replaced = 0;
    for (auto it = folders_.begin(); it != folders_.end();) {
        if (isInside(*it, n)) {
            it = folders_.erase(it);
            ++replaced;
        } else {
            ++it;
        }
    }
    folders_.push_back(n);
    return AddOutcome{replaced > 0 ? AddResult::ReplacedNested : AddResult::Added, n, replaced};
}

bool LibrarySources::remove(const Glib::ustring& folder)
{
    for (auto it = folders_.begin(); it != folders_.end(); ++it) {
        if (sameFolder(*it, folder)) {
            folders_.erase(it);
            return true;
        }
    }
    return false;
}

const std::vector<Glib::ustring>& LibrarySources::folders() const
{
    return folders_;
}

Glib::ustring LibrarySources::coveringFolder(const Glib::ustring& path) const
{
    for (const Glib::ustring& f : folders_) {
        if (isInside(path, f)) {
            return f;
        }
    }
    return Glib::ustring();
}

std::vector<Glib::ustring> LibrarySources::toList() const
{
    return folders_;
}

void LibrarySources::fromList(const std::vector<Glib::ustring>& list)
{
    folders_.clear();
    for (const Glib::ustring& item : list) {
        const Glib::ustring n = normalize(item);
        if (n.empty()) {
            continue;
        }
        bool duplicate = false;
        for (const Glib::ustring& f : folders_) {
            if (sameFolder(f, n)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            folders_.push_back(n);
        }
    }
}

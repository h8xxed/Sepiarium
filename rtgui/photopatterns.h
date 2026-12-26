// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cctype>
#include <functional>
#include <set>
#include <string>
#include <vector>

// «Add photos → Choose photos…»: the file filter of the system dialog and what becomes of the chosen files.
namespace photopatterns
{

// "*.ext" for each retained extension, lowercase, without repeats (the Windows dialog ignores case).
inline std::vector<std::string> patterns(const std::vector<std::string>& extensions)
{
    std::vector<std::string> result;
    std::set<std::string> seen;
    for (std::string ext : extensions) {
        if (!ext.empty() && ext[0] == '.') {
            ext.erase(0, 1);
        }
        if (ext.empty()) {
            continue;
        }
        for (char& c : ext) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (seen.insert(ext).second) {
            result.push_back("*." + ext);
        }
    }
    return result;
}

// The chosen files as the import window takes them: photos are added, the rest is only reported.
inline void split(const std::vector<std::string>& chosen, const std::function<bool(const std::string&)>& isPhoto,
                  std::vector<std::string>& photos, std::vector<std::string>& others)
{
    photos.clear();
    others.clear();
    for (const std::string& path : chosen) {
        (isPhoto(path) ? photos : others).push_back(path);
    }
}

}

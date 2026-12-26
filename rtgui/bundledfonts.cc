// SPDX-License-Identifier: GPL-3.0-or-later
#include "bundledfonts.h"

#include <algorithm>
#include <vector>

#include <glibmm/fileutils.h>
#include <glibmm/miscutils.h>
#include <glibmm/ustring.h>
#include <pango/pangocairo.h>

namespace
{

bool isFontFile(const std::string& name)
{
    const Glib::ustring lower = Glib::ustring(name).lowercase();
    const Glib::ustring::size_type length = lower.length();
    return length > 4 && (lower.substr(length - 4) == ".ttf" || lower.substr(length - 4) == ".otf");
}

}

int loadBundledFonts(const std::string& directory, std::string& error)
{
    std::vector<std::string> files;
    try {
        Glib::Dir dir(directory);
        for (Glib::DirIterator it = dir.begin(); it != dir.end(); ++it) {
            if (isFontFile(*it)) {
                files.push_back(*it);
            }
        }
    } catch (const Glib::FileError& e) {
        if (error.empty()) {
            error = "cannot open " + directory + ": " + e.what().raw();
        }
        return 0;
    }
    std::sort(files.begin(), files.end());

#if PANGO_VERSION_CHECK(1, 56, 0)
    PangoFontMap* fontMap = pango_cairo_font_map_get_default();
    int loaded = 0;
    for (const std::string& name : files) {
        const std::string path = Glib::build_filename(directory, name);
        GError* err = nullptr;
        if (pango_font_map_add_font_file(fontMap, path.c_str(), &err)) {
            ++loaded;
        } else if (error.empty()) {
            error = path + ": " + (err ? err->message : "not loaded");
        }
        if (err) {
            g_error_free(err);
        }
    }
    return loaded;
#else
    if (error.empty() && !files.empty()) {
        error = "Pango " PANGO_VERSION_STRING " cannot load font files (1.56 or newer is needed)";
    }
    return 0;
#endif
}

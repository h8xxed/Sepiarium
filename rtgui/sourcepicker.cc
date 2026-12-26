// SPDX-License-Identifier: GPL-3.0-or-later
#include "sourcepicker.h"

#include <string>
#include <vector>

#include "multilangmgr.h"
#include "options.h"
#include "photopatterns.h"

#include "rtengine/rtapp.h"

namespace sourcepicker
{

void fillMenu(Gtk::Menu& menu, const std::function<void()>& photos, const std::function<void()>& folder)
{
    auto* const photosItem = Gtk::manage(new Gtk::MenuItem(M("LIBRARY_ADD_MENU_PHOTOS")));
    photosItem->signal_activate().connect(photos);
    menu.append(*photosItem);
    auto* const folderItem = Gtk::manage(new Gtk::MenuItem(M("LIBRARY_ADD_MENU_FOLDER")));
    folderItem->signal_activate().connect(folder);
    menu.append(*folderItem);
    menu.show_all();
}

void popupMenu(Gtk::Menu& menu, Gtk::Widget& at)
{
    menu.popup_at_widget(&at, Gdk::GRAVITY_SOUTH_WEST, Gdk::GRAVITY_NORTH_WEST, nullptr);
}

bool choosePhotos(Gtk::Window& parent, const Glib::ustring& startFolder, ImportDialog::Request& request)
{
    const Glib::RefPtr<Gtk::FileChooserNative> chooser = Gtk::FileChooserNative::create(
        M("LIBRARY_ADD_PHOTOS"), parent, Gtk::FILE_CHOOSER_ACTION_OPEN);
    chooser->set_select_multiple(true);

    const Options& options = App::get().options();
    std::vector<std::string> extensions;
    for (const Glib::ustring& ext : options.parsedExtensions) {
        extensions.push_back(ext.raw());
    }
    const Glib::RefPtr<Gtk::FileFilter> filter = Gtk::FileFilter::create();
    filter->set_name(M("LIBRARY_ADD_FILTER_PHOTOS"));
    for (const std::string& pattern : photopatterns::patterns(extensions)) {
        filter->add_pattern(pattern);
    }
    chooser->add_filter(filter);
    if (!startFolder.empty() && Glib::file_test(startFolder, Glib::FILE_TEST_IS_DIR)) {
        chooser->set_current_folder(startFolder);
    }

    if (chooser->run() != Gtk::RESPONSE_ACCEPT) {
        return false;
    }

    std::vector<std::string> chosen;
    for (const std::string& name : chooser->get_filenames()) {
        chosen.push_back(Glib::filename_to_utf8(name).raw());
    }
    std::vector<std::string> photos;
    std::vector<std::string> others;
    photopatterns::split(chosen, [&options](const std::string& path) {
        return options.has_retained_extention(path);
    }, photos, others);

    request = ImportDialog::Request();
    request.files.assign(photos.begin(), photos.end());
    request.otherFiles.assign(others.begin(), others.end());
    return true;
}

Glib::ustring chooseFolder(Gtk::Window& parent, const Glib::ustring& startFolder)
{
    const Glib::RefPtr<Gtk::FileChooserNative> chooser = Gtk::FileChooserNative::create(
        M("LIBRARY_ADD_PHOTOS"), parent, Gtk::FILE_CHOOSER_ACTION_SELECT_FOLDER);
    if (!startFolder.empty() && Glib::file_test(startFolder, Glib::FILE_TEST_IS_DIR)) {
        chooser->set_current_folder(startFolder);
    }
    if (chooser->run() != Gtk::RESPONSE_ACCEPT) {
        return Glib::ustring();
    }
    return Glib::filename_to_utf8(chooser->get_filename());
}

}

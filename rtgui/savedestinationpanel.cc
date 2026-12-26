// SPDX-License-Identifier: GPL-3.0-or-later
#include "savedestinationpanel.h"

#include "guiutils.h"
#include "multilangmgr.h"
#include "options.h"

SaveDestinationPanel::SaveDestinationPanel() :
    Gtk::Box(Gtk::ORIENTATION_VERTICAL),
    useTemplate(Gtk::manage(new Gtk::RadioButton(M("QUEUE_LOCATION_TEMPLATE") + ":"))),
    templateEntry(Gtk::manage(new Gtk::Entry())),
    templateHelp(Gtk::manage(new Gtk::ToggleButton("?"))),
    useFolder(Gtk::manage(new Gtk::RadioButton(M("QUEUE_LOCATION_FOLDER") + ":"))),
    folderChooser(Gtk::manage(new MyFileChooserButton(M("QUEUE_LOCATION_FOLDER"), Gtk::FILE_CHOOSER_ACTION_SELECT_FOLDER)))
{
    pack_start(*useTemplate, Gtk::PACK_SHRINK, 4);

    auto* templateRow = Gtk::manage(new Gtk::Box());
    templateEntry->set_width_chars(16);
    templateRow->pack_start(*templateEntry);
    templateHelp->set_tooltip_markup(M("QUEUE_LOCATION_TEMPLATE_HELP_BUTTON_TOOLTIP"));
    templateRow->pack_start(*templateHelp, Gtk::PACK_SHRINK, 0);
    pack_start(*templateRow, Gtk::PACK_SHRINK, 0);
    templateEntry->set_tooltip_markup(M("QUEUE_LOCATION_TEMPLATE_TOOLTIP"));
    useTemplate->set_tooltip_markup(M("QUEUE_LOCATION_TEMPLATE_TOOLTIP"));

    pack_start(*useFolder, Gtk::PACK_SHRINK, 4);
    auto* folderRow = Gtk::manage(new Gtk::Box());
    folderRow->pack_start(*folderChooser);
    pack_start(*folderRow, Gtk::PACK_SHRINK, 4);

    Gtk::RadioButton::Group group = useTemplate->get_group();
    useFolder->set_group(group);

    loadFromOptions();

    templateEntry->signal_changed().connect(sigc::mem_fun(*this, &SaveDestinationPanel::onChanged));
    useTemplate->signal_toggled().connect(sigc::mem_fun(*this, &SaveDestinationPanel::onChanged));
    useFolder->signal_toggled().connect(sigc::mem_fun(*this, &SaveDestinationPanel::onChanged));
    folderChooser->signal_selection_changed().connect(sigc::mem_fun(*this, &SaveDestinationPanel::onFolderPicked));
}

void SaveDestinationPanel::loadFromOptions()
{
    const auto& options = App::get().options();
    loading = true;
    templateEntry->set_text(options.savePathTemplate);
    useTemplate->set_active(options.saveUsePathTemplate);
    useFolder->set_active(!options.saveUsePathTemplate);
    folder = options.savePathFolder;
    folderPicked = false;
    folderChooser->set_current_folder(Glib::file_test(folder, Glib::FILE_TEST_IS_DIR) ? folder : Glib::ustring(Glib::get_home_dir()));
    loading = false;
}

void SaveDestinationPanel::storeToOptions() const
{
    auto& options = App::get().mut_options();
    options.savePathTemplate = templateEntry->get_text();
    options.saveUsePathTemplate = useTemplate->get_active();
    if (folderPicked) {
        options.savePathFolder = folder;
        folderPicked = false;
    }
}

sigc::signal<void> SaveDestinationPanel::signalChanged()
{
    return changed;
}

Gtk::ToggleButton* SaveDestinationPanel::helpButton()
{
    return templateHelp;
}

void SaveDestinationPanel::onChanged()
{
    if (!loading) {
        changed.emit();
    }
}

void SaveDestinationPanel::onFolderPicked()
{
    if (loading) {
        return;
    }
    folder = folderChooser->get_filename();
    folderPicked = true;
    onChanged();
}

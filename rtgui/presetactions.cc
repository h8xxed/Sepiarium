// SPDX-License-Identifier: GPL-3.0-or-later
#include "presetactions.h"

#include <algorithm>
#include <set>

#include <glib/gstdio.h>

#include "dynamicprofileaccess.h"
#include "profileaccess.h"
#include "multilangmgr.h"
#include "options.h"
#include "paramsedited.h"
#include "presetfiles.h"
#include "presetsections.h"
#include "windows/partialpastedlg.h"

#include "rtengine/procparams.h"

using rtengine::procparams::PartialProfile;
using rtengine::procparams::ProcParams;

namespace
{

const char* const USER_ROOT = "${U}";
const char* const PP3 = ".pp3";

Glib::ustring userRoot()
{
    return App::get().options().getUserProfilePath();
}

Glib::ustring globalRoot()
{
    return App::get().options().getGlobalProfilePath();
}

bool underUser(const Glib::ustring& virtualPath)
{
    return presetfiles::samePath(virtualPath, USER_ROOT) || presetfiles::refersTo(virtualPath, USER_ROOT, true);
}

Glib::ustring withoutExtension(const Glib::ustring& path)
{
    const Glib::ustring folded = path.casefold();
    return folded.size() > 4 && folded.substr(folded.size() - 4) == PP3 ? path.substr(0, path.size() - 4) : path;
}

// The name entry and the folder choice above the section checks of a new preset.
class NameAndFolder
{
public:
    NameAndFolder(PartialPasteDlg& dialog, const std::vector<Glib::ustring>& folders, const Glib::ustring& folder,
                  const Glib::ustring& name)
    {
        auto* grid = Gtk::manage(new Gtk::Grid());
        grid->set_row_spacing(6);
        grid->set_column_spacing(8);
        grid->set_margin_bottom(6);
        auto* nameLabel = Gtk::manage(new Gtk::Label(M("PRESETS_DLG_NAME")));
        nameLabel->set_halign(Gtk::ALIGN_START);
        entry = Gtk::manage(new Gtk::Entry());
        entry->set_text(name);
        entry->set_hexpand(true);
        entry->set_activates_default(true);
        auto* folderLabel = Gtk::manage(new Gtk::Label(M("PRESETS_DLG_FOLDER")));
        folderLabel->set_halign(Gtk::ALIGN_START);
        combo = Gtk::manage(new Gtk::ComboBoxText());
        for (const auto& f : folders) {
            combo->append(f, PresetActions::folderLabel(f));
        }
        if (!combo->set_active_id(folder)) {
            combo->set_active(0);
        }
        grid->attach(*nameLabel, 0, 0, 1, 1);
        grid->attach(*entry, 1, 0, 1, 1);
        grid->attach(*folderLabel, 0, 1, 1, 1);
        grid->attach(*combo, 1, 1, 1, 1);
        dialog.get_content_area()->pack_start(*grid, Gtk::PACK_SHRINK, 2);
        dialog.get_content_area()->reorder_child(*grid, 0);
        grid->show_all();
        entry->grab_focus();
    }

    Glib::ustring name() const
    {
        Glib::ustring text = entry->get_text();
        while (!text.empty() && (text[0] == ' ' || text[0] == '\t')) {
            text.erase(0, 1);
        }
        while (!text.empty() && (text[text.size() - 1] == ' ' || text[text.size() - 1] == '\t')) {
            text.erase(text.size() - 1);
        }
        return text;
    }

    Glib::ustring folder() const
    {
        return combo->get_active_id();
    }

private:
    Gtk::Entry* entry;
    Gtk::ComboBoxText* combo;
};

std::vector<std::string> checkNames(PartialPasteDlg& dialog)
{
    std::vector<std::string> names;
    for (const auto& item : dialog.namedChecks()) {
        names.push_back(item.first);
    }
    return names;
}

}

PresetActions::PresetActions(Gtk::Window* parent, std::function<bool(ProcParams&)> currentParams,
                             std::function<void(const Glib::ustring&)> toast, std::function<void()> reparse) :
    parent(parent),
    currentParams(std::move(currentParams)),
    toast(std::move(toast)),
    reparse(std::move(reparse))
{
}

Glib::ustring PresetActions::folderLabel(const Glib::ustring& folderVirtual)
{
    if (presetfiles::samePath(folderVirtual, USER_ROOT)) {
        return M("PRESETS_ROOT_FOLDER");
    }
    const Glib::ustring root = Glib::ustring(USER_ROOT) + "\\";
    return folderVirtual.size() > root.size() ? folderVirtual.substr(root.size()) : folderVirtual;
}

std::vector<Glib::ustring> PresetActions::userFolders() const
{
    std::vector<Glib::ustring> result{USER_ROOT};
    const Glib::ustring root = userRoot();
    for (const auto& folder : presetfiles::listFolders(root)) {
        result.push_back(presetfiles::virtualPath(folder, root));
    }
    return result;
}

Glib::ustring PresetActions::realFolder(const Glib::ustring& folderVirtual) const
{
    return presetfiles::realPath(folderVirtual, userRoot(), globalRoot());
}

Glib::ustring PresetActions::realOf(const PresetBrowser::Row& row) const
{
    const Glib::ustring path = realFolder(row.virtualPath);
    return row.kind == PresetBrowser::Kind::Preset ? path + PP3 : path;
}

void PresetActions::showError(const Glib::ustring& text)
{
    Gtk::MessageDialog dialog(*parent, text, false, Gtk::MESSAGE_ERROR, Gtk::BUTTONS_OK, true);
    dialog.run();
}

bool PresetActions::confirm(const Glib::ustring& text, const Glib::ustring& secondary, const Glib::ustring& okLabel)
{
    Gtk::MessageDialog dialog(*parent, text, false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
    if (!secondary.empty()) {
        dialog.set_secondary_text(secondary);
    }
    dialog.add_button(M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
    dialog.add_button(okLabel, Gtk::RESPONSE_OK);
    dialog.set_default_response(Gtk::RESPONSE_CANCEL);
    return dialog.run() == Gtk::RESPONSE_OK;
}

bool PresetActions::askName(const Glib::ustring& title, const Glib::ustring& okLabel, Glib::ustring& name)
{
    Gtk::Dialog dialog(title, *parent, true);
    dialog.add_button(M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
    dialog.add_button(okLabel, Gtk::RESPONSE_OK);
    dialog.set_default_response(Gtk::RESPONSE_OK);
    Gtk::Entry entry;
    entry.set_text(name);
    entry.set_activates_default(true);
    entry.set_width_chars(32);
    entry.set_margin_start(12);
    entry.set_margin_end(12);
    entry.set_margin_top(12);
    entry.set_margin_bottom(6);
    dialog.get_content_area()->pack_start(entry, Gtk::PACK_SHRINK);
    entry.show();
    while (dialog.run() == Gtk::RESPONSE_OK) {
        const Glib::ustring text = entry.get_text();
        if (presetfiles::validName(text)) {
            name = text;
            return true;
        }
        showError(M("PRESETS_NAME_INVALID"));
    }
    return false;
}

bool PresetActions::writePreset(PartialPasteDlg& dialog, const ProcParams& params, const Glib::ustring& file)
{
    PartialProfile preset(true);
    dialog.applyPaste(preset.pparams, preset.pedited, &params, nullptr);
    const int result = preset.pparams->save(file, "", true, preset.pedited);
    preset.deleteInstance();
    if (result != 0) {
        showError(Glib::ustring::compose(M("PRESETS_FILE_ERROR"), Glib::path_get_basename(file)));
        return false;
    }
    return true;
}

void PresetActions::create(const Glib::ustring& suggestedFolderVirtual)
{
    ProcParams params;
    if (!currentParams(params)) {
        return;
    }
    auto& options = App::get().mut_options();
    const Glib::ustring folder = underUser(suggestedFolderVirtual) ? suggestedFolderVirtual : Glib::ustring(USER_ROOT);

    PartialPasteDlg dialog(M("PRESETS_DLG_CREATE_TITLE"), parent);
    dialog.updateSpotWidget(&params);
    std::set<std::string> off;
    if (options.presetSectionsSet) {
        for (const auto& name : options.presetSectionsOff) {
            off.insert(name);
        }
    } else {
        off = presetsections::defaultUnchecked();
    }
    dialog.setUnchecked(off);
    if (auto* ok = dialog.get_widget_for_response(Gtk::RESPONSE_OK)) {
        static_cast<Gtk::Button*>(ok)->set_label(M("PRESETS_DLG_CREATE"));
    }
    const Glib::ustring defaultName =
        presetfiles::uniqueName(realFolder(folder), M("PRESETS_DLG_CREATE_TITLE"), PP3);
    NameAndFolder nameAndFolder(dialog, userFolders(), folder, defaultName);

    while (dialog.run() == Gtk::RESPONSE_OK) {
        const Glib::ustring name = nameAndFolder.name();
        if (!presetfiles::validName(name)) {
            showError(M("PRESETS_NAME_INVALID"));
            continue;
        }
        const Glib::ustring dir = realFolder(nameAndFolder.folder());
        const Glib::ustring file = Glib::build_filename(dir, name + PP3);
        if (Glib::file_test(dir + "\\" + name, Glib::FILE_TEST_IS_DIR)) {
            showError(Glib::ustring::compose(M("PRESETS_NAME_TAKEN"), name));
            continue;
        }
        if (Glib::file_test(file, Glib::FILE_TEST_EXISTS)
            && !confirm(Glib::ustring::compose(M("PRESETS_REPLACE_Q"), name), "", M("PRESETS_BTN_REPLACE"))) {
            continue;
        }
        g_mkdir_with_parents(dir.c_str(), 0755);
        dialog.hide();
        if (writePreset(dialog, params, file)) {
            options.presetSectionsOff.clear();
            for (const auto& item : dialog.unchecked()) {
                options.presetSectionsOff.push_back(item);
            }
            options.presetSectionsSet = true;
            reparse();
        }
        return;
    }
}

void PresetActions::update(const PresetBrowser::Row& row)
{
    ProcParams params;
    if (row.kind != PresetBrowser::Kind::Preset || row.readOnly || !currentParams(params)) {
        return;
    }
    const Glib::ustring file = realOf(row);

    PartialPasteDlg dialog(Glib::ustring::compose(M("PRESETS_DLG_UPDATE_TITLE"), row.label), parent);
    dialog.updateSpotWidget(&params);
    Glib::KeyFile pp3;
    try {
        pp3.load_from_file(file);
    } catch (const Glib::Error&) {
    }
    dialog.setUnchecked(presetsections::uncheckedFor(pp3, checkNames(dialog)));
    if (auto* ok = dialog.get_widget_for_response(Gtk::RESPONSE_OK)) {
        static_cast<Gtk::Button*>(ok)->set_label(M("PRESETS_DLG_UPDATE"));
    }
    if (dialog.run() != Gtk::RESPONSE_OK) {
        return;
    }
    dialog.hide();
    if (writePreset(dialog, params, file)) {
        reparse();
    }
}

void PresetActions::rewriteReferences(const Glib::ustring& oldVirtual, const Glib::ustring& newVirtual, bool folder)
{
    // A reference keeps its own separator.
    auto rewrite = [&](const Glib::ustring& reference) {
        Glib::ustring target = newVirtual;
        if (reference.find('/') != Glib::ustring::npos && reference.find('\\') == Glib::ustring::npos) {
            std::string s = target.raw();
            std::replace(s.begin(), s.end(), '\\', '/');
            target = s;
        }
        return presetfiles::rewriteReference(reference, oldVirtual, target, folder);
    };

    auto& options = App::get().mut_options();
    const Glib::ustring raw = rewrite(options.defProfRaw);
    const Glib::ustring img = rewrite(options.defProfImg);
    if (raw != options.defProfRaw || img != options.defProfImg) {
        profileaccess::setDefaultProfiles(options.defProfRaw, options.defProfImg, raw, img);
        try {
            Options::save();
        } catch (const Options::Error&) {
        }
    }

    auto rules = lockedDynamicProfileRules();
    bool changed = false;
    for (auto& rule : rules) {
        const Glib::ustring path = rewrite(rule.profilepath);
        if (path != rule.profilepath) {
            rule.profilepath = path;
            changed = true;
        }
    }
    if (changed) {
        lockedStoreDynamicProfileRules(rules);
    }
}

void PresetActions::rename(const PresetBrowser::Row& row)
{
    if (row.readOnly || (row.kind != PresetBrowser::Kind::Preset && row.kind != PresetBrowser::Kind::Folder)
        || presetfiles::samePath(row.virtualPath, USER_ROOT)) {
        return;
    }
    Glib::ustring name = row.label;
    if (!askName(M("PRESETS_DLG_RENAME_TITLE"), M("PRESETS_DLG_RENAME_TITLE"), name)
        || name == row.label) {
        return;
    }
    Glib::ustring newPath, error;
    if (!presetfiles::rename(realOf(row), name, newPath, error)) {
        const bool taken = presetfiles::nameTaken(Glib::path_get_dirname(realOf(row)), name);
        showError(Glib::ustring::compose(M(taken ? "PRESETS_NAME_TAKEN" : "PRESETS_FILE_ERROR"), name));
        return;
    }
    rewriteReferences(row.virtualPath, withoutExtension(presetfiles::virtualPath(newPath, userRoot())),
                      row.kind == PresetBrowser::Kind::Folder);
    reparse();
}

void PresetActions::moveTo(const PresetBrowser::Row& row, const Glib::ustring& folderVirtual)
{
    if (row.readOnly || !underUser(folderVirtual)) {
        return;
    }
    const Glib::ustring source = realOf(row);
    if (presetfiles::nameTaken(realFolder(folderVirtual), Glib::path_get_basename(source))) {
        showError(Glib::ustring::compose(M("PRESETS_NAME_TAKEN"), row.label));
        return;
    }
    Glib::ustring newPath, error;
    if (!presetfiles::move(source, realFolder(folderVirtual), newPath, error)) {
        showError(Glib::ustring::compose(M("PRESETS_FILE_ERROR"), error));
        return;
    }
    rewriteReferences(row.virtualPath, withoutExtension(presetfiles::virtualPath(newPath, userRoot())),
                      row.kind == PresetBrowser::Kind::Folder);
    reparse();
}

void PresetActions::newFolder(const Glib::ustring& parentVirtual)
{
    const Glib::ustring parentFolder = underUser(parentVirtual) ? parentVirtual : Glib::ustring(USER_ROOT);
    const Glib::ustring parentReal = realFolder(parentFolder);
    g_mkdir_with_parents(parentReal.c_str(), 0755);
    Glib::ustring name = presetfiles::uniqueName(parentReal, M("PRESETS_MENU_NEWFOLDER"), "");
    while (askName(M("PRESETS_MENU_NEWFOLDER"), M("PRESETS_DLG_CREATE"), name)) {
        Glib::ustring newPath, error;
        if (presetfiles::makeFolder(parentReal, name, newPath, error)) {
            reparse();
            return;
        }
        showError(Glib::ustring::compose(M("PRESETS_NAME_TAKEN"), name));
    }
}

void PresetActions::remove(const PresetBrowser::Row& row)
{
    if (row.readOnly || (row.kind != PresetBrowser::Kind::Preset && row.kind != PresetBrowser::Kind::Folder)
        || presetfiles::samePath(row.virtualPath, USER_ROOT)) {
        return;
    }
    const Glib::ustring path = realOf(row);
    const Glib::ustring question = row.kind == PresetBrowser::Kind::Folder
                                   ? Glib::ustring::compose(M("PRESETS_DELETE_FOLDER_Q"), row.label, presetfiles::countPresets(path))
                                   : Glib::ustring::compose(M("PRESETS_DELETE_Q"), row.label);

    Glib::ustring details;
    auto addLine = [&details](const Glib::ustring& line) {
        details += (details.empty() ? "" : "\n") + line;
    };
    const auto& options = App::get().options();
    const bool folder = row.kind == PresetBrowser::Kind::Folder;
    if (presetfiles::refersTo(options.defProfRaw, row.virtualPath, folder)) {
        addLine(M("PRESETS_DELETE_DEFRAW"));
    }
    if (presetfiles::refersTo(options.defProfImg, row.virtualPath, folder)) {
        addLine(M("PRESETS_DELETE_DEFIMG"));
    }
    Glib::ustring ruleNumbers;
    const auto rules = lockedDynamicProfileRules();
    for (size_t i = 0; i < rules.size(); ++i) {
        if (presetfiles::refersTo(rules[i].profilepath, row.virtualPath, folder)) {
            ruleNumbers += (ruleNumbers.empty() ? "" : ", ") + Glib::ustring::format(i + 1);
        }
    }
    if (!ruleNumbers.empty()) {
        addLine(Glib::ustring::compose(M("PRESETS_DELETE_RULES"), ruleNumbers));
    }

    if (!confirm(question, details, M("PRESETS_BTN_DELETE"))) {
        return;
    }
    Glib::ustring error;
    if (!presetfiles::remove(path, presetfiles::trashRemover(), error)) {
        showError(Glib::ustring::compose(M("PRESETS_FILE_ERROR"), error));
        return;
    }
    reparse();
}

void PresetActions::importFiles(const std::vector<Glib::ustring>& paths, const Glib::ustring& folderVirtual)
{
    if (paths.empty()) {
        return;
    }
    const Glib::ustring dest = realFolder(underUser(folderVirtual) ? folderVirtual : Glib::ustring(USER_ROOT));
    g_mkdir_with_parents(dest.c_str(), 0755);
    const presetfiles::ImportResult result = presetfiles::importFiles(paths, dest);
    toast(result.skipped == 0 ? Glib::ustring::compose(M("PRESETS_TOAST_IMPORTED"), result.added)
                              : Glib::ustring::compose(M("PRESETS_TOAST_IMPORTED_SKIPPED"), result.added, result.skipped));
    if (result.added > 0) {
        reparse();
    }
}

void PresetActions::importChosen(const Glib::ustring& folderVirtual)
{
    const int CHOOSE_FOLDER = 1;
    std::vector<std::string> chosen;
    {
        Gtk::FileChooserDialog dialog(*parent, M("PRESETS_IMPORT_TITLE"), Gtk::FILE_CHOOSER_ACTION_OPEN);
        dialog.set_select_multiple(true);
        auto filter = Gtk::FileFilter::create();
        filter->set_name(M("FILECHOOSER_FILTER_PP"));
        filter->add_pattern("*.pp3");
        filter->add_pattern("*.PP3");
        dialog.add_filter(filter);
        dialog.add_button(M("PRESETS_IMPORT_FOLDER"), CHOOSE_FOLDER);
        dialog.add_button(M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
        dialog.add_button(M("GENERAL_OK"), Gtk::RESPONSE_OK);
        const int response = dialog.run();
        if (response == Gtk::RESPONSE_OK) {
            chosen = dialog.get_filenames();
        } else if (response != CHOOSE_FOLDER) {
            return;
        }
    }
    if (chosen.empty()) {
        Gtk::FileChooserDialog dialog(*parent, M("PRESETS_IMPORT_TITLE"), Gtk::FILE_CHOOSER_ACTION_SELECT_FOLDER);
        dialog.add_button(M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
        dialog.add_button(M("GENERAL_OK"), Gtk::RESPONSE_OK);
        if (dialog.run() != Gtk::RESPONSE_OK) {
            return;
        }
        chosen.push_back(dialog.get_filename());
    }
    importFiles(std::vector<Glib::ustring>(chosen.begin(), chosen.end()), folderVirtual);
}

void PresetActions::exportRow(const PresetBrowser::Row& row)
{
    Gtk::FileChooserDialog dialog(*parent, M("PRESETS_EXPORT_TITLE"), Gtk::FILE_CHOOSER_ACTION_SELECT_FOLDER);
    dialog.add_button(M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
    dialog.add_button(M("GENERAL_OK"), Gtk::RESPONSE_OK);
    if (dialog.run() != Gtk::RESPONSE_OK) {
        return;
    }
    const std::string destination = dialog.get_filename();
    dialog.hide();
    Glib::ustring error;
    if (!presetfiles::copyTree(realOf(row), destination, error)) {
        showError(Glib::ustring::compose(M("PRESETS_FILE_ERROR"), error));
    }
}

void PresetActions::copyToMine(const PresetBrowser::Row& row)
{
    const Glib::ustring root = userRoot();
    g_mkdir_with_parents(root.c_str(), 0755);
    Glib::ustring error;
    if (!presetfiles::copyTree(realOf(row), root, error)) {
        showError(Glib::ustring::compose(M("PRESETS_FILE_ERROR"), error));
        return;
    }
    reparse();
}

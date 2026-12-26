// SPDX-License-Identifier: GPL-3.0-or-later
#include "exportdlg.h"

#include "aidenoise.h"
#include "multilangmgr.h"
#include "options.h"
#include "savedestinationpanel.h"
#include "saveformatpanel.h"

ExportDialog::ExportDialog(Gtk::Window& parent, int count) :
    Gtk::Dialog(Glib::ustring::compose(M("EXPORTDLG_TITLE"), count), parent, true),
    destination(Gtk::manage(new SaveDestinationPanel())),
    format(Gtk::manage(new SaveFormatPanel()))
{
    const auto& options = App::get().options();
    set_name("ExportDialog");
    set_default_size(420, -1);

    auto* destinationFrame = Gtk::manage(new Gtk::Frame(M("EXPORTDLG_DESTINATION")));
    destinationFrame->set_label_align(0.0, 0.5);
    destinationFrame->add(*destination);

    auto* formatFrame = Gtk::manage(new Gtk::Frame(M("EXPORTDLG_FORMAT")));
    formatFrame->set_label_align(0.0, 0.5);
    formatFrame->add(*format);

    auto* settings = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 10));
    settings->set_margin_start(6);
    settings->set_margin_end(6);
    settings->set_margin_top(3);
    settings->pack_start(*destinationFrame, Gtk::PACK_SHRINK);
    settings->pack_start(*formatFrame, Gtk::PACK_SHRINK);

    if (aidenoise::available(App::get().argv0())) {
        ai = Gtk::manage(new Gtk::CheckButton(M("SAVEDLG_AI_DENOISE")));
        ai->set_tooltip_text(M("SAVEDLG_AI_DENOISE_TOOLTIP"));
        ai->set_active(options.exportAiDenoise);
        settings->pack_start(*ai, Gtk::PACK_SHRINK);
    }

    get_content_area()->pack_start(*settings);

    add_button(M("GENERAL_CANCEL"), Gtk::RESPONSE_CANCEL);
    Gtk::Button* exportButton = add_button(M("EXPORTDLG_EXPORT"), Gtk::RESPONSE_OK);
    set_default_response(Gtk::RESPONSE_OK);

    show_all_children();
    // The template help is a long text that lives beside the queue; the entry's tooltip covers it here.
    destination->helpButton()->hide();
    // After show_all_children: init hides the options the chosen format does not use.
    format->init(options.saveFormatBatch);
    // Enter exports, and the template text is not selected for overtyping.
    exportButton->grab_focus();
}

void ExportDialog::store()
{
    destination->storeToOptions();
    auto& options = App::get().mut_options();
    options.saveFormatBatch = format->getFormat();
    if (ai) {
        options.exportAiDenoise = ai->get_active();
    }
}

bool ExportDialog::aiDenoise() const
{
    return ai && ai->get_active();
}

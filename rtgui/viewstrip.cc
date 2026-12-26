// SPDX-License-Identifier: GPL-3.0-or-later
#include "viewstrip.h"

#include "guiutils.h"
#include "motion.h"
#include "multilangmgr.h"
#include "rtimage.h"

namespace
{

constexpr int REVEAL_MS = 200;

// The theme sets "* { font-size }" from the window, which beats a theme rule for the captions,
// so their size is set here, one priority above the application's.
void setCaptionFont(Gtk::Label& label)
{
    static Glib::RefPtr<Gtk::CssProvider> provider;
    if (!provider) {
        provider = Gtk::CssProvider::create();
        provider->load_from_data("label { font-size: 10px; }");
    }
    label.get_style_context()->add_provider(provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

}

ViewStrip::ViewStrip(const std::map<viewstriplayout::Control, Gtk::Widget*>& widgets, bool hasCatalog) :
    Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0),
    revealer(Gtk::manage(new Gtk::Revealer())),
    scroll(Gtk::manage(new MyScrolledToolbar())),
    tongue(Gtk::manage(new Gtk::Button())),
    tongueIcon(Gtk::manage(new RTImage("arrow-down-small", Gtk::ICON_SIZE_BUTTON)))
{
    set_name("ViewStripBox");
    set_halign(Gtk::ALIGN_CENTER);
    set_valign(Gtk::ALIGN_START);

    auto* groups = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
    groups->set_name("ViewStripGroups");
    bool first = true;

    for (const auto& group : viewstriplayout::groups(hasCatalog)) {
        auto* row = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 2));
        for (auto control : group.controls) {
            const auto it = widgets.find(control);
            if (it != widgets.end() && it->second) {
                row->pack_start(*it->second, Gtk::PACK_SHRINK);
            }
        }
        if (row->get_children().empty()) {
            delete row;
            continue;
        }

        if (!first) {
            groups->pack_start(*Gtk::manage(new Gtk::Separator(Gtk::ORIENTATION_VERTICAL)), Gtk::PACK_SHRINK, 4);
        }
        first = false;

        auto* column = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 0));
        auto* caption = Gtk::manage(new Gtk::Label(M(group.titleKey)));
        caption->get_style_context()->add_class("view-strip-group-title");
        caption->set_halign(Gtk::ALIGN_START);
        setCaptionFont(*caption);
        column->pack_start(*caption, Gtk::PACK_SHRINK);
        column->pack_start(*row, Gtk::PACK_SHRINK);
        groups->pack_start(*column, Gtk::PACK_SHRINK);
    }

    // Too narrow a stage scrolls the strip sideways (wheel) instead of cutting it off.
    scroll->set_name("ViewStrip");
    scroll->set_propagate_natural_width(true);
    scroll->add(*groups);

    revealer->set_transition_type(Gtk::REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    revealer->set_transition_duration(motion::animationsEnabled() ? REVEAL_MS : 0);
    revealer->add(*scroll);

    tongue->set_name("ViewStripTongue");
    tongue->set_relief(Gtk::RELIEF_NONE);
    tongue->set_can_focus(false);
    tongue->set_halign(Gtk::ALIGN_CENTER);
    tongue->set_size_request(28, 12);
    tongue->set_tooltip_markup(M("EDITOR_VIEWSTRIP_TOOLTIP"));
    tongue->add(*tongueIcon);
    tongue->signal_clicked().connect(sigc::mem_fun(*this, &ViewStrip::toggle));

    pack_start(*revealer, Gtk::PACK_SHRINK);
    pack_start(*tongue, Gtk::PACK_SHRINK);
    show_all();
}

void ViewStrip::setOpen(bool open)
{
    if (open == revealer->get_reveal_child()) {
        return;
    }
    revealer->set_transition_duration(motion::animationsEnabled() ? REVEAL_MS : 0);
    revealer->set_reveal_child(open);
    updateTongue();
    openChanged.emit(open);
}

bool ViewStrip::isOpen() const
{
    return revealer->get_reveal_child();
}

int ViewStrip::openHeight() const
{
    int minimum = 0;
    int natural = 0;
    scroll->get_preferred_height(minimum, natural);
    return natural;
}

void ViewStrip::toggle()
{
    setOpen(!isOpen());
}

sigc::signal<void, bool> ViewStrip::signalOpenChanged()
{
    return openChanged;
}

void ViewStrip::updateTongue()
{
    tongueIcon->set_from_icon_name(isOpen() ? "arrow-up-small" : "arrow-down-small");
}

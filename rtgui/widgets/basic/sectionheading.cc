// SPDX-License-Identifier: GPL-3.0-or-later
#include "sectionheading.h"

#include "rtimage.h"
#include "rtscalable.h"

namespace
{

// "HistoryHeader" + "Fold" -> "HistoryFold".
Glib::ustring renamed(const Glib::ustring& widgetName, const char* suffix)
{
    const Glib::ustring header = "Header";
    const Glib::ustring::size_type n = widgetName.size();
    const bool ends = n >= header.size() && widgetName.substr(n - header.size()) == header;
    return (ends ? widgetName.substr(0, n - header.size()) : widgetName) + suffix;
}

} // namespace

SectionHeading::SectionHeading(const Glib::ustring& widgetName, const Glib::ustring& iconName,
                               const Glib::ustring& title, bool foldable, const Glib::ustring& foldTooltip) :
    Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, RTScalable::scalePixelSize(2)),
    arrow(nullptr),
    foldable(foldable),
    folded(false)
{
    set_name(widgetName);

    auto* icon = Gtk::manage(new RTImage(iconName, Gtk::ICON_SIZE_SMALL_TOOLBAR));
    icon->get_style_context()->add_class("SectionIcon");
    icon->set_valign(Gtk::ALIGN_CENTER);

    auto* label = Gtk::manage(new Gtk::Label(title));
    label->set_halign(Gtk::ALIGN_START);
    label->get_style_context()->add_class(renamed(widgetName, "Title"));

    if (!foldable) {
        label->set_hexpand(true);
        pack_start(*icon, Gtk::PACK_SHRINK);
        pack_start(*label, Gtk::PACK_EXPAND_WIDGET);
        return;
    }

    // Icon, title and arrow in one button; the arrow follows the title, the button takes the
    // width up to the section's own buttons.
    arrowName = "expander-open-small";
    arrow = Gtk::manage(new RTImage(arrowName));
    arrow->set_valign(Gtk::ALIGN_CENTER);
    auto* inner = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0));
    inner->set_halign(Gtk::ALIGN_START);
    inner->pack_start(*icon, Gtk::PACK_SHRINK);
    inner->pack_start(*label, Gtk::PACK_SHRINK);
    inner->pack_start(*arrow, Gtk::PACK_SHRINK);

    auto* fold = Gtk::manage(new Gtk::Button());
    fold->set_name(renamed(widgetName, "Fold"));
    fold->set_relief(Gtk::RELIEF_NONE);
    fold->set_tooltip_text(foldTooltip);
    fold->add(*inner);
    fold->signal_clicked().connect([this]() {
        setFolded(!folded);
        foldedSignal.emit(folded);
    });
    pack_start(*fold, Gtk::PACK_EXPAND_WIDGET);
}

void SectionHeading::packButton(Gtk::Widget& button)
{
    pack_start(button, Gtk::PACK_SHRINK);
}

bool SectionHeading::isFoldable() const
{
    return foldable;
}

bool SectionHeading::isFolded() const
{
    return folded;
}

void SectionHeading::setFolded(bool fold)
{
    if (!foldable) {
        return;
    }

    folded = fold;
    arrowName = fold ? "expander-closed-small" : "expander-open-small";
    arrow->set_from_icon_name(arrowName);
}

sigc::signal<void, bool>& SectionHeading::signalFolded()
{
    return foldedSignal;
}

Glib::ustring SectionHeading::arrowIconName() const
{
    return arrowName;
}

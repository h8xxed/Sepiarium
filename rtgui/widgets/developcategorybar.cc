// SPDX-License-Identifier: GPL-3.0-or-later
#include "developcategorybar.h"

#include <algorithm>
#include <iostream>

#include "../rtimage.h"
#include "../toolcolors.h"

namespace
{

// Caption font sizes relative to the button's font: the normal step and the smaller one.
constexpr double CAPTION_SCALE = 0.833333;
constexpr double SMALL_CAPTION_SCALE = 0.75;

}

// The tiles have no borders, so the buttons touch; the space between the icons comes from their equal widths.
DevelopCategoryBar::DevelopCategoryBar() :
    Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 0)
{
    set_name("DevelopCategoryBar");
    // A homogeneous box shares the width among the visible categories only.
    set_homogeneous(true);
    set_hexpand(true);
    // Captions depend on the width the bar gets; the change waits for idle so it never happens inside an allocation.
    signal_size_allocate().connect([this](Gtk::Allocation& allocation) {
        const CaptionSize wanted = captionSizeFor(allocation.get_width());
        if (wanted != captionSize) {
            Glib::signal_idle().connect_once(sigc::bind(sigc::mem_fun(*this, &DevelopCategoryBar::setCaptionSize), wanted));
        }
    });
    installCaptionStyle();
}

void DevelopCategoryBar::addCategory(Gtk::Widget* key, const Glib::ustring& iconName, const Glib::ustring& label, const Glib::ustring& tooltip)
{
    auto* const button = Gtk::manage(new Gtk::ToggleButton());
    button->set_name("DevelopCategory");
    button->set_relief(Gtk::RELIEF_NONE);
    button->set_tooltip_text(tooltip);
    button->get_accessible()->set_name(label);
    button->set_can_focus(true);

    auto* const content = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 2));
    auto* const tile = Gtk::manage(new Gtk::Box());
    tile->set_name("DevelopCategoryIcon");
    tile->get_style_context()->add_class(Glib::ustring("tint-") + toolcolors::tileTint(iconName));
    tile->set_halign(Gtk::ALIGN_CENTER);
    auto* const image = Gtk::manage(new RTImage(iconName, Gtk::ICON_SIZE_LARGE_TOOLBAR));
    tile->pack_start(*image, Gtk::PACK_EXPAND_WIDGET);

    auto* const overlay = Gtk::manage(new Gtk::Overlay());
    overlay->set_halign(Gtk::ALIGN_CENTER);
    overlay->add(*tile);
    auto* const dot = Gtk::manage(new Gtk::Box());
    dot->set_name("DevelopCategoryDot");
    dot->set_halign(Gtk::ALIGN_END);
    dot->set_valign(Gtk::ALIGN_START);
    dot->set_no_show_all(true);
    overlay->add_overlay(*dot);
    overlay->set_overlay_pass_through(*dot, true);

    auto* const caption = Gtk::manage(new Gtk::Label(label));
    caption->set_name("DevelopCategoryLabel");
    caption->set_ellipsize(Pango::ELLIPSIZE_END);
    caption->set_no_show_all(true);
    caption->set_visible(captionSize != CaptionSize::Hidden);

    content->pack_start(*overlay, Gtk::PACK_SHRINK);
    content->pack_start(*caption, Gtk::PACK_SHRINK);
    button->add(*content);
    content->show_all();
    caption->set_visible(captionSize != CaptionSize::Hidden);

    button->signal_clicked().connect(sigc::bind(sigc::mem_fun(*this, &DevelopCategoryBar::onClicked), key));
    categories.push_back({key, button, content, overlay, caption, dot});
    pack_start(*button, Gtk::PACK_EXPAND_WIDGET);
    button->show();
}

DevelopCategoryBar::Category* DevelopCategoryBar::find(Gtk::Widget* key)
{
    for (auto& category : categories) {
        if (category.key == key) {
            return &category;
        }
    }
    return nullptr;
}

void DevelopCategoryBar::setCategoryVisible(Gtk::Widget* key, bool visible)
{
    Category* const category = find(key);
    if (!category) {
        return;
    }
    category->button->set_no_show_all(true);
    category->button->set_visible(visible);
}

void DevelopCategoryBar::setSelected(Gtk::Widget* key)
{
    selected = key;
    updating = true;
    for (auto& category : categories) {
        category.button->set_active(category.key == key);
    }
    updating = false;
}

Gtk::Widget* DevelopCategoryBar::getSelected() const
{
    return selected;
}

void DevelopCategoryBar::setHasActive(Gtk::Widget* key, bool active)
{
    if (Category* const category = find(key)) {
        category->dot->set_visible(active);
    }
}

void DevelopCategoryBar::setCaptionSize(CaptionSize size)
{
    if (captionSize == size) {
        return;
    }
    captionSize = size;
    for (auto& category : categories) {
        category.label->set_visible(captionSize != CaptionSize::Hidden);
    }
    const Glib::RefPtr<Gtk::StyleContext> style = get_style_context();
    if (captionSize == CaptionSize::Small) {
        style->add_class("small-captions");
    } else {
        style->remove_class("small-captions");
    }
    if (captionSize == CaptionSize::Hidden) {
        style->add_class("compact");
    } else {
        style->remove_class("compact");
    }
}

DevelopCategoryBar::CaptionSize DevelopCategoryBar::captionSizeFor(int available) const
{
    // The buttons share the width equally, so every button needs the room of the widest caption.
    int visible = 0;
    int widestNormal = 0;
    int widestSmall = 0;
    for (const auto& category : categories) {
        if (!category.button->get_visible()) {
            continue;
        }
        ++visible;
        int minimum;
        int buttonWidth;
        category.button->get_preferred_width(minimum, buttonWidth);
        int contentWidth;
        category.content->get_preferred_width(minimum, contentWidth);
        int iconWidth;
        category.icon->get_preferred_width(minimum, iconWidth);
        // GTK reports a hidden caption as 0 px wide, and the label's own font follows the current step,
        // so the text is measured on its own layout at both sizes, relative to the button's font.
        const Pango::FontDescription buttonFont = category.button->get_pango_context()->get_font_description();
        const int padding = buttonWidth - contentWidth;
        for (const double scale : {CAPTION_SCALE, SMALL_CAPTION_SCALE}) {
            Pango::FontDescription font = category.label->get_pango_context()->get_font_description();
            const int size = static_cast<int>(buttonFont.get_size() * scale + 0.5);
            if (buttonFont.get_size_is_absolute()) {
                font.set_absolute_size(size);
            } else {
                font.set_size(size);
            }
            const Glib::RefPtr<Pango::Layout> caption = category.label->create_pango_layout(category.label->get_text());
            caption->set_font_description(font);
            int captionWidth;
            int captionHeight;
            caption->get_pixel_size(captionWidth, captionHeight);
            int& widest = scale == CAPTION_SCALE ? widestNormal : widestSmall;
            widest = std::max(widest, padding + std::max(iconWidth, captionWidth));
        }
    }
    return chooseCaptionSize(visible, widestNormal, widestSmall, get_spacing(), available);
}

void DevelopCategoryBar::installCaptionStyle()
{
    static bool installed = false;
    const Glib::RefPtr<Gdk::Screen> screen = Gdk::Screen::get_default();
    if (installed || !screen) {
        return;
    }
    installed = true;

    // The sizes are CAPTION_SCALE and SMALL_CAPTION_SCALE (written out: CSS needs a dot whatever the locale).
    const Glib::RefPtr<Gtk::CssProvider> provider = Gtk::CssProvider::create();
    try {
        provider->load_from_data(
            "#DevelopCategoryLabel { font-size: 0.833333em; margin: 0; padding: 0; }\n"
            "#DevelopCategoryBar.small-captions #DevelopCategoryLabel { font-size: 0.75em; }\n");
    } catch (const Glib::Error& error) {
        std::cerr << "Category bar CSS: " << error.what() << std::endl;
        return;
    }
    Gtk::StyleContext::add_provider_for_screen(screen, provider, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
}

sigc::signal<void, Gtk::Widget*>& DevelopCategoryBar::signal_selected()
{
    return selectedSignal;
}

void DevelopCategoryBar::onClicked(Gtk::Widget* key)
{
    if (updating) {
        return;
    }
    // A click on the selected category keeps it selected; the listener decides what to show.
    setSelected(key);
    selectedSignal.emit(key);
}

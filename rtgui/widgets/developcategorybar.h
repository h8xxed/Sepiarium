// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

#include <gtkmm.h>

// Row of category icons above the develop tools: one toggle per category, at most one selected.
// CSS names: DevelopCategoryBar (the row), DevelopCategory (each button), DevelopCategoryIcon (the
// icon tile), DevelopCategoryLabel (the caption) and DevelopCategoryDot (shown while a tool of the
// category is on). The row gets the class "small-captions" when the captions are one step smaller and
// "compact" when they are hidden.
class DevelopCategoryBar final : public Gtk::Box
{
public:
    // Captions shrink one step before they disappear, so that a wider font keeps them.
    enum class CaptionSize { Normal, Small, Hidden };

    // The largest caption size at which the visible buttons fit: widestNormal and widestSmall are the
    // width every button needs (the buttons share the row equally) with captions of each size.
    static CaptionSize chooseCaptionSize(int visible, int widestNormal, int widestSmall, int spacing, int available)
    {
        const int gaps = visible > 0 ? (visible - 1) * spacing : 0;
        if (visible * widestNormal + gaps <= available) {
            return CaptionSize::Normal;
        }
        return visible * widestSmall + gaps <= available ? CaptionSize::Small : CaptionSize::Hidden;
    }

    DevelopCategoryBar();

    // key identifies the category (the page it shows); the bar does not own it.
    void addCategory(Gtk::Widget* key, const Glib::ustring& iconName, const Glib::ustring& label, const Glib::ustring& tooltip);
    void setCategoryVisible(Gtk::Widget* key, bool visible);
    // nullptr selects nothing. Does not emit signal_selected().
    void setSelected(Gtk::Widget* key);
    Gtk::Widget* getSelected() const;
    void setHasActive(Gtk::Widget* key, bool active);
    // Hidden captions leave the tooltips to name the categories. The bar calls it itself as its width changes.
    void setCaptionSize(CaptionSize size);

    // Emitted when the user picks a category (also when it is already selected).
    sigc::signal<void, Gtk::Widget*>& signal_selected();

private:
    struct Category {
        Gtk::Widget* key;
        Gtk::ToggleButton* button;
        Gtk::Widget* content;
        Gtk::Widget* icon;
        Gtk::Label* label;
        Gtk::Widget* dot;
    };

    Category* find(Gtk::Widget* key);
    // The caption size for a row of this width (see chooseCaptionSize).
    CaptionSize captionSizeFor(int available) const;
    void onClicked(Gtk::Widget* key);
    // Caption font sizes of both steps; every theme gets them, above the theme priority.
    static void installCaptionStyle();

    std::vector<Category> categories;
    Gtk::Widget* selected = nullptr;
    bool updating = false;
    CaptionSize captionSize = CaptionSize::Normal;
    sigc::signal<void, Gtk::Widget*> selectedSignal;
};

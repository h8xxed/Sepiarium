// SPDX-License-Identifier: GPL-3.0-or-later
#include "masklistcard.h"

#include "multilangmgr.h"
#include "options.h"
#include "rtimage.h"
#include "rtengine/rtapp.h"

namespace
{

const char* shapeIcon(maskpult::Shape s)
{
    switch (s) {
        case maskpult::Shape::Linear:
            return "pe-mask-linear";

        case maskpult::Shape::Radial:
            return "pe-mask-radial";

        case maskpult::Shape::Rect:
            return "pe-mask-rect";

        case maskpult::Shape::Whole:
            return "pe-mask-whole";

        case maskpult::Shape::Excluding:
        default:
            return "pe-mask-exclude";
    }
}

Gtk::MenuItem* menuItem(const char* icon, const char* label)
{
    auto* const item = Gtk::manage(new Gtk::MenuItem());
    auto* const box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 8));

    if (icon) {
        box->pack_start(*Gtk::manage(new RTImage(icon, Gtk::ICON_SIZE_SMALL_TOOLBAR)), Gtk::PACK_SHRINK);
    }

    auto* const text = Gtk::manage(new Gtk::Label(M(label)));
    text->set_halign(Gtk::ALIGN_START);
    box->pack_start(*text, Gtk::PACK_EXPAND_WIDGET);
    item->add(*box);
    return item;
}

}

MaskListCard::MaskListCard()
    : Gtk::Box(Gtk::ORIENTATION_VERTICAL, 4),
      foldButton(Gtk::manage(new Gtk::Button())),
      foldArrow(Gtk::manage(new Gtk::Label("▾"))),
      body(Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, 4))),
      create(Gtk::manage(new Gtk::MenuButton())),
      drawHint(Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6))),
      list(Gtk::manage(new Gtk::ListBox())),
      empty(Gtk::manage(new Gtk::Label(M("MASKS_LIST_EMPTY")))),
      overlay(Gtk::manage(new Gtk::CheckButton(M("MASKS_SHOW_OVERLAY")))),
      moreIndex(-1),
      editing(-1),
      updating(false)
{
    set_name("MaskListCard");
    set_halign(Gtk::ALIGN_END);
    set_valign(Gtk::ALIGN_START);
    set_margin_top(10);
    set_margin_end(10);

    // Header: the title folds the card, "+ Create" opens the shapes.
    auto* const header = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
    auto* const foldBox = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 4));
    auto* const title = Gtk::manage(new Gtk::Label(M("MASKS_LIST_TITLE")));
    title->set_name("MaskListTitle");
    foldArrow->set_name("MaskListArrow");
    foldBox->pack_start(*title, Gtk::PACK_SHRINK);
    foldBox->pack_start(*foldArrow, Gtk::PACK_SHRINK);
    foldButton->add(*foldBox);
    foldButton->set_name("MaskListFold");
    foldButton->set_relief(Gtk::RELIEF_NONE);
    foldButton->signal_clicked().connect([this]() {
        Options& options = App::get().mut_options();
        options.masksListCollapsed = !options.masksListCollapsed;
        setFolded(options.masksListCollapsed);
    });
    header->pack_start(*foldButton, Gtk::PACK_SHRINK);

    create->set_name("MaskCreateButton");
    create->set_label(M("MASKS_CREATE"));
    create->set_relief(Gtk::RELIEF_NONE);
    create->set_no_show_all(true);
    const struct {
        maskpult::Shape shape;
        const char* label;
    } items[] = {
        {maskpult::Shape::Linear, "MASKS_CREATE_LINEAR"},
        {maskpult::Shape::Radial, "MASKS_CREATE_RADIAL"},
        {maskpult::Shape::Whole, "MASKS_CREATE_WHOLE"},
    };

    for (const auto& item : items) {
        Gtk::MenuItem* const menuEntry = menuItem(shapeIcon(item.shape), item.label);
        const maskpult::Shape shape = item.shape;
        menuEntry->signal_activate().connect([this, shape]() {
            later([this, shape]() {
                if (onCreate) {
                    onCreate(shape);
                }
            });
        });
        createMenu.append(*menuEntry);
    }

    createMenu.show_all();
    create->set_popup(createMenu);
    header->pack_end(*create, Gtk::PACK_SHRINK);
    pack_start(*header, Gtk::PACK_SHRINK);

    // Hint while a linear mask is drawn.
    drawHint->set_name("MaskDrawHint");
    auto* const hint = Gtk::manage(new Gtk::Label(M("MASKS_DRAW_HINT")));
    hint->set_line_wrap(true);
    hint->set_max_width_chars(24);
    hint->set_xalign(0.f);
    auto* const cancel = Gtk::manage(new Gtk::Button(M("MASKS_DRAW_CANCEL")));
    cancel->signal_clicked().connect([this]() {
        if (onCancelDraw) {
            onCancelDraw();
        }
    });
    drawHint->pack_start(*hint, Gtk::PACK_EXPAND_WIDGET);
    drawHint->pack_start(*cancel, Gtk::PACK_SHRINK);
    hint->show();
    cancel->show();
    drawHint->set_no_show_all(true);
    body->pack_start(*drawHint, Gtk::PACK_SHRINK);

    list->set_name("MaskList");
    list->set_selection_mode(Gtk::SELECTION_SINGLE);
    list->set_activate_on_single_click(false); // a double click renames
    list->signal_row_selected().connect([this](Gtk::ListBoxRow* row) {
        if (!updating && row && onSelect) {
            onSelect(row->get_index());
        }
    });
    list->signal_row_activated().connect([this](Gtk::ListBoxRow* row) {
        startRename(row->get_index());
    });
    body->pack_start(*list, Gtk::PACK_SHRINK);

    empty->set_name("MaskListEmpty");
    empty->set_line_wrap(true);
    empty->set_max_width_chars(24);
    empty->set_xalign(0.f);
    empty->set_no_show_all(true);
    body->pack_start(*empty, Gtk::PACK_SHRINK);

    overlay->set_name("MaskOverlayCheck");
    overlay->signal_toggled().connect([this]() {
        if (!updating && onOverlay) {
            onOverlay(overlay->get_active());
        }
    });
    body->pack_start(*overlay, Gtk::PACK_SHRINK);
    body->set_size_request(232, -1);
    body->show_all(); // before no_show_all, which makes show_all() do nothing
    body->set_no_show_all(true);
    pack_start(*body, Gtk::PACK_SHRINK);

    // "⋯" of a row: one menu for all rows, opened at the row's button (rows are rebuilt).
    Gtk::MenuItem* const duplicate = menuItem(nullptr, "MASKS_DUPLICATE");
    Gtk::MenuItem* const remove = menuItem(nullptr, "MASKS_REMOVE");
    duplicate->signal_activate().connect([this]() {
        const int i = moreIndex;
        later([this, i]() {
            if (onDuplicate) {
                onDuplicate(i);
            }
        });
    });
    remove->signal_activate().connect([this]() {
        const int i = moreIndex;
        later([this, i]() {
            if (onRemove) {
                onRemove(i);
            }
        });
    });
    moreMenu.append(*duplicate);
    moreMenu.append(*remove);
    moreMenu.show_all();

    // Shown by MaskAdjustments::setActive only (EditorPanel calls show_all()).
    show_all();
    set_no_show_all(true);
    hide();
    setFolded(App::get().options().masksListCollapsed);
}

MaskListCard::~MaskListCard() = default;

void MaskListCard::later(std::function<void()> f)
{
    // Tracked by this card: nothing runs after it is gone.
    Glib::signal_idle().connect_once(sigc::bind(sigc::mem_fun(*this, &MaskListCard::runLater), f));
}

void MaskListCard::runLater(std::function<void()> f)
{
    f();
}

void MaskListCard::setFolded(bool folded)
{
    foldArrow->set_text(folded ? "▸" : "▾");
    body->set_visible(!folded);
    create->set_visible(!folded);
    get_style_context()->remove_class("folded");

    if (folded) {
        get_style_context()->add_class("folded");
    }
}

void MaskListCard::setRows(const std::vector<Row>& newRows, int selected)
{
    updating = true;
    bool same = newRows.size() == rows.size();

    for (size_t i = 0; same && i < rows.size(); ++i) {
        same = rows[i].shape == newRows[i].shape;
    }

    if (same) {
        for (size_t i = 0; i < rows.size(); ++i) {
            updateRow(rows[i], newRows[i]);
        }
    } else {
        rebuildRows(newRows);
    }

    selectRow(selected);
    empty->set_visible(newRows.empty());
    list->set_visible(!newRows.empty());
    updating = false;
}

void MaskListCard::rebuildRows(const std::vector<Row>& newRows)
{
    editing = -1;

    if (moreMenu.get_visible()) {
        moreMenu.popdown();
    }

    for (Gtk::Widget* child : list->get_children()) {
        list->remove(*child); // managed: destroyed
    }

    rows.clear();

    for (size_t n = 0; n < newRows.size(); ++n) {
        const int i = static_cast<int>(n);
        RowWidgets w;
        w.row = Gtk::manage(new Gtk::ListBoxRow());
        // GtkListBox gives the clicked row the focus on release: after a double click that took it
        // from the name field just opened, and the letters typed went to the window's shortcuts.
        w.row->set_can_focus(false);
        w.shape = newRows[n].shape;
        auto* const box = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_HORIZONTAL, 6));
        box->set_name("MaskRow");

        w.icon = Gtk::manage(new RTImage(shapeIcon(w.shape), Gtk::ICON_SIZE_SMALL_TOOLBAR));
        box->pack_start(*w.icon, Gtk::PACK_SHRINK);

        w.nameStack = Gtk::manage(new Gtk::Stack());
        w.name = Gtk::manage(new Gtk::Label());
        w.name->set_halign(Gtk::ALIGN_START);
        w.name->set_xalign(0.f); // an ellipsized label fills its width and aligns by xalign
        w.name->set_ellipsize(Pango::ELLIPSIZE_END);
        w.name->set_width_chars(10);
        w.name->set_tooltip_text(M("MASKS_RENAME_TOOLTIP"));
        w.entry = Gtk::manage(new Gtk::Entry());
        w.entry->set_width_chars(10);
        w.entry->signal_activate().connect([this, i]() {
            finishRename(i, true);
        });
        w.entry->signal_key_press_event().connect([this, i](GdkEventKey* event) {
            if (event->keyval == GDK_KEY_Escape) {
                finishRename(i, false);
                return true;
            }

            return false;
        }, false);
        w.entry->signal_focus_out_event().connect([this, i](GdkEventFocus*) {
            finishRename(i, true);
            return false;
        });
        w.nameStack->add(*w.name, "label");
        w.nameStack->add(*w.entry, "entry");
        w.nameStack->set_hexpand(true);
        box->pack_start(*w.nameStack, Gtk::PACK_EXPAND_WIDGET);

        w.active = true;
        w.eye = Gtk::manage(new Gtk::Button());
        w.eyeIcon = Gtk::manage(new RTImage("pe-mask-eye", Gtk::ICON_SIZE_SMALL_TOOLBAR));
        w.eye->set_image(*w.eyeIcon);
        w.eye->set_relief(Gtk::RELIEF_NONE);
        w.eye->set_tooltip_text(M("MASKS_EYE_TOOLTIP"));
        w.eye->get_style_context()->add_class("MaskRowButton");
        w.eye->signal_clicked().connect([this, i]() {
            if (onActive) {
                onActive(i, !rows[i].active);
            }
        });
        box->pack_start(*w.eye, Gtk::PACK_SHRINK);

        w.more = Gtk::manage(new Gtk::Button());
        w.more->set_image(*Gtk::manage(new RTImage("pe-mask-more", Gtk::ICON_SIZE_SMALL_TOOLBAR)));
        w.more->set_relief(Gtk::RELIEF_NONE);
        w.more->set_tooltip_text(M("MASKS_MORE_TOOLTIP"));
        w.more->get_style_context()->add_class("MaskRowButton");
        w.more->signal_clicked().connect([this, i]() {
            showMore(i);
        });
        box->pack_start(*w.more, Gtk::PACK_SHRINK);

        w.row->add(*box);
        w.row->show_all();
        list->append(*w.row);
        rows.push_back(w);
        updateRow(rows.back(), newRows[n]);
    }
}

void MaskListCard::updateRow(RowWidgets& w, const Row& r)
{
    if (w.name->get_text() != r.name) {
        w.name->set_text(r.name);
    }

    w.active = r.active;
    w.eyeIcon->set_from_icon_name(r.active ? "pe-mask-eye" : "pe-mask-eye-off");
    auto style = w.row->get_style_context();

    if (r.active) {
        style->remove_class("off");
    } else {
        style->add_class("off");
    }
}

void MaskListCard::selectRow(int index)
{
    if (index < 0 || index >= static_cast<int>(rows.size())) {
        list->unselect_all();
    } else if (list->get_selected_row() != rows[index].row) {
        list->select_row(*rows[index].row);
    }
}

void MaskListCard::startRename(int index)
{
    if (index < 0 || index >= static_cast<int>(rows.size())) {
        return;
    }

    if (editing >= 0 && editing != index) {
        finishRename(editing, true);
    }

    editing = index;
    RowWidgets& w = rows[index];
    w.entry->set_text(w.name->get_text());
    w.nameStack->set_visible_child("entry");
    w.entry->grab_focus();
    w.entry->select_region(0, -1);
}

void MaskListCard::finishRename(int index, bool keep)
{
    if (editing != index || index >= static_cast<int>(rows.size())) {
        return;
    }

    editing = -1;
    RowWidgets& w = rows[index];
    const Glib::ustring text = w.entry->get_text();
    w.nameStack->set_visible_child("label");

    if (keep && onRename) {
        later([this, index, text]() {
            onRename(index, text);
        });
    }
}

void MaskListCard::showMore(int index)
{
    if (index < 0 || index >= static_cast<int>(rows.size())) {
        return;
    }

    moreIndex = index;
    moreMenu.popup_at_widget(rows[index].more, Gdk::GRAVITY_SOUTH_EAST, Gdk::GRAVITY_NORTH_EAST, nullptr);
}

void MaskListCard::setOverlayShown(bool shown)
{
    updating = true;
    overlay->set_active(shown);
    updating = false;
}

void MaskListCard::setDrawing(bool drawing)
{
    drawHint->set_visible(drawing);
    create->set_sensitive(!drawing);
}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <vector>

#include <gtkmm.h>

#include "maskpult.h"

class RTImage;

// The list of masks floating over the photo: "+ Create" (linear, radial,
// whole image), one row per mask (shape, name, eye, "⋯" with duplicate and remove), "Show overlay"
// and a fold button. Only widgets: MaskAdjustments fills it and does the work in its callbacks.
class MaskListCard final : public Gtk::Box
{
public:
    struct Row {
        Glib::ustring name;
        maskpult::Shape shape;
        bool active;
    };

    MaskListCard();
    ~MaskListCard() override;

    // The masks and the selected one (-1: none). With the same number and shapes the rows are
    // updated in place (an open menu or name field stays).
    void setRows(const std::vector<Row>& rows, int selected);
    void setOverlayShown(bool shown);
    // While a linear mask is being drawn: a hint instead of the create button.
    void setDrawing(bool drawing);

    std::function<void(maskpult::Shape)> onCreate;
    std::function<void(int)> onSelect;
    std::function<void(int, const Glib::ustring&)> onRename;
    std::function<void(int, bool)> onActive;
    std::function<void(int)> onDuplicate;
    std::function<void(int)> onRemove;
    std::function<void(bool)> onOverlay;
    std::function<void()> onCancelDraw;

private:
    struct RowWidgets {
        Gtk::ListBoxRow* row;
        RTImage* icon;
        Gtk::Stack* nameStack;
        Gtk::Label* name;
        Gtk::Entry* entry;
        Gtk::Button* eye;
        RTImage* eyeIcon;
        Gtk::Button* more;
        maskpult::Shape shape;
        bool active;
    };

    void rebuildRows(const std::vector<Row>& rows);
    void updateRow(RowWidgets& w, const Row& r);
    void selectRow(int index);
    void startRename(int index);
    void finishRename(int index, bool keep);
    void showMore(int index);
    void setFolded(bool folded);
    // Runs f after the current handler, outside the menu or row that called it.
    void later(std::function<void()> f);
    void runLater(std::function<void()> f);

    Gtk::Button* foldButton;
    Gtk::Label* foldArrow;
    Gtk::Box* body;
    Gtk::MenuButton* create;
    Gtk::Menu createMenu;
    Gtk::Box* drawHint;
    Gtk::ListBox* list;
    Gtk::Label* empty;
    Gtk::CheckButton* overlay;
    // Menus, not popovers: a popover from a widget in the overlay over the photo was drawn without
    // its plate. "⋯" is one menu for all rows.
    Gtk::Menu moreMenu;
    std::vector<RowWidgets> rows;
    int moreIndex;
    int editing;
    bool updating;
};

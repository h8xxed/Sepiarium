// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <vector>

#include <gtkmm.h>

#include "presettree.h"
#include "rtengine/profilestore.h"

class SectionHeading;

// The preset list of the develop panel: a header with "+" and "…", a search field once there are
// more than ten presets, the service rows (last saved, custom, neutral) and the tree of folders and
// presets. It only shows and reports: ProfilePanel decides what a click, a hover or a drop does.
class PresetBrowser final : public Gtk::Box
{
public:
    enum class Kind { Preset, Folder, LastSaved, Custom, Internal };
    struct Row {
        Kind kind = Kind::Preset;
        const ProfileStoreEntry* entry = nullptr;
        Glib::ustring virtualPath;  // preset or folder; "${U}" for the top level of the user presets
        Glib::ustring label;
        bool readOnly = false;
    };
    typedef presettree::Node<ProfileStoreEntry> Node;

    PresetBrowser();
    ~PresetBrowser() override;

    // The tree from the profile store; the service rows are shown in this order above it.
    void rebuild(const std::vector<Node>& tree, bool lastSaved, bool custom, bool internal);
    // Highlights the applied row (or none), without a signal.
    void setActive(const Row& row);

    // Left press on a preset or a service row, or Enter.
    sigc::signal<void, Row>& signalApply() { return applySignal; }
    // 150 ms on a row under the pointer, or under the keyboard cursor while the list has the focus;
    // nullptr when the pointer or the focus leaves, or the row is a folder.
    sigc::signal<void, const Row*>& signalHover() { return hoverSignal; }
    // Right click on a row (kind Folder for a folder).
    sigc::signal<void, Row, GdkEventButton*>& signalContext() { return contextSignal; }
    // Files dropped from outside; the row is the folder they go to.
    sigc::signal<void, std::vector<Glib::ustring>, Row>& signalDropFiles() { return dropSignal; }

    Gtk::Button* newButton() { return newPreset; }
    Gtk::MenuButton* moreButton() { return more; }

    // Folded, only the heading shows: the search and the list are hidden. Sends nothing.
    void setFolded(bool fold);
    bool isFolded() const;
    // Called after a click on the heading folded or unfolded the presets, with the new state.
    void setFoldListener(std::function<void(bool)> listener) { foldListener = listener; }

private:
    class Columns : public Gtk::TreeModel::ColumnRecord
    {
    public:
        Gtk::TreeModelColumn<Glib::ustring> label;
        Gtk::TreeModelColumn<int> index;  // into rows
        Columns()
        {
            add(label);
            add(index);
        }
    };

    Columns columns;
    Glib::RefPtr<Gtk::TreeStore> store;
    Gtk::TreeView* view;
    Gtk::CellRendererText* textCell;
    SectionHeading* heading;
    Gtk::Box* body;  // the search and the list: what folding hides
    std::function<void(bool)> foldListener;
    Gtk::SearchEntry* search;
    Gtk::Button* newPreset;
    Gtk::MenuButton* more;
    std::vector<Row> rows;
    std::vector<Node> tree;
    bool showLastSaved = false;
    bool showCustom = false;
    bool showInternal = false;
    Row active;
    bool hasActive = false;
    bool filling = false;

    Gtk::TreePath pendingHover;
    int hoverIndex = -1;          // row under the pointer, for its background
    bool hoverShown = false;      // a non-null hover was sent
    sigc::connection hoverTimer;
    sigc::connection restoreScroll;

    sigc::signal<void, Row> applySignal;
    sigc::signal<void, const Row*> hoverSignal;
    sigc::signal<void, Row, GdkEventButton*> contextSignal;
    sigc::signal<void, std::vector<Glib::ustring>, Row> dropSignal;

    void fill();
    void appendNodes(const std::vector<Node>& nodes, const Gtk::TreeModel::Row* parent);
    int addRow(const Row& row, const Gtk::TreeModel::Row* parent);
    int indexAt(int x, int y, Gtk::TreePath* path = nullptr) const;
    int indexOf(const Gtk::TreeModel::iterator& iter) const;
    bool isActive(const Row& row) const;
    // The applied preset's row in rows, -1 without one.
    int activeIndex() const;
    // Where row `index` is drawn, in the list's widget coordinates; false while a closed folder hides it.
    bool rowArea(int index, Gdk::Rectangle& area) const;
    // Under the drawn list, in a theme with pe_preset_active: the applied and the hovered row as
    // rounded pills (other themes give the applied row a cell background in renderCell).
    bool drawRows(const Cairo::RefPtr<Cairo::Context>& cr);
    // Paints the accent bar at the left edge of the applied preset's row, over the drawn list; the
    // bar follows the pill's rounded corners.
    bool drawMark(const Cairo::RefPtr<Cairo::Context>& cr);
    void renderCell(Gtk::CellRenderer* cell, const Gtk::TreeModel::iterator& iter);

    void hoverPath(const Gtk::TreePath& path);
    void endHover();
    bool hoverTimeout();

    bool onButtonPress(GdkEventButton* event);
    bool onMotion(GdkEventMotion* event);
    bool onLeave(GdkEventCrossing* event);
    bool onFocusOut(GdkEventFocus* event);
    void onCursorChanged();
    void onRowActivated(const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn* column);
    void onRowExpandedOrCollapsed(const Gtk::TreeModel::iterator& iter, const Gtk::TreeModel::Path& path);
    void onDragDataReceived(const Glib::RefPtr<Gdk::DragContext>& context, int x, int y,
                            const Gtk::SelectionData& data, guint info, guint time);
};

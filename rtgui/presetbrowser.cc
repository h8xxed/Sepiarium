// SPDX-License-Identifier: GPL-3.0-or-later
#include "presetbrowser.h"

#include "multilangmgr.h"
#include "options.h"
#include "presetfiles.h"
#include "roundedrect.h"
#include "rtimage.h"
#include "rtscalable.h"
#include "widgets/basic/sectionheading.h"

namespace
{

const unsigned HOVER_DELAY_MS = 150;
const int SEARCH_FROM = 11;  // the search field shows once there are more than ten presets

bool samePreset(const PresetBrowser::Row& a, const PresetBrowser::Row& b)
{
    if (a.kind != b.kind) {
        return false;
    }
    if (a.kind == PresetBrowser::Kind::Preset || a.kind == PresetBrowser::Kind::Folder) {
        return a.entry ? a.entry == b.entry : presetfiles::samePath(a.virtualPath, b.virtualPath);
    }
    return true;
}

bool folderOpen(const Glib::ustring& virtualPath)
{
    for (const auto& open : App::get().options().presetFoldersOpen) {
        if (presetfiles::samePath(open, virtualPath)) {
            return true;
        }
    }
    return false;
}

}

PresetBrowser::PresetBrowser() :
    Gtk::Box(Gtk::ORIENTATION_VERTICAL, RTScalable::scalePixelSize(4))
{
    set_name("PresetBrowser");

    heading = Gtk::manage(new SectionHeading("PresetBrowserHeader", "pe-section-presets", M("EDITOR_PRESETS"), true, M("PRESETS_FOLD_TOOLTIP")));
    newPreset = Gtk::manage(new Gtk::Button());
    newPreset->set_image(*Gtk::manage(new RTImage("add-small", Gtk::ICON_SIZE_BUTTON)));
    newPreset->set_relief(Gtk::RELIEF_NONE);
    newPreset->set_tooltip_text(M("PRESETS_NEW_TOOLTIP"));
    more = Gtk::manage(new Gtk::MenuButton());
    more->add(*Gtk::manage(new Gtk::Label("\xe2\x80\xa6")));
    more->set_relief(Gtk::RELIEF_NONE);
    more->set_tooltip_text(M("PRESETS_MORE_TOOLTIP"));
    heading->packButton(*newPreset);
    heading->packButton(*more);
    heading->signalFolded().connect([this](bool fold) {
        setFolded(fold);
        if (foldListener) {
            foldListener(fold);
        }
    });
    pack_start(*heading, Gtk::PACK_SHRINK);

    body = Gtk::manage(new Gtk::Box(Gtk::ORIENTATION_VERTICAL, RTScalable::scalePixelSize(4)));
    pack_start(*body, Gtk::PACK_EXPAND_WIDGET);

    search = Gtk::manage(new Gtk::SearchEntry());
    search->set_placeholder_text(M("PRESETS_SEARCH"));
    search->set_no_show_all(true);
    search->signal_search_changed().connect([this]() { fill(); });
    body->pack_start(*search, Gtk::PACK_SHRINK);

    store = Gtk::TreeStore::create(columns);
    view = Gtk::manage(new Gtk::TreeView(store));
    view->set_name("PresetList");
    view->set_headers_visible(false);
    view->set_enable_search(false);
    view->set_grid_lines(Gtk::TREE_VIEW_GRID_LINES_NONE);
    view->get_selection()->set_mode(Gtk::SELECTION_NONE);
    view->set_has_tooltip(false);
    textCell = Gtk::manage(new Gtk::CellRendererText());
    textCell->property_ellipsize() = Pango::ELLIPSIZE_END;
    // 26 px rows: GTK 3 CSS cannot size the rows of a tree view.
    textCell->set_fixed_size(-1, RTScalable::scalePixelSize(26));
    auto* column = Gtk::manage(new Gtk::TreeViewColumn());
    column->pack_start(*textCell, true);
    column->set_cell_data_func(*textCell, sigc::mem_fun(*this, &PresetBrowser::renderCell));
    column->set_expand(true);
    view->append_column(*column);
    view->add_events(Gdk::POINTER_MOTION_MASK | Gdk::LEAVE_NOTIFY_MASK | Gdk::FOCUS_CHANGE_MASK);
    view->signal_button_press_event().connect(sigc::mem_fun(*this, &PresetBrowser::onButtonPress), false);
    view->signal_motion_notify_event().connect(sigc::mem_fun(*this, &PresetBrowser::onMotion));
    view->signal_leave_notify_event().connect(sigc::mem_fun(*this, &PresetBrowser::onLeave));
    view->signal_focus_out_event().connect(sigc::mem_fun(*this, &PresetBrowser::onFocusOut));
    view->signal_cursor_changed().connect(sigc::mem_fun(*this, &PresetBrowser::onCursorChanged));
    view->signal_row_activated().connect(sigc::mem_fun(*this, &PresetBrowser::onRowActivated));
    view->signal_draw().connect(sigc::mem_fun(*this, &PresetBrowser::drawRows), false);
    view->signal_draw().connect(sigc::mem_fun(*this, &PresetBrowser::drawMark), true);
    view->signal_row_expanded().connect(sigc::mem_fun(*this, &PresetBrowser::onRowExpandedOrCollapsed));
    view->signal_row_collapsed().connect(sigc::mem_fun(*this, &PresetBrowser::onRowExpandedOrCollapsed));
    view->drag_dest_set({Gtk::TargetEntry("text/uri-list")}, Gtk::DEST_DEFAULT_ALL, Gdk::ACTION_COPY);
    view->signal_drag_data_received().connect(sigc::mem_fun(*this, &PresetBrowser::onDragDataReceived));

    auto* scroll = Gtk::manage(new Gtk::ScrolledWindow());
    scroll->set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
    scroll->set_min_content_height(RTScalable::scalePixelSize(180));
    scroll->add(*view);
    body->pack_start(*scroll, Gtk::PACK_EXPAND_WIDGET);

    show_all_children();
    // Only folding shows or hides the body: the editor's show_all() after its construction would
    // otherwise unfold presets that start folded. rebuild() decides the search inside it.
    body->set_no_show_all(true);
}

void PresetBrowser::setFolded(bool fold)
{
    heading->setFolded(fold);
    body->set_visible(!fold);
}

bool PresetBrowser::isFolded() const
{
    return !body->get_visible();
}

PresetBrowser::~PresetBrowser()
{
    hoverTimer.disconnect();
    restoreScroll.disconnect();
}

void PresetBrowser::rebuild(const std::vector<Node>& newTree, bool lastSaved, bool custom, bool internal)
{
    tree = newTree;
    showLastSaved = lastSaved;
    showCustom = custom;
    showInternal = internal;
    search->set_visible(presettree::countPresets(tree) >= SEARCH_FROM);
    if (!search->get_visible() && !search->get_text().empty()) {
        search->set_text("");
    }
    // A reparse (a preset saved, renamed, moved) keeps the list where it was. The new rows are measured
    // in the tree view's own idle handlers, so the position goes back after them.
    const double top = view->get_vadjustment()->get_value();
    fill();
    restoreScroll.disconnect();
    restoreScroll = Glib::signal_idle().connect([this, top]() {
        view->get_vadjustment()->set_value(top);
        return false;
    });
}

void PresetBrowser::fill()
{
    endHover();
    filling = true;
    store->clear();
    rows.clear();
    hoverIndex = -1;

    if (showLastSaved) {
        Row row;
        row.kind = Kind::LastSaved;
        row.label = "(" + M("PROFILEPANEL_PLASTSAVED") + ")";
        addRow(row, nullptr);
    }
    if (showCustom) {
        Row row;
        row.kind = Kind::Custom;
        row.label = "(" + M("PROFILEPANEL_PCUSTOM") + ")";
        addRow(row, nullptr);
    }
    if (showInternal) {
        Row row;
        row.kind = Kind::Internal;
        row.entry = ProfileStore::getInstance()->getInternalDefaultPSE();
        row.label = row.entry ? row.entry->label : Glib::ustring("(" + M("PROFILEPANEL_PINTERNAL") + ")");
        addRow(row, nullptr);
    }

    const Glib::ustring query = search->get_visible() ? search->get_text() : Glib::ustring();
    const std::vector<Node> shown = query.empty() ? tree : presettree::filter(tree, query);
    const int before = static_cast<int>(rows.size());
    appendNodes(shown, nullptr);
    for (const auto& indices : presettree::openFolderPaths(shown, folderOpen, !query.empty(), before)) {
        Gtk::TreePath path;
        for (int index : indices) {
            path.push_back(index);
        }
        view->expand_row(path, false);
    }
    filling = false;
    view->queue_draw();
}

int PresetBrowser::addRow(const Row& row, const Gtk::TreeModel::Row* parent)
{
    const auto iter = parent ? store->append(parent->children()) : store->append();
    (*iter)[columns.label] = row.label;
    (*iter)[columns.index] = static_cast<int>(rows.size());
    rows.push_back(row);
    return static_cast<int>(rows.size()) - 1;
}

void PresetBrowser::appendNodes(const std::vector<Node>& nodes, const Gtk::TreeModel::Row* parent)
{
    for (const auto& node : nodes) {
        Row row;
        row.kind = node.folder ? Kind::Folder : Kind::Preset;
        row.entry = node.entry;
        row.virtualPath = node.virtualPath;
        row.label = node.bundledRoot ? M("PRESETS_BUNDLED_FOLDER") : node.label;
        row.readOnly = node.readOnly;
        const auto iter = parent ? store->append(parent->children()) : store->append();
        (*iter)[columns.label] = row.label;
        (*iter)[columns.index] = static_cast<int>(rows.size());
        rows.push_back(row);
        if (node.folder) {
            const Gtk::TreeModel::Row treeRow = *iter;
            appendNodes(node.children, &treeRow);
        }
    }
}

int PresetBrowser::indexOf(const Gtk::TreeModel::iterator& iter) const
{
    if (!iter) {
        return -1;
    }
    const int index = (*iter)[columns.index];
    return index >= 0 && index < static_cast<int>(rows.size()) ? index : -1;
}

int PresetBrowser::indexAt(int x, int y, Gtk::TreePath* pathOut) const
{
    Gtk::TreePath path;
    Gtk::TreeViewColumn* column = nullptr;
    int cellX = 0;
    int cellY = 0;
    if (!view->get_path_at_pos(x, y, path, column, cellX, cellY)) {
        return -1;
    }
    if (pathOut) {
        *pathOut = path;
    }
    return indexOf(store->get_iter(path));
}

bool PresetBrowser::isActive(const Row& row) const
{
    return hasActive && samePreset(row, active);
}

void PresetBrowser::setActive(const Row& row)
{
    active = row;
    hasActive = row.kind != Kind::Folder;
    view->queue_draw();
}

int PresetBrowser::activeIndex() const
{
    for (size_t i = 0; i < rows.size(); ++i) {
        if (isActive(rows[i])) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool PresetBrowser::rowArea(int index, Gdk::Rectangle& area) const
{
    if (index < 0 || !view->get_column(0)) {
        return false;
    }

    Gtk::TreePath path;
    store->foreach_iter([this, index, &path](const Gtk::TreeModel::iterator& iter) {
        if (indexOf(iter) == index) {
            path = store->get_path(iter);
            return true;
        }
        return false;
    });
    if (path.empty()) {
        return false;
    }
    for (Gtk::TreePath parent = path; parent.up() && !parent.empty();) {
        if (!view->row_expanded(parent)) {
            return false;
        }
    }

    Gdk::Rectangle cell;
    view->get_background_area(path, *view->get_column(0), cell);
    int x = 0;
    int y = 0;
    view->convert_bin_window_to_widget_coords(0, cell.get_y(), x, y);
    area = Gdk::Rectangle(x, y, std::max(0, view->get_allocated_width() - x), cell.get_height());
    return true;
}

namespace
{

int rowRadius()
{
    return RTScalable::scalePixelSize(6);
}

} // namespace

bool PresetBrowser::drawRows(const Cairo::RefPtr<Cairo::Context>& cr)
{
    auto style = view->get_style_context();
    Gdk::RGBA activeColour;
    if (!style->lookup_color("pe_preset_active", activeColour)) {
        return false;
    }
    Gdk::RGBA hoverColour;
    const bool hoverPainted = style->lookup_color("pe_preset_hover", hoverColour);

    const int active = activeIndex();
    auto pill = [this, &cr](int index, const Gdk::RGBA& colour) {
        Gdk::Rectangle area;
        if (!rowArea(index, area)) {
            return;
        }
        cr->set_source_rgba(colour.get_red(), colour.get_green(), colour.get_blue(), colour.get_alpha());
        roundedRectPath(cr, area.get_x(), area.get_y(), area.get_width(), area.get_height(), rowRadius());
        cr->fill();
    };
    if (hoverPainted && hoverIndex >= 0 && hoverIndex != active) {
        pill(hoverIndex, hoverColour);
    }
    if (hasActive) {
        pill(active, activeColour);
    }
    return false;
}

bool PresetBrowser::drawMark(const Cairo::RefPtr<Cairo::Context>& cr)
{
    Gdk::Rectangle area;
    if (!hasActive || !rowArea(activeIndex(), area)) {
        return false;
    }

    // The theme's accent; a theme without one gets its own selection colour, fully opaque.
    auto style = view->get_style_context();
    Gdk::RGBA accent;
    if (!style->lookup_color("pe_accent", accent)) {
        accent = style->get_background_color(Gtk::STATE_FLAG_SELECTED);
    }
    cr->save();
    roundedRectPath(cr, area.get_x(), area.get_y(), area.get_width(), area.get_height(), rowRadius());
    cr->clip();
    cr->set_source_rgb(accent.get_red(), accent.get_green(), accent.get_blue());
    cr->rectangle(area.get_x(), area.get_y(), RTScalable::scalePixelSize(2), area.get_height());
    cr->fill();
    cr->restore();
    return false;
}

void PresetBrowser::renderCell(Gtk::CellRenderer* cell, const Gtk::TreeModel::iterator& iter)
{
    auto* text = static_cast<Gtk::CellRendererText*>(cell);
    const int index = indexOf(iter);
    if (index < 0) {
        return;
    }
    const Row& row = rows[index];
    text->property_text() = row.label;
    text->property_weight() = row.kind == Kind::Folder || isActive(row) ? Pango::WEIGHT_SEMIBOLD : Pango::WEIGHT_NORMAL;
    text->property_style() = row.kind == Kind::LastSaved || row.kind == Kind::Custom || row.kind == Kind::Internal
                             ? Pango::STYLE_ITALIC : Pango::STYLE_NORMAL;

    // A theme with pe_preset_active gets rounded rows from drawRows; in the others the applied
    // preset's cell gets the selection colour.
    auto style = view->get_style_context();
    Gdk::RGBA background;
    const bool pills = style->lookup_color("pe_preset_active", background);
    const bool paint = !pills && isActive(row);
    if (paint) {
        background = style->get_background_color(Gtk::STATE_FLAG_SELECTED);
        background.set_alpha(0.35);
    }
    text->property_cell_background_set() = paint;
    if (paint) {
        text->property_cell_background_rgba() = background;
    }
}

void PresetBrowser::hoverPath(const Gtk::TreePath& path)
{
    if (!pendingHover.empty() && path == pendingHover && hoverTimer.connected()) {
        return;
    }
    pendingHover = path;
    hoverTimer.disconnect();
    hoverTimer = Glib::signal_timeout().connect(sigc::mem_fun(*this, &PresetBrowser::hoverTimeout), HOVER_DELAY_MS);
}

bool PresetBrowser::hoverTimeout()
{
    const int index = pendingHover.empty() ? -1 : indexOf(store->get_iter(pendingHover));
    if (index >= 0 && rows[index].kind != Kind::Folder) {
        const Row row = rows[index];
        hoverShown = true;
        hoverSignal.emit(&row);
    } else if (hoverShown) {
        hoverShown = false;
        hoverSignal.emit(nullptr);
    }
    return false;
}

void PresetBrowser::endHover()
{
    hoverTimer.disconnect();
    pendingHover = Gtk::TreePath();
    if (hoverShown) {
        hoverShown = false;
        hoverSignal.emit(nullptr);
    }
}

bool PresetBrowser::onMotion(GdkEventMotion* event)
{
    Gtk::TreePath path;
    const int index = indexAt(static_cast<int>(event->x), static_cast<int>(event->y), &path);
    if (index != hoverIndex) {
        hoverIndex = index;
        view->queue_draw();
    }
    if (index < 0) {
        endHover();
    } else {
        hoverPath(path);
    }
    return false;
}

bool PresetBrowser::onLeave(GdkEventCrossing* event)
{
    // Leaving into a child window (the expander) is not leaving the list.
    if (event->detail == GDK_NOTIFY_INFERIOR) {
        return false;
    }
    if (hoverIndex >= 0) {
        hoverIndex = -1;
        view->queue_draw();
    }
    endHover();
    return false;
}

bool PresetBrowser::onFocusOut(GdkEventFocus*)
{
    endHover();
    return false;
}

void PresetBrowser::onCursorChanged()
{
    if (filling || !view->has_focus()) {
        return;
    }
    Gtk::TreePath path;
    Gtk::TreeViewColumn* column = nullptr;
    view->get_cursor(path, column);
    if (!path.empty()) {
        hoverPath(path);
    }
}

bool PresetBrowser::onButtonPress(GdkEventButton* event)
{
    Gtk::TreePath path;
    const int index = indexAt(static_cast<int>(event->x), static_cast<int>(event->y), &path);
    if (index < 0) {
        return false;
    }
    if (event->type == GDK_BUTTON_PRESS && event->button == 3) {
        contextSignal.emit(rows[index], event);
        return true;
    }
    // A preset applies on the press, the way a row is chosen in a list.
    if (event->type == GDK_BUTTON_PRESS && event->button == 1 && rows[index].kind != Kind::Folder) {
        const Row row = rows[index];
        applySignal.emit(row);
        return false;
    }
    // A double click on a folder reaches onRowActivated (the tree view's own gesture), which opens or closes it.
    return false;
}

void PresetBrowser::onRowActivated(const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn*)
{
    const int index = indexOf(store->get_iter(path));
    if (index < 0) {
        return;
    }
    if (rows[index].kind == Kind::Folder) {
        if (view->row_expanded(path)) {
            view->collapse_row(path);
        } else {
            view->expand_row(path, false);
        }
        return;
    }
    const Row row = rows[index];
    applySignal.emit(row);
}

void PresetBrowser::onRowExpandedOrCollapsed(const Gtk::TreeModel::iterator& iter, const Gtk::TreeModel::Path& path)
{
    const int index = indexOf(iter);
    if (filling || index < 0 || (search->get_visible() && !search->get_text().empty())) {
        return;
    }
    auto& open = App::get().mut_options().presetFoldersOpen;
    const Glib::ustring& folder = rows[index].virtualPath;
    for (auto it = open.begin(); it != open.end();) {
        it = presetfiles::samePath(*it, folder) ? open.erase(it) : it + 1;
    }
    if (view->row_expanded(path)) {
        open.push_back(folder);
    }
}

void PresetBrowser::onDragDataReceived(const Glib::RefPtr<Gdk::DragContext>& context, int x, int y,
                                       const Gtk::SelectionData& data, guint, guint time)
{
    std::vector<Glib::ustring> paths;
    for (const Glib::ustring& uri : data.get_uris()) {
        try {
            paths.push_back(Glib::filename_to_utf8(Glib::filename_from_uri(uri)));
        } catch (const Glib::Error&) {
        }
    }

    // The drop goes into the folder under the pointer, or the folder of the preset there; bundled
    // presets and the service rows send it to the top level of the user presets.
    Row target;
    target.kind = Kind::Folder;
    target.virtualPath = "${U}";
    int binX = 0;
    int binY = 0;
    view->convert_widget_to_bin_window_coords(x, y, binX, binY);
    const int index = indexAt(binX, binY);
    if (index >= 0 && !rows[index].readOnly) {
        const Row& row = rows[index];
        if (row.kind == Kind::Folder) {
            target = row;
        } else if (row.kind == Kind::Preset) {
            const auto separator = row.virtualPath.rfind('\\');
            if (separator != Glib::ustring::npos) {
                target.virtualPath = row.virtualPath.substr(0, separator);
            }
        }
    }
    context->drag_finish(!paths.empty(), false, time);
    if (!paths.empty()) {
        dropSignal.emit(paths, target);
    }
}

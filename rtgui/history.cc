/*
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2004-2010 Gabor Horvath <hgabor@rawtherapee.com>
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "history.h"

#include <cstdio>

#include "eventmapper.h"
#include "guiutils.h"
#include "multilangmgr.h"
#include "roundedrect.h"
#include "rtimage.h"
#include "widgets/basic/sectionheading.h"

#include "rtengine/procparams.h"
#include "rtscalable.h"

using namespace rtengine;
using namespace rtengine::procparams;


History::History (bool bookmarkSupport) : snapshots (nullptr), chips (nullptr), addChip (nullptr), renameEntry (nullptr), chipTarget (-1), compare (nullptr), listScroll (nullptr), heading (nullptr), folded (false), blistener (nullptr), tpc (nullptr), bmnum (1)
{
    set_orientation(Gtk::ORIENTATION_VERTICAL);

    blistenerLock = false; // sets default that the Before preview will not be locked
    /*
        // fill history event message array
        for (int i = 0; i < NUMOFEVENTS; i++) {
            eventDescrArray[i] = M (Glib::ustring::compose ("HISTORY_MSG_%1", i + 1));
        }
    */
    // History List
    // ~~~~~~~~~~~~
    Gtk::ScrolledWindow* hscrollw = Gtk::manage (new Gtk::ScrolledWindow ());
    hscrollw->set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
    // As tall as its steps: the snapshots follow the last step, the room left stays below them.
    hscrollw->set_propagate_natural_height (true);
    listScroll = hscrollw;

    // Heading like the other sections of the left panel, with "Before / after" on the right. The
    // icon, title and arrow fold the history.
    heading = Gtk::manage (new SectionHeading ("HistoryHeader", "pe-section-history", M ("HISTORY_LABEL"), true, M ("HISTORY_FOLD_TOOLTIP")));
    heading->signalFolded().connect ([this](bool fold) {
        setFolded (fold);
        if (foldListener) {
            foldListener (folded);
        }
    });

    if (bookmarkSupport) {
        compare = Gtk::manage (new Gtk::ToggleButton (M ("EDITOR_COMPARE")));
        compare->set_name ("HistoryCompare");
        compare->set_relief (Gtk::RELIEF_NONE);
        compare->set_tooltip_markup (M ("MAIN_TOOLTIP_TOGGLE"));
        heading->packButton (*compare);
    }

    Gtk::Box* histBox = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL));
    histBox->pack_start (*heading, Gtk::PACK_SHRINK);
    histBox->pack_start (*hscrollw, Gtk::PACK_EXPAND_WIDGET);

    Gtk::Frame* histFrame = Gtk::manage (new Gtk::Frame ());
    histFrame->set_name ("HistoryPanel");
    histFrame->add (*histBox);

    hTreeView = Gtk::manage (new Gtk::TreeView ());
    hTreeView->set_name ("HistoryList");
    hscrollw->add (*hTreeView);
    // A theme with pe_preset_active draws the selected step as one rounded pill across both
    // columns (its CSS makes the cells' own selection transparent), like the applied preset.
    hTreeView->signal_draw().connect ([this](const Cairo::RefPtr<Cairo::Context>& cr) {
        Gdk::RGBA colour;
        Gtk::TreeModel::iterator selected = hTreeView->get_selection()->get_selected ();
        if (!selected || !hTreeView->get_column (0) || !hTreeView->get_style_context()->lookup_color ("pe_preset_active", colour)) {
            return false;
        }
        Gdk::Rectangle cell;
        hTreeView->get_background_area (historyModel->get_path (selected), *hTreeView->get_column (0), cell);
        int x = 0;
        int y = 0;
        hTreeView->convert_bin_window_to_widget_coords (0, cell.get_y(), x, y);
        cr->set_source_rgba (colour.get_red(), colour.get_green(), colour.get_blue(), colour.get_alpha());
        roundedRectPath (cr, x, y, hTreeView->get_allocated_width() - x, cell.get_height(), RTScalable::scalePixelSize (6));
        cr->fill ();
        return false;
    }, false);

    historyModel = Gtk::ListStore::create (historyColumns);
    hTreeView->set_model (historyModel);
    hTreeView->set_headers_visible (false);
    hTreeView->set_hscroll_policy (Gtk::SCROLL_MINIMUM);
    hTreeView->set_vscroll_policy (Gtk::SCROLL_NATURAL);
    hTreeView->set_size_request (80, -1);

    Gtk::CellRendererText *changecrt = Gtk::manage (new Gtk::CellRendererText());
    changecrt->property_ellipsize() = Pango::ELLIPSIZE_END;
    Gtk::CellRendererText *valuecrt  = Gtk::manage (new Gtk::CellRendererText());
    valuecrt->property_ellipsize() = Pango::ELLIPSIZE_END;
    // The dot of the tool's category before the name; the theme gives the colours.
    Gtk::CellRendererText *dotcrt = Gtk::manage (new Gtk::CellRendererText());
    Gtk::TreeView::Column *hviewcol = Gtk::manage (new Gtk::TreeView::Column (""));
    hviewcol->pack_start (*dotcrt, false);
    hviewcol->pack_start (*changecrt, true);
    hviewcol->add_attribute (changecrt->property_markup (), historyColumns.text);
    hviewcol->set_cell_data_func (*dotcrt, [this, dotcrt](Gtk::CellRenderer*, const Gtk::TreeModel::iterator& iter) {
        const Glib::ustring dot = (*iter)[historyColumns.dot];
        Gdk::RGBA colour;
        // A step of no tool (the photo loaded, a preset applied) gets a grey dot, so all names line up.
        const bool shown = hTreeView->get_style_context()->lookup_color (dot.empty() ? Glib::ustring ("pe_text_secondary") : "pe_tint_" + dot, colour);
        // Markup, not the foreground property: GTK drops that one on the selected row.
        char markup[96] = "";
        if (shown) {
            snprintf (markup, sizeof (markup), "<span foreground=\"#%02x%02x%02x\" fgalpha=\"%d%%\">\u25CF</span>",
                      int (colour.get_red() * 255 + 0.5), int (colour.get_green() * 255 + 0.5), int (colour.get_blue() * 255 + 0.5),
                      int ((isUndone (iter) ? 40 : 100) * colour.get_alpha() + 0.5));
        }
        dotcrt->property_markup() = markup;
    });
    hviewcol->set_cell_data_func (*changecrt, [this, changecrt](Gtk::CellRenderer*, const Gtk::TreeModel::iterator& iter) {
        changecrt->property_sensitive() = !isUndone (iter);
    });
    hviewcol->set_expand (true);
    hviewcol->set_resizable (true);
    hviewcol->set_fixed_width (35);
    hviewcol->set_min_width (35);
    hviewcol->set_sizing (Gtk::TREE_VIEW_COLUMN_AUTOSIZE);

    Gtk::TreeView::Column *hviewcol2 = Gtk::manage (new Gtk::TreeView::Column (""));
    hviewcol2->pack_start (*valuecrt, true);
    hviewcol2->add_attribute (valuecrt->property_markup (), historyColumns.value);
    hviewcol2->set_cell_data_func (*valuecrt, [this, valuecrt](Gtk::CellRenderer*, const Gtk::TreeModel::iterator& iter) {
        valuecrt->property_sensitive() = !isUndone (iter);
    });
    // The step's name gets the room. The column takes the cell's minimum width, which for cut text
    // is three characters: a value gets up to eight before it is cut (the preset applied on loading).
    hviewcol2->set_expand (false);
    valuecrt->property_width_chars() = 8;
    hviewcol2->set_resizable (true);
    hviewcol2->set_fixed_width (-1);
    hviewcol2->set_min_width (35);
    hviewcol2->set_sizing (Gtk::TREE_VIEW_COLUMN_AUTOSIZE);
    valuecrt->set_alignment (1.f, 0.f);

    hTreeView->set_has_tooltip (true);
    hTreeView->signal_query_tooltip().connect ( sigc::mem_fun (*this, &History::on_query_tooltip) );
    hTreeView->append_column (*hviewcol);
    hTreeView->append_column (*hviewcol2);

    selchangehist = hTreeView->get_selection()->signal_changed().connect (sigc::mem_fun (*this, &History::historySelectionChanged));
    // Selecting a step changes which of the others are pale, not only the two rows GTK redraws.
    hTreeView->get_selection()->signal_changed().connect ([this]() { hTreeView->queue_draw (); });

    // Snapshots: chips under the history
    // ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

    bookmarkModel = Gtk::ListStore::create (bookmarkColumns);
    pack_start (*histFrame, Gtk::PACK_SHRINK);

    if (bookmarkSupport) {
        chips = Gtk::manage (new Gtk::FlowBox ());
        chips->set_name ("SnapshotChips");
        chips->set_selection_mode (Gtk::SELECTION_NONE);
        chips->set_max_children_per_line (6);
        chips->set_homogeneous (false);
        chips->set_column_spacing (RTScalable::scalePixelSize (4));
        chips->set_row_spacing (RTScalable::scalePixelSize (4));

        addChip = Gtk::manage (new Gtk::Button (M ("SNAPSHOT_ADD")));
        addChip->get_style_context()->add_class ("SnapshotChip");
        addChip->get_style_context()->add_class ("SnapshotAdd");
        addChip->set_relief (Gtk::RELIEF_NONE);
        addChip->set_halign (Gtk::ALIGN_START);
        addChip->set_tooltip_markup (M ("HISTORY_NEWSNAPSHOT_TOOLTIP"));
        addChip->signal_clicked().connect (sigc::mem_fun (*this, &History::addBookmarkPressed));
        chips->add (*addChip);
        // A small grey heading over the chips, in capitals; its size is set here because the
        // window's "* { font-size }" outranks the themes.
        auto* snapshotsTitle = Gtk::manage (new Gtk::Label (M ("SNAPSHOT_HEADING").uppercase ()));
        snapshotsTitle->set_name ("SnapshotsTitle");
        snapshotsTitle->set_halign (Gtk::ALIGN_START);
        Pango::AttrList smaller;
        Pango::Attribute scale = Pango::Attribute::create_attr_scale (0.833333333333333333);
        smaller.insert (scale);
        snapshotsTitle->set_attributes (smaller);

        snapshots = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 0));
        snapshots->set_name ("SnapshotsSection");
        snapshots->pack_start (*snapshotsTitle, Gtk::PACK_SHRINK);
        snapshots->pack_start (*chips, Gtk::PACK_SHRINK);
        pack_start (*snapshots, Gtk::PACK_SHRINK);

        // A new row arrives empty and gets its text in row_changed; renaming only changes a label,
        // so the chip under an open popover or menu is never destroyed by it.
        bookmarkModel->signal_row_inserted().connect ([this](const Gtk::TreeModel::Path&, const Gtk::TreeModel::iterator&) { rebuildChips (); });
        bookmarkModel->signal_row_deleted().connect ([this](const Gtk::TreeModel::Path&) { rebuildChips (); });
        bookmarkModel->signal_row_changed().connect ([this](const Gtk::TreeModel::Path& path, const Gtk::TreeModel::iterator& iter) {
            const int row = path.empty() ? -1 : path[0];
            if (row >= 0 && row < int (chipLabels.size())) {
                const Glib::ustring text = (*iter)[bookmarkColumns.text];
                chipLabels[row]->set_text (text);
                chipLabels[row]->get_parent()->set_tooltip_text (text);
            }
        });

        chipMenu.reset (new Gtk::Menu ());
        Gtk::MenuItem* rename = Gtk::manage (new Gtk::MenuItem (M ("SNAPSHOT_RENAME")));
        rename->signal_activate().connect ([this]() { startRename (chipTarget); });
        Gtk::MenuItem* remove = Gtk::manage (new Gtk::MenuItem (M ("SNAPSHOT_DELETE")));
        remove->signal_activate().connect ([this]() { deleteBookmark (bookmarkAt (chipTarget)); });
        chipMenu->append (*rename);
        chipMenu->append (*remove);
        chipMenu->show_all ();

        // Rename in place: the popover points at the chip but belongs to the row of chips, which
        // lives as long as the history.
        renamePopover.reset (new Gtk::Popover (*chips));
        renamePopover->set_position (Gtk::POS_BOTTOM);
        renameEntry = Gtk::manage (new Gtk::Entry ());
        renameEntry->set_width_chars (16);
        renamePopover->add (*renameEntry);
        renameEntry->show ();
        renameEntry->signal_activate().connect ([this]() {
            const Glib::ustring text = renameEntry->get_text();
            renamePopover->popdown ();
            const Gtk::TreeModel::iterator iter = bookmarkAt (chipTarget);
            if (iter && !text.empty()) {
                (*iter)[bookmarkColumns.text] = text;
            }
        });
    }

    hTreeView->set_grid_lines (Gtk::TREE_VIEW_GRID_LINES_NONE);
    hTreeView->set_enable_search (false);

    show_all_children ();

    // Only folding shows or hides these: the editor's show_all() after its construction would
    // otherwise unfold a history that starts folded.
    listScroll->set_no_show_all (true);
    if (snapshots) {
        snapshots->set_no_show_all (true);
    }
}

void History::setFolded (bool fold)
{
    folded = fold;
    heading->setFolded (fold);
    listScroll->set_visible (!fold);

    if (snapshots) {
        snapshots->set_visible (!fold);
    }
}

Gtk::TreeModel::iterator History::bookmarkAt (int row) const
{
    const Gtk::TreeModel::Children rows = bookmarkModel->children();
    if (row < 0 || row >= int (rows.size())) {
        return Gtk::TreeModel::iterator ();
    }
    return rows[row];
}

void History::rebuildChips ()
{
    if (!chips) {
        return;
    }

    for (Gtk::Widget* child : chips->get_children()) {
        const Gtk::FlowBoxChild* const box = static_cast<Gtk::FlowBoxChild*> (child);
        if (box->get_child() != addChip) {
            gtk_widget_destroy (child->gobj());
        }
    }
    chipLabels.clear ();

    const Gtk::TreeModel::Children rows = bookmarkModel->children();
    int row = 0;
    for (const auto& snapshot : rows) {
        const Glib::ustring text = snapshot[bookmarkColumns.text];
        Gtk::Button* chip = Gtk::manage (new Gtk::Button ());
        chip->get_style_context()->add_class ("SnapshotChip");
        chip->set_relief (Gtk::RELIEF_NONE);
        chip->set_halign (Gtk::ALIGN_START);
        chip->set_tooltip_text (text);
        Gtk::Label* label = Gtk::manage (new Gtk::Label (text));
        label->set_ellipsize (Pango::ELLIPSIZE_END);
        label->set_max_width_chars (14);
        chip->add (*label);
        chipLabels.push_back (label);

        chip->signal_clicked().connect ([this, row]() { applyBookmark (bookmarkAt (row)); });
        // Before the button's own handler: the right button opens the menu, a double click renames.
        chip->signal_button_press_event().connect ([this, row](GdkEventButton* event) -> bool {
            if (event->button == 3 && event->type == GDK_BUTTON_PRESS) {
                chipTarget = row;
                chipMenu->popup_at_pointer (reinterpret_cast<GdkEvent*> (event));
                return true;
            }
            if (event->button == 1 && event->type == GDK_2BUTTON_PRESS) {
                startRename (row);
                return true;
            }
            return false;
        }, false);

        chips->insert (*chip, row);
        ++row;
    }

    // The box itself is shown or hidden by folding only (no_show_all), so its children one by one.
    for (Gtk::Widget* child : chips->get_children()) {
        child->show_all ();
    }
}

void History::startRename (int row)
{
    const Gtk::TreeModel::iterator iter = bookmarkAt (row);
    Gtk::FlowBoxChild* const box = chips ? chips->get_child_at_index (row) : nullptr;
    if (!iter || !box) {
        return;
    }

    chipTarget = row;
    int x = 0;
    int y = 0;
    box->translate_coordinates (*chips, 0, 0, x, y);
    renamePopover->set_pointing_to (Gdk::Rectangle (x, y, box->get_allocated_width(), box->get_allocated_height()));
    const Glib::ustring text = (*iter)[bookmarkColumns.text];
    renameEntry->set_text (text);
    renamePopover->popup ();
    renameEntry->grab_focus ();
    renameEntry->select_region (0, -1);
}

bool History::isUndone (const Gtk::TreeModel::iterator& iter) const
{
    const Gtk::TreeModel::iterator selected = hTreeView->get_selection()->get_selected();
    if (!selected) {
        return false;
    }
    return historyModel->get_path (iter) > historyModel->get_path (selected);
}

void History::initHistory ()
{

    ConnectionBlocker selBlocker (selchangehist);
    historyModel->clear ();
    bookmarkModel->clear ();
}

void History::historySelectionChanged ()
{

    Glib::RefPtr<Gtk::TreeSelection> selection = hTreeView->get_selection();
    Gtk::TreeModel::iterator iter = selection->get_selected();

    if (iter) {
        Gtk::TreeModel::Row row = *iter;

        if (row && tpc) {
            ProcParams pparams = row[historyColumns.params];
            ParamsEdited pe (true);
            pe.locallab.spots.resize(pparams.locallab.spots.size(), LocallabParamsEdited::LocallabSpotEdited(true));
            PartialProfile pp (&pparams, &pe);
            ParamsEdited paramsEdited = row[historyColumns.paramsEdited];

            tpc->profileChange (&pp, EvHistoryBrowsed, row[historyColumns.text], &paramsEdited);
        }

        if (blistener && !blistenerLock) {
            Gtk::TreeModel::Path path = historyModel->get_path (iter);
            path.prev ();
            iter = historyModel->get_iter (path);

            if (blistener && iter) {
                blistener->historyBeforeLineChanged (iter->get_value (historyColumns.params));
            }
        }
    }
}

void History::applyBookmark (const Gtk::TreeModel::iterator& iter)
{
    if (!iter) {
        return;
    }

    const Gtk::TreeModel::Row row = *iter;
    hTreeView->get_selection()->unselect_all ();

    if (tpc) {
        ProcParams pparams = row[bookmarkColumns.params];
        ParamsEdited pe (true);
        pe.locallab.spots.resize(pparams.locallab.spots.size(), LocallabParamsEdited::LocallabSpotEdited(true));
        PartialProfile pp (&pparams, &pe);
        ParamsEdited paramsEdited = row[bookmarkColumns.paramsEdited];
        tpc->profileChange (&pp, EvBookmarkSelected, row[bookmarkColumns.text], &paramsEdited);
    }
}

void History::procParamsChanged(
    const ProcParams* params,
    const ProcEvent& ev,
    const Glib::ustring& descr,
    const ParamsEdited* paramsEdited
)
{
    // to prevent recursion, we filter out the events triggered by the history and events that should not be registered
    if (ev == EvHistoryBrowsed || ev == EvMonitorTransform || descr == "")  {
        return;
    }

    selchangehist.block(true);

    if (ev == EvPhotoLoaded) {
        initHistory();
    }

    // construct formatted list content

    Glib::RefPtr<Gtk::TreeSelection> selection = hTreeView->get_selection();
    Gtk::TreeModel::iterator iter = selection->get_selected();

    // remove all rows after the selection
    if (iter) {
        ++iter;

        while (iter) {
            iter = historyModel->erase(iter);
        }
    }

    // lookup the last remaining item in the list
    const int size = historyModel->children().size();
    Gtk::TreeModel::Row row;

    if (size > 0) {
        row = historyModel->children()[size - 1];
    }

    // if there is no last item or its chev!=ev, create a new one
    if (size == 0 || !row || row[historyColumns.chev] != ev || ev == EvProfileChanged
            || ev == EvLocallabSpotCreated || ev == EvLocallabSpotDeleted) { // Special cases: If Locallab spot is created , deleted or duplicated several times in a row, a new history row is used
        Gtk::TreeModel::Row newrow = * (historyModel->append());
        newrow[historyColumns.text] = ProcEventMapper::getInstance()->getHistoryMsg(ev);
        newrow[historyColumns.value] = g_markup_escape_text (descr.c_str(), -1);
        newrow[historyColumns.chev] = ev;
        newrow[historyColumns.params] = *params;
        newrow[historyColumns.paramsEdited] = paramsEdited ? *paramsEdited : defParamsEdited;
        newrow[historyColumns.dot] = dotProvider ? dotProvider(ev) : Glib::ustring();

        if (ev != EvBookmarkSelected) {
            selection->select(newrow);
        }

        if (blistener && row && !blistenerLock) {
            blistener->historyBeforeLineChanged(row[historyColumns.params]);
        } else if (blistener && size == 0 && !blistenerLock) {
            blistener->historyBeforeLineChanged(newrow[historyColumns.params]);
        }
    } else { // else just update it
        row[historyColumns.value] = g_markup_escape_text(descr.c_str(), -1);
        row[historyColumns.params] = *params;
        row[historyColumns.paramsEdited] = paramsEdited ? *paramsEdited : defParamsEdited;

        if (ev != EvBookmarkSelected) {
            selection->select(row);
        }
    }


    if (!selection->get_selected_rows().empty()) {
        std::vector<Gtk::TreeModel::Path> selp = selection->get_selected_rows();
        hTreeView->scroll_to_row(*selp.begin());
    }

    selchangehist.block(false);
}

void History::clearParamChanges ()
{
    initHistory ();
}

void History::addBookmarkWithText (Glib::ustring text)
{

    // lookup the selected item in the history
    Glib::RefPtr<Gtk::TreeSelection> selection = hTreeView->get_selection();
    Gtk::TreeModel::iterator iter = selection->get_selected();
    Gtk::TreeModel::Row row = *iter;

    if (!row) {
        return;
    }

    // append new row to bookmarks
    Gtk::TreeModel::Row newrow = * (bookmarkModel->append());
    newrow[bookmarkColumns.text] = text;
    ProcParams params = row[historyColumns.params];
    newrow[bookmarkColumns.params] = params;
    ParamsEdited paramsEdited = row[historyColumns.paramsEdited];
    newrow[bookmarkColumns.paramsEdited] = paramsEdited;
}

void History::addBookmarkPressed ()
{

    if (hTreeView->get_selection()->get_selected()) {
        addBookmarkWithText (Glib::ustring::compose ("%1 %2", M ("HISTORY_SNAPSHOT"), bmnum++));
    }
}

void History::deleteBookmark (const Gtk::TreeModel::iterator& iter)
{
    if (!iter) {
        return;
    }

    bookmarkModel->erase (iter);
    // select last item in history
    const int size = historyModel->children().size ();
    if (size > 0) {
        hTreeView->get_selection()->select (historyModel->children()[size - 1]);
    }
}

void History::undo ()
{

    Glib::RefPtr<Gtk::TreeSelection> selection = hTreeView->get_selection();
    Gtk::TreeModel::iterator iter = selection->get_selected();

    if (iter && iter != historyModel->children().begin()) {
        selection->select (--iter);
    } else if (!iter) {
        int size = historyModel->children().size ();

        if (size > 1) {
            selection->select (historyModel->children().operator [] (size - 2));
        }
    }
}

void History::redo ()
{

    Glib::RefPtr<Gtk::TreeSelection> selection = hTreeView->get_selection();
    Gtk::TreeModel::iterator iter = selection->get_selected();

    if (iter) {
        ++iter;

        if (iter != historyModel->children().end()) {
            selection->select (iter);
        }
    } else {
        int size = historyModel->children().size ();

        if (size > 1) {
            selection->select (historyModel->children().operator [] (size - 2));
        }
    }
}

/*
void History::resized (Gtk::Allocation& req)
{
}
*/

bool History::getBeforeLineParams (rtengine::procparams::ProcParams& params)
{

    int size = historyModel->children().size ();

    if (size == 0 || !blistener) {
        return false;
    }

    Gtk::TreeModel::Row row;
    row = historyModel->children()[size == 1 ? 0 : size - 2];
    params = row[historyColumns.params];
    return true;
}

bool History::on_query_tooltip (int x, int y, bool keyboard_tooltip, const Glib::RefPtr<Gtk::Tooltip>& tooltip)
{
    bool displayTooltip = false;

    Gtk::TreeModel::Path path;
    int x2 = -1;
    int y2 = -1;
    hTreeView->convert_widget_to_bin_window_coords (x, y, x2, y2);
    bool hasPath = hTreeView->get_path_at_pos (x2, y2, path);

    if (hasPath) {
        if (path && !path.empty()) {
            Gtk::TreeModel::iterator iter = historyModel->get_iter (path);

            if (iter) {
//                Glib::ustring param, val;
//                iter->get_value<Glib::ustring> (1, param);
//                iter->get_value<Glib::ustring> (2, val);
                const Glib::ustring text = (*iter)[historyColumns.text];
                const Glib::ustring val = (*iter)[historyColumns.value];

                /*
                 *
                 *
                 * Why this doesn't work ???
                 *
                 *
                 *
                Gtk::Label *left = Gtk::manage (new Gtk::Label(param+" :"));
                Gtk::Label *right = Gtk::manage (new Gtk::Label(val));
                right->set_justify(Gtk::JUSTIFY_LEFT);
                Gtk::Box *hbox = Gtk::manage (new Gtk::Box());
                hbox->set_spacing(5);
                hbox->pack_start(*left, Gtk::PACK_SHRINK, 0);
                hbox->pack_start(*right, Gtk::PACK_SHRINK, 0);
                tooltip->set_custom(*hbox);
                */

//               tooltip->set_text (param + " : " + val);
                tooltip->set_text (text + " : " + val);
                displayTooltip = true;
            }
        }
    }

    return displayTooltip;
}

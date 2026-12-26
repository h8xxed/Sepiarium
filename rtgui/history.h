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
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <gtkmm.h>

#include "paramsedited.h"
#include "pparamschangelistener.h"
#include "profilechangelistener.h"

#include "rtengine/rtengine.h"

class SectionHeading;

class HistoryBeforeLineListener
{
public:
    virtual ~HistoryBeforeLineListener() = default;
    virtual void historyBeforeLineChanged(const rtengine::procparams::ProcParams& params) = 0;
};

class History : public Gtk::Box, public PParamsChangeListener
{

public:

    class HistoryColumns : public Gtk::TreeModel::ColumnRecord
    {
    public:
        Gtk::TreeModelColumn<Glib::ustring>  text;
        Gtk::TreeModelColumn<Glib::ustring>  value;
        Gtk::TreeModelColumn<rtengine::procparams::ProcParams>     params;
        Gtk::TreeModelColumn<rtengine::ProcEvent>    chev;
        Gtk::TreeModelColumn<ParamsEdited>     paramsEdited;
        // Colour of the dot before the step (pe_tint_<dot> in the theme), "" for none.
        Gtk::TreeModelColumn<Glib::ustring>  dot;
        HistoryColumns()
        {
            add(text);
            add(value);
            add(chev);
            add(params);
            add(paramsEdited);
            add(dot);
        }
    };
    HistoryColumns historyColumns;
    class BookmarkColumns : public Gtk::TreeModel::ColumnRecord
    {
    public:
        Gtk::TreeModelColumn<Glib::ustring>  text;
        Gtk::TreeModelColumn<rtengine::procparams::ProcParams>     params;
        Gtk::TreeModelColumn<ParamsEdited>     paramsEdited;
        BookmarkColumns()
        {
            add(text);
            add(params);
            add(paramsEdited);
        }
    };
    BookmarkColumns bookmarkColumns;

protected:
    Gtk::TreeView*          hTreeView;
    Glib::RefPtr<Gtk::ListStore> historyModel;

    // The snapshots, shown as chips under the history (only with bookmark support).
    Glib::RefPtr<Gtk::ListStore> bookmarkModel;
    Gtk::Box*               snapshots;  // the "Snapshots" heading and the chips: what folding hides
    Gtk::FlowBox*           chips;
    Gtk::Button*            addChip;
    std::vector<Gtk::Label*> chipLabels;
    std::unique_ptr<Gtk::Menu> chipMenu;
    std::unique_ptr<Gtk::Popover> renamePopover;
    Gtk::Entry*             renameEntry;
    int                     chipTarget;   // row of the snapshot the menu or the rename is for

    Gtk::ToggleButton*      compare;

    // Folding to the heading: the steps' list and the snapshots are hidden.
    Gtk::ScrolledWindow*    listScroll;
    SectionHeading*         heading;
    bool                    folded;
    std::function<void(bool)> foldListener;

    std::function<Glib::ustring(const rtengine::ProcEvent&)> dotProvider;

    sigc::connection        selchangehist;

    HistoryBeforeLineListener * blistener;
    ProfileChangeListener* tpc;
    ParamsEdited defParamsEdited;
    int bmnum;

    bool on_query_tooltip(int x, int y, bool keyboard_tooltip, const Glib::RefPtr<Gtk::Tooltip>& tooltip);
    // Steps after the selected one (undone) are drawn pale.
    bool isUndone(const Gtk::TreeModel::iterator& iter) const;
    // Snapshot of a chip, or an invalid iterator when the row is gone.
    Gtk::TreeModel::iterator bookmarkAt(int row) const;
    void startRename(int row);

public:

    explicit History (bool bookmarkSupport = true);

    void setProfileChangeListener     (ProfileChangeListener* tpc_)
    {
        tpc = tpc_;
    }
    void setHistoryBeforeLineListener (HistoryBeforeLineListener* bll)
    {
        blistener = bll;
    }
    // Gives the colour of the dot of a new step from its event.
    void setDotProvider(std::function<Glib::ustring(const rtengine::ProcEvent&)> provider)
    {
        dotProvider = std::move(provider);
    }
    // Folds the history to its heading ("History" and "Before / after"): the steps and the snapshots
    // are hidden. A click on the heading folds or unfolds it and then tells the listener.
    void setFolded(bool fold);
    bool isFolded() const
    {
        return folded;
    }
    void setFoldListener(std::function<void(bool)> listener)
    {
        foldListener = std::move(listener);
    }
    // "Before / after" in the heading, or nullptr without bookmark support.
    Gtk::ToggleButton* compareButton()
    {
        return compare;
    }

    // pparamschangelistener interface
    void procParamsChanged(
        const rtengine::procparams::ProcParams* params,
        const rtengine::ProcEvent& ev,
        const Glib::ustring& descr,
        const ParamsEdited* paramsEdited = nullptr
    ) override;
    void clearParamChanges () override;

    void historySelectionChanged ();
    void initHistory ();
    // Returns to a snapshot (a click on its chip).
    void applyBookmark (const Gtk::TreeModel::iterator& iter);
    void deleteBookmark (const Gtk::TreeModel::iterator& iter);
    // One chip per snapshot, then "+ Snapshot".
    void rebuildChips ();

    bool getBeforeLineParams (rtengine::procparams::ProcParams& params);

    void addBookmarkWithText (Glib::ustring text);
    void addBookmarkPressed ();

    //void resized (Gtk::Allocation& req);

    void undo ();
    void redo ();

    bool blistenerLock;
    void resetSnapShotNumber()
    {
        bmnum = 1;
    };
};

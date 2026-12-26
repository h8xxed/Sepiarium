// SPDX-License-Identifier: GPL-3.0-or-later
// The heading of a section of the develop panel's left side (navigator, presets, history): a grey
// icon, the bold title, an optional fold arrow, and the section's buttons on the right.
#pragma once

#include <gtkmm.h>

class RTImage;

class SectionHeading : public Gtk::Box
{
public:
    // widgetName ends in "Header" ("HistoryHeader"); the title gets the class with "Title" in its
    // place ("HistoryTitle") and the fold button the name with "Fold" ("HistoryFold"), as the themes
    // expect. A foldable heading folds on a click on its icon, title or arrow.
    SectionHeading(const Glib::ustring& widgetName, const Glib::ustring& iconName,
                   const Glib::ustring& title, bool foldable, const Glib::ustring& foldTooltip = "");

    // Right side, in call order.
    void packButton(Gtk::Widget& button);

    bool isFoldable() const;
    bool isFolded() const;
    // Only the arrow: nothing is sent. Ignored by a heading that does not fold.
    void setFolded(bool folded);
    // After a click, with the new state.
    sigc::signal<void, bool>& signalFolded();
    // "expander-open-small" / "expander-closed-small"; empty for a heading that does not fold.
    Glib::ustring arrowIconName() const;

private:
    RTImage* arrow;
    Glib::ustring arrowName;
    bool foldable;
    bool folded;
    sigc::signal<void, bool> foldedSignal;
};

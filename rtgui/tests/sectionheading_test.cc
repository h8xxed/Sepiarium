// SPDX-License-Identifier: GPL-3.0-or-later
// Checks the heading of the develop panel's left-side sections: names, folding and buttons.
#include "../widgets/basic/sectionheading.h"

#include <iostream>

namespace
{

int checks = 0;
int failures = 0;

void check(bool ok, const char* what, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cout << "FAIL line " << line << ": " << what << std::endl;
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

// The fold button is the heading's first child, as a user clicks it.
void clickFold(SectionHeading& heading)
{
    std::vector<Gtk::Widget*> children = heading.get_children();
    Gtk::Button* fold = children.empty() ? nullptr : dynamic_cast<Gtk::Button*>(children.front());
    if (fold) {
        fold->clicked();
    }
}

} // namespace

int main(int argc, char** argv)
{
    Gtk::Main kit(argc, argv);

    SectionHeading h("HistoryHeader", "pe-section-history", "History", true, "Fold");
    bool got = false;
    bool state = true;
    h.signalFolded().connect([&](bool f) { got = true; state = f; });
    CHECK(h.get_name() == "HistoryHeader");
    CHECK(h.isFoldable() && !h.isFolded());
    CHECK(h.arrowIconName() == "expander-open-small");

    // Programmatic folding changes the arrow and sends nothing.
    h.setFolded(true);
    CHECK(h.isFolded() && !got);
    CHECK(h.arrowIconName() == "expander-closed-small");

    // A click unfolds and tells the listener the new state.
    clickFold(h);
    CHECK(got && !state && !h.isFolded());
    CHECK(h.arrowIconName() == "expander-open-small");
    got = false;
    clickFold(h);
    CHECK(got && state && h.isFolded());

    // The fold button and the title keep the names the themes use.
    std::vector<Gtk::Widget*> children = h.get_children();
    CHECK(!children.empty() && children.front()->get_name() == "HistoryFold");

    SectionHeading n("NavigatorHeader", "pe-section-navigator", "Navigator", false);
    CHECK(!n.isFoldable() && !n.isFolded());
    CHECK(n.arrowIconName().empty());
    n.setFolded(true);
    CHECK(!n.isFolded());
    Gtk::Button b;
    n.packButton(b);
    CHECK(b.get_parent() == &n);
    std::vector<Gtk::Widget*> nchildren = n.get_children();
    CHECK(!nchildren.empty() && nchildren.back() == &b);

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

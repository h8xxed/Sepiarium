// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of viewstriplayout. Built and run by Scripts/test-viewstriplayout.sh.
#include <iostream>
#include <string>

#include "../viewstriplayout.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const char* what, int line)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL line " << line << ": " << what << std::endl;
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

} // namespace

int main()
{
    using viewstriplayout::Control;
    using viewstriplayout::Place;

    // Every old control has exactly one new place; the strip shows the catalog-only ones only with a catalog.
    for (bool cat : {true, false}) {
        for (auto c : viewstriplayout::allLegacyControls()) {
            int inStrip = 0;
            for (const auto& g : viewstriplayout::groups(cat)) {
                for (auto x : g.controls) {
                    inStrip += (x == c);
                }
            }
            const bool strip = viewstriplayout::placeOf(c) == Place::Strip;
            const bool catalogOnly = c == Control::NavPrev || c == Control::NavSync || c == Control::NavNext || c == Control::Filmstrip;
            CHECK(inStrip == (strip && (cat || !catalogOnly) ? 1 : 0));
        }
        for (const auto& g : viewstriplayout::groups(cat)) {
            CHECK(!g.controls.empty());
        }
    }

    CHECK(viewstriplayout::allLegacyControls().size() == 20);
    CHECK(viewstriplayout::placeOf(Control::ZoomAndCompare) == Place::Capsule);
    CHECK(viewstriplayout::placeOf(Control::Export) == Place::Shortcut);
    CHECK(viewstriplayout::placeOf(Control::Queue) == Place::Shortcut);
    CHECK(viewstriplayout::placeOf(Control::Status) == Place::Pill);
    CHECK(viewstriplayout::placeOf(Control::Orientation) == Place::Strip);
    CHECK(std::string(viewstriplayout::groups(true).front().titleKey) == "EDITOR_VIEWSTRIP_PANELS");
    CHECK(std::string(viewstriplayout::groups(true).back().titleKey) == "EDITOR_VIEWSTRIP_BROWSE");
    CHECK(viewstriplayout::groups(true).size() == 5);
    CHECK(viewstriplayout::groups(false).size() == 5); // "Browse" keeps the external editor

    // The place of the filmstrip (top or bottom) is chosen beside its toggle, only with a catalog.
    const auto panels = viewstriplayout::groups(true).front().controls;
    CHECK(panels.size() == 5 && panels[3] == Control::Filmstrip && panels[4] == Control::FilmstripPlace);
    CHECK(viewstriplayout::groups(false).front().controls.size() == 3);
    CHECK(viewstriplayout::placeOf(Control::FilmstripPlace) == Place::Strip);

    // J: both clipping indicators on when neither is on, otherwise both off
    auto t = viewstriplayout::toggleBoth({false, false});
    CHECK(t.highlights && t.shadows);
    t = viewstriplayout::toggleBoth({true, false});
    CHECK(!t.highlights && !t.shadows);
    t = viewstriplayout::toggleBoth({false, true});
    CHECK(!t.highlights && !t.shadows);
    t = viewstriplayout::toggleBoth({true, true});
    CHECK(!t.highlights && !t.shadows);

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

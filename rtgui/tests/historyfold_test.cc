// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of historyfold. Built and run by Scripts/test-historyfold.sh.
#include <iostream>

#include "../historyfold.h"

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
    // Nothing remembered yet: the history gets its own height (here 260) and the navigator and
    // presets the rest; on a short panel the history takes at most 40 %.
    CHECK(historyfold::unfoldedPosition(0, 1000, 260) == 740);
    CHECK(historyfold::unfoldedPosition(-5, 1000, 260) == 740);
    CHECK(historyfold::unfoldedPosition(0, 965, 260) == 705);
    CHECK(historyfold::unfoldedPosition(0, 600, 260) == 360);
    CHECK(historyfold::unfoldedPosition(0, 400, 260) == 240);

    // The user's divider comes back where it was.
    CHECK(historyfold::unfoldedPosition(300, 600, 260) == 300);
    CHECK(historyfold::unfoldedPosition(599, 600, 260) == 599);

    // A divider that no longer fits (the window got smaller) falls back to the default.
    CHECK(historyfold::unfoldedPosition(600, 600, 260) == 360);
    CHECK(historyfold::unfoldedPosition(900, 1000, 260) == 900);
    CHECK(historyfold::unfoldedPosition(1000, 1000, 260) == 740);

    // No height yet.
    CHECK(historyfold::unfoldedPosition(0, 0, 260) == 0);
    CHECK(historyfold::unfoldedPosition(250, 0, 260) == 0);

    // Folded, the divider is pushed past any screen and GTK clamps it above the history's header.
    CHECK(historyfold::foldedPosition >= 100000);

    // Both sections: folded presets put the divider under their heading, whatever the history does.
    CHECK(historyfold::dividerPosition(false, false, 400, 1000, 260) == 400);
    CHECK(historyfold::dividerPosition(false, false, 0, 1000, 260) == 740);
    CHECK(historyfold::dividerPosition(false, true, 400, 1000, 260) == historyfold::foldedPosition);
    CHECK(historyfold::dividerPosition(true, false, 400, 1000, 260) == 0);
    CHECK(historyfold::dividerPosition(true, true, 400, 1000, 260) == 0);

    // Open presets take all the room the window gains; the history keeps its height and grows only
    // under folded presets (both folded, the empty room stays under the history's heading).
    CHECK(historyfold::presetsResize(false) && !historyfold::presetsResize(true));
    CHECK(!historyfold::historyResize(false));
    CHECK(historyfold::historyResize(true));

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

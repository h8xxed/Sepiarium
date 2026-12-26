// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of filmstripplace. Built and run by Scripts/test-filmstripplace.sh.
#include <iostream>
#include <string>

#include "../filmstripplace.h"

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
    using namespace filmstripplace;

    // A divider moved by hand keeps the height of the part that comes first now, so both heights stay.
    CHECK(dividerPosition(true, 120) == 120);
    CHECK(dividerPosition(true, 875) == 875);

    // Otherwise the strip takes its own height and follows the size of the thumbnails.
    CHECK(dividerPosition(false, 120) == NATURAL);

    // Before the first layout there is no height to keep.
    CHECK(dividerPosition(true, 1) == NATURAL);
    CHECK(dividerPosition(true, 0) == NATURAL);

    // The strip leaves room for its scroll bar, also when the bar was never laid out (its height is 1 then).
    CHECK(barHeight(12, 12) == 12);
    CHECK(barHeight(1, 12) == 12);
    CHECK(barHeight(12, 0) == 12);

    // The arrow of the show / hide button points where the strip goes.
    CHECK(std::string(toggleIcon(true, true)) == "panel-to-top");
    CHECK(std::string(toggleIcon(true, false)) == "panel-to-bottom");
    CHECK(std::string(toggleIcon(false, true)) == "panel-to-bottom");
    CHECK(std::string(toggleIcon(false, false)) == "panel-to-top");

    // The command names the place the strip moves to.
    CHECK(std::string(moveKey(true)) == "EDITOR_FILMSTRIP_MOVE_BOTTOM");
    CHECK(std::string(moveKey(false)) == "EDITOR_FILMSTRIP_MOVE_TOP");
    CHECK(std::string(moveIcon(true)) == "pe-filmstrip-bottom");
    CHECK(std::string(moveIcon(false)) == "pe-filmstrip-top");

    std::cout << "filmstripplace: " << (checks - failures) << " passed, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}

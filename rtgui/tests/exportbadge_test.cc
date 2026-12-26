// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of exportbadge. Built and run by Scripts/test-exportbadge.sh.
#include <iostream>
#include <string>

#include "../exportbadge.h"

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
    // An empty queue has no badge, whatever the state.
    CHECK(!exportbadge::badgeFor(0, false).visible);
    CHECK(!exportbadge::badgeFor(-1, true).visible);

    // The count, up to two digits.
    CHECK(exportbadge::badgeFor(1, false).visible);
    CHECK(exportbadge::badgeFor(1, false).text == "1");
    CHECK(exportbadge::badgeFor(99, true).text == "99");
    CHECK(exportbadge::badgeFor(100, true).text == "99+");
    CHECK(exportbadge::badgeFor(5000, false).text == "99+");

    // The running state is carried as is.
    CHECK(exportbadge::badgeFor(3, true).running && !exportbadge::badgeFor(3, false).running);

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

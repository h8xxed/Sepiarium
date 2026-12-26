// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the day groups of the library grid. Built and run by Scripts/test-librarydates.sh.
#include <iostream>
#include <vector>

#include <glibmm/init.h>

#include "../librarydates.h"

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

}

#define CHECK(cond) check((cond), #cond, __LINE__)

using namespace librarydates;

int main()
{
    Glib::init();

    CHECK(dayKey(2026, 12, 6) == 20261206);
    CHECK(previousDay(20260101) == 20251231);
    CHECK(previousDay(20280301) == 20280229);
    CHECK(previousDay(20270301) == 20270228);
    CHECK(previousDay(20261201) == 20261130);
    DayNames n{"Сегодня", "Вчера", "%1 %2 %3", {"января", "февраля", "марта", "апреля", "мая", "июня",
               "июля", "августа", "сентября", "октября", "ноября", "декабря"}};
    CHECK(dayTitle(20261206, 20261206, n) == "Сегодня");
    CHECK(dayTitle(20261205, 20261206, n) == "Вчера");
    CHECK(dayTitle(20251231, 20260101, n) == "Вчера");
    CHECK(dayTitle(20261204, 20261206, n) == "4 декабря 2026");
    auto g = groupByDay({20261206, 20261206, 20261206, 20261205, 20261205, 20261205, 20261205, 20261205, 20261205, 20261205});
    CHECK(g.size() == 2 && g[0].count == 3 && g[1].first == 3 && g[1].count == 7);
    auto l = layoutGroups(g, 5, 100, 40);
    CHECK(l.headerY == std::vector<int>({0, 140}) && l.firstRowY == std::vector<int>({40, 180}) && l.height == 380);
    CHECK(groupByDay({}).empty() && layoutGroups({}, 5, 100, 40).height == 0);

    // Column widths: every day starts in the first column, so a column is as wide as its widest photo
    // counted from the start of each day (P portrait 100, L landscape 150).
    std::vector<int> widths;
    columnWidths({100, 150, 150, 100, 100}, {{20261206, 0, 1}, {20261205, 1, 4}}, 5, widths);
    CHECK(widths == std::vector<int>({150, 150, 100, 100, 0}));
    columnWidths({100, 150, 150, 100, 100, 120}, {{20261206, 0, 6}}, 5, widths);   // one day: as a plain grid
    CHECK(widths == std::vector<int>({120, 150, 150, 100, 100}));

    if (failures) {
        std::cerr << "librarydates: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "librarydates: " << checks << " checks passed" << std::endl;
    return 0;
}

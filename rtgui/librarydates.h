// SPDX-License-Identifier: GPL-3.0-or-later
// Days of the library grid: the key of a day, its title and the layout of the day groups.
// No GTK widgets here, so it can be tested alone.
#pragma once

#include <array>
#include <vector>

#include <glibmm/ustring.h>

namespace librarydates
{

// YYYYMMDD
int dayKey(int year, int month, int day);
// The day before, across months, years and 29 February.
int previousDay(int key);

struct DayGroup {
    int dayKey;
    int first;  // index of the first key of the group
    int count;
};

// Runs of equal keys, in their order: the grid is sorted already.
std::vector<DayGroup> groupByDay(const std::vector<int>& keys);

struct GroupLayout {
    std::vector<int> headerY;
    std::vector<int> firstRowY;
    int height;
};

// Every group starts on a new row below its header.
GroupLayout layoutGroups(const std::vector<DayGroup>& groups, int columns, int rowHeight, int headerHeight);

// Widths of the columns when every group starts in the first column: the widest entry of each column.
// widths holds one width per key of the groups; result gets one width per column (0 if no entry is there).
void columnWidths(const std::vector<int>& widths, const std::vector<DayGroup>& groups, int columns, std::vector<int>& result);

struct DayNames {
    Glib::ustring today, yesterday, format;  // format: %1 day, %2 month, %3 year
    std::array<Glib::ustring, 12> months;
};

// "Today", "Yesterday", otherwise the date written by the format.
Glib::ustring dayTitle(int key, int todayKey, const DayNames& names);

}

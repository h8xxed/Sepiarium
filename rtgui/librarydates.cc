// SPDX-License-Identifier: GPL-3.0-or-later
#include "librarydates.h"

#include <algorithm>

namespace librarydates
{

namespace
{

int daysInMonth(int year, int month)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) {
        return 29;
    }
    return days[month - 1];
}

}

int dayKey(int year, int month, int day)
{
    return year * 10000 + month * 100 + day;
}

int previousDay(int key)
{
    int year = key / 10000;
    int month = key / 100 % 100;
    const int day = key % 100;
    if (day > 1) {
        return key - 1;
    }
    if (month > 1 && month <= 12) {
        --month;
    } else {
        --year;
        month = 12;
    }
    return dayKey(year, month, daysInMonth(year, month));
}

std::vector<DayGroup> groupByDay(const std::vector<int>& keys)
{
    std::vector<DayGroup> groups;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (groups.empty() || groups.back().dayKey != keys[i]) {
            groups.push_back(DayGroup{keys[i], static_cast<int>(i), 0});
        }
        ++groups.back().count;
    }
    return groups;
}

GroupLayout layoutGroups(const std::vector<DayGroup>& groups, int columns, int rowHeight, int headerHeight)
{
    if (columns < 1) {
        columns = 1;
    }
    GroupLayout layout{{}, {}, 0};
    layout.headerY.reserve(groups.size());
    layout.firstRowY.reserve(groups.size());
    for (const auto& group : groups) {
        layout.headerY.push_back(layout.height);
        layout.height += headerHeight;
        layout.firstRowY.push_back(layout.height);
        layout.height += (group.count + columns - 1) / columns * rowHeight;
    }
    return layout;
}

void columnWidths(const std::vector<int>& widths, const std::vector<DayGroup>& groups, int columns, std::vector<int>& result)
{
    if (columns < 1) {
        columns = 1;
    }
    result.assign(columns, 0);
    for (const auto& group : groups) {
        for (int i = 0; i < group.count; ++i) {
            int& column = result[i % columns];
            column = std::max(column, widths[group.first + i]);
        }
    }
}

Glib::ustring dayTitle(int key, int todayKey, const DayNames& names)
{
    if (key == todayKey) {
        return names.today;
    }
    if (key == previousDay(todayKey)) {
        return names.yesterday;
    }
    const int month = key / 100 % 100;
    return Glib::ustring::compose(names.format, key % 100, month >= 1 && month <= 12 ? names.months[month - 1] : Glib::ustring(), key / 10000);
}

}

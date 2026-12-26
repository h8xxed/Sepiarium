// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the tool search text helpers. Built and run by Scripts/test-toolsearch.sh.
#include <iostream>
#include <vector>

#include <glibmm/init.h>

#include "../toolsearch.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const char* what)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << std::endl;
    }
}

std::vector<Glib::ustring> words(std::initializer_list<const char*> list)
{
    std::vector<Glib::ustring> result;
    for (const char* w : list) {
        result.push_back(w);
    }
    return result;
}

}

int main()
{
    Glib::init();

    check(toolsearch::normalize("  Чёткость ") == "четкость", "normalize trims, lowers and folds yo");
    check(toolsearch::normalize("ЭКСПОЗИЦИЯ") == "экспозиция", "normalize lowers Cyrillic");
    check(toolsearch::normalize("Тени  и   света") == "тени и света", "normalize collapses spaces");

    check(toolsearch::matches(words({"четкость", "дымка"}), "четк"), "prefix matches");
    check(!toolsearch::matches(words({"четкость"}), "резк"), "other word does not match");
    check(toolsearch::matches(words({"кривые rgb"}), "rgb"), "substring inside a phrase matches");
    check(toolsearch::matches(words({}), ""), "empty query matches");
    check(!toolsearch::matches(words({}), "x"), "no words, non-empty query");

    if (failures) {
        std::cerr << "toolsearch: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "toolsearch: " << checks << " checks passed" << std::endl;
    return 0;
}

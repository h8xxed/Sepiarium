// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of themechoice. Built and run by Scripts/test-themechoice.sh.
#include <iostream>
#include <set>
#include <string>

#include "../themechoice.h"

namespace
{

int failures = 0;
int checks = 0;

void check(const std::string& got, const std::string& expected, int line)
{
    ++checks;
    if (got != expected) {
        ++failures;
        std::cerr << "FAIL line " << line << ": expected '" << expected << "', got '" << got << "'" << std::endl;
    }
}

#define CHECK(got, expected) check(got, expected, __LINE__)

std::string load(const std::string& chosen, const std::set<std::string>& installed)
{
    return themechoice::themeToLoad(chosen, [&installed](const std::string& name) { return installed.count(name) > 0; });
}

}

int main()
{
    const std::string own = themechoice::OWN;
    const std::string base = themechoice::BASE;

    // The chosen theme, while its file is there.
    CHECK(load("TooWaBlue", {own, base, "TooWaBlue"}), "TooWaBlue");
    CHECK(load(base, {own, base}), base);
    // Its file is gone (removed or renamed by an update): the program's own look, not the plain one.
    CHECK(load("Some older theme", {own, base}), own);
    CHECK(load("", {own, base}), own);
    // Without the own theme the base one remains, as before.
    CHECK(load("Some older theme", {base}), base);
    CHECK(load("Some older theme", {}), base);

    std::cout << "themechoice: " << checks - failures << " passed, " << failures << " failed" << std::endl;
    return failures ? 1 : 0;
}

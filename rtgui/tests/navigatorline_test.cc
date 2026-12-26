// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of navigatorline. Built and run by Scripts/test-navigatorline.sh.
#include <iostream>
#include <string>

#include "../navigatorline.h"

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
    CHECK(navigatorline::nextMode(0) == 1);
    CHECK(navigatorline::nextMode(1) == 2);
    CHECK(navigatorline::nextMode(2) == 0);
    CHECK(navigatorline::nextMode(7) == 0);
    CHECK(navigatorline::nextMode(-1) == 0);

    CHECK(navigatorline::compose(0, "182", "140", "96") == "R 182   G 140   B 96");
    CHECK(navigatorline::compose(1, "30", "47", "71") == "H 30   S 47   V 71");
    CHECK(navigatorline::compose(2, "61", "8", "27") == "L 61   a 8   b 27");
    CHECK(navigatorline::compose(9, "1", "2", "3") == "R 1   G 2   B 3");

    // U+00D7 multiplication sign, U+00B7 middle dot, in UTF-8.
    CHECK(navigatorline::dimensions(3898, 2594, "IMG_1707.CR2") == "3898 \xC3\x97 2594 \xC2\xB7 IMG_1707.CR2");
    CHECK(navigatorline::dimensions(0, 2594, "IMG_1707.CR2") == "IMG_1707.CR2");
    CHECK(navigatorline::dimensions(3898, 2594, "") == "3898 \xC3\x97 2594");

    // Without the pointer over the photo: the mode's letters with en dashes (U+2013).
    CHECK(navigatorline::placeholder(0) == "R \xE2\x80\x93   G \xE2\x80\x93   B \xE2\x80\x93");
    CHECK(navigatorline::placeholder(1) == "H \xE2\x80\x93   S \xE2\x80\x93   V \xE2\x80\x93");
    CHECK(navigatorline::placeholder(2) == "L \xE2\x80\x93   a \xE2\x80\x93   b \xE2\x80\x93");
    CHECK(navigatorline::placeholder(7) == navigatorline::placeholder(0));

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// The filmstrip of «Develop» opens a photo on one click; the library keeps its double click.
#include <cstdio>
#include <string>

#include "../filmstripclick.h"

static int failures = 0;
static int checks = 0;

static void check(bool ok, const char* what)
{
    ++checks;

    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

int main()
{
    using filmstripclick::Action;
    using filmstripclick::onPress;

    // onPress(filmstrip, button, doublePress, shift, ctrl, onEntry)
    check(onPress(true, 1, false, false, false, true) == Action::Open, "filmstrip: one click on a photo opens it");
    check(onPress(true, 1, true, false, false, true) == Action::Ignore, "filmstrip: the second press of a double click opens nothing more");
    check(onPress(true, 1, false, true, false, true) == Action::Default, "filmstrip: Shift+click only selects");
    check(onPress(true, 1, false, false, true, true) == Action::Default, "filmstrip: Ctrl+click only selects");
    check(onPress(true, 1, false, false, false, false) == Action::Default, "filmstrip: a click between photos only clears the selection");
    check(onPress(true, 3, false, false, false, true) == Action::Default, "filmstrip: the right button keeps its menu");
    check(onPress(false, 1, false, false, false, true) == Action::Default, "library: one click selects");
    check(onPress(false, 1, true, false, false, true) == Action::Default, "library: a double click goes the old way (opens)");

    check(filmstripclick::alreadyOpen("C:/a/1.cr2", "C:/a/1.cr2"), "the photo of the editor is not loaded again");
    check(!filmstripclick::alreadyOpen("C:/a/1.cr2", "C:/a/2.cr2"), "another photo is opened");
    check(!filmstripclick::alreadyOpen("", ""), "an empty editor opens anything");

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}

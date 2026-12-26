// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the caption size choice of the develop category bar.
// Built and run by Scripts/test-categorybar.sh.
#include <iostream>

#include "../widgets/developcategorybar.h"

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

}

int main()
{
    using Size = DevelopCategoryBar::CaptionSize;
    // Eight buttons, 349 px: the widths measured in the window with Inter (46 / 42) and Segoe (43).
    check(DevelopCategoryBar::chooseCaptionSize(8, 43, 39, 0, 349) == Size::Normal, "captions that fit keep the normal size");
    check(DevelopCategoryBar::chooseCaptionSize(8, 46, 42, 0, 349) == Size::Small, "captions one step smaller when the normal ones do not fit");
    check(DevelopCategoryBar::chooseCaptionSize(8, 46, 45, 0, 349) == Size::Hidden, "captions hidden when even the small ones do not fit");
    check(DevelopCategoryBar::chooseCaptionSize(8, 43, 39, 2, 349) == Size::Small, "the spacing between buttons counts");
    check(DevelopCategoryBar::chooseCaptionSize(8, 44, 40, 0, 352) == Size::Normal, "an exact fit is a fit");
    check(DevelopCategoryBar::chooseCaptionSize(0, 0, 0, 0, 0) == Size::Normal, "no visible buttons keep the normal size");

    if (failures) {
        std::cerr << "categorybar: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "categorybar: " << checks << " checks passed" << std::endl;
    return 0;
}

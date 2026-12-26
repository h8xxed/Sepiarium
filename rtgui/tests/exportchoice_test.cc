// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of exportchoice. Built and run by Scripts/test-exportchoice.sh.
#include <iostream>
#include <string>

#include "../exportchoice.h"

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

struct Icm {
    std::string outputProfile = "RTv_sRGB_custom";
};

struct P {
    Icm icm;
};

} // namespace

int main()
{
    // AI denoise works in sRGB: the output profile becomes RTv4_sRGB.
    P a;
    exportchoice::applyAiDenoise(a, true);
    CHECK(a.icm.outputProfile == "RTv4_sRGB");

    // Without AI the photo's own output profile stays.
    P b;
    exportchoice::applyAiDenoise(b, false);
    CHECK(b.icm.outputProfile == "RTv_sRGB_custom");

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of presetpreview::reuseMatchedCurve. Built and run by Scripts/test-presetpreviewcurve.sh.
#include <iostream>
#include <vector>

#include "../presetpreviewcurve.h"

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

// The fields of rtengine::procparams::ToneCurveParams the rule reads and writes.
enum class Mode { STD, FILMLIKE };

struct Curve {
    bool histmatching = false;
    bool fromHistMatching = false;
    bool autoexp = false;
    double expcomp = 0.0;
    int brightness = 0;
    int contrast = 0;
    int black = 0;
    Mode curveMode = Mode::STD;
    std::vector<double> curve;
    std::vector<double> curve2;
};

// What the editor holds after it matched the curve to the photo (ImProcCoordinator).
Curve matchedCurrent()
{
    Curve c;
    c.histmatching = true;
    c.fromHistMatching = true;
    c.curveMode = Mode::FILMLIKE;
    c.curve = {4, 0.0, 0.0, 0.5, 0.7, 1.0, 1.0};
    c.curve2 = {0};
    return c;
}

// An "Auto-Matched Curve" preset: matching on, nothing matched yet.
Curve autoMatchedPreset()
{
    Curve c;
    c.histmatching = true;
    c.fromHistMatching = false;
    c.autoexp = true;
    c.expcomp = 0.7;
    c.brightness = 10;
    c.contrast = 20;
    c.black = 30;
    c.curve = {0};
    c.curve2 = {1, 0.0, 0.0, 1.0, 1.0};
    return c;
}

} // namespace

int main()
{
    {
        const Curve current = matchedCurrent();
        Curve merged = autoMatchedPreset();
        CHECK(presetpreview::reuseMatchedCurve(current, merged));
        CHECK(merged.fromHistMatching);
        CHECK(merged.histmatching);
        CHECK(merged.curve == current.curve);
        CHECK(merged.curveMode == Mode::FILMLIKE);
        CHECK(merged.curve2 == current.curve2);
        CHECK(merged.brightness == 0 && merged.contrast == 0 && merged.black == 0);
        CHECK(!merged.autoexp);
        CHECK(merged.expcomp == 0.0); // auto levels were on: the editor zeroes the exposure
    }
    {
        // Auto levels off: the preset's exposure stays.
        const Curve current = matchedCurrent();
        Curve merged = autoMatchedPreset();
        merged.autoexp = false;
        CHECK(presetpreview::reuseMatchedCurve(current, merged));
        CHECK(merged.expcomp == 0.7);
    }
    {
        // The photo has no matched curve: nothing to take.
        Curve current = matchedCurrent();
        current.fromHistMatching = false;
        Curve merged = autoMatchedPreset();
        const Curve before = merged;
        CHECK(!presetpreview::reuseMatchedCurve(current, merged));
        CHECK(merged.curve == before.curve && merged.brightness == before.brightness && !merged.fromHistMatching);

        current = matchedCurrent();
        current.histmatching = false;
        merged = autoMatchedPreset();
        CHECK(!presetpreview::reuseMatchedCurve(current, merged));
        CHECK(merged.curve == before.curve);
    }
    {
        // The preset has its own curve (matching off) or already carries a matched one: left as it is.
        const Curve current = matchedCurrent();
        Curve merged = autoMatchedPreset();
        merged.histmatching = false;
        CHECK(!presetpreview::reuseMatchedCurve(current, merged));
        CHECK(merged.curve == autoMatchedPreset().curve);

        merged = autoMatchedPreset();
        merged.fromHistMatching = true;
        merged.curve = {4, 0.0, 0.0, 0.3, 0.2, 1.0, 1.0};
        CHECK(!presetpreview::reuseMatchedCurve(current, merged));
        CHECK(merged.curve != current.curve);
    }

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

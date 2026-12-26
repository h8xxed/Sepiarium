// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the section table of presets. Built and run by Scripts/test-presetsections.sh.
#include <algorithm>
#include <iostream>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "../presetsections.h"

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

// The section checks of PartialPasteDlg, by member name.
const std::vector<std::string> allChecks = {
    "wb", "exposure", "localcontrast", "sh", "toneEqualizer", "epd", "fattal", "retinex", "pcvignette", "grain", "gradient",
    "labcurve", "colorappearance",
    "spot", "sharpen", "sharpenedge", "sharpenmicro", "impden", "dirpyrden", "defringe", "dirpyreq", "dehaze",
    "wavelet",
    "compressGamut", "icm", "vibrance", "chmixer", "blackwhite", "hsveq", "softlight", "filmSimulation", "rgbcurves",
    "colortoning",
    "distortion", "cacorr", "vignetting", "lcp",
    "coarserot", "finerot", "crop", "cropGuide", "resize", "prsharpening", "framing", "perspective", "commonTrans",
    "metadata", "exifch", "iptc",
    "raw_expos", "raw_black", "raw_ca_autocorrect", "raw_caredblue", "raw_ca_avoid_colourshift", "raw_hotpix_filt",
    "raw_deadpix_filt", "raw_pdaf_lines_filter", "raw_linenoise", "raw_greenthresh", "raw_method", "raw_border",
    "raw_imagenum", "raw_ccSteps", "raw_dcb_iterations", "raw_dcb_enhance", "raw_lmmse_iterations", "raw_pixelshift",
    "df_file", "df_AutoSelect", "ff_file", "ff_AutoSelect", "ff_FromMetaData", "ff_BlurRadius", "ff_BlurType",
    "ff_ClipControl",
    "filmNegative", "captureSharpening", "raw_preprocwb"};

std::set<std::string> allBut(const std::set<std::string>& kept)
{
    std::set<std::string> result;
    for (const auto& name : allChecks) {
        if (!kept.count(name)) {
            result.insert(name);
        }
    }
    return result;
}

Glib::KeyFile fileOf(const char* text)
{
    Glib::KeyFile keyFile;
    keyFile.load_from_data(text);
    return keyFile;
}

}

int main()
{
    const auto defaults = presetsections::defaultUnchecked();
    for (const char* name : {"crop", "resize", "spot", "df_file", "ff_file", "metadata", "coarserot", "commonTrans"}) {
        CHECK(defaults.count(name) == 1);
    }
    for (const char* name : {"exposure", "distortion", "lcp", "wb"}) {
        CHECK(defaults.count(name) == 0);
    }
    for (const auto& name : defaults) {
        CHECK(std::find(allChecks.begin(), allChecks.end(), name) != allChecks.end());
    }

    CHECK(presetsections::split(presetsections::join(defaults)) == defaults);
    CHECK(presetsections::join({"crop", "wb"}) == "crop,wb");
    CHECK(presetsections::split("").empty());
    CHECK(presetsections::split("a,,b") == std::set<std::string>({"a", "b"}));

    // the table: no repeated rows, no Version/General, every check present
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    std::set<std::string> covered;
    bool repeated = false, general = false;
    for (const auto& key : presetsections::sectionKeys) {
        repeated = repeated || !seen.insert(std::make_tuple(key.check, key.group, key.keyPrefix)).second;
        general = general || std::string(key.group) == "Version" || std::string(key.group) == "General";
        covered.insert(key.check);
    }
    CHECK(!repeated);
    CHECK(!general);
    for (const auto& name : allChecks) {
        if (!covered.count(name)) {
            std::cerr << "  not in the table: " << name << std::endl;
        }
        CHECK(covered.count(name) == 1);
    }
    CHECK(covered.size() == allChecks.size());

    // a preset with only the exposure
    CHECK(presetsections::uncheckedFor(fileOf("[Version]\nAppVersion=5.13\n[Exposure]\nCompensation=1\n"), allChecks)
          == allBut({"exposure"}));
    // HLRecovery belongs to the exposure too
    CHECK(presetsections::uncheckedFor(fileOf("[HLRecovery]\nEnabled=true\n"), allChecks) == allBut({"exposure"}));
    // a dark frame alone: its key is not a prefix of the others
    CHECK(presetsections::uncheckedFor(fileOf("[RAW]\nDarkFrame=x.dng\n"), allChecks) == allBut({"df_file"}));
    CHECK(presetsections::uncheckedFor(fileOf("[RAW]\nDarkFrameAuto=true\n"), allChecks) == allBut({"df_AutoSelect"}));
    // keys with a common start: PreBlack0..3, PixelShift…/pixelShift…
    CHECK(presetsections::uncheckedFor(fileOf("[RAW Bayer]\nPreBlack2=1\n"), allChecks) == allBut({"raw_black"}));
    CHECK(presetsections::uncheckedFor(fileOf("[RAW Bayer]\npixelShiftMedian=true\n"), allChecks)
          == allBut({"raw_pixelshift"}));
    CHECK(presetsections::uncheckedFor(fileOf("[RAW X-Trans]\nMethod=3-pass (best)\n"), allChecks)
          == allBut({"raw_method"}));
    // an empty preset: everything off
    CHECK(presetsections::uncheckedFor(fileOf("[Version]\nAppVersion=5.13\n"), allChecks) == allBut({}));

    // a file with every row of the table: nothing off
    Glib::KeyFile everything;
    for (const auto& key : presetsections::sectionKeys) {
        std::string name = key.keyPrefix;
        if (name.empty() || name.back() == '*') {
            if (!name.empty()) {
                name.pop_back();
            }
            name += "X";
        }
        everything.set_string(key.group, name, "1");
    }
    CHECK(presetsections::uncheckedFor(everything, allChecks).empty());

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

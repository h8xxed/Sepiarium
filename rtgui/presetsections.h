// SPDX-License-Identifier: GPL-3.0-or-later
// The section checks of the partial paste dialog seen from a preset file: which checks a new preset
// leaves off by default, how the choice is kept in the options, and which checks a PP3 file uses
// (so that updating a preset starts from the sections it already has). Knows nothing of GTK widgets.
#pragma once

#include <set>
#include <string>
#include <vector>

#include <glibmm/keyfile.h>

namespace presetsections
{

// Off in a new preset: what belongs to one photo (composition, spot removal, dark and flat field
// files, metadata).
inline std::set<std::string> defaultUnchecked()
{
    return {"coarserot", "finerot", "crop", "cropGuide", "resize", "prsharpening", "framing", "perspective",
            "commonTrans", "spot", "df_file", "df_AutoSelect", "ff_file", "ff_AutoSelect", "ff_FromMetaData",
            "ff_BlurRadius", "ff_BlurType", "ff_ClipControl", "metadata", "exifch", "iptc"};
}

inline std::string join(const std::set<std::string>& names)
{
    std::string result;
    for (const auto& name : names) {
        if (!result.empty()) {
            result += ',';
        }
        result += name;
    }
    return result;
}

inline std::set<std::string> split(const std::string& text)
{
    std::set<std::string> result;
    std::string::size_type start = 0;
    while (start <= text.size()) {
        const auto comma = text.find(',', start);
        const auto end = comma == std::string::npos ? text.size() : comma;
        if (end > start) {
            result.insert(text.substr(start, end - start));
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return result;
}

// Which PP3 group and keys a check of PartialPasteDlg writes (ProcParams::save, and which part of
// ParamsEdited PartialPasteDlg::applyPaste leaves out for it). keyPrefix "" is the whole group, a
// trailing '*' any key that starts with the rest, anything else that one key.
struct Key {
    const char* check;
    const char* group;
    const char* keyPrefix;
};

const Key sectionKeys[] = {
    {"wb", "White Balance", ""},
    {"exposure", "Exposure", ""},
    {"exposure", "HLRecovery", ""},
    {"localcontrast", "Local Contrast", ""},
    {"sh", "Shadows & Highlights", ""},
    {"toneEqualizer", "ToneEqualizer", ""},
    {"epd", "EPD", ""},
    {"fattal", "FattalToneMapping", ""},
    {"retinex", "Retinex", ""},
    {"pcvignette", "PCVignette", ""},
    {"grain", "Grain", ""},
    {"gradient", "Gradient", ""},
    {"labcurve", "Luminance Curve", ""},
    {"colorappearance", "Color appearance", ""},
    {"spot", "Spot removal", ""},
    {"sharpen", "Sharpening", ""},
    {"sharpenedge", "SharpenEdge", ""},
    {"sharpenmicro", "SharpenMicro", ""},
    {"impden", "Impulse Denoising", ""},
    {"dirpyrden", "Directional Pyramid Denoising", ""},
    {"defringe", "Defringing", ""},
    {"dirpyreq", "Directional Pyramid Equalizer", ""},
    {"dehaze", "Dehaze", ""},
    {"wavelet", "Wavelet", ""},
    {"compressGamut", "Compression gamut", ""},
    {"icm", "Color Management", ""},
    {"vibrance", "Vibrance", ""},
    {"chmixer", "Channel Mixer", ""},
    {"blackwhite", "Black & White", ""},
    {"hsveq", "HSV Equalizer", ""},
    {"softlight", "SoftLight", ""},
    {"filmSimulation", "Film Simulation", ""},
    {"rgbcurves", "RGB Curves", ""},
    {"colortoning", "ColorToning", ""},
    {"distortion", "Distortion", ""},
    {"cacorr", "CACorrection", ""},
    {"vignetting", "Vignetting Correction", ""},
    {"lcp", "LensProfile", ""},
    {"coarserot", "Coarse Transformation", ""},
    {"finerot", "Rotation", ""},
    {"crop", "Crop", ""},
    {"cropGuide", "CropGuide", ""},
    {"resize", "Resize", ""},
    {"prsharpening", "PostResizeSharpening", ""},
    {"framing", "Framing", ""},
    {"perspective", "Perspective", ""},
    {"commonTrans", "Common Properties for Transformations", ""},
    {"metadata", "MetaData", ""},
    {"exifch", "Exif", ""},
    {"iptc", "IPTC", ""},
    {"raw_expos", "RAW", "PreExposure"},
    {"raw_black", "RAW Bayer", "PreBlack*"},
    {"raw_black", "RAW Bayer", "PreTwoGreen"},
    {"raw_black", "RAW Bayer", "Dehablack"},
    {"raw_black", "RAW X-Trans", "PreBlack*"},
    {"raw_black", "RAW X-Trans", "Dehablackx"},
    {"raw_ca_autocorrect", "RAW", "CA"},
    {"raw_ca_autocorrect", "RAW", "CAAutoIterations"},
    {"raw_caredblue", "RAW", "CARed"},
    {"raw_caredblue", "RAW", "CABlue"},
    {"raw_ca_avoid_colourshift", "RAW", "CAAvoidColourshift"},
    {"raw_hotpix_filt", "RAW", "HotPixelFilter"},
    {"raw_hotpix_filt", "RAW", "HotDeadPixelThresh"},
    {"raw_deadpix_filt", "RAW", "DeadPixelFilter"},
    {"raw_deadpix_filt", "RAW", "HotDeadPixelThresh"},
    {"raw_pdaf_lines_filter", "RAW Bayer", "PDAFLinesFilter"},
    {"raw_linenoise", "RAW Bayer", "LineDenoise*"},
    {"raw_greenthresh", "RAW Bayer", "GreenEqThreshold"},
    {"raw_method", "RAW Bayer", "Method"},
    {"raw_method", "RAW Bayer", "DualDemosaic*"},
    {"raw_method", "RAW X-Trans", "Method"},
    {"raw_method", "RAW X-Trans", "DualDemosaic*"},
    {"raw_border", "RAW Bayer", "Border"},
    {"raw_border", "RAW X-Trans", "Border"},
    {"raw_imagenum", "RAW Bayer", "ImageNum"},
    {"raw_ccSteps", "RAW Bayer", "CcSteps"},
    {"raw_ccSteps", "RAW X-Trans", "CcSteps"},
    {"raw_dcb_iterations", "RAW Bayer", "DCBIterations"},
    {"raw_dcb_enhance", "RAW Bayer", "DCBEnhance"},
    {"raw_lmmse_iterations", "RAW Bayer", "LMMSEIterations"},
    {"raw_pixelshift", "RAW Bayer", "PixelShift*"},
    {"raw_pixelshift", "RAW Bayer", "pixelShift*"},
    {"df_file", "RAW", "DarkFrame"},
    {"df_AutoSelect", "RAW", "DarkFrameAuto"},
    {"ff_file", "RAW", "FlatFieldFile"},
    {"ff_AutoSelect", "RAW", "FlatFieldAutoSelect"},
    {"ff_FromMetaData", "RAW", "FlatFieldFromMetaData"},
    {"ff_BlurRadius", "RAW", "FlatFieldBlurRadius"},
    {"ff_BlurType", "RAW", "FlatFieldBlurType"},
    {"ff_ClipControl", "RAW", "FlatFieldClipControl"},
    {"ff_ClipControl", "RAW", "FlatFieldAutoClipControl"},
    {"filmNegative", "Film Negative", ""},
    {"captureSharpening", "PostDemosaicSharpening", ""},
    {"raw_preprocwb", "RAW Preprocess WB", ""},
};

inline bool matches(const Glib::KeyFile& pp3, const Key& key)
{
    if (!pp3.has_group(key.group)) {
        return false;
    }
    const std::string wanted = key.keyPrefix;
    if (wanted.empty()) {
        return true;
    }
    const bool prefix = wanted.back() == '*';
    const std::string start = prefix ? wanted.substr(0, wanted.size() - 1) : wanted;
    for (const auto& name : pp3.get_keys(key.group)) {
        const std::string k = name;
        if (prefix ? k.compare(0, start.size(), start) == 0 : k == start) {
            return true;
        }
    }
    return false;
}

// The checks of allChecks that the file has nothing for.
inline std::set<std::string> uncheckedFor(const Glib::KeyFile& pp3, const std::vector<std::string>& allChecks)
{
    std::set<std::string> used;
    for (const auto& key : sectionKeys) {
        if (!used.count(key.check) && matches(pp3, key)) {
            used.insert(key.check);
        }
    }
    std::set<std::string> result;
    for (const auto& name : allChecks) {
        if (!used.count(name)) {
            result.insert(name);
        }
    }
    return result;
}

}

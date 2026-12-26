// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstring>
#include <string>
#include <vector>

// Colours of the develop icons: which tint the tile under each category and tool icon gets, and
// which fill the sliders of a category get. Only names are kept here; the theme gives the colours
// (@define-color pe_tint_<name> and slider_fill_<name> in Sepiarium Glass), so other themes,
// which define none of them, keep their look.
namespace toolcolors
{

struct Entry {
    const char* icon;
    const char* colour;
};

// Category tiles first, then the tools in the order of their cards in each category, so that
// neighbouring cards differ.
const Entry tileTints[] = {
    {"pe-cat-light", "amber"},
    {"pe-cat-curves", "blue"},
    {"pe-cat-color", "spectrum"},
    {"pe-cat-detail", "green"},
    {"pe-cat-optics", "teal"},
    {"pe-cat-effects", "crimson"},
    {"pe-cat-masks", "orange"},
    {"pe-cat-raw", "grey"},
    {"pe-cat-favorites", "yellow"},

    // Light
    {"pe-tool-white-balance", "warmcool"},
    {"pe-tool-tone", "amber"},
    {"pe-tool-shadows-highlights", "purple"},
    {"pe-tool-tone-equalizer", "orange"},
    {"pe-tool-local-contrast", "green"},
    {"pe-tool-dehaze", "teal"},
    {"pe-tool-vibrance", "crimson"},

    // Detail
    {"pe-tool-spot", "orange"},
    {"pe-tool-sharpening", "blue"},
    {"pe-tool-sharpen-edge", "teal"},
    {"pe-tool-sharpen-micro", "green"},
    {"pe-tool-impulse-denoise", "purple"},
    {"pe-tool-noise", "amber"},
    {"pe-tool-defringe", "crimson"},
    {"pe-tool-contrast-levels", "teal"},

    // Colour
    {"pe-tool-gamut", "blue"},
    {"pe-tool-channel-mixer", "spectrum"},
    {"pe-tool-black-white", "grey"},
    {"pe-tool-hsv", "magenta"},
    {"pe-tool-film", "amber"},
    {"pe-tool-negative", "purple"},
    {"pe-tool-soft-light", "yellow"},
    {"pe-tool-rgb-curves", "crimson"},
    {"pe-tool-color-toning", "teal"},
    {"pe-tool-color-profile", "blue"},

    // Effects
    {"pe-tool-vignette", "purple"},
    {"pe-tool-grain", "grey"},
    {"pe-tool-gradient", "blue"},
    {"pe-tool-tone-mapping", "amber"},
    {"pe-tool-dynamic-range", "orange"},
    {"pe-tool-lab", "green"},
    {"pe-tool-retinex", "teal"},
    {"pe-tool-color-appearance", "magenta"},
    {"pe-tool-wavelet", "crimson"},

    // Masks
    {"pe-tool-local", "orange"},

    // Optics
    {"pe-tool-crop", "teal"},
    {"pe-tool-resize", "blue"},
    {"pe-tool-lens", "purple"},

    // RAW
    {"pe-tool-capture-sharpening", "blue"},
    {"pe-tool-bayer", "green"},
    {"pe-tool-xtrans", "teal"},
    {"pe-tool-raw-exposure", "amber"},
    {"pe-tool-raw-white-balance", "warmcool"},
    {"pe-tool-preprocess", "grey"},
    {"pe-tool-dark-frame", "purple"},
    {"pe-tool-flat-field", "orange"},
};

// Slider fill of each category. RAW and Favourites have none: RAW keeps the theme's white fill,
// and a tool shown in Favourites keeps the fill of its own category.
const Entry sliderFills[] = {
    {"pe-cat-light", "amber"},
    {"pe-cat-curves", "blue"},
    {"pe-cat-color", "purple"},
    {"pe-cat-detail", "green"},
    {"pe-cat-optics", "teal"},
    {"pe-cat-effects", "crimson"},
    {"pe-cat-masks", "orange"},
};

template<size_t N>
inline const char* find(const Entry (&table)[N], const std::string& icon, const char* otherwise)
{
    for (const Entry& entry : table) {
        if (icon == entry.icon) {
            return entry.colour;
        }
    }
    return otherwise;
}

// Tint of the tile under an icon; an icon missing from the table gets the plain "neutral" tile.
inline const char* tileTint(const std::string& iconName)
{
    return find(tileTints, iconName, "neutral");
}

// Slider fill of a category, or "" to keep the theme's slider_fill.
inline const char* sliderFill(const std::string& categoryIconName)
{
    return find(sliderFills, categoryIconName, "");
}

// Colour of the dot before a history step made by a tool of the category (pe_tint_<name> in the
// theme): the category's slider fill, grey for RAW, "" (no dot) otherwise.
inline const char* historyDot(const std::string& categoryIconName)
{
    if (categoryIconName == "pe-cat-raw") {
        return "grey";
    }
    return sliderFill(categoryIconName);
}

// Name of the theme colour for the first style class of the form fill-<name>, or "".
inline std::string fillColorFromClasses(const std::vector<std::string>& classes)
{
    static const char prefix[] = "fill-";
    const size_t length = sizeof(prefix) - 1;
    for (const std::string& name : classes) {
        if (name.size() > length && name.compare(0, length, prefix) == 0) {
            return "slider_fill_" + name.substr(length);
        }
    }
    return "";
}

// Calls apply(tool) for every tool nested in a tool tree node (field children), at any depth,
// but not for the node itself.
template<typename Tree, typename Apply>
void forEachNested(const Tree& tree, Apply apply)
{
    for (const auto& child : tree.children) {
        apply(child);
        forEachNested(child, apply);
    }
}

// Fill colour of a slider: that of the nearest widget, the slider itself included, whose style
// classes name one (fillColorFromClasses), or "". classesOf(widget) gives the classes of a widget,
// parentOf(widget) its parent or a null pointer.
template<typename Widget, typename Classes, typename Parent>
std::string fillColorOfAncestors(Widget widget, Classes classesOf, Parent parentOf)
{
    for (; widget; widget = parentOf(widget)) {
        const std::string name = fillColorFromClasses(classesOf(widget));
        if (!name.empty()) {
            return name;
        }
    }
    return "";
}

}

// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check that the fonts shipped with the program load and are used for text.
// Built and run by Scripts/test-bundledfonts.sh with the font folder as the argument.
#include <iostream>
#include <string>

#include <cairo.h>
#include <pango/pangocairo.h>

#include "../bundledfonts.h"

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

PangoContext* context()
{
    static PangoContext* ctx = pango_font_map_create_context(pango_cairo_font_map_get_default());
    return ctx;
}

// The description of the font that Pango picks for the description string.
PangoFontDescription* loadedDescription(const char* desc)
{
    PangoFontDescription* request = pango_font_description_from_string(desc);
    PangoFont* font = pango_context_load_font(context(), request);
    pango_font_description_free(request);
    if (!font) {
        return nullptr;
    }
    PangoFontDescription* loaded = pango_font_describe(font);
    g_object_unref(font);
    return loaded;
}

std::string familyOf(const char* desc)
{
    PangoFontDescription* loaded = loadedDescription(desc);
    if (!loaded) {
        return std::string();
    }
    const char* family = pango_font_description_get_family(loaded);
    const std::string result = family ? family : "";
    pango_font_description_free(loaded);
    return result;
}

int weightOf(const char* desc)
{
    PangoFontDescription* loaded = loadedDescription(desc);
    if (!loaded) {
        return 0;
    }
    const int weight = pango_font_description_get_weight(loaded);
    pango_font_description_free(loaded);
    return weight;
}

// The family of the font that a family list uses for the letter "A".
std::string fontsetFamily(const char* desc)
{
    PangoFontDescription* request = pango_font_description_from_string(desc);
    PangoFontset* fontset = pango_context_load_fontset(context(), request, pango_language_from_string("ru"));
    pango_font_description_free(request);
    if (!fontset) {
        return std::string();
    }
    PangoFont* font = pango_fontset_get_font(fontset, 'A');
    std::string result;
    if (font) {
        PangoFontDescription* loaded = pango_font_describe(font);
        const char* family = pango_font_description_get_family(loaded);
        result = family ? family : "";
        pango_font_description_free(loaded);
        g_object_unref(font);
    }
    g_object_unref(fontset);
    return result;
}

bool hasFamily(const char* name)
{
    PangoFontFamily** families = nullptr;
    int count = 0;
    pango_font_map_list_families(pango_cairo_font_map_get_default(), &families, &count);
    bool found = false;
    for (int i = 0; i < count && !found; ++i) {
        found = std::string(pango_font_family_get_name(families[i])) == name;
    }
    g_free(families);
    return found;
}

bool hasChar(const char* desc, gunichar codepoint)
{
    PangoFontDescription* request = pango_font_description_from_string(desc);
    PangoFont* font = pango_context_load_font(context(), request);
    pango_font_description_free(request);
    if (!font) {
        return false;
    }
    const bool result = pango_font_has_char(font, codepoint);
    g_object_unref(font);
    return result;
}

// True when the two descriptions draw the text with different pixels (an italic is slanted).
bool rendersDifferently(const char* descA, const char* descB, const char* text)
{
    const int width = 200;
    const int height = 80;
    std::string pixels[2];
    const char* descs[2] = {descA, descB};
    for (int i = 0; i < 2; ++i) {
        cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_A8, width, height);
        cairo_t* cr = cairo_create(surface);
        PangoLayout* layout = pango_cairo_create_layout(cr);
        PangoFontDescription* request = pango_font_description_from_string(descs[i]);
        pango_layout_set_font_description(layout, request);
        pango_layout_set_text(layout, text, -1);
        cairo_move_to(cr, 10, 5);
        pango_cairo_show_layout(cr, layout);
        cairo_surface_flush(surface);
        const unsigned char* data = cairo_image_surface_get_data(surface);
        pixels[i].assign(reinterpret_cast<const char*>(data), cairo_image_surface_get_stride(surface) * height);
        pango_font_description_free(request);
        g_object_unref(layout);
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
    }
    return pixels[0] != pixels[1];
}

int layoutWidth(const char* desc, const char* text)
{
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t* cr = cairo_create(surface);
    PangoLayout* layout = pango_cairo_create_layout(cr);
    PangoFontDescription* request = pango_font_description_from_string(desc);
    pango_layout_set_font_description(layout, request);
    pango_layout_set_text(layout, text, -1);
    int width = 0;
    pango_layout_get_pixel_size(layout, &width, nullptr);
    pango_font_description_free(request);
    g_object_unref(layout);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return width;
}

}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: bundledfonts_test <font folder>" << std::endl;
        return 2;
    }

    const bool interPreinstalled = hasFamily("Inter");
    if (interPreinstalled) {
        std::cout << "note: Inter is installed in the system, the fallback check is skipped" << std::endl;
    } else {
        check(fontsetFamily("Inter, Segoe UI Variable Text 13") != "Inter", "without the bundled files the family list falls back");
    }

    std::string error;
    check(loadBundledFonts("Z:/no/such/dir", error) == 0, "a missing folder loads nothing");
    check(!error.empty(), "a missing folder reports an error");
    error.clear();

    check(loadBundledFonts(argv[1], error) == 6, "all six bundled files load");
    check(error.empty(), "loading the bundled folder reports no error");
    if (!error.empty()) {
        std::cerr << "error: " << error << std::endl;
    }

    check(hasFamily("Inter"), "family Inter is listed");
    check(hasFamily("Inter Display"), "family Inter Display is listed");
    check(familyOf("Inter 13") == "Inter", "Inter 13 resolves to Inter");
    check(familyOf("Inter Semi-Bold 13") == "Inter", "Inter Semi-Bold resolves to family Inter");
    check(weightOf("Inter Semi-Bold 13") == PANGO_WEIGHT_SEMIBOLD, "Inter Semi-Bold has weight 600");
    check(weightOf("Inter Medium 13") == PANGO_WEIGHT_MEDIUM, "Inter Medium has weight 500");
    check(familyOf("Inter Display Semi-Bold 22") == "Inter Display", "Inter Display Semi-Bold resolves to Inter Display");
    check(fontsetFamily("Inter, Segoe UI Variable Text 13") == "Inter", "the family list of the theme picks Inter");
    check(hasChar("Inter 13", 0x042D) && hasChar("Inter 13", 0x0451) && hasChar("Inter 13", 0x042E), "Inter has Cyrillic letters");
    check(layoutWidth("Inter 13", "Экспозиция 0,00") != layoutWidth("Segoe UI Variable Text 13", "Экспозиция 0,00"), "text is set in Inter, not in Segoe");
    check(rendersDifferently("Inter 40", "Inter Italic 40", "lI1"), "Inter Italic is slanted (the batch add mode sets the number in italic)");

    std::cout << "families: Inter 13 -> " << familyOf("Inter 13")
              << ", Inter Semi-Bold 13 -> " << familyOf("Inter Semi-Bold 13") << " " << weightOf("Inter Semi-Bold 13")
              << ", Inter Display Semi-Bold 22 -> " << familyOf("Inter Display Semi-Bold 22") << std::endl;

    if (failures) {
        std::cerr << "bundledfonts: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "bundledfonts: " << checks << " checks passed" << std::endl;
    return 0;
}

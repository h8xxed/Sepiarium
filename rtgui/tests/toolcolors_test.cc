// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the develop icon colour table. Built and run by Scripts/test-toolcolors.sh.
#include <dirent.h>

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "../toolcolors.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const std::string& what)
{
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << std::endl;
    }
}

bool startsWith(const std::string& s, const char* prefix)
{
    return s.compare(0, std::strlen(prefix), prefix) == 0;
}

bool endsWith(const std::string& s, const char* suffix)
{
    const size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

void neighboursDiffer(const char* category, const std::vector<std::string>& tools)
{
    for (size_t i = 1; i < tools.size(); ++i) {
        const std::string a = toolcolors::tileTint("pe-tool-" + tools[i - 1]);
        const std::string b = toolcolors::tileTint("pe-tool-" + tools[i]);
        check(a != b, std::string(category) + ": " + tools[i - 1] + " and " + tools[i] + " have different tints");
    }
}

}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: toolcolors_test <icon folder>" << std::endl;
        return 2;
    }

    // Every category and tool icon has a colour of its own.
    int icons = 0;
    if (DIR* dir = opendir(argv[1])) {
        while (dirent* entry = readdir(dir)) {
            const std::string file = entry->d_name;
            if ((startsWith(file, "pe-cat-") || startsWith(file, "pe-tool-")) && endsWith(file, ".svg")) {
                ++icons;
                const std::string name = file.substr(0, file.size() - 4);
                check(std::string(toolcolors::tileTint(name)) != "neutral", name + " has a tint");
            }
        }
        closedir(dir);
    }
    check(icons > 50, "more than 50 develop icons were found");

    check(std::string(toolcolors::tileTint("pe-tool-unknown")) == "neutral", "an unknown icon gets the neutral tile");
    check(std::string(toolcolors::tileTint("pe-cat-light")) == "amber", "Light is amber");
    check(std::string(toolcolors::tileTint("pe-cat-color")) == "spectrum", "Colour is the spectrum");
    check(std::string(toolcolors::tileTint("pe-tool-white-balance")) == "warmcool", "white balance goes from cool to warm");

    neighboursDiffer("Light", {"white-balance", "tone", "shadows-highlights", "tone-equalizer", "local-contrast", "dehaze", "vibrance"});
    neighboursDiffer("Detail", {"spot", "sharpening", "sharpen-edge", "sharpen-micro", "impulse-denoise", "noise", "defringe", "contrast-levels"});
    neighboursDiffer("Colour", {"gamut", "channel-mixer", "black-white", "hsv", "film", "negative", "soft-light", "rgb-curves", "color-toning", "color-profile"});
    check(std::string(toolcolors::tileTint("pe-tool-grain")) == "grey", "film grain is grey");
    neighboursDiffer("Effects", {"vignette", "grain", "gradient", "tone-mapping", "dynamic-range", "lab", "retinex", "color-appearance", "wavelet"});
    neighboursDiffer("Optics", {"crop", "resize", "lens"});
    neighboursDiffer("RAW", {"capture-sharpening", "bayer", "xtrans", "raw-exposure", "raw-white-balance", "preprocess", "dark-frame", "flat-field"});

    check(std::string(toolcolors::sliderFill("pe-cat-light")) == "amber", "Light sliders are amber");
    check(std::string(toolcolors::sliderFill("pe-cat-color")) == "purple", "Colour sliders are purple");
    check(std::string(toolcolors::sliderFill("pe-cat-raw")) == "", "RAW sliders keep the theme fill");
    check(std::string(toolcolors::sliderFill("pe-cat-favorites")) == "", "Favourites have no fill of their own");
    check(std::string(toolcolors::sliderFill("pe-cat-unknown")) == "", "an unknown category keeps the theme fill");

    check(std::string(toolcolors::historyDot("pe-cat-light")) == "amber", "a Light step gets an amber dot");
    check(std::string(toolcolors::historyDot("pe-cat-detail")) == "green", "a Detail step gets a green dot");
    check(std::string(toolcolors::historyDot("pe-cat-raw")) == "grey", "a RAW step gets a grey dot");
    check(std::string(toolcolors::historyDot("pe-cat-favorites")) == "", "Favourites give no dot of their own");
    check(std::string(toolcolors::historyDot("x")) == "", "an unknown category gives no dot");

    check(toolcolors::fillColorFromClasses({"ToolCard", "fill-amber"}) == "slider_fill_amber", "the fill class names the colour");
    check(toolcolors::fillColorFromClasses({"enabledTool"}) == "", "no fill class, no colour");
    check(toolcolors::fillColorFromClasses({"fill-"}) == "", "an empty fill class names no colour");

    // A slider finds the fill of the nearest card above it: a nested tool takes it from its top card.
    struct Node {
        std::vector<std::string> classes;
        const Node* parent;
    };
    const Node window{{"background"}, nullptr};
    const Node topCard{{"ToolCard", "fill-amber"}, &window};
    const Node nestedCard{{"ToolCard"}, &topCard};
    const Node slider{{}, &nestedCard};
    const Node innerCard{{"fill-teal"}, &topCard};
    const Node innerSlider{{}, &innerCard};
    const Node looseSlider{{}, &window};
    auto classesOf = [](const Node* node) { return node->classes; };
    auto parentOf = [](const Node* node) { return node->parent; };
    check(toolcolors::fillColorOfAncestors(&slider, classesOf, parentOf) == "slider_fill_amber", "a nested slider takes the fill of its top card");
    check(toolcolors::fillColorOfAncestors(&innerSlider, classesOf, parentOf) == "slider_fill_teal", "the nearest fill wins");
    check(toolcolors::fillColorOfAncestors(&looseSlider, classesOf, parentOf) == "", "a slider outside a card has no fill");
    check(toolcolors::fillColorOfAncestors(static_cast<const Node*>(nullptr), classesOf, parentOf) == "", "no widget, no fill");

    // A nested tool can be a favourite and leave its top card, so every nested tool, at any depth,
    // carries the fill of its category itself.
    struct Tree {
        int id;
        std::vector<Tree> children;
    };
    const Tree lens{1, {{2, {}}, {3, {{4, {}}}}}};
    std::vector<int> visited;
    toolcolors::forEachNested(lens, [&visited](const Tree& tool) { visited.push_back(tool.id); });
    check(visited == std::vector<int>({2, 3, 4}), "every nested tool is visited once, the top tool is not");
    visited.clear();
    toolcolors::forEachNested(Tree{5, {}}, [&visited](const Tree& tool) { visited.push_back(tool.id); });
    check(visited.empty(), "a tool without nested tools visits nothing");

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

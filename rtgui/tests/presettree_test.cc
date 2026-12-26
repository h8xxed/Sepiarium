// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the preset list tree. Built and run by Scripts/test-presettree.sh.
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "../presettree.h"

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

struct FakeEntry {
    Glib::ustring label;
    bool folder;
    unsigned short parentFolderId;
    unsigned short folderId;
};

typedef presettree::Node<FakeEntry> Node;

std::map<int, Glib::ustring> folderPaths = {
    {0, "<<< ROOT >>>"}, {1, "${U}"}, {2, "${U}\\Свадьбы"}, {3, "${G}"}, {4, "${G}\\Pop"}};

auto folderPath = [](int id) { return folderPaths.at(id); };
auto isFolder = [](const FakeEntry* e) { return e->folder; };

std::vector<Glib::ustring> labels(const std::vector<Node>& nodes)
{
    std::vector<Glib::ustring> result;
    for (const auto& n : nodes) {
        result.push_back(n.label);
    }
    return result;
}

typedef std::vector<Glib::ustring> L;

}

int main()
{
    // with the wrapper folders of the store: "My profiles" (${U}) and "Bundled profiles" (${G})
    const FakeEntry mine{"Мои профили", true, 0, 1};
    const FakeEntry b{"Б", false, 1, 0};
    const FakeEntry weddings{"Свадьбы", true, 1, 2};
    const FakeEntry warm{"Тёплый", false, 2, 0};
    const FakeEntry bundled{"Bundled profiles", true, 0, 3};
    const FakeEntry popFolder{"Pop", true, 3, 4};
    const FakeEntry pop1{"Pop 1", false, 4, 0};
    const FakeEntry unclipped{"Unclipped", false, 3, 0};
    const FakeEntry neutral{"(Нейтральный)", false, 0, 0};
    const std::vector<const FakeEntry*> wrapped = {&mine, &b, &weddings, &warm, &bundled, &popFolder, &pop1, &unclipped, &neutral};

    const auto tree = presettree::build(wrapped, folderPath, isFolder, std::vector<Glib::ustring>());
    CHECK(labels(tree) == L({"Свадьбы", "Б", "Bundled profiles"}));
    CHECK(tree.size() == 3 && tree[0].folder && !tree[1].folder && tree[2].folder);
    CHECK(tree.size() == 3 && tree[0].virtualPath == "${U}\\Свадьбы" && tree[0].entry == &weddings);
    CHECK(tree.size() == 3 && tree[0].children.size() == 1 && tree[0].children[0].virtualPath == "${U}\\Свадьбы\\Тёплый");
    CHECK(tree.size() == 3 && tree[1].virtualPath == "${U}\\Б" && !tree[1].readOnly && !tree[1].bundledRoot);
    CHECK(tree.size() == 3 && tree[2].bundledRoot && tree[2].readOnly && tree[2].virtualPath == "${G}");
    CHECK(tree.size() == 3 && labels(tree[2].children) == L({"Pop", "Unclipped"}));
    CHECK(tree.size() == 3 && tree[2].children.size() == 2 && tree[2].children[0].readOnly && tree[2].children[0].children.size() == 1
          && tree[2].children[0].children[0].readOnly && tree[2].children[0].children[0].virtualPath == "${G}\\Pop\\Pop 1");
    CHECK(presettree::countPresets(tree) == 4);

    // bundled presets off: the user entries hang right under ${U}, without a wrapper
    {
        const FakeEntry b2{"Б", false, 1, 0};
        const FakeEntry weddings2{"Свадьбы", true, 1, 2};
        const std::vector<const FakeEntry*> plain = {&b2, &weddings2, &warm, &neutral};
        const auto t = presettree::build(plain, folderPath, isFolder, std::vector<Glib::ustring>());
        CHECK(labels(t) == L({"Свадьбы", "Б"}));
        bool anyBundled = false;
        for (const auto& n : t) {
            anyBundled = anyBundled || n.bundledRoot;
        }
        CHECK(!anyBundled);
    }

    // no presets of the user yet: the folders on disk still show, with their parents
    {
        const auto t = presettree::build(std::vector<const FakeEntry*>(), folderPath, isFolder,
                                         {"${U}\\Пусто", "${U}\\А\\Б"});
        CHECK(labels(t) == L({"А", "Пусто"}));
        CHECK(t.size() == 2 && t[0].folder && t[0].entry == nullptr && t[0].virtualPath == "${U}\\А");
        CHECK(t.size() == 2 && labels(t[0].children) == L({"Б"}) && t[0].children[0].virtualPath == "${U}\\А\\Б");
        CHECK(presettree::countPresets(t) == 0);
    }

    // a folder the store knows and the same one on disk appear once
    {
        const auto t = presettree::build(wrapped, folderPath, isFolder, {"${U}/свадьбы", "${U}\\Новая"});
        CHECK(labels(t) == L({"Новая", "Свадьбы", "Б", "Bundled profiles"}));
    }

    // order: folders first, then presets, each by name ignoring case
    {
        const FakeEntry lowerB{"б", false, 1, 0};
        const FakeEntry upperA{"А", false, 1, 0};
        const FakeEntry folderV{"в", true, 1, 2};
        const auto t = presettree::build(std::vector<const FakeEntry*>({&lowerB, &upperA, &folderV}), folderPath, isFolder,
                                         std::vector<Glib::ustring>());
        CHECK(labels(t) == L({"в", "А", "б"}));
    }

    // search
    {
        const auto found = presettree::filter(tree, "ТЁП");
        CHECK(labels(found) == L({"Свадьбы"}));
        CHECK(found.size() == 1 && labels(found[0].children) == L({"Тёплый"}));
        CHECK(presettree::filter(tree, "нет такого").empty());
        CHECK(labels(presettree::filter(tree, "")) == labels(tree));
        CHECK(presettree::countPresets(presettree::filter(tree, "")) == 4);
        const auto pop = presettree::filter(tree, "pop");
        CHECK(labels(pop) == L({"Bundled profiles"}) && pop[0].bundledRoot);
        CHECK(pop.size() == 1 && labels(pop[0].children) == L({"Pop"}) && labels(pop[0].children[0].children) == L({"Pop 1"}));
    }

    // folders to open after a fill, as tree paths: parents first (GTK opens a row only under an open parent)
    {
        auto folder = [](const char* path, std::vector<Node> children) {
            Node node;
            node.folder = true;
            node.virtualPath = path;
            node.children = children;
            return node;
        };
        Node preset;
        preset.virtualPath = "${U}\\A\\B\\p";
        const std::vector<Node> nested = {
            folder("${U}\\A", {folder("${U}\\A\\B", {preset}), preset}),
            folder("${U}\\C", {}),
        };
        typedef std::vector<std::vector<int>> Paths;
        auto openAB = [](const Glib::ustring& path) { return path == "${U}\\A" || path == "${U}\\A\\B"; };
        CHECK(presettree::openFolderPaths(nested, openAB, false, 1) == Paths({{1}, {1, 0}}));
        auto openB = [](const Glib::ustring& path) { return path == "${U}\\A\\B"; };
        CHECK(presettree::openFolderPaths(nested, openB, false, 0).empty());
        auto none = [](const Glib::ustring&) { return false; };
        CHECK(presettree::openFolderPaths(nested, none, true, 2) == Paths({{2}, {2, 0}, {3}}));
    }

    // "+" offers the folder of the applied preset when it is the user's (ProfileStore gives "/" or "\")
    CHECK(presettree::newPresetFolder("${U}/Свадьбы") == "${U}\\Свадьбы");
    CHECK(presettree::newPresetFolder("${U}\\Свадьбы\\Зима") == "${U}\\Свадьбы\\Зима");
    CHECK(presettree::newPresetFolder("${U}") == "${U}");
    CHECK(presettree::newPresetFolder("${G}\\Pop") == "${U}");
    CHECK(presettree::newPresetFolder("<<< ROOT >>>") == "${U}");
    CHECK(presettree::newPresetFolder("") == "${U}");

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

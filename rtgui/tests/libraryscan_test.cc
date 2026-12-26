// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the folder walk. Built and run by Scripts/test-libraryscan.sh.
#include <chrono>
#include <cstdio>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include <giomm.h>

#include "../libraryscan.h"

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

void touch(const std::string& path)
{
    Glib::file_set_contents(path, "");
}

std::set<std::string> list(const std::string& root, const ScanOptions& o, size_t* explored = nullptr)
{
    std::vector<Glib::ustring> files;
    std::vector<Glib::RefPtr<Gio::File>> folders;
    listImageFiles(root, o, files, &folders);
    if (explored) {
        *explored = folders.size();
    }
    std::set<std::string> names;
    for (const auto& f : files) {
        names.insert(Glib::path_get_basename(f));
    }
    return names;
}

}

#define CHECK(cond) check((cond), #cond, __LINE__)

int main()
{
    Gio::init();
    typedef std::set<std::string> S;

    const std::string root = Glib::build_filename(Glib::get_tmp_dir(), "pe-scan-" + std::to_string(g_get_real_time()));
    g_mkdir_with_parents(Glib::build_filename(root, "sub1", "sub2").c_str(), 0755);
    g_mkdir_with_parents(Glib::build_filename(root, "Фото 2").c_str(), 0755);
    touch(Glib::build_filename(root, "a.CR2"));
    touch(Glib::build_filename(root, "b.jpg"));
    touch(Glib::build_filename(root, "notes.txt"));
    touch(Glib::build_filename(root, "sub1", "c.cr2"));
    touch(Glib::build_filename(root, "sub1", "sub2", "d.NEF"));
    touch(Glib::build_filename(root, "Фото 2", "e.JPG"));

    ScanOptions o{false, false, {"cr2", "jpg", "nef"}, 10, 0};
    CHECK(list(root, o) == (S{"a.CR2", "b.jpg"}));
    o.maxFolders = 100;
    CHECK(list(root, o) == (S{"a.CR2", "b.jpg", "c.cr2", "d.NEF", "e.JPG"}));
    size_t explored = 0;
    list(root, o, &explored);
    CHECK(explored == 4);
    o.maxDepth = 1;
    CHECK(!list(root, o).count("d.NEF"));
    o.maxDepth = 10;
    o.maxFolders = 1;
    CHECK(list(root, o).size() == 3);

    // Export folders hidden from the library walk.
    {
        auto folderSet = [](const ExportSkip& r) { return std::set<std::string>(r.folderNames.begin(), r.folderNames.end()); };
        auto absSet = [](const ExportSkip& r) {
            std::set<std::string> out;
            for (const auto& f : r.folders) {
                out.insert(f.raw());
            }
            return out;
        };
        ExportSkip r = exportSkipRule("%p1/converted/%f", true, "");
        CHECK(folderSet(r) == S{"converted"} && r.folders.empty());
        r = exportSkipRule("%p1\\out\\jpeg\\%f", true, "");
        CHECK(folderSet(r) == S{"out"} && r.folders.empty());
        r = exportSkipRule("%p2/Converted/%f", true, "");
        CHECK(folderSet(r) == S{"converted"});
        r = exportSkipRule("%p1/%d1-x/%f", true, "");
        CHECK(r.folderNames.empty() && r.folders.empty());
        r = exportSkipRule("%f", true, "");
        CHECK(r.folderNames.empty() && r.folders.empty());
        r = exportSkipRule("D:/Exports/%f", true, "");
        CHECK(absSet(r) == S{"D:/Exports"} && r.folderNames.empty());
        r = exportSkipRule("D:/Exports/%d1/%f", true, "");
        CHECK(absSet(r) == S{"D:/Exports"});
        r = exportSkipRule("Exports/%f", true, "");
        CHECK(r.folderNames.empty() && r.folders.empty());
        r = exportSkipRule("%p1/converted/%f", false, "D:/Out");
        CHECK(absSet(r) == S{"D:/Out"} && r.folderNames.empty());
        r = exportSkipRule("%p1/converted/%f", false, "");
        CHECK(r.folderNames.empty() && r.folders.empty());

        const std::string sk = Glib::build_filename(root, "skiptree");
        g_mkdir_with_parents(Glib::build_filename(sk, "converted").c_str(), 0755);
        g_mkdir_with_parents(Glib::build_filename(sk, "sub", "Converted").c_str(), 0755);
        g_mkdir_with_parents(Glib::build_filename(sk, "convertedX").c_str(), 0755);
        touch(Glib::build_filename(sk, "a.cr2"));
        touch(Glib::build_filename(sk, "converted", "a.jpg"));
        touch(Glib::build_filename(sk, "sub", "Converted", "b.jpg"));
        touch(Glib::build_filename(sk, "sub", "d.jpg"));
        touch(Glib::build_filename(sk, "convertedX", "c.jpg"));
        ScanOptions so{false, false, {"cr2", "jpg"}, 10, 100};
        CHECK(list(sk, so) == (S{"a.cr2", "a.jpg", "b.jpg", "d.jpg", "c.jpg"}));
        so.skip.folderNames = {"converted"};
        CHECK(list(sk, so) == (S{"a.cr2", "d.jpg", "c.jpg"}));
        so.skip.folderNames.clear();
        so.skip.folders = {Glib::ustring(Glib::build_filename(sk, "sub"))};
        CHECK(list(sk, so) == (S{"a.cr2", "a.jpg", "c.jpg"}));
        // another spelling: upper case, backslashes, trailing separator
        std::string odd = Glib::build_filename(sk, "SUB") + "\\";
        so.skip.folders = {Glib::ustring(odd)};
        CHECK(list(sk, so) == (S{"a.cr2", "a.jpg", "c.jpg"}));

        // The rule for one folder, as the walk and the sidebar ask it.
        ExportSkip names;
        names.folderNames = {"converted"};
        CHECK(skipsFolder(names, "converted", "D:/Shoot/converted"));
        CHECK(skipsFolder(names, "Converted", "D:/Shoot/Converted"));
        CHECK(!skipsFolder(names, "convertedX", "D:/Shoot/convertedX"));
        CHECK(!skipsFolder(ExportSkip(), "converted", "D:/Shoot/converted"));
        ExportSkip absolute;
        absolute.folders = {"D:/Exports"};
        CHECK(skipsFolder(absolute, "exports", "d:\\EXPORTS\\"));
        CHECK(!skipsFolder(absolute, "sub", "D:/Exports/sub"));
        CHECK(!skipsFolder(absolute, "Exports", "E:/Exports"));

        // The subfolders the sidebar shows: one level, sorted without case, without the export folders.
        typedef std::vector<std::string> V;
        const auto subfolders = [](const std::string& folder, const ScanOptions& options) {
            V out;
            for (const auto& name : listSubfolders(folder, options)) {
                out.push_back(name.raw());
            }
            return out;
        };
        ScanOptions sidebar{false, false, {"cr2", "jpg"}, 20, 5000};
        CHECK(subfolders(sk, sidebar) == (V{"converted", "convertedX", "sub"}));
        sidebar.skip.folderNames = {"converted"};
        CHECK(subfolders(sk, sidebar) == (V{"convertedX", "sub"}));
        CHECK(subfolders(Glib::build_filename(sk, "sub"), sidebar).empty());
        sidebar.skip.folderNames.clear();
        sidebar.skip.folders = {Glib::ustring(Glib::build_filename(sk, "sub"))};
        CHECK(subfolders(sk, sidebar) == (V{"converted", "convertedX"}));
        CHECK(subfolders(Glib::build_filename(sk, "missing"), sidebar).empty());
    }

    // Timing: 50 folders of 100 files.
    const std::string big = Glib::build_filename(root, "big");
    for (int d = 0; d < 50; ++d) {
        const std::string dir = Glib::build_filename(big, "d" + std::to_string(d));
        g_mkdir_with_parents(dir.c_str(), 0755);
        for (int i = 0; i < 100; ++i) {
            touch(Glib::build_filename(dir, "f" + std::to_string(i) + ".cr2"));
        }
    }
    ScanOptions bo{false, false, {"cr2"}, 20, 5000};
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<Glib::ustring> all;
    listImageFiles(big, bo, all, nullptr);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "5000 files listed in " << ms << " ms" << std::endl;
    CHECK(all.size() == 5000 && ms < 1000);

    // clean up
    Glib::spawn_command_line_sync("cmd /c rd /s /q \"" + root + "\"");

    if (failures) {
        std::cerr << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "libraryscan: " << checks << " checks passed" << std::endl;
    return 0;
}

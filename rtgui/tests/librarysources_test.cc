// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the library folder list. Built and run by Scripts/test-librarysources.sh.
#include <iostream>
#include <vector>

#include <glibmm/init.h>

#include "../librarysection.h"
#include "../librarysources.h"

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

}

#define CHECK(cond) check((cond), #cond, __LINE__)

int main()
{
    Glib::init();

    LibrarySources s;
    CHECK(s.add("C:\\Фото").result == LibrarySources::AddResult::Added);
    auto o = s.add("c:/фото/2026/");                      // nested, other case and separators
    CHECK(o.result == LibrarySources::AddResult::AlreadyCovered && o.folder == "C:\\Фото");
    CHECK(s.add("C:\\Фото2").result == LibrarySources::AddResult::Added);   // same prefix, not nested
    CHECK(s.folders().size() == 2);
    s.add("D:\\Архив\\А");
    s.add("D:\\Архив\\Б");
    o = s.add("D:\\Архив");                                // the parent replaces both
    CHECK(o.result == LibrarySources::AddResult::ReplacedNested && o.replaced == 2);
    CHECK(s.folders().back() == "D:\\Архив" && s.folders().size() == 3);
    CHECK(s.coveringFolder("D:\\архив\\Б\\IMG_1.CR2") == "D:\\Архив");
    CHECK(s.coveringFolder("D:\\Архив2\\x.jpg").empty());
    CHECK(LibrarySources::normalize("E:/") == "E:\\");
    CHECK(LibrarySources::normalize("C:\\Фото\\") == "C:\\Фото");
    CHECK(s.add("E:\\").result == LibrarySources::AddResult::Added);
    CHECK(s.add("E:\\DCIM").result == LibrarySources::AddResult::AlreadyCovered);
    CHECK(s.remove("c:\\фото") && !s.remove("C:\\Нет"));
    LibrarySources r;
    r.fromList({"", "C:\\A", "c:\\a\\", "C:\\B"});
    CHECK(r.toList() == std::vector<Glib::ustring>({"C:\\A", "C:\\B"}));

    // Sections of the library: which folders each one opens, and the key kept in options.
    {
        LibrarySources s; s.add("C:\\A"); s.add("E:\\Карта");
        auto up = [](const Glib::ustring& p) { return p != "E:\\Карта"; };
        CHECK(sectionRoots({LibrarySection::All, ""}, s, "", up) == std::vector<Glib::ustring>({"C:\\A"}));
        CHECK(sectionRoots({LibrarySection::Marked, ""}, s, "", up) == std::vector<Glib::ustring>({"C:\\A"}));
        CHECK(sectionRoots({LibrarySection::LastImport, ""}, s, "E:\\Карта", up).empty());
        CHECK(sectionRoots({LibrarySection::LastImport, ""}, s, "C:\\A\\2026", up) == std::vector<Glib::ustring>({"C:\\A\\2026"}));
        CHECK(sectionRoots({LibrarySection::Folder, "C:\\A\\x"}, s, "", up) == std::vector<Glib::ustring>({"C:\\A\\x"}));
        CHECK(sectionKey(parseSectionKey("folder:C:\\Фото")) == "folder:C:\\Фото");
        CHECK(parseSectionKey("что-то").kind == LibrarySection::All);
        CHECK(sectionKey({LibrarySection::Browse, "C:\\B"}) == "all");
    }

    // The count next to the section title: all photos, or the shown ones of all while a filter hides some.
    CHECK(countText(128, 128, "%1 фото", "%1 из %2 фото") == "128 фото");
    CHECK(countText(12, 128, "%1 фото", "%1 из %2 фото") == "12 из 128 фото");
    CHECK(countText(0, 0, "%1 фото", "%1 из %2 фото") == "0 фото");

    if (failures) {
        std::cerr << "librarysources: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "librarysources: " << checks << " checks passed" << std::endl;
    return 0;
}

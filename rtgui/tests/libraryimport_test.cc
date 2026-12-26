// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of import planning and copying. Built and run by Scripts/test-libraryimport.sh.
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#include <giomm.h>
#include <glib/gstdio.h>

#include "../libraryimport.h"

using namespace libraryimport;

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

typedef std::string S;

S join(const S& a, const S& b)
{
    return a + "\\" + b;
}

void mkdirs(const S& dir)
{
    g_mkdir_with_parents(dir.c_str(), 0755);
}

void write(const S& path, size_t size, char fill)
{
    mkdirs(Glib::path_get_dirname(path));
    Glib::file_set_contents(path, std::string(size, fill));
}

bool exists(const S& path)
{
    return Glib::file_test(path, Glib::FILE_TEST_EXISTS);
}

guint64 sizeOf(const S& path)
{
    return Gio::File::create_for_path(path)->query_info("standard::size")->get_size();
}

guint64 mtime(const S& path)
{
    return Gio::File::create_for_path(path)->query_info("time::modified")->get_attribute_uint64("time::modified");
}

void setMtime(const S& path, guint64 t)
{
    Gio::File::create_for_path(path)->set_attribute_uint64("time::modified", t, Gio::FILE_QUERY_INFO_NONE);
}

S contents(const S& path)
{
    return Glib::file_get_contents(path);
}

bool noPartFiles(const S& dir)
{
    try {
        Glib::Dir d(dir);
        for (const auto& name : d) {
            const S p = join(dir, name);
            if (Glib::file_test(p, Glib::FILE_TEST_IS_DIR)) {
                if (!noPartFiles(p)) {
                    return false;
                }
            } else if (name.size() >= 5 && name.compare(name.size() - 5, 5, ".part") == 0) {
                return false;
            }
        }
    } catch (const Glib::Error&) {
    }
    return true;
}

void removeAll(const S& path)
{
    if (Glib::file_test(path, Glib::FILE_TEST_IS_DIR)) {
        try {
            Glib::Dir d(path);
            for (const auto& name : d) {
                removeAll(join(path, name));
            }
        } catch (const Glib::Error&) {
        }
    }
    g_remove(path.c_str());
}

}

int main()
{
    Gio::init();

    // names and plans
    CHECK(destinationFolder("D:\\Изображения\\Sepiarium", 2026, 12, 6, "E:\\DCIM\\Норвегия", "Импорт")
          == "D:\\Изображения\\Sepiarium\\2026\\12-06 Норвегия");
    CHECK(destinationFolder("D:\\P", 2027, 1, 9, "E:\\", "Импорт") == "D:\\P\\2027\\01-09 Импорт"
          && destinationFolder("D:\\P\\", 2027, 1, 9, "E:", "Импорт") == "D:\\P\\2027\\01-09 Импорт"
          && destinationFolder("D:\\P", 2027, 11, 19, "F:/Photos/Trip/", "x") == "D:\\P\\2027\\11-19 Trip"
          && destinationFolder("D:\\P", 2027, 1, 9, "", "Импорт") == "D:\\P\\2027\\01-09 Импорт");
    // name, size and time: a file with all three equal is the same photo (FAT keeps times to 2 s)
    CHECK(planCopy(false, 10, 1000, 0, 0) == CopyPlan::Copy);
    CHECK(planCopy(true, 10, 1000, 10, 1000) == CopyPlan::Skip);
    CHECK(planCopy(true, 10, 1000, 11, 1000) == CopyPlan::CopyRenamed);
    CHECK(planCopy(true, 10, 1000, 10, 1002) == CopyPlan::Skip && planCopy(true, 10, 1000, 10, 998) == CopyPlan::Skip
          && planCopy(true, 10, 1000, 10, 1003) == CopyPlan::CopyRenamed && planCopy(true, 10, 1003, 10, 1000) == CopyPlan::CopyRenamed);

    // what a copy leaves behind: neither photos nor the sidecars of the photos in the same folder
    CHECK(leftOutFiles({"C:\\c\\IMG_1.CR2", "C:\\c\\IMG_2.JPG"},
                       {"C:\\c\\IMG_1.CR2.pp3", "C:\\c\\img_1.xmp", "C:\\c\\IMG_2.JPG.XMP", "C:\\c\\MVI_3.MOV",
                        "C:\\c\\MVI_3.THM", "C:\\c\\IMG_9.xmp", "C:\\d\\IMG_1.CR2.pp3"})
          == std::vector<Glib::ustring>({"C:\\c\\MVI_3.MOV", "C:\\c\\MVI_3.THM", "C:\\c\\IMG_9.xmp", "C:\\d\\IMG_1.CR2.pp3"}));
    CHECK(leftOutFiles({}, {}).empty() && leftOutFiles({"C:\\c\\a.CR2"}, {}).empty());

    // sizes in the summary of the import window
    CHECK(formatSize(3328599654ull, "%1 МБ", "%1 ГБ", ",") == "3,1 ГБ");
    CHECK(formatSize(52428800ull, "%1 МБ", "%1 ГБ", ",") == "50 МБ");
    CHECK(formatSize(0, "%1 MB", "%1 GB", ".") == "0 MB");

    const S root = join(Glib::get_tmp_dir(), "pe-import-" + std::to_string(g_get_real_time()));
    const S src = join(root, "Исходники");
    const S dst = join(root, "Назначение");
    const S src2 = join(root, "big");
    const S dst2 = join(root, "big-out");
    const S src3 = join(root, "gone");
    const S dst3 = join(root, "gone-out");

    ScanOptions scan{false, false, {"cr2", "jpg"}, 20, 5000};
    const std::function<void(int, int, guint64)> noProgress = [](int, int, guint64) {};
    const std::atomic<bool> noCancel(false);

    // src: a.CR2 (100 bytes) with sidecars, sub\b.jpg (50), notes.txt; dst empty
    write(join(src, "a.CR2"), 100, 'a');
    write(join(src, "a.CR2.pp3"), 10, 'p');
    write(join(src, "a.xmp"), 5, 'x');
    write(join(join(src, "подпапка"), "b.jpg"), 50, 'b');
    write(join(src, "notes.txt"), 7, 'n');
    write(join(join(src, "подпапка"), "clip.MOV"), 9, 'v');
    mkdirs(dst);
    setMtime(join(src, "a.CR2"), 1300000000);  // an old date, so equality means the date was kept
    const S originalA = contents(join(src, "a.CR2"));

    auto s = summarize(src, true, scan);
    CHECK(s.files.size() == 2 && s.bytes == 150 && s.subfolders == 1
          && s.files[0] == join(src, "a.CR2") && s.files[1] == join(join(src, "подпапка"), "b.jpg")
          && sidecarsOf(join(src, "a.CR2")).size() == 2);
    CHECK(summarize(src, false, scan).files.size() == 1);
    // the text file and the video stay behind, the sidecars of a.CR2 travel with it; without subfolders only the text
    CHECK(s.leftOut.size() == 2 && summarize(src, false, scan).leftOut == std::vector<Glib::ustring>({join(src, "notes.txt")}));

    auto r1 = copyFiles(s.files, src, dst, noProgress, noCancel);
    CHECK(r1.copied == 2 && r1.skipped == 0 && r1.renamed == 0 && r1.failed == 0 && !r1.cancelled
          && exists(join(join(dst, "подпапка"), "b.jpg")) && exists(join(dst, "a.CR2.pp3")) && exists(join(dst, "a.xmp"))
          && !exists(join(dst, "notes.txt")) && noPartFiles(dst));
    CHECK(mtime(join(dst, "a.CR2")) == mtime(join(src, "a.CR2")) && mtime(join(dst, "a.CR2")) == 1300000000);
    CHECK(contents(join(src, "a.CR2")) == originalA && exists(join(src, "a.CR2.pp3")) && sizeOf(join(dst, "a.CR2")) == 100);

    auto r2 = copyFiles(s.files, src, dst, noProgress, noCancel);
    CHECK(r2.copied == 0 && r2.skipped == 2);

    write(join(dst, "a.CR2"), 90, 'z');  // the same name, another size
    auto r3 = copyFiles(s.files, src, dst, noProgress, noCancel);
    CHECK(r3.renamed == 1 && r3.copied == 0 && r3.skipped == 1
          && exists(join(dst, "a (2).CR2")) && exists(join(dst, "a (2).CR2.pp3")) && exists(join(dst, "a (2).xmp"))
          && sizeOf(join(dst, "a.CR2")) == 90 && sizeOf(join(dst, "a (2).CR2")) == 100
          && freeName(dst, "a.CR2") == "a (3).CR2");

    // adding again must not make "a (3).CR2": the renamed copy is already there
    auto r3b = copyFiles(s.files, src, dst, noProgress, noCancel);
    CHECK(r3b.renamed == 0 && r3b.skipped == 2 && !exists(join(dst, "a (3).CR2")));

    // An export folder of the source is not imported (derived files), but the summary says it stays behind
    const S exported = join(root, "exported");
    write(join(exported, "a.cr2"), 10, 'a');
    write(join(join(exported, "converted"), "a.jpg"), 5, 'j');
    write(join(join(join(exported, "sub"), "Converted"), "b.jpg"), 5, 'j');
    ScanOptions library = scan;
    library.skip.folderNames = {"converted"};
    const auto withExports = summarize(exported, true, library);
    const auto leftHas = [&withExports](const S& path) {
        return std::find(withExports.leftOut.begin(), withExports.leftOut.end(), Glib::ustring(path)) != withExports.leftOut.end();
    };
    CHECK(withExports.files == std::vector<Glib::ustring>({join(exported, "a.cr2")}) && withExports.subfolders == 0);
    CHECK(withExports.leftOut.size() == 2 && leftHas(join(join(exported, "converted"), "a.jpg"))
          && leftHas(join(join(join(exported, "sub"), "Converted"), "b.jpg")));
    // without subfolders nothing below the source is looked at
    CHECK(summarize(exported, false, library).leftOut.empty());

    // src4: first.CR2 + its pp3, second.CR2; cancelled right after the first image is in place
    const S src4 = join(root, "side");
    const S dst4 = join(root, "side-out");
    write(join(src4, "first.CR2"), 30, 'f');
    write(join(src4, "first.CR2.pp3"), 12, 'p');
    write(join(src4, "second.CR2"), 30, 'g');
    mkdirs(dst4);
    auto s4 = summarize(src4, true, scan);
    std::atomic<bool> stop4(false);
    auto r7 = copyFiles(s4.files, src4, dst4,
                        [&](int, int, guint64) { if (exists(join(dst4, "first.CR2"))) { stop4 = true; } }, stop4);
    CHECK(r7.cancelled && r7.copied == 1 && exists(join(dst4, "first.CR2.pp3")) && !exists(join(dst4, "second.CR2"))
          && noPartFiles(dst4));

    // src2: big.CR2 (16 MiB), small.jpg (10 bytes); cancelled in the middle of the first file
    write(join(src2, "big.CR2"), 16u << 20, 'B');
    write(join(src2, "small.jpg"), 10, 's');
    mkdirs(dst2);
    auto s2 = summarize(src2, true, scan);
    std::atomic<bool> stop(false);
    auto r4 = copyFiles(s2.files, src2, dst2,
                        [&](int done, int, guint64 bytes) { if (done == 0 && bytes > 0) { stop = true; } }, stop);
    CHECK(r4.cancelled && r4.copied == 0 && r4.failed == 0 && !exists(join(dst2, "big.CR2")) && noPartFiles(dst2));
    auto r5 = copyFiles(s2.files, src2, dst2, noProgress, noCancel);
    CHECK(r5.copied == 2 && !r5.cancelled && sizeOf(join(dst2, "big.CR2")) == (16u << 20));

    // src3: one.jpg, gone.jpg; gone.jpg disappears after summarize
    write(join(src3, "one.jpg"), 20, '1');
    write(join(src3, "gone.jpg"), 20, '2');
    mkdirs(dst3);
    auto s3 = summarize(src3, true, scan);
    g_remove(join(src3, "gone.jpg").c_str());
    auto r6 = copyFiles(s3.files, src3, dst3, noProgress, noCancel);
    CHECK(r6.copied == 1 && r6.failed == 1 && r6.errors.size() == 1 && noPartFiles(dst3) && exists(join(dst3, "one.jpg")));

    // A card imported again on another day, or from its DCIM folder instead of 100CANON: the photos already under
    // the library root are found in any dated folder and skipped with their sidecars.
    const S lib = join(root, "lib");
    const S dcim = join(join(root, "card"), "DCIM");
    const S canon = join(dcim, "100CANON");
    write(join(canon, "p1.CR2"), 40, '1');
    write(join(canon, "p1.CR2.pp3"), 8, 'p');
    write(join(canon, "p2.CR2"), 41, '2');
    setMtime(join(canon, "p1.CR2"), 1400000000);
    setMtime(join(canon, "p2.CR2"), 1400000100);
    const auto card = summarize(canon, true, scan);

    LibraryIndex empty;
    empty.build(lib, scan); // the root does not exist yet
    const S day1 = join(lib, "2026\\12-06 100CANON");
    auto d1 = copyFiles(card.files, canon, day1, noProgress, noCancel, &empty);
    CHECK(d1.copied == 2 && d1.skipped == 0 && exists(join(day1, "p1.CR2.pp3")));

    LibraryIndex index;
    index.build(lib, scan);
    CHECK(index.holds(join(canon, "p1.CR2")) && index.holds(join(canon, "p2.CR2")) && countHeld(index, card.files) == 2);

    const S day2 = join(lib, "2026\\12-07 100CANON");
    auto d2 = copyFiles(card.files, canon, day2, noProgress, noCancel, &index);
    CHECK(d2.skipped == 2 && d2.copied == 0 && d2.renamed == 0 && d2.failed == 0 && !exists(day2));

    const auto wholeCard = summarize(dcim, true, scan);
    const S sameDay = join(lib, "2026\\12-06 DCIM");
    auto d3 = copyFiles(wholeCard.files, dcim, sameDay, noProgress, noCancel, &index);
    CHECK(d3.skipped == 2 && d3.copied == 0 && !exists(sameDay));

    // The same name in another case, a time within 2 s, a renamed copy of an earlier import: still the same photos.
    const S other = join(root, "other");
    write(join(other, "P1.cr2"), 40, '1');
    setMtime(join(other, "P1.cr2"), 1400000002);
    write(join(other, "p3.CR2"), 30, '3');
    setMtime(join(other, "p3.CR2"), 1400000300);
    write(join(lib, "2025\\01-02 Old\\sub\\p3 (2).CR2"), 30, '3');
    setMtime(join(lib, "2025\\01-02 Old\\sub\\p3 (2).CR2"), 1400000300);
    LibraryIndex again;
    again.build(lib, scan);
    const auto others = summarize(other, true, scan);
    CHECK(countHeld(again, others.files) == 2);
    auto d4 = copyFiles(others.files, other, join(lib, "2026\\12-08 other"), noProgress, noCancel, &again);
    CHECK(d4.skipped == 2 && d4.copied == 0 && !exists(join(lib, "2026\\12-08 other")));

    // The same name and size with another time, or another size: other photos, copied.
    const S later = join(root, "later");
    write(join(later, "p1.CR2"), 40, 'x');
    setMtime(join(later, "p1.CR2"), 1400000003);
    write(join(later, "p2.CR2"), 99, 'y');
    setMtime(join(later, "p2.CR2"), 1400000100);
    const auto laterFiles = summarize(later, true, scan);
    CHECK(countHeld(again, laterFiles.files) == 0);
    const S day4 = join(lib, "2026\\12-09 later");
    auto d5 = copyFiles(laterFiles.files, later, day4, noProgress, noCancel, &again);
    CHECK(d5.copied == 2 && d5.skipped == 0 && sizeOf(join(day4, "p1.CR2")) == 40 && sizeOf(join(day4, "p2.CR2")) == 99);
    // into the folder that holds the first p1.CR2: copied beside it under the next free name
    auto d6 = copyFiles({join(later, "p1.CR2")}, later, day1, noProgress, noCancel);
    CHECK(d6.renamed == 1 && d6.skipped == 0 && exists(join(day1, "p1 (2).CR2")) && contents(join(day1, "p1 (2).CR2")) == S(40, 'x'));

    // A cancelled walk leaves the index incomplete; nothing is taken for a duplicate then.
    std::atomic<bool> cancelled(true);
    LibraryIndex cut;
    cut.build(lib, scan, &cancelled);
    CHECK(!cut.holds(join(canon, "p1.CR2")) && countHeld(cut, card.files) == 0);

    CHECK(!isRemovable("C:\\") && !isRemovable("\\\\server\\share\\x") && !isRemovable(""));

    // FAT keeps local time: a card read across the daylight-saving change shows its photos an hour apart
    CHECK(sameFile(100, 5000000, 100, 5003600) && sameFile(100, 5003601, 100, 5000000) && sameFile(100, 5003599, 100, 5000000)
          && !sameFile(100, 5000000, 100, 5001800) && !sameFile(100, 5000000, 101, 5000000)
          && !sameFile(100, 5000000, 100, 5003603) && !sameFile(100, 5000000, 101, 5003600) && sameFile(100, 5000000, 100, 5000002));
    CHECK(planCopy(true, 10, 1000000, 10, 1003600) == CopyPlan::Skip && planCopy(true, 10, 1000000, 11, 1003600) == CopyPlan::CopyRenamed);

    // a card is a removable drive or one with DCIM at its root (any case); a network path only by its type
    const S cardRoot = join(root, "R");
    const S plainRoot = join(root, "P");
    const S lowerRoot = join(root, "L");
    mkdirs(join(join(cardRoot, "DCIM"), "100CANON"));
    mkdirs(plainRoot);
    write(join(plainRoot, "DCIM"), 3, 'f');  // a file called DCIM is not a camera folder
    mkdirs(join(lowerRoot, "dcim"));
    CHECK(hasCameraFolder(cardRoot) && !hasCameraFolder(plainRoot) && hasCameraFolder(lowerRoot)
          && !hasCameraFolder(join(root, "missing")) && !hasCameraFolder(""));
    CHECK(!looksLikeCard("\\\\server\\share\\x") && !looksLikeCard(""));

    removeAll(root);

    if (failures) {
        std::cerr << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "libraryimport: " << checks << " checks passed" << std::endl;
    return 0;
}

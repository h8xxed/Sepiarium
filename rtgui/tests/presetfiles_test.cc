// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the preset file operations. Built and run by Scripts/test-presetfiles.sh.
#include <iostream>
#include <string>
#include <vector>

#include <giomm.h>
#include <glib/gstdio.h>

#include "../presetfiles.h"

using namespace presetfiles;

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

void write(const S& path, const S& content)
{
    g_mkdir_with_parents(Glib::path_get_dirname(path).c_str(), 0755);
    Glib::file_set_contents(path, content);
}

bool exists(const S& path)
{
    return Glib::file_test(path, Glib::FILE_TEST_EXISTS);
}

const S PP3 = "[Version]\nAppVersion=5.13\nVersion=351\n\n[Exposure]\nCompensation=1\n";

bool deleteForReal(const Glib::RefPtr<Gio::File>& file)
{
    if (file->query_file_type() == Gio::FILE_TYPE_DIRECTORY) {
        auto children = file->enumerate_children("standard::name");
        while (auto info = children->next_file()) {
            deleteForReal(file->get_child(info->get_name()));
        }
    }
    return file->remove();
}

}

int main()
{
    Gio::init();

    // virtual and real paths
    CHECK(realPath("${U}\\Свадьбы\\Тёплый.pp3", "C:\\u", "C:\\g") == "C:\\u\\Свадьбы\\Тёплый.pp3");
    CHECK(realPath("${U}/Свадьбы/Тёплый.pp3", "C:\\u", "C:\\g") == "C:\\u\\Свадьбы\\Тёплый.pp3");
    CHECK(realPath("${G}\\Pop\\Pop 1.pp3", "C:\\u", "C:\\g") == "C:\\g\\Pop\\Pop 1.pp3");
    CHECK(realPath("${U}", "C:\\u", "C:\\g") == "C:\\u");
    CHECK(realPath("D:\\x\\y.pp3", "C:\\u", "C:\\g") == "D:\\x\\y.pp3");
    CHECK(virtualPath("C:\\u\\Свадьбы", "C:\\u") == "${U}\\Свадьбы");
    CHECK(virtualPath("C:/u/Свадьбы/Тёплый.pp3", "C:\\u") == "${U}\\Свадьбы\\Тёплый.pp3");
    CHECK(virtualPath("C:\\u", "C:\\u") == "${U}");
    CHECK(virtualPath("C:\\uu\\x", "C:\\u") == "");
    CHECK(virtualPath("D:\\x", "C:\\u") == "");
    CHECK(samePath("C:\\U\\Свадьбы", "c:/u/Свадьбы"));
    CHECK(!samePath("C:\\u\\a", "C:\\u\\b"));

    // names Windows accepts
    CHECK(validName("Тёплый портрет"));
    CHECK(validName("CONSOLE"));
    CHECK(validName("Pop 1 (2)"));
    CHECK(!validName(""));
    CHECK(!validName("a."));
    CHECK(!validName("a "));
    CHECK(!validName("a/b"));
    CHECK(!validName("a\\b"));
    CHECK(!validName("a:b"));
    CHECK(!validName("a*b") && !validName("a?b") && !validName("a\"b") && !validName("a<b") && !validName("a>b") && !validName("a|b"));
    CHECK(!validName("a\tb"));
    CHECK(!validName("CON"));
    CHECK(!validName("con.pp3"));
    CHECK(!validName("LPT9"));
    CHECK(!validName("com1"));
    CHECK(!validName("Nul.txt"));

    const S root = join(Glib::get_tmp_dir(), "pe-presets-" + std::to_string(g_get_real_time()));
    const S user = join(root, "user");
    g_mkdir_with_parents(user.c_str(), 0755);

    // unique names
    write(join(user, "Тёплый.pp3"), PP3);
    write(join(user, "Тёплый (2).pp3"), PP3);
    CHECK(uniqueName(user, "Тёплый", ".pp3") == "Тёплый (3)");
    CHECK(uniqueName(user, "Холодный", ".pp3") == "Холодный");
    g_mkdir_with_parents(join(user, "Папка").c_str(), 0755);
    CHECK(uniqueName(user, "Папка", "") == "Папка (2)");

    // folders, empty ones too
    g_mkdir_with_parents(join(user, "Пусто").c_str(), 0755);
    g_mkdir_with_parents(join(join(user, "А"), "Б").c_str(), 0755);
    {
        const auto folders = listFolders(user);
        auto has = [&folders](const S& p) {
            for (const auto& f : folders) {
                if (samePath(f, p)) {
                    return true;
                }
            }
            return false;
        };
        CHECK(has(join(user, "Пусто")));
        CHECK(has(join(user, "А")));
        CHECK(has(join(join(user, "А"), "Б")));
        CHECK(!has(user));
        CHECK(folders.size() == 4);
        CHECK(folders.size() == 4 && samePath(folders[0], join(user, "А")) && samePath(folders[1], join(join(user, "А"), "Б")));
    }

    // what a PP3 file is
    write(join(root, "ok.pp3"), PP3);
    write(join(root, "text.pp3"), "just some text");
    write(join(root, "noversion.pp3"), "[Exposure]\nCompensation=1\n");
    CHECK(isPp3(join(root, "ok.pp3")));
    CHECK(!isPp3(join(root, "text.pp3")));
    CHECK(!isPp3(join(root, "noversion.pp3")));
    CHECK(!isPp3(join(root, "missing.pp3")));

    // import: files and folders
    {
        const S src = join(root, "src");
        write(join(src, "Тёплый.pp3"), PP3);
        write(join(src, "Новый.PP3"), PP3);
        write(join(src, "notes.txt"), "x");
        write(join(src, "Битый.pp3"), "nonsense");
        const ImportResult r = importFiles({join(src, "Тёплый.pp3"), join(src, "Новый.PP3"), join(src, "notes.txt"), join(src, "Битый.pp3")}, user);
        CHECK(r.added == 2);
        CHECK(r.skipped == 2);
        CHECK(exists(join(user, "Тёплый (3).pp3")));
        CHECK(exists(join(user, "Новый.PP3")) || exists(join(user, "Новый.pp3")));

        const S pack = join(root, "Набор");
        write(join(pack, "Один.pp3"), PP3);
        write(join(join(pack, "Вложенная"), "Два.pp3"), PP3);
        write(join(pack, "readme.txt"), "x");
        const ImportResult r2 = importFiles({pack}, user);
        CHECK(r2.added == 2);
        CHECK(r2.skipped == 1);
        CHECK(exists(join(join(user, "Набор"), "Один.pp3")));
        CHECK(exists(join(join(join(user, "Набор"), "Вложенная"), "Два.pp3")));
        CHECK(countPresets(join(user, "Набор")) == 2);
    }

    // export: a file and a whole folder
    {
        const S out = join(root, "out");
        g_mkdir_with_parents(out.c_str(), 0755);
        Glib::ustring error;
        CHECK(copyTree(join(user, "Тёплый.pp3"), out, error));
        CHECK(exists(join(out, "Тёплый.pp3")));
        CHECK(copyTree(join(user, "Тёплый.pp3"), out, error));
        CHECK(exists(join(out, "Тёплый (2).pp3")));
        CHECK(copyTree(join(user, "Набор"), out, error));
        CHECK(exists(join(join(join(out, "Набор"), "Вложенная"), "Два.pp3")));
    }

    // rename and move keep the file when the name is taken
    {
        Glib::ustring newPath, error;
        CHECK(rename(join(user, "Тёплый (2).pp3"), "Мягкий", newPath, error));
        CHECK(samePath(newPath, join(user, "Мягкий.pp3")));
        CHECK(exists(join(user, "Мягкий.pp3")) && !exists(join(user, "Тёплый (2).pp3")));
        CHECK(!rename(join(user, "Мягкий.pp3"), "Тёплый", newPath, error));
        CHECK(exists(join(user, "Мягкий.pp3")));
        CHECK(error == "Тёплый");
        CHECK(rename(join(user, "Пусто"), "Пустая", newPath, error));
        CHECK(exists(join(user, "Пустая")));

        write(join(join(user, "Свадьбы"), "Тёплый.pp3"), PP3);
        CHECK(!move(join(user, "Тёплый.pp3"), join(user, "Свадьбы"), newPath, error));
        CHECK(exists(join(user, "Тёплый.pp3")));
        CHECK(move(join(user, "Мягкий.pp3"), join(user, "Свадьбы"), newPath, error));
        CHECK(samePath(newPath, join(join(user, "Свадьбы"), "Мягкий.pp3")));
        CHECK(exists(join(join(user, "Свадьбы"), "Мягкий.pp3")));

        CHECK(makeFolder(user, "Венчание", newPath, error));
        CHECK(Glib::file_test(join(user, "Венчание"), Glib::FILE_TEST_IS_DIR));
        CHECK(!makeFolder(user, "Венчание", newPath, error));
    }

    // a preset and a folder of the same name take each other's name
    {
        Glib::ustring newPath, error;
        write(join(user, "Пара.pp3"), PP3);
        CHECK(!makeFolder(user, "Пара", newPath, error));
        CHECK(!Glib::file_test(join(user, "Пара"), Glib::FILE_TEST_IS_DIR));
        CHECK(!rename(join(user, "Тёплый.pp3"), "Венчание", newPath, error));
        CHECK(exists(join(user, "Тёплый.pp3")) && !exists(join(user, "Венчание.pp3")));
        CHECK(!rename(join(user, "Венчание"), "Пара", newPath, error));
        CHECK(Glib::file_test(join(user, "Венчание"), Glib::FILE_TEST_IS_DIR));
        CHECK(uniqueName(user, "Венчание", ".pp3") == "Венчание (2)");
        CHECK(uniqueName(user, "Пара", "") == "Пара (2)");
        CHECK(nameTaken(user, "Пара") && nameTaken(user, "Пара.pp3") && nameTaken(user, "Венчание.pp3"));
        CHECK(!nameTaken(user, "Никто"));

        g_mkdir_with_parents(join(join(user, "Свадьбы"), "Пара").c_str(), 0755);
        CHECK(!move(join(user, "Пара.pp3"), join(user, "Свадьбы"), newPath, error));
        CHECK(exists(join(user, "Пара.pp3")));
        g_mkdir_with_parents(join(user, "Мягкий").c_str(), 0755);
        CHECK(!move(join(user, "Мягкий"), join(user, "Свадьбы"), newPath, error));
        CHECK(Glib::file_test(join(user, "Мягкий"), Glib::FILE_TEST_IS_DIR));
    }

    // remove through a remover (the test deletes for real; the program moves to the Recycle Bin)
    {
        Glib::ustring error;
        CHECK(remove(join(user, "Тёплый (3).pp3"), deleteForReal, error));
        CHECK(!exists(join(user, "Тёплый (3).pp3")));
        CHECK(remove(join(user, "Набор"), deleteForReal, error));
        CHECK(!exists(join(user, "Набор")));
    }

    // references to presets: a virtual path without the extension
    CHECK(rewriteReference("${U}\\Свадьбы\\Тёплый", "${U}\\Свадьбы\\Тёплый", "${U}\\Тёплый 2", false) == "${U}\\Тёплый 2");
    CHECK(rewriteReference("${U}/Свадьбы/Тёплый", "${U}\\Свадьбы", "${U}\\Венчание", true) == "${U}\\Венчание\\Тёплый");
    CHECK(rewriteReference("${U}\\Тёплый", "${U}\\Свадьбы\\Тёплый", "${U}\\Х", false) == "${U}\\Тёплый");
    CHECK(rewriteReference("${U}\\Свадьбы 2\\X", "${U}\\Свадьбы", "${U}\\В", true) == "${U}\\Свадьбы 2\\X");
    CHECK(rewriteReference("${G}\\Pop\\Pop 1", "${U}\\Pop", "${U}\\В", true) == "${G}\\Pop\\Pop 1");
    CHECK(refersTo("${U}\\Свадьбы\\Тёплый", "${U}\\Свадьбы\\Тёплый", false));
    CHECK(refersTo("${U}/Свадьбы/Тёплый", "${U}\\Свадьбы", true));
    CHECK(!refersTo("${U}\\Тёплый", "${U}\\Свадьбы\\Тёплый", false));
    CHECK(!refersTo("${U}\\Свадьбы 2\\X", "${U}\\Свадьбы", true));
    // a preset and a folder of the same name (made outside the program) keep their own references
    CHECK(rewriteReference("${U}\\Свадьбы\\Тёплый", "${U}\\Свадьбы", "${U}\\Свадьбы старый", false) == "${U}\\Свадьбы\\Тёплый");
    CHECK(rewriteReference("${U}\\Свадьбы", "${U}\\Свадьбы", "${U}\\Венчание", true) == "${U}\\Свадьбы");
    CHECK(!refersTo("${U}\\Свадьбы\\Тёплый", "${U}\\Свадьбы", false));
    CHECK(!refersTo("${U}\\Свадьбы", "${U}\\Свадьбы", true));

    deleteForReal(Gio::File::create_for_path(root));

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// The file filter of «Add photos → Choose photos…»: one "*.ext" pattern per retained extension, and the
// chosen files split into photos and the rest, the way a drop on the window splits them.
#include <cstdio>
#include <string>
#include <vector>

#include "../photopatterns.h"

static int failures = 0;
static int checks = 0;

static void check(bool ok, const char* what)
{
    ++checks;

    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

int main()
{
    using V = std::vector<std::string>;

    check(photopatterns::patterns({"cr2", "jpg", "nef"}) == V{"*.cr2", "*.jpg", "*.nef"}, "one pattern per extension, in order");
    check(photopatterns::patterns({".dng"}) == V{"*.dng"}, "a leading dot is dropped");
    check(photopatterns::patterns({"CR3"}) == V{"*.cr3"}, "lowercase");
    check(photopatterns::patterns({"jpg", "", "JPG", ".jpg", "tif"}) == V{"*.jpg", "*.tif"}, "empty and repeated extensions are skipped");
    check(photopatterns::patterns({}).empty(), "no extensions, no patterns");

    const auto isPhoto = [](const std::string& path) {
        return path.size() > 4 && (path.compare(path.size() - 4, 4, ".cr2") == 0 || path.compare(path.size() - 4, 4, ".jpg") == 0);
    };
    V photos{"stale"};
    V others{"stale"};
    photopatterns::split({"C:/a/1.cr2", "C:/a/clip.mp4", "C:/a/2.jpg", "C:/a/notes.txt"}, isPhoto, photos, others);
    check(photos == V{"C:/a/1.cr2", "C:/a/2.jpg"}, "photos keep their order");
    check(others == V{"C:/a/clip.mp4", "C:/a/notes.txt"}, "the rest is reported, not added");
    photopatterns::split({}, isPhoto, photos, others);
    check(photos.empty() && others.empty(), "nothing chosen clears both lists");

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}

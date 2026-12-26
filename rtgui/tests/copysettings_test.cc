// SPDX-License-Identifier: GPL-3.0-or-later
// «Скопировать настройки» / «Вставить настройки»: the keys, the right button over the photo in
// «Проявка», when the menu items work, and which groups the copy dialog leaves off when it opens.
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "../copysettings.h"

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
    using copysettings::Key;
    using copysettings::keyAction;
    using copysettings::RightRelease;
    using copysettings::onPhotoRightRelease;

    // keyAction(ctrl, shift, alt, latin, insert)
    check(keyAction(true, true, false, 'C', false) == Key::CopyChosen, "Ctrl+Shift+C opens the dialog");
    check(keyAction(true, false, false, 'C', false) == Key::CopyAll, "Ctrl+C copies everything");
    check(keyAction(true, false, false, 'V', false) == Key::Paste, "Ctrl+V pastes");
    check(keyAction(true, true, false, 'V', false) == Key::Paste, "Ctrl+Shift+V pastes");
    check(keyAction(true, false, false, 0, true) == Key::CopyAll, "Ctrl+Insert copies everything");
    check(keyAction(false, true, false, 0, true) == Key::Paste, "Shift+Insert pastes");
    check(keyAction(false, false, false, 0, true) == Key::None, "Insert alone does nothing");
    check(keyAction(true, true, false, 0, true) == Key::None, "Ctrl+Shift+Insert does nothing");
    check(keyAction(false, false, false, 'C', false) == Key::None, "C alone is not a copy");
    check(keyAction(false, true, false, 'V', false) == Key::None, "Shift+V is not a paste");
    check(keyAction(true, false, true, 'C', false) == Key::None, "Ctrl+Alt+C (AltGr) is not a copy");
    check(keyAction(true, true, true, 'V', false) == Key::None, "Ctrl+Shift+Alt+V is not a paste");
    check(keyAction(true, false, false, 'X', false) == Key::None, "Ctrl+X is not ours");

    // onPhotoRightRelease(ownGesture, shiftOrCtrl, handTool, editing)
    check(onPhotoRightRelease(false, false, true, false) == RightRelease::Menu, "hand, nothing edited: the menu of the photo");
    check(onPhotoRightRelease(false, false, false, false) == RightRelease::ToHand, "crop or picker tool: back to the hand first");
    check(onPhotoRightRelease(false, false, true, true) == RightRelease::ToHand, "a curve pipette or mask handles: left for the hand, no menu");
    check(onPhotoRightRelease(false, false, false, true) == RightRelease::ToHand, "another tool and editing: back to the hand");
    check(onPhotoRightRelease(true, false, true, false) == RightRelease::Nothing, "a right drag of a handle ends without a menu");
    check(onPhotoRightRelease(false, true, true, false) == RightRelease::Nothing, "Shift or Ctrl with the right button: nothing");

    check(copysettings::canCopy(1), "one selected photo can be copied");
    check(!copysettings::canCopy(0), "nothing to copy from");
    check(!copysettings::canCopy(2), "two photos: which one to copy is unclear");
    check(copysettings::canPaste(true, 1), "paste on one photo");
    check(copysettings::canPaste(true, 40), "paste on many photos");
    check(!copysettings::canPaste(false, 3), "nothing copied yet");
    check(!copysettings::canPaste(true, 0), "no photo to paste on");

    const std::set<std::string> first = copysettings::uncheckedOnOpen(false, {});
    check(first == presetsections::defaultUnchecked(), "the first time the dialog leaves off what a new preset does");
    check(first.count("crop") && first.count("coarserot") && first.count("spot"), "the first time crop, rotation and spots stay with their photo");
    check(!first.count("exposure") && !first.count("wb") && !first.count(copysettings::MASKS), "the first time tone, white balance and masks are copied");
    check(copysettings::uncheckedOnOpen(true, {}).empty(), "after «Отметить все» and «Копировать» everything is checked next time");
    const std::set<std::string> last = copysettings::uncheckedOnOpen(true, {"wb", copysettings::MASKS});
    check(last == std::set<std::string>({"wb", "locallab"}), "the last choice comes back, masks included");

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}

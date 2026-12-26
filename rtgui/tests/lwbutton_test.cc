// SPDX-License-Identifier: GPL-3.0-or-later
// A hidden thumbnail button (LWButton::setVisible(false)) must not answer the pointer:
// a photo whose buttons are not drawn takes the click itself.
// Built against the real lwbutton.cc, with rtsurface.h and guiutils.h from tests/lwbutton-stubs.
// Run: Scripts/test-lwbutton.sh

#include <iostream>
#include <memory>

#include "../widgets/basic/lwbutton.h"

namespace
{

int failures = 0;
int checks = 0;

void check(bool ok, const char* what)
{
    ++checks;

    if (!ok) {
        ++failures;
        std::cout << "FAIL: " << what << std::endl;
    }
}

class Listener : public LWButtonListener
{
public:
    int pressed = 0;
    int redraws = 0;

    void buttonPressed(LWButton*, int, void*) override
    {
        ++pressed;
    }

    void redrawNeeded(LWButton*) override
    {
        ++redraws;
    }
};

// The button sits at (10, 20) and is 16 x 16, so (18, 28) is its middle.
const int midX = 18;
const int midY = 28;

std::unique_ptr<LWButton> makeButton(Listener& listener, Glib::ustring* tooltip)
{
    std::unique_ptr<LWButton> button(new LWButton(std::make_shared<RTSurface>(16, 16), 7, nullptr, LWButton::Left, LWButton::Center, tooltip));
    button->setPosition(10, 20);
    button->setButtonListener(&listener);
    return button;
}

void clickTwice(LWButton& button)
{
    button.pressNotify(midX, midY);
    button.releaseNotify(midX, midY);
    button.pressNotify(midX, midY);
    button.releaseNotify(midX, midY);
}

} // namespace

int main()
{
    Glib::ustring tooltip("Export");

    {
        // A shown button works as before.
        Listener listener;
        auto button = makeButton(listener, &tooltip);
        check(button->inside(midX, midY), "a shown button contains its middle");
        check(!button->inside(5, 5), "a shown button does not contain a point outside");
        check(button->motionNotify(midX, midY), "a shown button answers the pointer moving in");
        check(button->getToolTip(midX, midY) == tooltip, "a shown button gives its tooltip");
        clickTwice(*button);
        check(listener.pressed == 2, "two clicks on a shown button act twice");
    }

    {
        // A hidden button answers nothing.
        Listener listener;
        auto button = makeButton(listener, &tooltip);
        button->setVisible(false);
        check(!button->inside(midX, midY), "a hidden button does not contain its middle");
        check(!button->motionNotify(midX, midY), "a hidden button ignores the pointer moving in");
        check(!button->pressNotify(midX, midY), "a hidden button does not take a press");
        check(!button->releaseNotify(midX, midY), "a hidden button does not take a release");
        check(listener.pressed == 0, "a click on a hidden button does nothing");
        check(button->getToolTip(midX, midY).empty(), "a hidden button gives no tooltip");
        check(listener.redraws == 0, "a hidden button asks for no redraw");
    }

    {
        // A button hidden between press and release does not act.
        Listener listener;
        auto button = makeButton(listener, &tooltip);
        check(button->pressNotify(midX, midY), "a shown button takes a press");
        button->setVisible(false);
        button->releaseNotify(midX, midY);
        check(listener.pressed == 0, "a button hidden during the click does not act");

        // Shown again, it works from a fresh state.
        button->setVisible(true);
        check(button->inside(midX, midY), "a button shown again contains its middle");
        listener.pressed = 0;
        clickTwice(*button);
        check(listener.pressed == 2, "a button shown again acts on each click");
    }

    if (failures) {
        std::cout << "lwbutton: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }

    std::cout << "lwbutton: " << checks << " checks passed" << std::endl;
    return 0;
}

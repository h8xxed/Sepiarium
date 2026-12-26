// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>

#include <gtkmm.h>

// Short interface animations. Every animation respects the system setting
// "gtk-enable-animations" (Windows: "Show animations in Windows"): when it is off,
// the final state is applied at once.
namespace motion
{

bool animationsEnabled();

// Fast start, soft stop (t in [0, 1]).
double easeOutCubic(double t);

// Fades a top-level window in from transparent.
void fadeIn(Gtk::Window& window, int durationMs = 180);

// Makes every dialog fade in when it is shown. Call once at startup.
void installDialogFadeIn();

// Frame-by-frame interpolation from one value to another on the frame clock of a widget.
class Tween
{
public:
    Tween() = default;
    Tween(const Tween&) = delete;
    Tween& operator=(const Tween&) = delete;
    ~Tween();

    // onFrame receives the eased value on every frame and always receives `to` last,
    // also when animations are disabled.
    void start(Gtk::Widget& owner, double from, double to, int durationMs, std::function<void(double)> onFrame);
    void stop();
    bool running() const;

private:
    static gboolean onTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data);

    GtkWidget* widget = nullptr;
    guint tickId = 0;
    gint64 startTime = -1;
    double from = 0.;
    double to = 0.;
    gint64 duration = 0;
    std::function<void(double)> onFrame;
};

}

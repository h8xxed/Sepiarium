// SPDX-License-Identifier: GPL-3.0-or-later
#include "motion.h"

#include <algorithm>
#include <utility>

namespace motion
{

bool animationsEnabled()
{
    const auto settings = Gtk::Settings::get_default();
    return !settings || settings->property_gtk_enable_animations().get_value();
}

double easeOutCubic(double t)
{
    t = std::min(1., std::max(0., t));
    const double u = 1. - t;
    return 1. - u * u * u;
}

namespace
{

// Owned by the window it animates; removed when the fade ends or the window is destroyed.
struct Fade {
    gint64 startTime = -1;
    gint64 duration = 0;
};

gboolean fadeTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data)
{
    auto* fade = static_cast<Fade*>(data);
    const gint64 now = gdk_frame_clock_get_frame_time(clock);
    if (fade->startTime < 0) {
        fade->startTime = now;
    }
    const double t = fade->duration > 0 ? double(now - fade->startTime) / fade->duration : 1.;
    gtk_widget_set_opacity(widget, easeOutCubic(t));
    return t < 1. ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

void freeFade(gpointer data)
{
    delete static_cast<Fade*>(data);
}

void startFade(GtkWidget* window, int durationMs)
{
    if (!animationsEnabled() || durationMs <= 0) {
        gtk_widget_set_opacity(window, 1.);
        return;
    }
    gtk_widget_set_opacity(window, 0.);
    auto* fade = new Fade;
    fade->duration = gint64(durationMs) * 1000;
    gtk_widget_add_tick_callback(window, &fadeTick, fade, &freeFade);
}

gboolean onMapHook(GSignalInvocationHint*, guint nParams, const GValue* params, gpointer)
{
    if (nParams > 0) {
        GObject* object = static_cast<GObject*>(g_value_get_object(&params[0]));
        if (GTK_IS_DIALOG(object) && gtk_widget_is_toplevel(GTK_WIDGET(object))) {
            startFade(GTK_WIDGET(object), 180);
        }
    }
    return TRUE; // keep the hook installed
}

}

void fadeIn(Gtk::Window& window, int durationMs)
{
    startFade(GTK_WIDGET(window.gobj()), durationMs);
}

void installDialogFadeIn()
{
    static bool installed = false;
    if (installed) {
        return;
    }
    installed = true;
    const guint signalId = g_signal_lookup("map", GTK_TYPE_WIDGET);
    if (signalId) {
        g_signal_add_emission_hook(signalId, 0, &onMapHook, nullptr, nullptr);
    }
}

Tween::~Tween()
{
    stop();
}

void Tween::start(Gtk::Widget& owner, double fromValue, double toValue, int durationMs, std::function<void(double)> frame)
{
    stop();
    onFrame = std::move(frame);
    if (!animationsEnabled() || durationMs <= 0 || !owner.get_mapped()) {
        if (onFrame) {
            onFrame(toValue);
        }
        return;
    }
    widget = GTK_WIDGET(owner.gobj());
    from = fromValue;
    to = toValue;
    duration = gint64(durationMs) * 1000;
    startTime = -1;
    tickId = gtk_widget_add_tick_callback(widget, &Tween::onTick, this, nullptr);
}

void Tween::stop()
{
    if (tickId && widget) {
        gtk_widget_remove_tick_callback(widget, tickId);
    }
    tickId = 0;
    widget = nullptr;
}

bool Tween::running() const
{
    return tickId != 0;
}

gboolean Tween::onTick(GtkWidget*, GdkFrameClock* clock, gpointer data)
{
    auto* self = static_cast<Tween*>(data);
    const gint64 now = gdk_frame_clock_get_frame_time(clock);
    if (self->startTime < 0) {
        self->startTime = now;
    }
    const double t = double(now - self->startTime) / self->duration;
    const bool done = t >= 1.;
    const double value = done ? self->to : self->from + (self->to - self->from) * easeOutCubic(t);
    if (done) {
        self->tickId = 0;
        self->widget = nullptr;
    }
    if (self->onFrame) {
        self->onFrame(value);
    }
    return done ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
}

}

// SPDX-License-Identifier: GPL-3.0-or-later
// A time slice for idle callbacks that come in bulk, one per photo (previews of the catalog, thumbnail updates).
// GLib dispatches every ready source of one priority in a single main loop iteration, without polling for input
// and without the frame clock in between. Thousands of queued callbacks of half a millisecond each therefore froze
// the window for seconds while a 5 000-photo section loaded. A callback that asks mayRun() and gets false keeps its
// source and runs in a later iteration, after GTK has handled input and painted.
// GUI thread only (the dispatch of idle sources). Header only, GLib only, so it can be tested alone.
#pragma once

#include <glib.h>

namespace idlebudget
{

// Time the callbacks in bulk may take in one main loop iteration.
constexpr gint64 SLICE_US = 20000;

struct Slice {
    gint64 start = 0;
    bool open = false;
};

inline Slice& currentSlice()
{
    static Slice slice;
    return slice;
}

inline gboolean closeSlice(gpointer)
{
    currentSlice().open = false;
    return G_SOURCE_REMOVE;
}

// True: the callback may run now. The first callback of an iteration always may, so every callback runs in the end.
inline bool mayRun()
{
    Slice& slice = currentSlice();
    const gint64 now = g_get_monotonic_time();
    if (!slice.open) {
        slice.open = true;
        slice.start = now;
        // GLib picks the sources of an iteration before dispatching them, so this one runs in the next iteration
        // and only then opens a new slice.
        g_idle_add_full(G_PRIORITY_HIGH, closeSlice, nullptr, nullptr);
        return true;
    }
    return now - slice.start < SLICE_US;
}

}

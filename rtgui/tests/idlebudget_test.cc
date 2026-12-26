// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of the time slice for idle callbacks that come in bulk. Built and run by Scripts/test-idlebudget.sh.
// A GLib main loop stands in for GTK's: a timeout at the redraw priority plays the frame clock, and idle sources
// play the per-photo callbacks of the catalog.
#include <algorithm>
#include <iostream>
#include <vector>

#include <glib.h>

#include "../idlebudget.h"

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

const gint REDRAW_PRIORITY = G_PRIORITY_HIGH_IDLE + 20; // GDK_PRIORITY_REDRAW

void busy(gint64 us)
{
    const gint64 end = g_get_monotonic_time() + us;
    while (g_get_monotonic_time() < end) {
    }
}

struct Run {
    GMainLoop* loop = nullptr;
    gint64 cost = 0;
    bool throttled = false;
    std::vector<int> order;
    std::vector<gint64> ticks;
    int pending = 0;
    int doneWhenFinished = -1;
};

struct Job {
    Run* run;
    int index;
};

gboolean jobCallback(gpointer data)
{
    Job* job = static_cast<Job*>(data);
    if (job->run->throttled && !idlebudget::mayRun()) {
        return G_SOURCE_CONTINUE; // the same as IdleRegister does for a callback added in bulk
    }
    busy(job->run->cost);
    job->run->order.push_back(job->index);
    --job->run->pending;
    delete job;
    return G_SOURCE_REMOVE;
}

gboolean tick(gpointer data)
{
    Run* run = static_cast<Run*>(data);
    run->ticks.push_back(g_get_monotonic_time());
    return G_SOURCE_CONTINUE;
}

// Comes after the jobs: posted one priority step lower, as FileCatalog::previewsFinished after previewReady.
gboolean finished(gpointer data)
{
    Run* run = static_cast<Run*>(data);
    run->doneWhenFinished = static_cast<int>(run->order.size());
    g_main_loop_quit(run->loop);
    return G_SOURCE_REMOVE;
}

// Longest time without a tick while the jobs ran.
gint64 run(Run& r, int jobs, gint64 cost, bool throttled)
{
    r.loop = g_main_loop_new(nullptr, FALSE);
    r.cost = cost;
    r.throttled = throttled;
    r.pending = jobs;
    for (int i = 0; i < jobs; ++i) {
        g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, jobCallback, new Job{&r, i}, nullptr);
    }
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE + 1, finished, &r, nullptr);
    const guint ticker = g_timeout_add_full(REDRAW_PRIORITY, 5, tick, &r, nullptr);
    const gint64 start = g_get_monotonic_time();
    g_main_loop_run(r.loop);
    const gint64 end = g_get_monotonic_time();
    g_source_remove(ticker);
    g_main_loop_unref(r.loop);

    gint64 longest = 0;
    gint64 previous = start;
    for (gint64 t : r.ticks) {
        longest = std::max(longest, t - previous);
        previous = t;
    }
    return std::max(longest, end - previous);
}

bool inOrder(const std::vector<int>& order, int jobs)
{
    if (static_cast<int>(order.size()) != jobs) {
        return false;
    }
    for (int i = 0; i < jobs; ++i) {
        if (order[i] != i) {
            return false;
        }
    }
    return true;
}

}

#define CHECK(cond) check((cond), #cond, __LINE__)

int main()
{
    // Plain idle sources: GLib dispatches every ready source of one priority in a single iteration, so 300
    // callbacks of 1 ms keep the higher-priority "frame clock" waiting for all of them.
    Run plain;
    const gint64 plainGap = run(plain, 300, 1000, false);
    CHECK(plainGap >= 250000);

    // The same callbacks asking for the slice: the loop gets back to the frame clock after each slice.
    Run sliced;
    const gint64 slicedGap = run(sliced, 300, 1000, true);
    CHECK(slicedGap < idlebudget::SLICE_US + 40000);
    CHECK(inOrder(sliced.order, 300));
    CHECK(sliced.pending == 0);
    CHECK(sliced.doneWhenFinished == 300);

    // A callback longer than the slice still runs: the first one of an iteration always may.
    Run slow;
    const gint64 slowGap = run(slow, 5, idlebudget::SLICE_US + 10000, true);
    CHECK(inOrder(slow.order, 5));
    CHECK(slow.ticks.size() >= 4 && slowGap < 2 * (idlebudget::SLICE_US + 10000) + 40000);

    std::cout << "slice " << idlebudget::SLICE_US / 1000 << " ms; longest wait of the frame clock: plain "
              << plainGap / 1000 << " ms, sliced " << slicedGap / 1000 << " ms, slow callbacks " << slowGap / 1000
              << " ms" << std::endl;
    if (failures) {
        std::cerr << "idlebudget: " << failures << " of " << checks << " checks failed" << std::endl;
        return 1;
    }
    std::cout << "idlebudget: " << checks << " checks passed" << std::endl;
    return 0;
}

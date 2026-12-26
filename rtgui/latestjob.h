// SPDX-License-Identifier: GPL-3.0-or-later
// A queue of one for a single worker thread where only the newest job matters: a new job replaces
// the one still waiting, and every job has a ticket that goes stale as soon as a newer job is
// posted or the jobs are cancelled, so a result that arrives late can be told from a current one.
#pragma once

#include <condition_variable>
#include <mutex>

template<typename Job>
class LatestJob
{
public:
    // Replaces a waiting job; returns the ticket of the new one.
    unsigned long post(Job job)
    {
        std::lock_guard<std::mutex> lock(mutex);
        waiting = std::move(job);
        hasJob = true;
        ++serial;
        wake.notify_one();
        return serial;
    }

    // Drops a waiting job; every ticket handed out so far is stale.
    unsigned long cancel()
    {
        std::lock_guard<std::mutex> lock(mutex);
        hasJob = false;
        return ++serial;
    }

    // Blocks until there is a job or stop(); false after stop().
    bool wait(Job& job, unsigned long& ticket)
    {
        std::unique_lock<std::mutex> lock(mutex);
        wake.wait(lock, [this]() { return stopped || hasJob; });
        if (stopped) {
            return false;
        }
        job = std::move(waiting);
        hasJob = false;
        ticket = serial;
        return true;
    }

    // No post or cancel since that ticket.
    bool current(unsigned long ticket) const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return ticket == serial;
    }

    void stop()
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopped = true;
        hasJob = false;
        wake.notify_all();
    }

private:
    mutable std::mutex mutex;
    std::condition_variable wake;
    Job waiting{};
    bool hasJob = false;
    bool stopped = false;
    unsigned long serial = 0;
};

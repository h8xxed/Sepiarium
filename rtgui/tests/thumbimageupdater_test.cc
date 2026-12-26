// SPDX-License-Identifier: GPL-3.0-or-later
// Tests the waiting of ThumbImageUpdater (removeJobs, removeAllJobs: a destroyed thumbnail entry waits there
// for the running jobs) against the real thumbimageupdater.cc, built next to the stubs of
// tests/thumbimageupdater-stubs by Scripts/test-thumbimageupdater.sh. A job runs Thumbnail::work of the stub.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <thread>

#include "thumbbrowserentrybase.h"
#include "thumbimageupdater.h"
#include "thumbnail.h"

// hidpi.cc is not linked: the one function of it that thumbimageupdater.cc calls.
hidpi::ScaledDeviceSize hidpi::LogicalSize::scaleToDevice(int device_scale) const
{
    ScaledDeviceSize result;
    result.width = width * device_scale;
    result.height = height * device_scale;
    result.device_scale = device_scale;
    return result;
}

namespace
{

int failures = 0;

void check(bool condition, const char* what)
{
    std::printf("%s: %s\n", condition ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    if (!condition) {
        ++failures;
    }
}

void sleepMs(int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

long long nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

class Listener : public ThumbImageUpdateListener
{
public:
    void updateImage(const ImageUpdate&) override {}
};

// Waits up to 2 s for done; a waiter that never returns keeps the updater busy for good, so the test ends.
void expectReturn(const std::atomic<bool>& done, const char* what)
{
    const long long end = nowMs() + 2000;
    while (!done && nowMs() < end) {
        sleepMs(1);
    }
    check(done, what);
    if (!done) {
        std::printf("hang: the remaining checks cannot run\n");
        std::fflush(stdout);
        std::_Exit(1);
    }
}

// One job that runs until it is released, and a call that has to wait for it.
void checkWaitsForRunningJob(bool all)
{
    Thumbnail thumbnail;
    ThumbBrowserEntryBase entry(&thumbnail);
    bool priority = false;
    Listener listener;
    std::atomic<bool> started(false);
    std::atomic<bool> release(false);
    thumbnail.work = [&]() {
        started = true;
        while (!release) {
            sleepMs(1);
        }
    };
    thumbImageUpdater->add(&entry, &priority, false, false, &listener);
    while (!started) {
        sleepMs(1);
    }

    std::atomic<bool> returned(false);
    std::thread waiter([&]() {
        if (all) {
            thumbImageUpdater->removeAllJobs();
        } else {
            thumbImageUpdater->removeJobs(&listener);
        }
        returned = true;
    });
    sleepMs(150);
    check(!returned, all ? "removeAllJobs waits while a job runs" : "removeJobs waits while a job runs");
    release = true;
    expectReturn(returned, all ? "removeAllJobs returns once the job has ended" : "removeJobs returns once the job has ended");
    waiter.join();
}

}

int main()
{
    {
        Listener listener;
        std::atomic<bool> returned(false);
        std::thread waiter([&]() {
            thumbImageUpdater->removeJobs(&listener);
            thumbImageUpdater->removeAllJobs();
            returned = true;
        });
        expectReturn(returned, "removeJobs and removeAllJobs return at once when no job runs");
        waiter.join();
    }

    checkWaitsForRunningJob(false);
    checkWaitsForRunningJob(true);

    // The last job ends right when removeJobs starts to wait (a section switch destroys entries while their
    // thumbnails are made). Before the fix removeJobs tested the count of running jobs without the mutex,
    // and a job that ended between that test and the wait left it waiting for good.
    {
        const int rounds = 20000;
        Thumbnail thumbnail;
        ThumbBrowserEntryBase entry(&thumbnail);
        bool priority = false;
        Listener listener;
        std::atomic<bool> started(false);
        std::atomic<int> spin(0);
        thumbnail.work = [&]() {
            started = true;
            for (volatile int k = 0; k < spin; k = k + 1) {
            }
        };

        std::atomic<long long> waitingSince(0);
        std::atomic<int> round(0);
        std::atomic<bool> finished(false);
        std::thread watchdog([&]() {
            while (!finished) {
                const long long since = waitingSince;
                if (since && nowMs() - since > 2000) {
                    std::printf("FAIL: removeJobs still waits 2 s after the last job of round %d ended\n", int(round));
                    std::printf("hang: the remaining checks cannot run\n");
                    std::fflush(stdout);
                    std::_Exit(1);
                }
                sleepMs(20);
            }
        });

        std::mt19937 random(12345);
        std::uniform_int_distribution<int> spins(0, 4000);
        for (int i = 0; i < rounds; ++i) {
            round = i;
            started = false;
            spin = spins(random);
            thumbImageUpdater->add(&entry, &priority, false, false, &listener);
            while (!started) {
                std::this_thread::yield();
            }
            waitingSince = nowMs();
            thumbImageUpdater->removeJobs(&listener);
            waitingSince = 0;
        }
        finished = true;
        watchdog.join();
        check(true, "20 000 jobs ending while removeJobs starts to wait: it always returned");
    }

    std::printf("%d failure(s)\n", failures);
    std::fflush(stdout);
    std::_Exit(failures ? 1 : 0);
}

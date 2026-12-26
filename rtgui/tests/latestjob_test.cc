// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone check of LatestJob. Built and run by Scripts/test-latestjob.sh.
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include "../latestjob.h"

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

void sleepMs(int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

}

int main()
{
    // three posts before a wait: only the newest is handed out, with its ticket
    {
        LatestJob<int> jobs;
        const unsigned long t1 = jobs.post(1);
        jobs.post(2);
        const unsigned long t3 = jobs.post(3);
        int job = 0;
        unsigned long ticket = 0;
        CHECK(jobs.wait(job, ticket));
        CHECK(job == 3);
        CHECK(ticket == t3);
        CHECK(jobs.current(t3));
        CHECK(!jobs.current(t1));

        // a second wait blocks until the next post
        std::atomic<int> got(0);
        std::atomic<bool> returned(false);
        std::thread waiter([&]() {
            int j = 0;
            unsigned long t = 0;
            if (jobs.wait(j, t)) {
                got = j;
            }
            returned = true;
        });
        sleepMs(50);
        CHECK(!returned);
        jobs.post(4);
        waiter.join();
        CHECK(got == 4);

        const unsigned long t5 = jobs.post(5);
        jobs.cancel();
        CHECK(!jobs.current(t5));
    }

    // cancel before the wait: the waiting job is gone, stop() wakes the waiter with false
    {
        LatestJob<int> jobs;
        jobs.post(7);
        jobs.cancel();
        std::atomic<bool> result(true);
        std::atomic<bool> returned(false);
        std::thread waiter([&]() {
            int j = 0;
            unsigned long t = 0;
            result = jobs.wait(j, t);
            returned = true;
        });
        sleepMs(50);
        CHECK(!returned);
        jobs.stop();
        waiter.join();
        CHECK(!result);
    }

    // a busy consumer only sees the newest of many posts
    {
        LatestJob<int> jobs;
        std::atomic<int> handled(0);
        std::atomic<int> last(-1);
        std::thread consumer([&]() {
            int j = 0;
            unsigned long t = 0;
            while (jobs.wait(j, t)) {
                sleepMs(1);
                ++handled;
                last = j;
            }
        });
        for (int i = 0; i < 1000; ++i) {
            jobs.post(i);
        }
        for (int i = 0; i < 500 && last != 999; ++i) {
            sleepMs(2);
        }
        jobs.stop();
        consumer.join();
        CHECK(handled < 1000);
        CHECK(last == 999);
    }

    std::cout << (checks - failures) << "/" << checks << " checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
}

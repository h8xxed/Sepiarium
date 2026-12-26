// SPDX-License-Identifier: GPL-3.0-or-later
// Tests the profile lock of profileaccess.h: readers wait for a writer on another thread, read together,
// and pass through on the writer's own thread (the listeners parseProfiles calls inside the write lock).
// Only the lock classes are used, so ProfileStore and Options are not linked.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

#include "profileaccess.h"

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

// Runs f on its own thread and checks that it returns. A deadlock leaves the lock held for good, so the
// test ends there.
template<typename F>
void checkFinishes(F f, const char* what)
{
    std::packaged_task<void()> task(f);
    std::future<void> done = task.get_future();
    std::thread(std::move(task)).detach();
    const bool finished = done.wait_for(std::chrono::milliseconds(2000)) == std::future_status::ready;
    check(finished, what);
    if (!finished) {
        std::printf("deadlock: the remaining checks cannot run\n");
        std::fflush(stdout);
        std::_Exit(1);
    }
}

void sleepMs(int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

}

int main()
{
    using profileaccess::ReadLock;
    using profileaccess::WriteLock;

    check(profileaccess::writerThread() == nullptr, "nobody holds the write lock at first");

    checkFinishes([]() {
        const WriteLock lock;
        const ReadLock read; // a listener reading on the writer's thread
        const ReadLock again;
    }, "a reader on the writer's thread passes through");

    checkFinishes([]() {
        const WriteLock outer;
        {
            const WriteLock inner;
        }
        // the inner one must not have let go of the lock
        check(profileaccess::writerThread() == g_thread_self(), "the outer writer still holds the lock after a nested one");
    }, "a nested writer on the same thread passes through");

    check(profileaccess::writerThread() == nullptr, "the writer is cleared when the lock is let go");

    {
        std::atomic<bool> writing(false);
        std::atomic<bool> release(false);
        std::atomic<bool> readerIn(false);
        std::thread writer([&]() {
            const WriteLock lock;
            writing = true;
            while (!release) {
                sleepMs(5);
            }
        });
        while (!writing) {
            sleepMs(1);
        }
        std::thread reader([&]() {
            const ReadLock lock;
            readerIn = true;
        });
        sleepMs(150);
        check(!readerIn, "a reader on another thread waits while a writer holds the lock");
        release = true;
        writer.join();
        reader.join();
        check(readerIn, "the reader gets in once the writer is done");
    }

    {
        // renaming a preset rewrites the default profile names while thumbnails read them
        Glib::ustring raw = "${U}\\Old", img = "${U}\\Old";
        std::atomic<bool> readerIn(false);
        std::atomic<bool> release(false);
        std::atomic<bool> written(false);
        std::thread reader([&]() {
            const ReadLock lock;
            readerIn = true;
            while (!release) {
                sleepMs(5);
            }
        });
        while (!readerIn) {
            sleepMs(1);
        }
        std::thread writer([&]() {
            profileaccess::setDefaultProfiles(raw, img, "${U}\\New", "${U}\\New img");
            written = true;
        });
        sleepMs(150);
        check(!written, "the default profile names wait for a reader to finish");
        release = true;
        reader.join();
        writer.join();
        check(written && raw == "${U}\\New" && img == "${U}\\New img", "the default profile names are written once the reader is done");
    }

    {
        std::atomic<bool> firstIn(false);
        std::atomic<bool> release(false);
        std::thread first([&]() {
            const ReadLock lock;
            firstIn = true;
            while (!release) {
                sleepMs(5);
            }
        });
        while (!firstIn) {
            sleepMs(1);
        }
        checkFinishes([]() {
            const ReadLock lock;
        }, "two readers on different threads read together");
        release = true;
        first.join();
    }

    {
        std::atomic<bool> readerIn(false);
        std::atomic<bool> release(false);
        std::atomic<bool> writerIn(false);
        std::thread reader([&]() {
            const ReadLock lock;
            readerIn = true;
            while (!release) {
                sleepMs(5);
            }
        });
        while (!readerIn) {
            sleepMs(1);
        }
        std::thread writer([&]() {
            const WriteLock lock;
            writerIn = true;
        });
        sleepMs(150);
        check(!writerIn, "a writer waits for a reader that is copying");
        release = true;
        reader.join();
        writer.join();
        check(writerIn, "the writer gets in once the reader is done");
    }

    std::printf("%d failure(s)\n", failures);
    std::fflush(stdout);
    std::_Exit(failures ? 1 : 0);
}

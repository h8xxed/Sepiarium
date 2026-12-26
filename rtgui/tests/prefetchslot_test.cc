// SPDX-License-Identifier: GPL-3.0-or-later
// The single editor reads the next photo of the filmstrip ahead, in one slot on its own thread. Opening
// that photo takes the read image (or waits for the read under way) instead of reading the file again.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "../prefetchslot.h"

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

// A loader that counts its reads and can be held at a gate, a release that counts, and file stamps
// that a test can change or remove.
struct Fake {
    std::atomic<int> loads{0};
    std::atomic<int> releases{0};
    std::mutex gateMutex;
    std::condition_variable gateChanged;
    bool gateOpen = true;
    std::mutex stampMutex;
    std::map<std::string, std::string> stamps{{"a", "1"}, {"b", "1"}};

    void hold()
    {
        std::lock_guard<std::mutex> lock(gateMutex);
        gateOpen = false;
    }

    void open()
    {
        {
            std::lock_guard<std::mutex> lock(gateMutex);
            gateOpen = true;
        }
        gateChanged.notify_all();
    }

    void setStamp(const std::string& name, const std::string& stamp)
    {
        std::lock_guard<std::mutex> lock(stampMutex);
        stamps[name] = stamp;
    }

    PrefetchSlot<std::string>::Loader loader()
    {
        return [this](const std::string& name) {
            std::unique_lock<std::mutex> lock(gateMutex);
            gateChanged.wait(lock, [this] { return gateOpen; });
            ++loads;
            return new std::string(name);
        };
    }

    PrefetchSlot<std::string>::Release releaser()
    {
        return [this](std::string* item) {
            ++releases;
            delete item;
        };
    }

    PrefetchSlot<std::string>::Stamp stamper()
    {
        return [this](const std::string& name) {
            std::lock_guard<std::mutex> lock(stampMutex);
            const auto it = stamps.find(name);
            return it == stamps.end() ? std::string() : it->second;
        };
    }
};

static void handsOverAReadPhoto()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    s.request("a");
    std::string* p = s.take("a");
    check(p && *p == "a", "the photo read ahead is handed over");
    check(f.loads == 1 && f.releases == 0, "read once, not released");
    delete p;
}

static void otherNameGetsNothing()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    s.request("a");
    s.waitIdle();
    check(s.take("b") == nullptr, "another photo gets nothing");
    std::string* p = s.take("a");
    check(p != nullptr, "the photo read ahead stays for its own opening");
    delete p;
}

static void takingDuringTheReadWaits()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    f.hold();
    s.request("a");
    std::atomic<bool> done{false};
    std::string* p = nullptr;
    std::thread opener([&] {
        p = s.take("a");
        done = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    check(!done, "opening waits for the read under way");
    f.open();
    opener.join();
    check(p && *p == "a" && f.loads == 1, "and then gets it, read once");
    delete p;
}

static void changedFileIsReadFresh()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    s.request("a");
    s.waitIdle();
    f.setStamp("a", "2");
    check(s.take("a") == nullptr, "a photo changed on disk since the read is not handed over");
    check(f.releases == 1, "the stale read is released");
}

static void newRequestReplaces()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    s.request("a");
    s.waitIdle();
    s.request("b");
    s.waitIdle();
    check(f.loads == 2 && f.releases == 1, "a new request replaces the photo read before");
    std::string* p = s.take("b");
    check(p && *p == "b", "the new one is handed over");
    delete p;
}

static void requestDuringReadWaitsItsTurn()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    f.hold();
    s.request("a");
    s.request("b");
    f.open();
    s.waitIdle();
    check(f.loads == 2 && f.releases == 1, "a request during a read is read next");
    std::string* p = s.take("b");
    check(p && *p == "b", "and kept");
    delete p;
}

static void sameRequestDoesNothing()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    s.request("a");
    s.request("a");
    s.waitIdle();
    s.request("a");
    s.waitIdle();
    check(f.loads == 1, "asking again for the photo being read or kept reads nothing");
}

static void queuedNameIsLeftToTheOpener()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    f.hold();
    s.request("a");
    s.request("b");
    check(s.take("b") == nullptr, "a photo only queued is opened by its own read");
    f.open();
    s.waitIdle();
    check(f.loads == 1, "and is not read ahead any more");
}

static void missingFileIsNotRead()
{
    Fake f;
    PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
    s.request("x");
    s.waitIdle();
    check(f.loads == 0 && s.take("x") == nullptr, "a missing file is not read");
}

static void destructorWaitsAndReleases()
{
    Fake f;
    std::thread opener;
    {
        PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
        f.hold();
        s.request("a");
        opener = std::thread([&f] {
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
            f.open();
        });
    }
    opener.join();
    check(f.loads == 1 && f.releases == 1, "closing waits for the read under way and releases it");
}

static void handedOverIsNotReleasedAgain()
{
    Fake f;
    std::string* p = nullptr;
    {
        PrefetchSlot<std::string> s(f.loader(), f.releaser(), f.stamper());
        s.request("a");
        s.waitIdle();
        p = s.take("a");
    }
    check(p && f.releases == 0, "a photo handed over is not released by the slot");
    delete p;
}

int main()
{
    handsOverAReadPhoto();
    otherNameGetsNothing();
    takingDuringTheReadWaits();
    changedFileIsReadFresh();
    newRequestReplaces();
    requestDuringReadWaitsItsTurn();
    sameRequestDoesNothing();
    queuedNameIsLeftToTheOpener();
    missingFileIsNotRead();
    destructorWaitsAndReleases();
    handedOverIsNotReleasedAgain();

    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}

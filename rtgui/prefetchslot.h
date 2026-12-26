/*
 *  This file is part of RawTherapee.
 *
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

// One photo read ahead on a thread of its own. The single editor asks for the next photo of the filmstrip
// once the open one is shown; opening that photo then takes the read image instead of reading the file.
//
// request() starts reading at once when the thread is free, otherwise the name waits for its turn (only
// the latest one). take() is called by the thread that opens a photo: it waits for a read of that photo
// under way, hands over the photo read before if its file has not changed since (same stamp), and gives
// nullptr otherwise, when the caller reads the file itself. The slot owns what it read until it hands it
// over; a newer read or the destructor releases it. The destructor waits for a read under way.
template<class Item>
class PrefetchSlot
{
public:
    using Loader = std::function<Item*(const std::string& name)>;
    using Release = std::function<void(Item*)>;
    using Stamp = std::function<std::string(const std::string& name)>;  // "" when the file is missing

    PrefetchSlot(Loader loader, Release release, Stamp stamp) :
        loader(std::move(loader)),
        release(std::move(release)),
        stamp(std::move(stamp)),
        ready(nullptr),
        stopping(false),
        worker(&PrefetchSlot::work, this)
    {
    }

    PrefetchSlot(const PrefetchSlot&) = delete;
    PrefetchSlot& operator=(const PrefetchSlot&) = delete;

    ~PrefetchSlot()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            wanted.clear();
        }
        changed.notify_all();
        worker.join();

        if (ready) {
            release(ready);
        }
    }

    void request(const std::string& name)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);

            if (name.empty() || stopping) {
                return;
            }

            if (name == loading || (ready && name == readyName)) {
                wanted.clear();
                return;
            }

            if (loading.empty()) {
                loading = name;
            } else {
                wanted = name;
            }
        }
        changed.notify_all();
    }

    Item* take(const std::string& name)
    {
        std::unique_lock<std::mutex> lock(mutex);

        if (wanted == name) {
            wanted.clear();  // only queued: the caller's own read is as quick
        }

        changed.wait(lock, [this, &name] { return loading != name; });

        if (!ready || readyName != name) {
            return nullptr;
        }

        Item* const item = ready;
        const std::string expected = readyStamp;
        ready = nullptr;
        readyName.clear();
        readyStamp.clear();
        lock.unlock();

        if (!expected.empty() && stamp(name) == expected) {
            return item;
        }

        release(item);
        return nullptr;
    }

    // Waits until nothing is being read or waiting to be read.
    void waitIdle()
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [this] { return loading.empty() && wanted.empty(); });
    }

private:
    void work()
    {
        std::unique_lock<std::mutex> lock(mutex);

        for (;;) {
            changed.wait(lock, [this] { return stopping || !loading.empty(); });

            if (stopping) {
                loading.clear();
                changed.notify_all();
                return;
            }

            const std::string name = loading;
            lock.unlock();
            const std::string fileStamp = stamp(name);
            Item* const item = fileStamp.empty() ? nullptr : loader(name);
            lock.lock();

            Item* const old = ready;
            ready = item;
            readyName = item ? name : std::string();
            readyStamp = item ? fileStamp : std::string();
            loading.clear();

            if (!wanted.empty() && !stopping) {
                loading = wanted;
                wanted.clear();
            }

            lock.unlock();
            changed.notify_all();

            if (old) {
                release(old);
            }

            lock.lock();
        }
    }

    const Loader loader;
    const Release release;
    const Stamp stamp;
    std::mutex mutex;
    std::condition_variable changed;
    std::string loading;     // being read now
    std::string wanted;      // to read after it
    Item* ready;             // read and kept until handed over
    std::string readyName;
    std::string readyStamp;  // the file's stamp when the read began
    bool stopping;
    std::thread worker;      // last: starts when everything above is set
};

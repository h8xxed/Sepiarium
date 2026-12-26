// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <memory>

#include <glib.h>
#include <glibmm/threads.h>
#include <glibmm/ustring.h>

#include "dynamicprofileaccess.h"
#include "options.h"

#include "rtengine/procparams.h"
#include "rtengine/profilestore.h"

// ProfileStore (rtengine) reads the profile folders again without a lock of its own: parseProfiles deletes
// every profile and entry and builds new ones, while getProfile and getDefaultProcParams hand out pointers
// into those lists. The GUI thread reparses (Preferences, saving a profile in the profile panel) and sets
// the default profiles (options.defProfRaw/defProfImg, Preferences); thumbnails read both from the preview
// loader threads. So every rtgui reparse and every write of the default profile names holds the write lock
// below, and the thumbnail code reads through the functions below, which copy what they need (ProcParams by
// value, strings) under the read lock: no pointer into the store leaves it.
//
// Lock order: this lock first, then dynamicProfileRulesMutex (dynamicprofileaccess.h) and the store's own
// parseMutex. A reader holds it only while it copies: it does not call into the GUI meanwhile and does not
// take it a second time (a writer waiting in between would block the second read). The writer is the GUI
// thread; it holds the lock around parseProfiles, whose listeners (combo boxes, menus) run on that thread
// and read the store directly, and around plain assignments of options. A read function reached from the
// thread that holds the write lock passes straight through: that thread has the store to itself already.
//
// Readers may hold a Thumbnail::mutex while they wait for the read lock (the loaders compute the pencil under it).
// So while the write lock is held, never take a Thumbnail::mutex, never remove thumbnail jobs (that waits for the
// loaders, which may wait for this lock) and never run a nested main loop (a dialog's run(), which could do either).
namespace profileaccess
{

inline Glib::Threads::RWLock& rwLock()
{
    static Glib::Threads::RWLock lock;
    return lock;
}

// The thread holding the write lock, nullptr while none does. Only that thread can find itself here.
inline std::atomic<GThread*>& writerThread()
{
    static std::atomic<GThread*> thread(nullptr);
    return thread;
}

// Around a reparse of the profiles and around writes of options.defProfRaw/defProfImg (GUI thread).
class WriteLock
{
public:
    WriteLock() : outer(writerThread() != g_thread_self())
    {
        if (outer) {
            rwLock().writer_lock();
            writerThread() = g_thread_self();
        }
    }

    ~WriteLock()
    {
        if (outer) {
            writerThread() = nullptr;
            rwLock().writer_unlock();
        }
    }

    WriteLock(const WriteLock&) = delete;
    WriteLock& operator=(const WriteLock&) = delete;

private:
    const bool outer; // false: this thread holds the write lock already
};

class ReadLock
{
public:
    ReadLock() : held(writerThread() != g_thread_self())
    {
        if (held) {
            rwLock().reader_lock();
        }
    }

    ~ReadLock()
    {
        if (held) {
            rwLock().reader_unlock();
        }
    }

    ReadLock(const ReadLock&) = delete;
    ReadLock& operator=(const ReadLock&) = delete;

private:
    const bool held; // false: this thread holds the write lock
};

// Writes the default profile names (options.defProfRaw/defProfImg), which the thumbnail loaders read.
inline void setDefaultProfiles(Glib::ustring& raw, Glib::ustring& img, const Glib::ustring& newRaw, const Glib::ustring& newImg)
{
    const WriteLock lock;
    raw = newRaw;
    img = newImg;
}

// ProfileStore::parseProfiles, which also calls the store's listeners.
inline void parseProfiles()
{
    const WriteLock lock;
    ProfileStore::getInstance()->parseProfiles();
}

// A copy of the parameters of the default profile for raw (isRaw) or other photos: the built-in
// profile when that profile is missing (ProfileStore::getDefaultProcParams).
inline rtengine::procparams::ProcParams defaultProcParams(bool isRaw)
{
    const ReadLock lock;
    return *ProfileStore::getInstance()->getDefaultProcParams(isRaw);
}

// A copy of the parameters of the profile at path ("${G}/...", "${U}/..."); nullptr when there is none.
inline std::unique_ptr<rtengine::procparams::ProcParams> profileProcParams(const Glib::ustring& path)
{
    const ReadLock lock;
    const rtengine::procparams::PartialProfile* const profile = ProfileStore::getInstance()->getProfile(path);
    return std::unique_ptr<rtengine::procparams::ProcParams>(
        profile ? new rtengine::procparams::ProcParams(*profile->pparams) : nullptr
    );
}

// The dynamic profile of a photo (lockedLoadDynamicProfile), a new copy the caller owns.
inline rtengine::procparams::PartialProfile* loadDynamicProfile(const rtengine::FramesMetaData* metadata, const Glib::ustring& fileName)
{
    const ReadLock lock;
    return lockedLoadDynamicProfile(metadata, fileName);
}

}

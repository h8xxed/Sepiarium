// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <mutex>
#include <vector>

#include <glibmm/ustring.h>

#include "rtengine/dynamicprofile.h"
#include "rtengine/profilestore.h"

// ProfileStore loads the dynamic profile rules lazily and without a lock
// (ProfileStore::loadDynamicProfile, DynamicProfileRules::loadRules), and while
// dynamicprofile.cfg is missing it reloads them, clearing the list, on every call.
// Thumbnails ask for the dynamic profile from the preview loader threads, so every
// rtgui use of the rules goes through these functions, which share one mutex.
// The mutex is taken last: ProfileStore may lock its own profile list inside it,
// and nothing here calls back into rtgui, so no other lock is taken while it is held.
// Code that may run while the profiles are parsed again (thumbnails) goes through
// profileaccess::loadDynamicProfile, which takes the profile lock (profileaccess.h) before it.

inline std::mutex& dynamicProfileRulesMutex()
{
    static std::mutex mutex;
    return mutex;
}

// ProfileStore::loadDynamicProfile; the caller owns the result.
inline rtengine::procparams::PartialProfile* lockedLoadDynamicProfile(const rtengine::FramesMetaData* metadata, const Glib::ustring& fileName)
{
    std::lock_guard<std::mutex> lock(dynamicProfileRulesMutex());
    return ProfileStore::getInstance()->loadDynamicProfile(metadata, fileName);
}

// A copy of the rules, loading them first if needed.
inline std::vector<DynamicProfileRule> lockedDynamicProfileRules()
{
    std::lock_guard<std::mutex> lock(dynamicProfileRulesMutex());
    return ProfileStore::getInstance()->getRules();
}

// Replaces the rules and writes them to dynamicprofile.cfg; false if writing failed.
inline bool lockedStoreDynamicProfileRules(const std::vector<DynamicProfileRule>& rules)
{
    std::lock_guard<std::mutex> lock(dynamicProfileRulesMutex());
    ProfileStore::getInstance()->setRules(rules);
    return ProfileStore::getInstance()->storeRules();
}

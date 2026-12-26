// SPDX-License-Identifier: GPL-3.0-or-later
// Stub for the test of thumbimageupdater.cc: only what ThumbImageUpdater uses of an entry.
#pragma once

#include <utility>

#include "hidpi.h"

class Thumbnail;

class ThumbBrowserEntryBase
{
public:
    explicit ThumbBrowserEntryBase(Thumbnail* thm) : thumbnail(thm) {}

    std::pair<hidpi::LogicalSize, int> getDesiredPreviewSize() const
    {
        return std::make_pair(hidpi::LogicalSize(160, 120), 1);
    }

    Thumbnail* thumbnail;
};

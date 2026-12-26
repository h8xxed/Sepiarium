// SPDX-License-Identifier: GPL-3.0-or-later
// Stub for the test of thumbimageupdater.cc: making the image of a job runs work, which the test sets,
// and gives no image, so the listener is not called.
#pragma once

#include <functional>

#include "rtengine/procparams.h"

namespace rtengine
{
class IImage8;
}

class Thumbnail
{
public:
    bool isQuick() const
    {
        return true;
    }

    rtengine::IImage8* processThumbImage(const rtengine::procparams::ProcParams&, int, double&)
    {
        if (work) {
            work();
        }
        return nullptr;
    }

    rtengine::IImage8* upgradeThumbImage(const rtengine::procparams::ProcParams& pparams, int height, double& scale, bool)
    {
        return processThumbImage(pparams, height, scale);
    }

    const rtengine::procparams::ProcParams& getProcParams() const
    {
        return params;
    }

    std::function<void()> work;
    rtengine::procparams::ProcParams params;
};

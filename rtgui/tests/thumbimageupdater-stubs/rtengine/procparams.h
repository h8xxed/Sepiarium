// SPDX-License-Identifier: GPL-3.0-or-later
// Stub for the test of thumbimageupdater.cc: the parameters a job hands to its listener.
#pragma once

namespace rtengine
{
namespace procparams
{

struct CropParams {
};

struct CropGuideParams {
};

struct ProcParams {
    CropParams crop;
    CropGuideParams cropGuide;
};

}
}

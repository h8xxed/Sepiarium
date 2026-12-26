// SPDX-License-Identifier: GPL-3.0-or-later
// Whether the preview window (Crop::update) has to read the source image again.
//
// Events of the exposure group (AUTOEXP: exposure, tone curves, HSV, vibrance, B&W...) carry M_HDR
// so that dehaze and dynamic range compression, which work on the data just read, run again. With
// those tools off, and with no other tool that edits the read data in place (spot removal, noise
// reduction, film negative), the second read gives the same pixels: it is skipped. On a 24 MP
// photo at Fit this saves about 50 ms of each exposure step. The export (simpleprocess) is not
// affected.
#pragma once

#include <string>

#include "refreshmap.h"

namespace sourcereread
{

// What the read depends on besides the window, which forces a full update when it changes
// (needsinitupdate -> ALL). Events that change these carry M_INIT today; the comparison keeps the
// read correct even for one that does not.
struct Inputs {
    double wbTemp;
    double wbGreen;
    double wbEqual;
    bool hrEnabled;
    std::string hrMethod;
    int hlbl;
    double hlth;
    bool clampOOG;
    int coarseRotate;
    bool coarseHFlip;
    bool coarseVFlip;

    bool operator==(const Inputs& other) const
    {
        return wbTemp == other.wbTemp && wbGreen == other.wbGreen && wbEqual == other.wbEqual
            && hrEnabled == other.hrEnabled && hrMethod == other.hrMethod && hlbl == other.hlbl
            && hlth == other.hlth && clampOOG == other.clampOOG && coarseRotate == other.coarseRotate
            && coarseHFlip == other.coarseHFlip && coarseVFlip == other.coarseVFlip;
    }
};

// No member initializers: in C++11 they would stop the struct from being an aggregate.
struct State {
    bool read;      // the window holds data read for the current window
    bool altered;   // a tool wrote into that data afterwards (spots, denoise, dehaze, tone mapping...)
    Inputs inputs;  // what it was read with
};

// The state after a read made with these inputs. With an in-place tool on, the data no longer
// matches a plain read: removing the last spot or turning the tool off sends M_HDR without M_INIT,
// and that has to read again.
inline State afterRead(const Inputs& inputs, bool inPlaceToolsActive)
{
    State state;
    state.read = true;
    state.altered = inPlaceToolsActive;
    state.inputs = inputs;
    return state;
}

// inPlaceToolsActive: dehaze, dynamic range compression, spot removal, noise reduction or film
// negative is on (they edit the read data, or need it fresh).
inline bool needed(int todo, const State& last, const Inputs& now, bool inPlaceToolsActive)
{
    if (todo & (M_INIT | M_LINDENOISE)) {
        return true;
    }

    if (!(todo & M_HDR)) {
        return false;
    }

    return !last.read || last.altered || inPlaceToolsActive || !(last.inputs == now);
}

}

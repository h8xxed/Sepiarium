// SPDX-License-Identifier: GPL-3.0-or-later
// Test stand-in for rtgui/rtscalable.h: no scaling.
#pragma once

class RTScalable
{
public:
    static int scalePixelSize(int pixel) { return pixel; }
};

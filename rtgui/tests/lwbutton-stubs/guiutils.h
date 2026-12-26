// SPDX-License-Identifier: GPL-3.0-or-later
// Test stand-in for rtgui/guiutils.h: lwbutton.cc only needs GThreadLock, and the test has one thread.
#pragma once

class GThreadLock
{
public:
    GThreadLock() {}
    ~GThreadLock() {}
};

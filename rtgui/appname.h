// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The name of the program in titles and in the About window (PE_APP_NAME of CMake). It lives in its own
// file because version.h changes with every commit and would rebuild the large files that only need the name.
extern const char* const APP_NAME;

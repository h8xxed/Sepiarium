// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

// Adds the .ttf and .otf files of a folder to the default PangoCairo font map, so that
// themes can name fonts that ship with the program (nothing is installed in the system).
// The default PangoCairo font map belongs to the calling thread: call this from the GUI
// thread before the first window is created.
// Returns the number of files loaded. The first problem (missing folder, a file that did
// not load, Pango older than 1.56) is written to error; error is left untouched otherwise.
// Nothing is printed.
int loadBundledFonts(const std::string& directory, std::string& error);

// SPDX-License-Identifier: GPL-3.0-or-later
// A build without the noise reduction model: the choice is not offered.
#include "aidenoise.h"

bool aidenoise::available(const Glib::ustring&)
{
    return false;
}

bool aidenoise::apply(rtengine::IImagefloat&, const Glib::ustring&, rtengine::ProgressListener*)
{
    return false;
}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <glibmm/ustring.h>

namespace rtengine {
class IImagefloat;
class ProgressListener;
}

namespace aidenoise {

bool available(const Glib::ustring& appDir);
bool apply(rtengine::IImagefloat& image, const Glib::ustring& appDir, rtengine::ProgressListener* progress);

} // namespace aidenoise

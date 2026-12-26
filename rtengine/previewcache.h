// SPDX-License-Identifier: GPL-3.0-or-later
// Whether the navigator preview (ImProcCoordinator::updatePreviewImage) can use the image it kept after the
// geometry correction (lens, rotation, perspective: ipf.transform) instead of computing it again.
//
// The preview corrects the geometry at every update, about 13-23 ms on a 24 MP photo, although only
// M_TRANSFORM events change it. The source of the preview carries a version that grows whenever the data
// under the correction can change: a read, spot removal, dehaze or tone mapping, local adjustments written
// back. The kept image is used again while its version is current and the event has no M_TRANSFORM.
#pragma once

#include "refreshmap.h"

namespace previewcache
{

inline bool reuseTransform(bool cached, int todo, unsigned cachedVersion, unsigned sourceVersion)
{
    return cached && !(todo & M_TRANSFORM) && cachedVersion == sourceVersion;
}

}

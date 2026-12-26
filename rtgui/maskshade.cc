// SPDX-License-Identifier: GPL-3.0-or-later
#include "maskshade.h"

#include <algorithm>
#include <cstdint>

#include "editcoordsys.h"

MaskShade::MaskShade()
{
    datum = IMAGE;
    setHoverable(false);
}

void MaskShade::setSpot(const ControlSpotPanel::SpotRow& spot, int imW, int imH)
{
    imW_ = imW;
    imH_ = imH;
    shape_ = spot.shape;
    const float xc = imW * (spot.centerX / 2000.f + 0.5f);
    const float yc = imH * (spot.centerY / 2000.f + 0.5f);
    box_ = {xc, yc, imW * spot.locX / 2000.f, imW * spot.locXL / 2000.f, imH * spot.locY / 2000.f, imH * spot.locYT / 2000.f};
    linear_ = rtengine::locallabshape::makeLinear(xc, yc, spot.gradAngle, spot.gradWidth / 2000.f * std::max(imW, imH));
    ach_ = spot.transit / 100.f;
    weak_ = spot.transitweak;
    gradient_ = spot.transitgrad;
}

void MaskShade::setCrop(bool enabled, int x, int y, int w, int h)
{
    crop_ = enabled;
    cropX_ = x;
    cropY_ = y;
    cropW_ = w;
    cropH_ = h;
}

float MaskShade::strengthAt(float x, float y) const
{
    switch (shape_) {
        case 0:
            return rtengine::locallabshape::ellipseStrength(box_, x, y, ach_, weak_, gradient_);

        case 2:
            return rtengine::locallabshape::linearStrength(linear_, x, y, weak_);

        default:
            return rtengine::locallabshape::rectStrength(box_, x, y, ach_, weak_, gradient_);
    }
}

void MaskShade::drawOuterGeometry(Cairo::RefPtr<Cairo::Context>& cr, ObjectMOBuffer*, EditCoordSystem& coordSystem)
{
    if (!(flags & F_VISIBLE) || imW_ <= 0 || imH_ <= 0) {
        return;
    }

    double x1, y1, x2, y2;
    cr->get_clip_extents(x1, y1, x2, y2);
    const int left = static_cast<int>(x1);
    const int top = static_cast<int>(y1);
    const int cols = static_cast<int>((x2 - left) / CELL) + 1;
    const int rows = static_cast<int>((y2 - top) / CELL) + 1;

    if (cols <= 0 || rows <= 0) {
        return;
    }

    // One pixel per cell (premultiplied ARGB), scaled up with bilinear filtering.
    const Cairo::RefPtr<Cairo::ImageSurface> cells = Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, cols, rows);
    cells->flush();
    unsigned char* const data = cells->get_data();
    const int stride = cells->get_stride();

    for (int row = 0; row < rows; ++row) {
        uint32_t* const line = reinterpret_cast<uint32_t*>(data + row * stride);

        for (int col = 0; col < cols; ++col) {
            int ix, iy;
            coordSystem.screenCoordToImage(left + col * CELL + CELL / 2., top + row * CELL + CELL / 2., ix, iy);
            float s = 0.f;

            const bool shown = crop_ ? ix >= cropX_ && iy >= cropY_ && ix < cropX_ + cropW_ && iy < cropY_ + cropH_
                                     : ix >= 0 && iy >= 0 && ix < imW_ && iy < imH_;

            if (shown) {
                s = std::max(0.f, std::min(1.f, strengthAt(ix, iy)));
            }

            // rgba(255, 59, 48, 0.45 * s), premultiplied
            const uint32_t a = static_cast<uint32_t>(0.45f * s * 255.f + 0.5f);
            line[col] = (a << 24) | (a << 16) | ((a * 59 / 255) << 8) | (a * 48 / 255);
        }
    }

    cells->mark_dirty();

    const Cairo::RefPtr<Cairo::SurfacePattern> pattern = Cairo::SurfacePattern::create(cells);
    pattern->set_filter(Cairo::FILTER_BILINEAR);
    cr->save();
    cr->translate(left, top);
    cr->scale(CELL, CELL);
    cr->set_source(pattern);
    cr->rectangle(0, 0, cols, rows);
    cr->fill();
    cr->restore();
}

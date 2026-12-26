// SPDX-License-Identifier: GPL-3.0-or-later
// Red overlay of the selected local adjustment spot: the strength of its shape and transition,
// drawn over the preview without processing the image again.
#pragma once

#include "controlspotpanel.h"
#include "editwidgets.h"
#include "rtengine/locallabshape.h"

class MaskShade : public Geometry
{
public:
    static constexpr int CELL = 6; // the strength is sampled every 6 screen pixels

    MaskShade();

    void setSpot(const ControlSpotPanel::SpotRow& spot, int imW, int imH);
    // Only the cropped part of the image is shown; nothing is drawn outside it.
    void setCrop(bool enabled, int x, int y, int w, int h);
    // Strength 0..1 at a point of the full image, as the engine computes the spot's shape.
    float strengthAt(float x, float y) const;

    void drawOuterGeometry(Cairo::RefPtr<Cairo::Context>& cr, ObjectMOBuffer* objectBuffer, EditCoordSystem& coordSystem) override;
    void drawInnerGeometry(Cairo::RefPtr<Cairo::Context>&, ObjectMOBuffer*, EditCoordSystem&) override {}
    void drawToMOChannel(Cairo::RefPtr<Cairo::Context>&, unsigned short, ObjectMOBuffer*, EditCoordSystem&) override {}

private:
    int shape_ = 0; // as SpotRow::shape
    rtengine::locallabshape::Box box_ {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    rtengine::locallabshape::Linear linear_ {0.f, 0.f, 1.f, 0.f, 1.f};
    float ach_ = 0.6f;
    float weak_ = 1.f;
    float gradient_ = 0.f;
    int imW_ = 0;
    int imH_ = 0;
    bool crop_ = false;
    int cropX_ = 0, cropY_ = 0, cropW_ = 0, cropH_ = 0;
};

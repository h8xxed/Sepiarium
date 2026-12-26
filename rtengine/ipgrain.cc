/* -*- C++ -*-
 *
 *  This file is part of RawTherapee.
 *
 *  Copyright (c) 2018 Alberto Griggio <alberto.griggio@gmail.com>
 *  Small adaptation to Rawtherapee Locallab October 2019
 *  RawTherapee is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  RawTherapee is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with RawTherapee.  If not, see <http://www.gnu.org/licenses/>.
 */

/* film grain emulation.
 * Ported from darktable (src/iop/grain.c). Original copyright/license follows
 */
/*
    This file is part of darktable,
    copyright (c) 2010-2012 Henrik Andersson.
    adaptation to Rawtherapee 2021 Jacques Desmis jdesmis@gmail.com

    darktable is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    darktable is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with darktable.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "filmgrain.h"
#include "imagefloat.h"
#include "improcfun.h"
#include "labimage.h"
#include "procparams.h"

namespace rtengine
{

void ImProcFunctions::filmGrain(Imagefloat *rgb, int isogr, int strengr, int scalegr, float divgr, int bfw, int bfh, int call, int fw, int fh)
{
    if (settings->verbose) {
        printf("iso=%i strength=%i scale=%i gamma=%f\n", isogr, strengr, scalegr, divgr);
    }

    // The frame the grain is laid out on: the spot's buffer, or the full image for calls 1 and 3.
    const bool fullImage = call == 1 || call == 3;
    filmgrain::apply(rgb->g.ptrs, rgb->getWidth(), rgb->getHeight(), filmgrain::fromLocallab(isogr, strengr, scalegr, divgr),
                     0, 0, fullImage ? fw : bfw, fullImage ? fh : bfh, scale, multiThread);
}

void ImProcFunctions::globalGrain(LabImage *lab, const procparams::GrainParams &p, int ox, int oy, int fullW, int fullH, double previewScale)
{
    if (!p.enabled || p.amount <= 0) {
        return;
    }

    filmgrain::apply(lab->L, lab->W, lab->H, filmgrain::fromSliders(p.amount, p.size, p.roughness),
                     ox, oy, fullW, fullH, previewScale, multiThread);
}

} // namespace rtengine

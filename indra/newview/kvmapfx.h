/**
 * @file kvmapfx.h
 * @brief S24 Map effects: relief, contours, water depth, extruded buildings with sun shadows, and the screen effects
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef LL_KVMAPFX_H
#define LL_KVMAPFX_H

#include "v3dmath.h"
#include "v3math.h"
#include "v4color.h"

#include <functional>

class LLViewerRegion;

// The effects of the S24 Map, drawn over a map that shows a flat picture of each region. They use only what the viewer already
// holds: the heights of the regions near you, the objects it knows, and the sun of the world. Far regions get none of it.
namespace KVMapFx
{
    // the relief, contours and water depth of one region over its land picture (left..right, bottom..top in view pixels)
    void drawRelief(LLViewerRegion* region, F32 left, F32 bottom, F32 right, F32 top, const LLColor4& accent);

    // the objects around a point as extruded boxes with sun shadows. to_view turns a global position into view pixels; a
    // building rises up the screen by lift times its height (0 draws footprints and roofs only).
    void drawBuildings(const std::function<LLVector3(const LLVector3d&)>& to_view, const LLVector3d& centre, F32 pixels_per_meter,
                       S32 view_width, S32 view_height, F32 lift, const LLColor4& accent);

    // fine dark lines and an edge vignette over a view
    void drawScreenFx(S32 view_width, S32 view_height);

    // a turning radar arm from a point, fading behind it
    // a ring of degree ticks with a pointer at north, round the middle of the map
    void drawCompass(F32 x, F32 y, F32 radius, const LLColor4& accent);

    // the glow of a busy region: a soft disc of the accent colour
    void drawGlow(F32 cx, F32 cy, F32 radius, F32 strength, const LLColor4& accent);
}

#endif  // LL_KVMAPFX_H

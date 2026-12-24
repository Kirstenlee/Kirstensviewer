/**
 * @file llvowater.h
 * @brief Description of LLVOWater class
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#ifndef LL_VOWATER_H
#define LL_VOWATER_H

#include "llviewerobject.h"
#include "llviewertexture.h"
#include "dxpipeline.h"
#include "v2math.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llvowater: water surface objects. LLVOWater is region and hole water,
// LLVOVoidWater the void water beyond the region.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24

class LLVOWater : public LLStaticViewerObject
{
public:
    // +---------------------------------------------------------------------+
    // | STATE                                                               |
    // +---------------------------------------------------------------------+

    // [LL] edge patch flag, set for the void water around the region.
    void setIsEdgePatch(const bool edge_patch);
    bool getIsEdgePatch() const { return mIsEdgePatch; }

    // +---------------------------------------------------------------------+
    // | LIFETIME                                                            |
    // +---------------------------------------------------------------------+

    // [LL] construction.
    LLVOWater(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp);

    // +---------------------------------------------------------------------+
    // | OBJECT UPDATES                                                      |
    // +---------------------------------------------------------------------+

    // [LL] always false, so idleUpdate() is not called.
    /*virtual*/ bool isActive() const;
    /*virtual*/ void idleUpdate(LLAgent &agent, const F64 &time);
    // [LL] fixed angle and area.
    /*virtual*/ void setPixelAreaAndAngle(LLAgent &agent);

    // +---------------------------------------------------------------------+
    // | GEOMETRY AND SPATIAL EXTENTS                                        |
    // +---------------------------------------------------------------------+

    // [LL] drawable, water grid and bounds.
    /*virtual*/ LLDrawable* createDrawable(LLPipeline *pipeline);
    /*virtual*/ bool        updateGeometry(LLDrawable* drawable);
    /*virtual*/ void        updateSpatialExtents(LLVector4a& newMin, LLVector4a& newMax);

    // +---------------------------------------------------------------------+
    // | PARTITIONS                                                          |
    // +---------------------------------------------------------------------+

    // [LL] water or void water partition.
    virtual U32 getPartitionType() const;

protected:
    bool mIsEdgePatch;
    S32  mRenderType;   // [LL] water or void water render type
};

// [LL] void water: same grid, its own render type and partition.
class LLVOVoidWater : public LLVOWater
{
public:
    LLVOVoidWater(LLUUID const& id, LLPCode pcode, LLViewerRegion* regionp) : LLVOWater(id, pcode, regionp)
    {
        mRenderType = LLPipeline::RENDER_TYPE_VOIDWATER;
    }

    /*virtual*/ U32 getPartitionType() const;
};

#endif // LL_VOWATER_H

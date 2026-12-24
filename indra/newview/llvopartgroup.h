/**
 * @file llvopartgroup.h
 * @brief Group of particle systems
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

#ifndef LL_LLVOPARTGROUP_H
#define LL_LLVOPARTGROUP_H

#include "llviewerobject.h"
#include "v3math.h"
#include "v3color.h"
#include "llframetimer.h"
#include "llviewerpartsim.h"
#include "DXVertexBuffer.h"

class LLViewerPartGroup;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llvopartgroup: particle groups - faces, billboard quads, picking, batching.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// Sections: STATE, LIFETIME, OBJECT UPDATES, PARTICLE QUERIES, FACES, QUADS,
//           PICKING, PARTITION

class LLVOPartGroup : public LLAlphaObject
{
public:
    // +---------------------------------------------------------------------+
    // | STATE                                                               |
    // +---------------------------------------------------------------------+

    // [LL] Vertex streams of a particle buffer.
    enum
    {
        VERTEX_DATA_MASK =  DXVertexBuffer::MAP_VERTEX |
                            DXVertexBuffer::MAP_NORMAL |
                            DXVertexBuffer::MAP_TEXCOORD0 |
                            DXVertexBuffer::MAP_COLOR |
                            DXVertexBuffer::MAP_EMISSIVE |
                            DXVertexBuffer::MAP_TEXTURE_INDEX
    };

    // +---------------------------------------------------------------------+
    // | LIFETIME                                                            |
    // +---------------------------------------------------------------------+

    // [LL] Create with no particle group.
    LLVOPartGroup(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp);

    // [LL] Particle drawable.
    /*virtual*/ LLDrawable* createDrawable(LLPipeline *pipeline);

    // +---------------------------------------------------------------------+
    // | OBJECT UPDATES                                                      |
    // +---------------------------------------------------------------------+

    // [LL] Idle and texture hooks.
    /*virtual*/ bool    isActive() const; // Whether this object needs to do an idleUpdate.
    void idleUpdate(LLAgent &agent, const F64 &time);
    /*virtual*/ void updateTextures();

    // [S24] Leaves the pixel area alone.
    /*virtual*/ void setPixelAreaAndAngle(LLAgent &agent);

    // [LL] Bounds.
    virtual F32 getBinRadius();
    virtual void updateSpatialExtents(LLVector4a& newMin, LLVector4a& newMax);

    // +---------------------------------------------------------------------+
    // | PARTICLE QUERIES                                                    |
    // +---------------------------------------------------------------------+

    // [LL] Per particle, by face index.
    void getBlendFunc(S32 idx, DXRender::eBlendFactor& src, DXRender::eBlendFactor& dst);
    LLUUID getPartOwner(S32 idx);
    LLUUID getPartSource(S32 idx);

    // [LL] Owning particle group.
    void setViewerPartGroup(LLViewerPartGroup *part_groupp)     { mViewerPartGroupp = part_groupp; }
    LLViewerPartGroup* getViewerPartGroup() { return mViewerPartGroupp; }

    // [LL] Partition.
    virtual U32 getPartitionType() const;

    // +---------------------------------------------------------------------+
    // | FACES AND QUADS                                                     |
    // +---------------------------------------------------------------------+

    // [LL] Faces per particle, then vertex data.
    /*virtual*/ bool        updateGeometry(LLDrawable* drawable);
    void        getGeometry(const LLViewerPart& part,
                                LLStrider<LLVector4a>& verticesp);
                void        getGeometry(S32 idx,
                                LLStrider<LLVector4a>& verticesp,
                                LLStrider<LLVector3>& normalsp,
                                LLStrider<LLVector2>& texcoordsp,
                                LLStrider<LLColor4U>& colorsp,
                                LLStrider<LLColor4U>& emissivep,
                                LLStrider<U16>& indicesp);
    void updateFaceSize(S32 idx) { }

    // +---------------------------------------------------------------------+
    // | PICKING                                                             |
    // +---------------------------------------------------------------------+

    // [LL] Ray pick against the quads.
    /*virtual*/ bool lineSegmentIntersect(const LLVector4a& start, const LLVector4a& end,
                                          S32 face,
                                          bool pick_transparent,
                                          bool pick_rigged,
                                          bool pick_unselectable,
                                          S32* face_hit,
                                          LLVector4a* intersection,
                                          LLVector2* tex_coord,
                                          LLVector4a* normal,
                                          LLVector4a* tangent);

protected:
    // [LL] Destroyed through unref().
    ~LLVOPartGroup();

    // [LL] The particles drawn by this object.
    LLViewerPartGroup *mViewerPartGroupp;

    // [LL] Point the billboards face.
    virtual LLVector3 getCameraPosition() const;
};

// [LL] HUD particles: own render type, partition and view point.
class LLVOHUDPartGroup : public LLVOPartGroup
{
public:
    LLVOHUDPartGroup(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp) :
      LLVOPartGroup(id, pcode, regionp)
    {
    }
protected:
    LLDrawable* createDrawable(LLPipeline *pipeline);
    U32 getPartitionType() const;
    virtual LLVector3 getCameraPosition() const;
};

#endif // LL_LLVOPARTGROUP_H

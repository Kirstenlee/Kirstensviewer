/**
 * @file llvotree.h
 * @brief LLVOTree class header file
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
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

#ifndef LL_LLVOTREE_H
#define LL_LLVOTREE_H

#include "llviewerobject.h"
#include "xform.h"

class LLFace;
class LLDrawPool;
class LLViewerFetchedTexture;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llvotree: Linden trees - species table, level of detail, mesh build, picking.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// Sections: STATE, SPECIES TABLE, LIFETIME, UPDATES, DETAIL, GEOMETRY,
//           MESH BUILDING, BOUNDS AND PICKING

class LLVOTree : public LLViewerObject
{
protected:
    // [LL] Reference counted; destroyed through unref().
    ~LLVOTree();

public:
    // +-------------------------------------------------------------------------+
    // | SPECIES TABLE                                                           |
    // +-------------------------------------------------------------------------+

    // [LL] One species as read from trees.xml.
    struct TreeSpeciesData
    {
        LLUUID mTextureID;

        F32             mBranchLength;  // Scale (length) of tree branches
        F32             mDroop;         // Droop from vertical (degrees) at each branch recursion
        F32             mTwist;         // Twist
        F32             mBranches;      // Number of branches emitted at each recursion level
        U8              mDepth;         // Number of recursions to tips of branches
        F32             mScaleStep;     // Multiplier for scale at each recursion level
        U8              mTrunkDepth;

        F32             mLeafScale;     // Scales leaf texture when rendering
        F32             mTrunkLength;   // Scales branch diameters when rendering
        F32             mBillboardScale; // Scales the billboard representation
        F32             mBillboardRatio; // Height to width aspect ratio
        F32             mTrunkAspect;
        F32             mBranchAspect;
        F32             mRandomLeafRotate;
        F32             mNoiseScale;    //  Scaling of noise function in perlin space (norm = 1.0)
        F32             mNoiseMag;      //  amount of perlin noise to deform by (0 = none)
        F32             mTaper;         //  amount of perlin noise to deform by (0 = none)
        F32             mRepeatTrunkZ;  //  Times to repeat the trunk texture vertically along trunk
    };

    // [LL] Load and free the species table.
    static void initClass();
    static void cleanupClass();

    // [LL] One past the highest species id.
    static S32 sMaxTreeSpecies;

    // +-------------------------------------------------------------------------+
    // | LIFETIME                                                                |
    // +-------------------------------------------------------------------------+

    // [LL] A new tree with no species yet.
    LLVOTree(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp);

    // [LL] One face in the tree pool.
    /*virtual*/ LLDrawable* createDrawable(LLPipeline *pipeline);

    // +-------------------------------------------------------------------------+
    // | UPDATES                                                                 |
    // +-------------------------------------------------------------------------+

    // [LL] Species and parameters from the simulator.
    /*virtual*/ U32 processUpdateMessage(LLMessageSystem *mesgsys,
                                            void **user_data,
                                            U32 block_num, const EObjectUpdateType update_type,
                                            LLDataPacker *dp);

    // [LL] Trunk LOD and rebuild triggers.
    /*virtual*/ void idleUpdate(LLAgent &agent, const F64 &time);

    // +-------------------------------------------------------------------------+
    // | DETAIL                                                                  |
    // +-------------------------------------------------------------------------+

    // [LL] True when the LOD factor hides every tree.
    static bool isTreeRenderingStopped();

    // [S24] Screen size and view angle for LOD.
    /*virtual*/ void setPixelAreaAndAngle(LLAgent &agent);

    // [LL] Debug overlay of the pixel area.
    /*virtual*/ void updateTextures();

    // [LL] Tree LOD factor, and the number of trunk LODs.
    static F32 sTreeFactor;
    static const S32 sMAX_NUM_TREE_LOD_LEVELS;

    // +-------------------------------------------------------------------------+
    // | GEOMETRY                                                                |
    // +-------------------------------------------------------------------------+

    // [LL] Reference shapes, then the per-tree mesh.
    /*virtual*/ bool        updateGeometry(LLDrawable* drawable);
    void updateMesh();

    // +-------------------------------------------------------------------------+
    // | MESH BUILDING                                                           |
    // +-------------------------------------------------------------------------+

    // [LL] Buffer sizes; walks exactly as genBranchPipeline does.
    void calcNumVerts(U32& vert_count, U32& index_count, S32 trunk_LOD, S32 stop_level, U16 depth, U16 trunk_depth, F32 branches);

    // [LL] Copy one reference shape into the mesh.
    void appendMesh(LLStrider<LLVector3>& vertices,
                         LLStrider<LLVector3>& normals,
                         LLStrider<LLVector2>& tex_coords,
                         LLStrider<LLColor4U>& colors,
                         LLStrider<U16>& indices,
                         U16& idx_offset,
                         LLMatrix4& matrix,
                         LLMatrix4& norm_mat,
                         S32 vertex_offset,
                         S32 vertex_count,
                         S32 index_count,
                         S32 index_offset);

    // [LL] Recursive trunk, branch and leaf emitter.
    void genBranchPipeline(LLStrider<LLVector3>& vertices,
                                 LLStrider<LLVector3>& normals,
                                 LLStrider<LLVector2>& tex_coords,
                                 LLStrider<LLColor4U>& colors,
                                 LLStrider<U16>& indices,
                                 U16& index_offset,
                                 LLMatrix4& matrix,
                                 S32 trunk_LOD,
                                 S32 stop_level,
                                 U16 depth,
                                 U16 trunk_depth,
                                 F32 scale,
                                 F32 twist,
                                 F32 droop,
                                 F32 branches);

    // +-------------------------------------------------------------------------+
    // | BOUNDS AND PICKING                                                      |
    // +-------------------------------------------------------------------------+

    // [LL] Drawable radius and spatial box.
    void updateRadius();
    /*virtual*/ void        updateSpatialExtents(LLVector4a &min, LLVector4a &max);

    // [LL] Tree partition.
    virtual U32 getPartitionType() const;

    // [LL] Ray pick around the trunk.
     /*virtual*/ bool lineSegmentIntersect(const LLVector4a& start, const LLVector4a& end,
                                          S32 face = -1,                        // which face to check, -1 = ALL_SIDES
                                          bool pick_transparent = false,
                                          bool pick_rigged = false,
                                          bool pick_unselectable = true,
                                          S32* face_hit = NULL,                 // which face was hit
                                          LLVector4a* intersection = NULL,       // return the intersection point
                                          LLVector2* tex_coord = NULL,          // return the texture coordinates of the intersection point
                                          LLVector4a* normal = NULL,             // return the surface normal at the intersection point
                                          LLVector4a* tangent = NULL           // return the surface tangent at the intersection point
        );

    // [LL] The tree pool reads the protected state.
    friend class LLDrawPoolTree;

protected:
    // [LL] Per-tree state: species parameters, reference shapes, texture.
    LLPointer<DXVertexBuffer> mReferenceBuffer; //reference geometry for generating tree mesh
    F32 mAllocRetryTime = 0.f; // no rebuild retry before this frame time after a failed allocation
    LLPointer<LLViewerFetchedTexture> mTreeImagep;  // Pointer to proper tree image

    U8              mSpecies;       // Species of tree
    F32             mBranchLength = 0.f;  // Scale (length) of tree branches
    F32             mTrunkLength = 0.f;   // Trunk length (first recursion)
    F32             mDroop = 0.f;         // Droop from vertical (degrees) at each branch recursion
    F32             mTwist = 0.f;         // Twist
    F32             mBranches = 0.f;      // Number of branches emitted at each recursion level
    U8              mDepth = 0;         // Number of recursions to tips of branches
    F32             mScaleStep = 0.f;     // Multiplier for scale at each recursion level
    U8              mTrunkDepth = 0;
    U32             mTrunkLOD;
    F32             mLeafScale = 0.f;     // Scales leaf texture when rendering

    F32             mBillboardScale = 0.f;    //  How big to draw the billboard?
    F32             mBillboardRatio = 0.f;    //  Height to width ratio of billboard
    F32             mTrunkAspect = 0.f;       //  Ratio between width/length of trunk
    F32             mBranchAspect = 0.f;  //  Ratio between width/length of branch

    // [LL] Placement baked into the mesh, to spot moves.
    LLVector3 mLastPosition;
    LLQuaternion mLastRotation;

    typedef std::map<U32, TreeSpeciesData*> SpeciesMap;
    static SpeciesMap sSpeciesTable;

    static S32 sLODIndexOffset[4];
    static S32 sLODIndexCount[4];
    static S32 sLODVertexOffset[4];
    static S32 sLODVertexCount[4];
    static S32 sLODSlices[4];
    static F32 sLODAngles[4];
};

#endif

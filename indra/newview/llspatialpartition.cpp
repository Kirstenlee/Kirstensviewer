/**
 * @file llspatialpartition.cpp
 * @brief LLSpatialGroup class implementation and supporting functions
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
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

#include "llviewerprecompiledheaders.h"

#include "llspatialpartition.h"

#include "llappviewer.h"
#include "lltexturecache.h"
#include "lltexturefetch.h"
#include "llimageworker.h"
#include "llviewerwindow.h"
#include "llviewerobjectlist.h"
#include "llui.h"
#include "llvovolume.h"
#include "llvolume.h"
#include "llvolumeoctree.h"
#include "llviewercamera.h"
#include "llface.h"
#include "llfloatertools.h"
#include "llviewercontrol.h"
#include "llviewerregion.h"
#include "llcamera.h"
#include "dxpipeline.h"
#include "llreflectionmap.h"
#include "llmeshrepository.h"
#include "DXRender.h"
#include "dxdrawpool.h"
#include "lloctree.h"
#include "llphysicsshapebuilderutil.h"
#include "llvoavatar.h"
#include "llvolumemgr.h"
#include "llviewershadermgr.h"
#include "llcontrolavatar.h"
#include "DXDevice.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Spatial groups and partitions: the octree that culls, rebuilds, picks and
// debug-draws the scene, plus the draw info and cull result types.
//   [LL]  Linden code retained
//   [S24] written or changed by S24
//
// Sections, in file order:
//   GROUP LIFETIME AND MEMBERSHIP
//   GROUP REBUILD
//   OCTREE LISTENER, DISTANCE AND LOD
//   PARTITION - PUT, MOVE AND SHIFT
//   CULL TRAVERSALS
//   BOX DRAWING
//   CULLING ENTRY POINTS
//   VERTEX PUSHERS
//   DEBUG OVERLAYS - OCTREE, X-RAY AND BOUNDS
//   DEBUG OVERLAY - NORMALS
//   DEBUG OVERLAY - PHYSICS SHAPES
//   DEBUG OVERLAYS - BATCHES, TEXTURES AND LIGHTS
//   DEBUG OVERLAYS - RAYCAST AND AVATARS
//   DEBUG TRAVERSALS
//   PICKING
//   DRAW INFO
//   CULL RESULT
// +-------------------------------------------------------------------------+

extern bool gShiftFrame;

U32 LLSpatialGroup::sNodeCount = 0;

bool LLSpatialGroup::sNoDelete = false;

// enable expensive sanity checks around redundant drawable and group insertion to LLCullResult
#define LL_DEBUG_CULL_RESULT 0

// +-------------------------------------------------------------------------+
// | GROUP LIFETIME AND MEMBERSHIP                                           |
// +-------------------------------------------------------------------------+

// [LL] releases the draw map
LLSpatialGroup::~LLSpatialGroup()
{
    if (DXDevice::sDebugDX)
    {
        DXPipeline::checkReferences(gPipeline, this);
    }

    sNodeCount--;

    clearDrawMap();

    // [LL] a probe can outlive its group until the next sweep, or until its capture finishes
    if (mReflectionProbe.notNull() && mReflectionProbe->mGroup == this)
    {
        mReflectionProbe->mGroup = nullptr;
    }
}

// [LL] drops every batch
void LLSpatialGroup::clearDrawMap()
{
    mDrawMap.clear();
}

// [LL] live group in the HUD partition
bool LLSpatialGroup::isHUDGroup() const
{
    if (hasState(DEAD))
        return false;

    LLSpatialPartition* part = static_cast<LLSpatialPartition*>(mSpatialPartition);
    return part && part->isHUDPartition();
}

// [LL] true when a moved drawable still belongs to this node
bool LLSpatialGroup::updateInGroup(LLDrawable *drawablep)
{
    drawablep->updateSpatialExtents();

    OctreeNode* parent = mOctreeNode->getOctParent();

    if (mOctreeNode->isInside(drawablep->getPositionGroup()) &&
        (mOctreeNode->contains(drawablep->getEntry()) ||
         (drawablep->getBinRadius() > mOctreeNode->getSize()[0] &&
                parent && parent->getElementCount() >= gOctreeMaxCapacity)))
    {
        unbound();
        setState(OBJECT_DIRTY);
        return true;
    }

    return false;
}

// [S24] grows the bounds to cover another box; the half-size is max minus min
void LLSpatialGroup::expandExtents(const LLVector4a* addingExtents, const LLXformMatrix& currentTransform)
{
    // Get coordinates of the adding extents
    const LLVector4a& min = addingExtents[0];
    const LLVector4a& max = addingExtents[1];

    // Get coordinates of all corners of the bounding box
    LLVector3 corners[] =
    {
        LLVector3(min[0], min[1], min[2]),
        LLVector3(min[0], min[1], max[2]),
        LLVector3(min[0], max[1], min[2]),
        LLVector3(min[0], max[1], max[2]),
        LLVector3(max[0], min[1], min[2]),
        LLVector3(max[0], min[1], max[2]),
        LLVector3(max[0], max[1], min[2]),
        LLVector3(max[0], max[1], max[2])
    };

    // New extents (to be expanded)
    LLVector3 extents[] =
    {
        LLVector3(mExtents[0].getF32ptr()),
        LLVector3(mExtents[1].getF32ptr())
    };

    LLQuaternion backwardRotation = ~currentTransform.getWorldRotation();
    for (LLVector3& corner : corners)
    {
        // Make coordinates relative to the current position
        corner -= currentTransform.getWorldPosition();
        // Rotate coordinates backward to the current rotation
        corner.rotVec(backwardRotation);
        // Expand root extents on the current corner
        for (int j = 0; j < 3; ++j)
        {
            if (corner[j] < extents[0][j])
                extents[0][j] = corner[j];
            if (corner[j] > extents[1][j])
                extents[1][j] = corner[j];
        }
    }

    // Set new expanded extents
    mExtents[0].load3(extents[0].mV);
    mExtents[1].load3(extents[1].mV);

    // Calculate new center and size
    mBounds[0].setAdd(mExtents[0], mExtents[1]);
    mBounds[0].mul(0.5f);
    // [S24] max minus min: the half-size must be positive for the frustum test
    mBounds[1].setSub(mExtents[1], mExtents[0]);
    mBounds[1].mul(0.5f);
}

// [LL] takes a drawable and queues a rebuild
bool LLSpatialGroup::addObject(LLDrawable *drawablep)
{
    if(!drawablep)
    {
        return false;
    }
    {
        drawablep->setGroup(this);
        setState(static_cast<U32>(OBJECT_DIRTY) | static_cast<U32>(GEOM_DIRTY));
        setOcclusionState(LLSpatialGroup::DISCARD_QUERY, LLSpatialGroup::STATE_MODE_ALL_CAMERAS);
        DXPipeline::markRebuild(gPipeline, this);
        if (drawablep->isSpatialBridge())
        {
            mBridgeList.push_back((LLSpatialBridge*) drawablep);
        }
        if (drawablep->getRadius() > 1.f)
        {
            setState(IMAGE_DIRTY);
        }
    }

    return true;
}

// +-------------------------------------------------------------------------+
// | GROUP REBUILD                                                           |
// +-------------------------------------------------------------------------+

// [LL] rebuilds through the partition and queues any mesh update
void LLSpatialGroup::rebuildGeom()
{
    if (!isDead())
    {
        getSpatialPartition()->rebuildGeom(this);

        if (hasState(LLSpatialGroup::MESH_DIRTY))
        {
            DXPipeline::markMeshDirty(gPipeline, this);
        }
    }
}

// [LL] mesh update through the partition
void LLSpatialGroup::rebuildMesh()
{
    if (!isDead())
    {
        getSpatialPartition()->rebuildMesh(this);
    }
}

// [S24] one vertex buffer per group; a failed allocation is retried a few times
void LLSpatialPartition::rebuildGeom(LLSpatialGroup* group)
{
    if (group->isDead() || !group->hasState(LLSpatialGroup::GEOM_DIRTY))
    {
        return;
    }

    if (group->changeLOD())
    {
        group->mLastUpdateDistance = group->mDistance;
        group->mLastUpdateViewAngle = group->mViewAngle;
    }


    group->clearDrawMap();

    U32 index_count = 0;
    U32 vertex_count = 0;
    bool alloc_failed = false;

    addGeometryCount(group, vertex_count, index_count);

    if (vertex_count > 0 && index_count > 0)
    { //create vertex buffer containing volume geometry for this node
        {
            group->mBuilt = 1.f;
            if (group->mVertexBuffer.isNull() ||
                group->mVertexBuffer->getNumVerts() != vertex_count ||
                group->mVertexBuffer->getNumIndices() != index_count) // [S24] compare index count with index count
            {
                group->mVertexBuffer = new DXVertexBuffer(mVertexDataMask);
                if (!group->mVertexBuffer->allocateBuffer(vertex_count, index_count))
                {
                    LL_WARNS() << "Failed to allocate Vertex Buffer on rebuild to "
                        << vertex_count << " vertices and "
                        << index_count << " indices" << LL_ENDL;
                    group->mVertexBuffer = NULL;
                    group->mBufferMap.clear();
                    alloc_failed = true;
                }
            }
        }

        if (group->mVertexBuffer)
        {
            getGeometry(group);
        }
    }
    else
    {
        group->mVertexBuffer = NULL;
        group->mBufferMap.clear();
    }

    group->mLastUpdateTime = gFrameTimeSeconds;

    // [S24] a failed allocation stays dirty for a few retries, then waits for the next change to the group
    static constexpr U8 MAX_ALLOC_RETRIES = 5;
    if (alloc_failed && group->mAllocRetries < MAX_ALLOC_RETRIES)
    {
        ++group->mAllocRetries;
        return;
    }
    if (!alloc_failed)
    {
        group->mAllocRetries = 0;
    }
    group->clearState(LLSpatialGroup::GEOM_DIRTY);
}


// [LL] nothing to update in place
void LLSpatialPartition::rebuildMesh(LLSpatialGroup* group)
{

}

// [LL] parent node's group
LLSpatialGroup* LLSpatialGroup::getParent()
{
    return (LLSpatialGroup*)LLViewerOctreeGroup::getParent();
    }

// [S24] detaches a drawable and its bridge entry
bool LLSpatialGroup::removeObject(LLDrawable *drawablep, bool from_octree)
{

    if(!drawablep)
    {
        return false;
    }

    unbound();

    // bridges leave mBridgeList on both removal paths
    if (drawablep->isSpatialBridge())
    {
        for (bridge_list_t::iterator i = mBridgeList.begin(); i != mBridgeList.end(); ++i)
        {
            if (*i == drawablep)
            {
                mBridgeList.erase(i);
                break;
            }
        }
    }

    if (mOctreeNode && !from_octree)
    {
        drawablep->setGroup(NULL);
    }
    else
    {
        drawablep->setGroup(NULL);
        setState(GEOM_DIRTY);
        DXPipeline::markRebuild(gPipeline, this);

        if (getElementCount() == 0)
        { //delete draw map on last element removal since a rebuild might never happen
            clearDrawMap();
        }
    }
    return true;
}

// [LL] moves the node and its bounds with a region shift
void LLSpatialGroup::shift(const LLVector4a &offset)
{
    LLVector4a t = mOctreeNode->getCenter();
    t.add(offset);
    mOctreeNode->setCenter(t);
    mOctreeNode->updateMinMax();
    mBounds[0].add(offset);
    mExtents[0].add(offset);
    mExtents[1].add(offset);
    mObjectBounds[0].add(offset);
    mObjectExtents[0].add(offset);
    mObjectExtents[1].add(offset);

    if (!getSpatialPartition()->mRenderByGroup &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_TREE &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_TERRAIN &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_BRIDGE &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_AVATAR &&
        getSpatialPartition()->mPartitionType != LLViewerRegion::PARTITION_CONTROL_AV)
    {
        setState(GEOM_DIRTY);
        DXPipeline::markRebuild(gPipeline, this);
    }
}

// +-------------------------------------------------------------------------+
// | OCTREE LISTENER, DISTANCE AND LOD                                       |
// +-------------------------------------------------------------------------+

// [LL] attaches to a new octree node
LLSpatialGroup::LLSpatialGroup(OctreeNode* node, LLSpatialPartition* part) : LLOcclusionCullingGroup(node, part),
    mObjectBoxSize(1.f),
    mSurfaceArea(0.f),
    mBuilt(0.f),
    mVertexBuffer(NULL),
    mDistance(0.f),
    mDepth(0.f),
    mLastUpdateDistance(-1.f),
    mLastUpdateTime(gFrameTimeSeconds)
{
    ll_assert_aligned(this,16);

    sNodeCount++;

    mViewAngle.splat(0.f);
    mLastUpdateViewAngle.splat(-1.f);

    setState(SG_INITIAL_STATE_MASK);
    DXPipeline::markRebuild(gPipeline, this);

    // let the reflection map manager know about this spatial group
    mReflectionProbe = gPipeline.mSphereProbes.registerSpatialGroup(this);

    mRadius = 1;
    mPixelArea = 1024.f;
}

// [LL] refreshes radius, distance and pixel area from the world camera
void LLSpatialGroup::updateDistance(LLCamera &camera)
{
    if (LLViewerCamera::sCurCameraID != LLViewerCamera::CAMERA_WORLD)
    {
        LL_WARNS() << "Attempted to update distance for camera other than world camera!" << LL_ENDL;
        llassert(false);
        return;
    }

    if (gShiftFrame)
    {
        return;
    }

#if !LL_RELEASE_FOR_DOWNLOAD
    if (hasState(LLSpatialGroup::OBJECT_DIRTY))
    {
        LL_ERRS() << "Spatial group dirty on distance update." << LL_ENDL;
    }
#endif
    if (!isEmpty())
    {
        mRadius = getSpatialPartition()->mRenderByGroup ? mObjectBounds[1].getLength3().getF32() :
                        (F32) mOctreeNode->getSize().getLength3().getF32();
        mDistance = getSpatialPartition()->calcDistance(this, camera);
        mPixelArea = getSpatialPartition()->calcPixelArea(this, camera);
    }
}

// [S24] camera distance; re-sorts far alpha groups when the view angle changes
F32 LLSpatialPartition::calcDistance(LLSpatialGroup* group, LLCamera& camera)
{

    LLVector4a eye;
    LLVector4a origin;
    origin.load3(camera.getOrigin().mV);

    eye.setSub(group->mObjectBounds[0], origin);

    F32 dist = 0.f;

    if (group->mDrawMap.find(LLRenderPass::PASS_ALPHA) != group->mDrawMap.end())
    {
        LLVector4a v = eye;

        dist = eye.getLength3().getF32();
        eye.normalize3fast();

        if (!group->hasState(LLSpatialGroup::ALPHA_DIRTY))
        {
            if (!group->getSpatialPartition()->isBridge())
            {
                // Within the per-face sort distance faces are ordered at draw time, so no rebuild is needed;
                // the cleared angle rebuilds the group once when it leaves. Particles keep their own handling.
                static LLCachedControl<S32> sort_mode(gSavedSettings, "RenderAlphaSortMode", 1);
                static LLCachedControl<F32> face_sort_distance(gSavedSettings, "RenderAlphaFaceSortDistance", 24.f);
                const U32 partition_type = group->getSpatialPartition()->mPartitionType;
                // cleared angle = was in range; leaving needs a 10% margin so the boundary does not flicker
                const F32 sort_limit = group->mLastUpdateViewAngle.getLength3().getF32() > 0.f
                    ? (F32)face_sort_distance : (F32)face_sort_distance * 1.1f;
                const bool sorted_at_draw = sort_mode != 0
                    && partition_type != LLViewerRegion::PARTITION_PARTICLE
                    && partition_type != LLViewerRegion::PARTITION_HUD_PARTICLE
                    && dist + group->mObjectBounds[1].getLength3().getF32() <= sort_limit;

                if (sorted_at_draw)
                {
                    group->mViewAngle.splat(0.f);
                    group->mLastUpdateViewAngle.splat(0.f);
                }
                else
                {
                    LLVector4a view_angle = eye;

                    LLVector4a diff;
                    diff.setSub(view_angle, group->mLastUpdateViewAngle);

                    // Direction to the group changes with camera translation too, so this also re-sorts on movement.
                    // Lower values re-sort alpha draw order more often.
                    static LLCachedControl<F32> alpha_resort_threshold(gSavedSettings, "RenderAlphaResortThreshold", 0.05f);
                    if (diff.getLength3().getF32() > alpha_resort_threshold)
                    {
                        group->mViewAngle = view_angle;
                        group->mLastUpdateViewAngle = view_angle;
                        group->setState(LLSpatialGroup::ALPHA_DIRTY);
                        DXPipeline::markRebuild(gPipeline, group);
                    }
                }
            }
        }

        //calculate depth of node for alpha sorting

        LLVector3 at = camera.getAtAxis();

        LLVector4a ata;
        ata.load3(at.mV);

        LLVector4a t = ata;
        //front of bounding box
        t.mul(0.25f);
        t.mul(group->mObjectBounds[1]);
        v.sub(t);

        group->mDepth = v.dot3(ata).getF32();
    }
    else
    {
        dist = eye.getLength3().getF32();
    }

    if (dist < 16.f)
    {
        dist /= 16.f;
        dist *= dist;
        dist *= 16.f;
    }

    return dist;
}

// [LL] screen area of the object bounds
F32 LLSpatialPartition::calcPixelArea(LLSpatialGroup* group, LLCamera& camera)
{
    return DXPipeline::calcPixelArea(group->mObjectBounds[0], group->mObjectBounds[1], camera);
}

// [LL] true when distance or state calls for an LOD update
bool LLSpatialGroup::changeLOD()
{

    if (hasState(static_cast<U32>(ALPHA_DIRTY) | static_cast<U32>(OBJECT_DIRTY)))
    {
        //a rebuild is going to happen, update distance and LoD
        return true;
    }

    if (getSpatialPartition()->mSlopRatio > 0.f)
    {
        F32 ratio = (mDistance - mLastUpdateDistance)/(llmax(mLastUpdateDistance, mRadius));

        // box-centre distance can miss LOD changes when the box is much larger than its contents
        if (fabsf(ratio) >= getSpatialPartition()->mSlopRatio)
        {
            return true;
        }
    }

    if (needsUpdate())
    {
        return true;
    }

    return false;
}

// [LL] octree added an entry
void LLSpatialGroup::handleInsertion(const TreeNode* node, LLViewerOctreeEntry* entry)
{
    addObject(static_cast<LLDrawable*>(entry->getDrawable()));
    unbound();
    setState(OBJECT_DIRTY);
}

// [LL] octree removed an entry
void LLSpatialGroup::handleRemoval(const TreeNode* node, LLViewerOctreeEntry* entry)
{
    removeObject(static_cast<LLDrawable*>(entry->getDrawable()), true);
    LLViewerOctreeGroup::handleRemoval(node, entry);
}

// [LL] octree node is going away
void LLSpatialGroup::handleDestruction(const TreeNode* node)
{
    if(isDead())
    {
        return;
    }
    setState(DEAD);

    for (element_iter i = getDataBegin(); i != getDataEnd(); ++i)
    {
        LLViewerOctreeEntry* entry = *i;

        if (entry->getGroup() == this)
        {
            if(entry->hasDrawable())
            {
                static_cast<LLDrawable*>(entry->getDrawable())->setGroup(NULL);
            }
        }
    }

    clearDrawMap();
    mVertexBuffer = NULL;
    mBufferMap.clear();
    mOctreeNode = NULL;
}

// [LL] gives a new child node its group
void LLSpatialGroup::handleChildAddition(const OctreeNode* parent, OctreeNode* child)
{

    if (child->getListenerCount() == 0)
    {
        new LLSpatialGroup(child, getSpatialPartition());
    }
    else
    {
        OCT_ERRS << "LLSpatialGroup redundancy detected." << LL_ENDL;
    }

    unbound();

    assert_states_valid(this);
}

// [LL] recalculates bounds; an animated object root also covers its avatar
void LLSpatialGroup::rebound()
{
    if (!isDirty())
        return;

    super::rebound();

    if (mSpatialPartition->mDrawableType == LLPipeline::RENDER_TYPE_CONTROL_AV)
    {
        llassert(mSpatialPartition->mPartitionType == LLViewerRegion::PARTITION_CONTROL_AV);

        LLSpatialBridge* bridge = getSpatialPartition()->asBridge();
        if (bridge &&
            bridge->mDrawable &&
            bridge->mDrawable->getVObj() &&
            bridge->mDrawable->getVObj()->isRoot())
        {
            LLControlAvatar* controlAvatar = bridge->mDrawable->getVObj()->getControlAvatar();
            if (controlAvatar &&
                controlAvatar->mDrawable &&
                controlAvatar->mControlAVBridge &&
                controlAvatar->mControlAVBridge->mOctree)
            {
                LLSpatialGroup* root = static_cast<LLSpatialGroup*>(controlAvatar->mControlAVBridge->mOctree->getListener(0));
                if (this == root)
                {
                    const LLVector4a* addingExtents = controlAvatar->mDrawable->getSpatialExtents();
                    const LLXformMatrix* currentTransform = bridge->mDrawable->getXform();
                    expandExtents(addingExtents, *currentTransform);
                }
            }
        }
    }
}

// +-------------------------------------------------------------------------+
// | PARTITION - PUT, MOVE AND SHIFT                                         |
// +-------------------------------------------------------------------------+

// [LL] creates the octree and its root group
LLSpatialPartition::LLSpatialPartition(U32 data_mask, bool render_by_group, LLViewerRegion* regionp)
: mRenderByGroup(render_by_group), mBridge(NULL)
{
    mRegionp = regionp;
    mPartitionType = LLViewerRegion::PARTITION_NONE;
    mVertexDataMask = data_mask;
    mDepthMask = false;
    mSlopRatio = 0.25f;
    mInfiniteFarClip = false;

    new LLSpatialGroup(mOctree, this);
}

// [LL] tears down the octree
LLSpatialPartition::~LLSpatialPartition()
{
    cleanup();
}

// [LL] inserts a drawable
LLSpatialGroup *LLSpatialPartition::put(LLDrawable *drawablep, bool was_visible)
{
    drawablep->updateSpatialExtents();

    //keep drawable from being garbage collected
    LLPointer<LLDrawable> ptr = drawablep;

    if(!drawablep->getGroup())
    {
        mOctree->insert(drawablep->getEntry());
    }

    LLSpatialGroup* group = drawablep->getSpatialGroup();

    if (group && was_visible && group->isOcclusionState(LLSpatialGroup::QUERY_PENDING))
    {
        group->setOcclusionState(LLSpatialGroup::DISCARD_QUERY, LLSpatialGroup::STATE_MODE_ALL_CAMERAS);
    }

    return group;
}

// [S24] removes a drawable from its group
void LLSpatialPartition::remove(LLDrawable *drawablep, LLSpatialGroup *curp)
{
    if (!curp->removeObject(drawablep))
    {
        OCT_ERRS << "Failed to remove drawable from octree!" << LL_ENDL;
    }
    else
    {
        drawablep->setGroup(NULL);
    }
}

// [LL] re-places a drawable that moved, possibly into another partition
void LLSpatialPartition::move(LLDrawable *drawablep, LLSpatialGroup *curp, bool immediate)
{
    if (!drawablep)
    {
        OCT_ERRS << "LLSpatialPartition::move was passed a bad drawable." << LL_ENDL;
        return;
    }

    bool was_visible = curp ? curp->isVisible() : false;

    if (curp && curp->getSpatialPartition() != this)
    {
        //keep drawable from being garbage collected
        LLPointer<LLDrawable> ptr = drawablep;
        curp->getSpatialPartition()->remove(drawablep, curp);
        put(drawablep, was_visible);
        return;
    }

    if (curp && curp->updateInGroup(drawablep))
    {
        // Already updated, don't need to do anything
        return;
    }

    //keep drawable from being garbage collected
    LLPointer<LLDrawable> ptr = drawablep;
    if (curp)
    {
        remove(drawablep, curp);
    }

    put(drawablep, was_visible);
}

class LLSpatialShift : public OctreeTraveler
{
public:
    const LLVector4a& mOffset;

    // [LL] keeps the shift offset
    LLSpatialShift(const LLVector4a& offset) : mOffset(offset) { }
    // [LL] shifts one node's group
    virtual void visit(const OctreeNode* branch)
    {
        static_cast<LLSpatialGroup*>(branch->getListener(0))->shift(mOffset);
    }
};

// [LL] shifts every node
void LLSpatialPartition::shift(const LLVector4a &offset)
{ //shift octree node bounding boxes by offset
    LLSpatialShift shifter(offset);
    shifter.traverse(mOctree);
}

// +-------------------------------------------------------------------------+
// | CULL TRAVERSALS                                                         |
// +-------------------------------------------------------------------------+

class LLOctreeCull : public LLViewerOctreeCull
{
public:
    // [LL] frustum culler for a camera
    LLOctreeCull(LLCamera* camera) : LLViewerOctreeCull(camera) {}

    // [LL] skips occluded groups
    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        if (DXPipeline::sReflectionRender)
        {
            return false;
        }

        LLSpatialGroup* group = static_cast<LLSpatialGroup*>(base_group);
        group->checkOcclusion();

        if (group->getOctreeNode() &&
            group->getOctreeNode()->getParent() &&  //never occlusion cull the root node
            DXPipeline::sUseOcclusion &&            //ignore occlusion if disabled
            group->isOcclusionState(LLSpatialGroup::OCCLUDED))
        {
            DXPipeline::markOccluder(gPipeline, group);
            return true;
        }

        return false;
    }

    // [LL] node bounds against frustum and far sphere
    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        S32 res = AABBInFrustumNoFarClipGroupBounds(group);
        if (res != 0)
        {
            res = llmin(res, AABBSphereIntersectGroupExtents(group));
        }
        return res;
    }

    // [LL] object bounds against frustum and far sphere
    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        S32 res = AABBInFrustumNoFarClipObjectBounds(group);
        if (res != 0)
        {
            res = llmin(res, AABBSphereIntersectObjectExtents(group));
        }
        return res;
    }

    // [LL] marks the group as not culled
    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = static_cast<LLSpatialGroup*>(base_group);
        DXPipeline::markNotCulled(gPipeline, group, *mCamera);
    }
};

class LLOctreeCullNoFarClip : public LLOctreeCull
{
public:
    // [LL] culler without the far clip
    LLOctreeCullNoFarClip(LLCamera* camera)
        : LLOctreeCull(camera) { }

    // [LL] node bounds, no far clip
    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        return AABBInFrustumNoFarClipGroupBounds(group);
    }

    // [LL] object bounds, no far clip
    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        S32 res = AABBInFrustumNoFarClipObjectBounds(group);
        return res;
    }
};

class LLOctreeCullShadow : public LLOctreeCull
{
public:
    // [LL] shadow pass culler
    LLOctreeCullShadow(LLCamera* camera)
        : LLOctreeCull(camera) { }

    // [LL] node bounds with the far clip
    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        return AABBInFrustumGroupBounds(group);
    }

    // [LL] object bounds with the far clip
    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        return AABBInFrustumObjectBounds(group);
    }
};

class LLOctreeCullVisExtents: public LLOctreeCullShadow
{
public:
    // [LL] accumulates the extents of what is visible
    LLOctreeCullVisExtents(LLCamera* camera, LLVector4a& min, LLVector4a& max)
        : LLOctreeCullShadow(camera), mMin(min), mMax(max), mEmpty(true) { }

    // [LL] skips occluded groups
    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;

        if (group->getOctreeNode()->getParent() &&  //never occlusion cull the root node
            DXPipeline::sUseOcclusion &&            //ignore occlusion if disabled
            group->isOcclusionState(LLSpatialGroup::OCCLUDED))
        {
            return true;
        }

        return false;
    }

    // [LL] walk that stops frustum testing once wholly inside
    virtual void traverse(const OctreeNode* n)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) n->getListener(0);

        if (earlyFail(group))
        {
            return;
        }

        if ((mRes && group->hasState(LLSpatialGroup::SKIP_FRUSTUM_CHECK)) ||
            mRes == 2)
        {   //don't need to do frustum check
            descend(n);
        }
        else
        {
            mRes = frustumCheck(group);

            if (mRes)
            { //at least partially in, run on down
                descend(n);
            }

            mRes = 0;
        }
    }

    // [S24] wholly inside, a node's own extents already cover its children, so the walk can stop there
    // [S24] wholly inside, a node's own extents cover its children, so the walk stops there
    void descend(const OctreeNode* n)
    {
        if (mRes == 2 && n->getElementCount() > 0)
        {
            n->accept(this);
        }
        else
        {
            OctreeTraveler::traverse(n);
        }
    }

    // [LL] adds the group's extents
    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;

        llassert(!group->hasState(LLSpatialGroup::DIRTY) && !group->isEmpty());

        if (mRes < 2)
        {
            if (AABBInFrustumObjectBounds(group) > 0)
            {
                mEmpty = false;
                const LLVector4a* exts = group->getObjectExtents();
                update_min_max(mMin, mMax, exts[0]);
                update_min_max(mMin, mMax, exts[1]);
            }
        }
        else
        {
            mEmpty = false;
            const LLVector4a* exts = group->getExtents();
            update_min_max(mMin, mMax, exts[0]);
            update_min_max(mMin, mMax, exts[1]);
        }
    }

    bool mEmpty;
    LLVector4a& mMin;
    LLVector4a& mMax;
};

class LLOctreeSelect : public LLOctreeCull
{
public:
    // [LL] collects drawables in the frustum
    LLOctreeSelect(LLCamera* camera, std::vector<LLDrawable*>* results)
        : LLOctreeCull(camera), mResults(results) { }

    // [LL] selection ignores occlusion
    virtual bool earlyFail(LLViewerOctreeGroup* group) { return false; }

    // [LL] adds live drawables, expanding bridges
    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        LLSpatialGroup* group = (LLSpatialGroup*)base_group;
        OctreeNode* branch = group->getOctreeNode();

        for (OctreeNode::const_element_iter i = branch->getDataBegin(); i != branch->getDataEnd(); ++i)
        {
            LLDrawable* drawable = static_cast<LLDrawable*>((*i)->getDrawable());
            if (!drawable)
            {
                continue;
            }
            if (!drawable->isDead())
            {
                if (drawable->isSpatialBridge())
                {
                    drawable->setVisible(*mCamera, mResults, true);
                }
                else
                {
                    mResults->push_back(drawable);
                }
            }
        }
    }

    std::vector<LLDrawable*>* mResults;
};

// +-------------------------------------------------------------------------+
// | BOX DRAWING                                                             |
// +-------------------------------------------------------------------------+

// [LL] solid box from centre and half-size
void drawBox(const LLVector3& c, const LLVector3& r)
{
    DXVertexBuffer::unbind();

    gDX.begin(DXRender::TRIANGLE_STRIP);
    //left front
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,1,1))).mV);
    //right front
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,1,1))).mV);
    //right back
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,-1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,-1,1))).mV);
    //left back
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,-1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,-1,1))).mV);
    //left front
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,1,1))).mV);
    gDX.end();

    //bottom
    gDX.begin(DXRender::TRIANGLE_STRIP);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,-1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,1,-1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,-1,-1))).mV);
    gDX.end();

    //top
    gDX.begin(DXRender::TRIANGLE_STRIP);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,1,1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,1,1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(1,-1,1))).mV);
    gDX.vertex3fv((c+r.scaledVec(LLVector3(-1,-1,1))).mV);
    gDX.end();
}

// [LL] SIMD overload
void drawBox(const LLVector4a& c, const LLVector4a& r)
{
    drawBox(LLVector3(c), LLVector3(r));
}

// [LL] box edges from centre and half-size
void drawBoxOutline(const LLVector3& pos, const LLVector3& size)
{
    if (!pos.isFinite() || !size.isFinite())
        return;

    LLVector3 v1 = size.scaledVec(LLVector3( 1, 1,1));
    LLVector3 v2 = size.scaledVec(LLVector3(-1, 1,1));
    LLVector3 v3 = size.scaledVec(LLVector3(-1,-1,1));
    LLVector3 v4 = size.scaledVec(LLVector3( 1,-1,1));

    gDX.begin(DXRender::LINES);

    //top
    gDX.vertex3fv((pos+v1).mV);
    gDX.vertex3fv((pos+v2).mV);
    gDX.vertex3fv((pos+v2).mV);
    gDX.vertex3fv((pos+v3).mV);
    gDX.vertex3fv((pos+v3).mV);
    gDX.vertex3fv((pos+v4).mV);
    gDX.vertex3fv((pos+v4).mV);
    gDX.vertex3fv((pos+v1).mV);

    //bottom
    gDX.vertex3fv((pos-v1).mV);
    gDX.vertex3fv((pos-v2).mV);
    gDX.vertex3fv((pos-v2).mV);
    gDX.vertex3fv((pos-v3).mV);
    gDX.vertex3fv((pos-v3).mV);
    gDX.vertex3fv((pos-v4).mV);
    gDX.vertex3fv((pos-v4).mV);
    gDX.vertex3fv((pos-v1).mV);

    //right
    gDX.vertex3fv((pos+v1).mV);
    gDX.vertex3fv((pos-v3).mV);

    gDX.vertex3fv((pos+v4).mV);
    gDX.vertex3fv((pos-v2).mV);

    //left
    gDX.vertex3fv((pos+v2).mV);
    gDX.vertex3fv((pos-v4).mV);

    gDX.vertex3fv((pos+v3).mV);
    gDX.vertex3fv((pos-v1).mV);

    gDX.end();
}

// [LL] SIMD overload
void drawBoxOutline(const LLVector4a& pos, const LLVector4a& size)
{
    drawBoxOutline(LLVector3(pos), LLVector3(size));
}

// +-------------------------------------------------------------------------+
// | CULLING ENTRY POINTS                                                    |
// +-------------------------------------------------------------------------+

// [LL] extents of visible objects; true when there are none
bool LLSpatialPartition::getVisibleExtents(LLCamera& camera, LLVector3& visMin, LLVector3& visMax)
{
    LLVector4a visMina, visMaxa;
    visMina.load3(visMin.mV);
    visMaxa.load3(visMax.mV);

    {
        LLSpatialGroup* group = (LLSpatialGroup*) mOctree->getListener(0);
        group->rebound();
    }

    LLOctreeCullVisExtents vis(&camera, visMina, visMaxa);
    vis.traverse(mOctree);

    visMin.set(visMina.getF32ptr());
    visMax.set(visMaxa.getF32ptr());
    return vis.mEmpty;
}

// [LL] gathers drawables for selection
void LLSpatialPartition::cull(LLCamera &camera, std::vector<LLDrawable *>* results)
{
#if LL_OCTREE_PARANOIA_CHECK
    static_cast<LLSpatialGroup*>(mOctree->getListener(0))->checkStates();
#endif
    static_cast<LLSpatialGroup*>(mOctree->getListener(0))->rebound();

    LLOctreeSelect selecter(&camera, results);
    selecter.traverse(mOctree);
}

extern bool gCubeSnapshot;

// [LL] culls with the culler that suits the pass
S32 LLSpatialPartition::cull(LLCamera &camera, bool do_occlusion)
{
#if LL_OCTREE_PARANOIA_CHECK
    static_cast<LLSpatialGroup*>(mOctree->getListener(0))->checkStates();
#endif
    static_cast<LLSpatialGroup*>(mOctree->getListener(0))->rebound();

    if (DXPipeline::sShadowRender)
    {
        LLOctreeCullShadow culler(&camera);
        culler.traverse(mOctree);
    }
    else if (mInfiniteFarClip || (!DXPipeline::sUseFarClip && !gCubeSnapshot))
    {
        LLOctreeCullNoFarClip culler(&camera);
        culler.traverse(mOctree);
    }
    else
    {
        LLOctreeCull culler(&camera);
        culler.traverse(mOctree);
    }

    return 0;
}

// +-------------------------------------------------------------------------+
// | VERTEX PUSHERS                                                          |
// +-------------------------------------------------------------------------+

// [LL] draws one batch with its matrix
void pushVerts(LLDrawInfo* params)
{
    LLRenderPass::applyModelMatrix(*params);
    params->mVertexBuffer->setBuffer();
    params->mVertexBuffer->drawRange(DXRender::TRIANGLES,
                                params->mStart, params->mEnd, params->mCount, params->mOffset);
}

// [LL] draws one face
void pushVerts(LLFace* face)
{
    if (face)
    {
        llassert(face->verify());
        face->renderIndexed();
    }
}

// [LL] draws every face of a drawable
void pushVerts(LLDrawable* drawable)
{
    for (S32 i = 0; i < drawable->getNumFaces(); ++i)
    {
        pushVerts(drawable->getFace(i));
    }
}

// [LL] draws a volume from its own arrays
void pushVerts(LLVolume* volume)
{
    DXVertexBuffer::unbind();
    for (S32 i = 0; i < volume->getNumVolumeFaces(); ++i)
    {
        const LLVolumeFace& face = volume->getVolumeFace(i);
        DXVertexBuffer::drawElements(DXRender::TRIANGLES, face.mPositions, NULL, face.mNumIndices, face.mIndices);
    }
}

// [LL] draws a whole buffer
void pushBufferVerts(DXVertexBuffer* buffer)
{
    if (buffer)
    {
        buffer->setBuffer();
        buffer->drawRange(DXRender::TRIANGLES, 0, buffer->getNumVerts()-1, buffer->getNumIndices(), 0);
    }
}

// [S24] draws a group's mapped buffers
void pushBufferVerts(LLSpatialGroup* group)
{
    if (!group->getSpatialPartition()->mRenderByGroup)
    {
        return;
    }

    // draw map entries can be empty, so take the matrix from the first list that has a batch
    for (const auto& entry : group->mDrawMap)
    {
        if (entry.second.empty())
        {
            continue;
        }

        LLRenderPass::applyModelMatrix(*entry.second.front());

        for (LLSpatialGroup::buffer_map_t::iterator i = group->mBufferMap.begin(); i != group->mBufferMap.end(); ++i)
        {
            for (LLSpatialGroup::buffer_texture_map_t::iterator j = i->second.begin(); j != i->second.end(); ++j)
            {
                for (LLSpatialGroup::buffer_list_t::iterator k = j->second.begin(); k != j->second.end(); ++k)
                {
                    pushBufferVerts(*k);
                }
            }
        }
        break;
    }
}

// +-------------------------------------------------------------------------+
// | DEBUG OVERLAYS - OCTREE, X-RAY AND BOUNDS                               |
// +-------------------------------------------------------------------------+

// [S24] bounds, plus recently updated or moved faces coloured by kind
void renderOctree(LLSpatialGroup* group)
{
    gDX.setSceneBlendType(DXRender::BT_ADD_WITH_ALPHA);
    if (group->mBuilt > 0.f)
    {
        group->mBuilt -= 2.f * gFrameIntervalSeconds.value();

        {
            DXDepthTest depth(false, false); // solid fill: D3D11 has no per-draw wireframe

            gDX.diffuseColor4f(1,0,0,group->mBuilt);

            const LLVector4a* bounds = group->getObjectBounds();
            drawBoxOutline(bounds[0], bounds[1]);
            gDX.flush();

            const LLVOAvatar* lastAvatar = nullptr;
            U64 lastMeshId = 0;
            bool skipLastSkin = false;

            for (LLSpatialGroup::element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
            {
                LLDrawable* drawable = static_cast<LLDrawable*>((*i)->getDrawable());
                if(!drawable || drawable->getNumFaces() == 0)
                {
                    continue;
                }

                if (!group->getSpatialPartition()->isBridge())
                {
                    gDX.pushMatrix();
                    LLVector3 trans = drawable->getRegion()->getOriginAgent();
                    gDX.translatef(trans.mV[0], trans.mV[1], trans.mV[2]);
                }

                LLFace* face = drawable->getFace(0);
                bool rigged = face->isState(LLFace::RIGGED);
                gDebugProgram.bind(rigged);

                gDX.diffuseColor4f(1, 0, 0, 1);

                if (rigged)
                {
                    gDX.pushMatrix();
                    gDX.loadMatrix(gDXModelView);
                    if (!LLRenderPass::uploadMatrixPalette(face->mAvatar, face->mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
                    {
                        gDX.popMatrix();
                        if (!group->getSpatialPartition()->isBridge())
                        {
                            gDX.popMatrix();
                        }
                        continue;
                    }
                }
                LLVOVolume* vol = drawable->getVOVolume();
                for (S32 j = 0; j < drawable->getNumFaces(); j++)
                {
                    LLFace* face = drawable->getFace(j);
                    if (face && face->getVertexBuffer())
                    {
                        if (gFrameTimeSeconds - face->mLastUpdateTime < 0.5f)
                        {
                            if (vol && vol->isShrinkWrapped())
                            {
                                gDX.diffuseColor4f(0, 1, 1, group->mBuilt);
                            }
                            else
                            {
                                gDX.diffuseColor4f(0, 1, 0, group->mBuilt);
                            }
                        }
                        else if (gFrameTimeSeconds - face->mLastMoveTime < 0.5f)
                        {
                            if (vol && vol->isShrinkWrapped())
                            {
                                gDX.diffuseColor4f(1, 1, 0, group->mBuilt);
                            }
                            else
                            {
                                gDX.diffuseColor4f(1, 0, 0, group->mBuilt);
                            }
                        }
                        else
                        {
                            continue;
                        }

                        face->getVertexBuffer()->setBuffer();
                        face->getVertexBuffer()->draw(DXRender::TRIANGLES, face->getIndicesCount(), face->getIndicesStart());
                    }
                }

                if (rigged)
                {
                    gDX.popMatrix();
                }

                if (!group->getSpatialPartition()->isBridge())
                {
                    gDX.popMatrix();
                }
            }
            gDebugProgram.bind(); // make sure non-rigged variant is bound
            gDX.diffuseColor4f(1,1,1,1);
        }
    }

    gDX.setSceneBlendType(DXRender::BT_ALPHA);

    {
        //draw opaque outline
        gDX.diffuseColor4f(0,1,1,1);

        const LLVector4a* bounds = group->getBounds();
        drawBoxOutline(bounds[0], bounds[1]);
    }
}

std::set<LLSpatialGroup*> visible_selected_groups;

// [LL] draws a visible group and notes it if anything in it is selected
void renderXRay(LLSpatialGroup* group)
{
    bool render_objects = (!DXPipeline::sUseOcclusion || !group->isOcclusionState(LLSpatialGroup::OCCLUDED)) && group->isVisible() &&
                            !group->isEmpty();

    if (render_objects)
    {
        pushBufferVerts(group);

        bool selected = false;

        for (LLSpatialGroup::element_iter iter = group->getDataBegin(); iter != group->getDataEnd(); ++iter)
        {
            LLDrawable* drawable = static_cast<LLDrawable*>((*iter)->getDrawable());
            if (drawable->getVObj().notNull() && drawable->getVObj()->isSelected())
            {
                selected = true;
                break;
            }
        }

        if (selected)
        { //store for rendering occlusion volume as overlay

            if (!group->getSpatialPartition()->isBridge())
            {
                visible_selected_groups.insert(group);
            }
            else
            {
                visible_selected_groups.insert(group->getSpatialPartition()->asBridge()->getSpatialGroup());
            }
        }
    }
}

// [LL] three-axis cross
void renderCrossHairs(LLVector3 position, F32 size, LLColor4 color)
{
    gDX.color4fv(color.mV);
    gDX.begin(DXRender::LINES);
    {
        gDX.vertex3fv((position - LLVector3(size, 0.f, 0.f)).mV);
        gDX.vertex3fv((position + LLVector3(size, 0.f, 0.f)).mV);
        gDX.vertex3fv((position - LLVector3(0.f, size, 0.f)).mV);
        gDX.vertex3fv((position + LLVector3(0.f, size, 0.f)).mV);
        gDX.vertex3fv((position - LLVector3(0.f, 0.f, size)).mV);
        gDX.vertex3fv((position + LLVector3(0.f, 0.f, size)).mV);
    }
    gDX.end();
}

// [LL] tints a drawable by its last update type
void renderUpdateType(LLDrawable* drawablep)
{
    LLViewerObject* vobj = drawablep->getVObj();
    if (!vobj || OUT_UNKNOWN == vobj->getLastUpdateType())
    {
        return;
    }
    DXStateEnable blend(DX_BLEND);
    switch (vobj->getLastUpdateType())
    {
    case OUT_FULL:
        gDX.diffuseColor4f(0,1,0,0.5f);
        break;
    case OUT_TERSE_IMPROVED:
        gDX.diffuseColor4f(0,1,1,0.5f);
        break;
    case OUT_FULL_COMPRESSED:
        if (vobj->getLastUpdateCached())
        {
            gDX.diffuseColor4f(1,0,0,0.5f);
        }
        else
        {
            gDX.diffuseColor4f(1,1,0,0.5f);
        }
        break;
    case OUT_FULL_CACHED:
        gDX.diffuseColor4f(0,0,1,0.5f);
        break;
    default:
        LL_WARNS() << "Unknown update_type " << vobj->getLastUpdateType() << LL_ENDL;
        break;
    };
    pushVerts(drawablep);
}

// [LL] face and drawable boxes
void renderBoundingBox(LLDrawable* drawable, bool set_color = true)
{
    if (set_color)
    {
        if (drawable->isSpatialBridge())
        {
            gDX.diffuseColor4f(1,0.5f,0,1); // orange
        }
        else if (drawable->getVOVolume())
        {
            if (drawable->isRoot())
            {
                gDX.diffuseColor4f(1,1,0,1); // yellow
            }
            else
            {
                gDX.diffuseColor4f(0,1,0,1); // green
            }
        }
        else if (drawable->getVObj())
        {
            switch (drawable->getVObj()->getPCode())
            {
                case LLViewerObject::LL_VO_SURFACE_PATCH:
                        gDX.diffuseColor4f(0,1,1,1); // cyan
                        break;
                case LLViewerObject::LL_VO_CLOUDS:
                        // no longer used
                        break;
                case LLViewerObject::LL_VO_PART_GROUP:
                case LLViewerObject::LL_VO_HUD_PART_GROUP:
                        gDX.diffuseColor4f(0,0,1,1); // blue
                        break;
                case LLViewerObject::LL_VO_VOID_WATER:
                case LLViewerObject::LL_VO_WATER:
                        gDX.diffuseColor4f(0,0.5f,1,1); // medium blue
                        break;
                case LL_PCODE_LEGACY_TREE:
                        gDX.diffuseColor4f(0,0.5f,0,1); // dark green
                        break;
                default:
                    {
                        LLControlAvatar *cav = dynamic_cast<LLControlAvatar*>(drawable->getVObj()->asAvatar());
                        if (cav)
                        {
                            bool has_pos_constraint = (cav->mPositionConstraintFixup != LLVector3());
                            bool has_scale_constraint = (cav->mScaleConstraintFixup != 1.0f);
                            if (has_pos_constraint || has_scale_constraint)
                            {
                                gDX.diffuseColor4f(1,0,0,1);
                            }
                            else
                            {
                                gDX.diffuseColor4f(0,1,0.5,1);
                            }
                        }
                        else
                        {
                            gDX.diffuseColor4f(1,0,1,1); // magenta
                        }
                        break;
                    }
            }
        }
        else
        {
            gDX.diffuseColor4f(1,0,0,1);
        }
    }

    const LLVector4a* ext;
    LLVector4a pos, size;

    if (drawable->getVOVolume())
    {
        //render face bounding boxes
        for (S32 i = 0; i < drawable->getNumFaces(); i++)
        {
            LLFace* facep = drawable->getFace(i);
            if (facep)
            {
                ext = facep->mExtents;

                pos.setAdd(ext[0], ext[1]);
                pos.mul(0.5f);
                size.setSub(ext[1], ext[0]);
                size.mul(0.5f);

                drawBoxOutline(pos,size);
            }
        }
    }

    //render drawable bounding box
    ext = drawable->getSpatialExtents();

    pos.setAdd(ext[0], ext[1]);
    pos.mul(0.5f);
    size.setSub(ext[1], ext[0]);
    size.mul(0.5f);

    drawBoxOutline(pos,size);
}

// +-------------------------------------------------------------------------+
// | DEBUG OVERLAY - NORMALS                                                 |
// +-------------------------------------------------------------------------+

// [S24] normal and tangent lines, each on its own toggle
void renderNormals(LLDrawable *drawablep)
{
    if (!drawablep->isVisible())
        return;

    DXVertexBuffer::unbind();

    LLViewerObject* obj = drawablep->getVObj();
    LLVOVolume *vol = drawablep->getVOVolume();

    if (obj)
    {
        DXStateEnable blend(DX_BLEND);
        DXDepthTest depth_test(true, false);

        // Normals are in model space and need an inverse-transpose transform under non-uniform scale,
        // so the inverse scale is applied twice; the MVP re-applies one forward scale.
        LLVector4a inv_scale;
        float scale_len;
        if (vol)
        {
            LLVector3  scale_v3 = vol->getScale();
            // Create inverse-scale vector for normals
            inv_scale.set(1.0f / scale_v3.mV[VX], 1.0f / scale_v3.mV[VY], 1.0f/ scale_v3.mV[VZ], 0.0f);
            inv_scale.mul(inv_scale);  // Squared, to apply inverse scale twice

            inv_scale.normalize3fast();
            scale_len = scale_v3.length();
        }
        else
        {
            inv_scale.set(1.0, 1.0, 1.0, 0.0);
            scale_len = 1.0;
        }

        gDX.pushMatrix();
        if (vol)
        {
            gDX.multMatrix(&vol->getRelativeXform().mMatrix[0][0]);
        }

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

        // divide by the scale length so lines keep about the set length on screen
        static LLCachedControl<F32> normal_scale(gSavedSettings, "RenderDebugNormalScale");
        float draw_length = (F32)normal_scale / scale_len;

        std::vector<LLVolumeFace>* faces = nullptr;
        std::vector<LLFace*>* drawable_faces = nullptr;
        if (vol)
        {
            LLVolume* volume = vol->getVolume();
            faces = &volume->getVolumeFaces();
        }
        else
        {
            drawable_faces = &drawablep->getFaces();
        }

        // normals and tangents are independent toggles
        static LLCachedControl<bool> show_tangent_basis(gSavedSettings, "ShowTangentBasis");
        bool show_normals = gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_NORMALS);
        bool show_tangents = show_tangent_basis;

        if (faces)
        {
            if (show_normals)
            {
                gDX.flush();
                gDX.diffuseColor4f(1, 1, 0, 1);
                gDX.begin(DXRender::LINES);
                for (const LLVolumeFace& face : *faces)
                {
                    for (S32 j = 0; j < face.mNumVertices; ++j)
                    {
                        LLVector4a n = face.mNormals[j];
                        LLVector4a p;

                        n.mul(inv_scale);  // Pre-scale normal, so it's left with an inverse-transpose xform after MVP
                        n.normalize3fast();
                        n.mul(draw_length);
                        p.setAdd(face.mPositions[j], n);

                        gDX.vertex3fv(face.mPositions[j].getF32ptr());
                        gDX.vertex3fv(p.getF32ptr());
                    }
                }
                gDX.end();
            }

            // Tangents are simple vectors and do not require reorientation via pre-scaling
            if (show_tangents)
            {
                gDX.flush();
                gDX.diffuseColor4f(0, 1, 1, 1);
                gDX.begin(DXRender::LINES);
                for (const LLVolumeFace& face : *faces)
                {
                    if (!face.mTangents)
                    {
                        continue;
                    }

                    for (S32 j = 0; j < face.mNumVertices; ++j)
                    {
                        LLVector4a t = face.mTangents[j];
                        LLVector4a p;

                        t.normalize3fast();
                        t.mul(draw_length);
                        p.setAdd(face.mPositions[j], t);

                        gDX.vertex3fv(face.mPositions[j].getF32ptr());
                        gDX.vertex3fv(p.getF32ptr());
                    }
                }
                gDX.end();
            }
        }
        else if (drawable_faces)
        {
            // *HACK: Prepare to restore previous shader as other debug code depends on a simpler shader being present
            llassert(DXShaderProgram::sCurBoundShaderPtr == &gDebugProgram);
            DXShaderProgram* prev_shader = DXShaderProgram::sCurBoundShaderPtr;
            gDXLastMatrix = NULL; // the stack was pushed, so the cached matrix cannot be trusted
            for (auto it = drawable_faces->begin(); it != drawable_faces->end(); ++it)
            {
                LLFace* facep = *it;
                DXVertexBuffer* buf = facep->getVertexBuffer();
                if (!buf) { continue; }
                U32 mask_vn = DXVertexBuffer::TYPE_VERTEX | DXVertexBuffer::TYPE_NORMAL;
                if ((buf->getTypeMask() & mask_vn) != mask_vn) { continue; }

                DXShaderProgram* shader;
                if ((buf->getTypeMask() & DXVertexBuffer::TYPE_TANGENT) != DXVertexBuffer::TYPE_TANGENT)
                {
                    shader = &gNormalDebugProgram[NORMAL_DEBUG_SHADER_DEFAULT];
                }
                else
                {
                    shader = &gNormalDebugProgram[NORMAL_DEBUG_SHADER_WITH_TANGENTS];
                }
                shader->bind();

                shader->uniform1f(DXShaderLibrary::DEBUG_NORMAL_DRAW_LENGTH, draw_length);

                LLRenderPass::applyModelMatrix(&facep->getDrawable()->getRegion()->mRenderMatrix);

                buf->setBuffer();
                // triangles in, the geometry shader emits lines
                buf->drawRange(DXRender::TRIANGLES, facep->getGeomIndex(), facep->getGeomIndex() + facep->getGeomCount()-1, facep->getIndicesCount(), facep->getIndicesStart());
            }
            if (prev_shader)
            {
                prev_shader->bind();
            }
        }

        gDX.popMatrix();
        gDXLastMatrix = NULL;
    }
}

// +-------------------------------------------------------------------------+
// | DEBUG OVERLAY - PHYSICS SHAPES                                          |
// +-------------------------------------------------------------------------+

// [LL] volume detail used for the physics display
S32 get_physics_detail(const LLVector3& scale)
{
    const S32 DEFAULT_DETAIL = 1;
    const F32 LARGE_THRESHOLD = 5.f;
    const F32 MEGA_THRESHOLD = 25.f;

    S32 detail = DEFAULT_DETAIL;
    F32 avg_scale = (scale[0]+scale[1]+scale[2])/3.f;

    if (avg_scale > LARGE_THRESHOLD)
    {
        detail += 1;
        if (avg_scale > MEGA_THRESHOLD)
        {
            detail += 1;
        }
    }

    return detail;
}

// [S24] mesh base hull, or a box while there is none
void renderMeshBaseHull(LLVOVolume* volume, const LLColor4& color)
{
    LLUUID mesh_id = volume->getVolume()->getParams().getSculptID();
    LLModel::Decomposition* decomp = gMeshRepo.getDecomposition(mesh_id);

    const LLVector3 center(0,0,0);
    const LLVector3 size(0.25f,0.25f,0.25f);

    if (decomp)
    {
        if (!decomp->mBaseHullMesh.empty())
        {
            gDX.diffuseColor4fv(color.mV);
            DXVertexBuffer::drawArrays(DXRender::TRIANGLES, decomp->mBaseHullMesh.mPositions);
        }
        else
        {
            if (!decomp->mBaseHull.empty())
            {
                gMeshRepo.buildPhysicsMesh(*decomp);
            }
            gDX.diffuseColor4f(0,1,1,1);
            drawBoxOutline(center, size);
        }
    }
    else
    {
        gDX.diffuseColor3f(1,0,1);
        drawBoxOutline(center, size);
    }
}

// [LL] draws one hull mesh
void render_hull(LLModel::PhysicsMesh& mesh, const LLColor4& color)
{
    gDX.diffuseColor4fv(color.mV);
    DXVertexBuffer::drawArrays(DXRender::TRIANGLES, mesh.mPositions);
}

// [S24] draws the shape the physics engine uses for a volume
void renderPhysicsShape(LLVOVolume* volume, bool wireframe)
{
    U8 physics_type = volume->getPhysicsShapeType();

    if (physics_type == LLViewerObject::PHYSICS_SHAPE_NONE || volume->isFlexible())
    {
        return;
    }

    //not allowed to return at this point without rendering *something*

    static LLCachedControl<F32> threshold_setting(gSavedSettings, "ObjectCostHighThreshold");
    F32 threshold = threshold_setting();
    F32 cost = volume->getObjectCost();

    static LLCachedControl<LLColor4> low_setting(gSavedSettings, "ObjectCostLowColor");
    static LLCachedControl<LLColor4> mid_setting(gSavedSettings, "ObjectCostMidColor");
    static LLCachedControl<LLColor4> high_setting(gSavedSettings, "ObjectCostHighColor");
    LLColor4 low = low_setting();
    LLColor4 mid = mid_setting();
    LLColor4 high = high_setting();

    F32 normalizedCost = 1.f - exp( -(cost / threshold) );

    LLColor4 color;
    if ( normalizedCost <= 0.5f )
    {
        color = lerp( low, mid, 2.f * normalizedCost );
    }
    else
    {
        color = lerp( mid, high, 2.f * ( normalizedCost - 0.5f ) );
    }

    if (wireframe)
    {
        color = color * 0.5f;
    }

    LLVolumeParams volume_params = volume->getVolume()->getParams();

    LLPhysicsVolumeParams physics_params(volume_params,
        physics_type == LLViewerObject::PHYSICS_SHAPE_CONVEX_HULL);

    LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification physics_spec;
    LLPhysicsShapeBuilderUtil::determinePhysicsShape(physics_params, volume->getScale(), physics_spec);

    U32 type = physics_spec.getType();

    LLVector3 center(0,0,0);
    LLVector3 size(0.25f,0.25f,0.25f);

    gDX.pushMatrix();
    gDX.multMatrix(&volume->getRelativeXform().mMatrix[0][0]);

    if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::USER_MESH)
    {
        LLUUID mesh_id = volume->getVolume()->getParams().getSculptID();
        LLModel::Decomposition* decomp = gMeshRepo.getDecomposition(mesh_id);

        if (decomp)
        { //render a physics based mesh

            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

            if (!decomp->mHull.empty())
            { //decomposition exists, use that

                if (decomp->mMesh.empty())
                {
                    gMeshRepo.buildPhysicsMesh(*decomp);
                }

                const bool missing_hull = std::any_of(decomp->mMesh.begin(), decomp->mMesh.end(),
                    [](const LLModel::PhysicsMesh& mesh) { return mesh.mPositions.empty(); });

                if (missing_hull)
                {
                    renderMeshBaseHull(volume, color);
                }
                else
                {
                    for (U32 i = 0; i < decomp->mMesh.size(); ++i)
                    {
                        render_hull(decomp->mMesh[i], color);
                    }
                }
            }
            else if (!decomp->mPhysicsShapeMesh.empty())
            {
                //decomp has physics mesh, render that mesh
                gDX.diffuseColor4fv(color.mV);

                DXVertexBuffer::drawArrays(DXRender::TRIANGLES, decomp->mPhysicsShapeMesh.mPositions);
            }
            else
            { //no mesh or decomposition, render base hull
                renderMeshBaseHull(volume, color);

                if (decomp->mPhysicsShapeMesh.empty())
                {
                    //attempt to fetch physics shape mesh if available
                    gMeshRepo.fetchPhysicsShape(mesh_id);
                }
            }
        }
        else
        {
            gDX.diffuseColor3f(1,1,0);
            drawBoxOutline(center, size);
        }
    }
    else if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::USER_CONVEX ||
        type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::PRIM_CONVEX)
    {
        if (volume->isMesh())
        {
            renderMeshBaseHull(volume, color);
        }
        else
        {
            S32 detail = get_physics_detail(volume->getScale());
            LLVolume* phys_volume = LLPrimitive::sVolumeManager->refVolume(volume_params, detail);

            // a negative point count marks a failed build, so it is not retried every frame
            if (!phys_volume->mHullPoints && phys_volume->mNumHullPoints >= 0)
            { //build convex hull
                std::vector<LLVector3> pos;
                std::vector<U16> index;

                S32 index_offset = 0;

                for (S32 i = 0; i < phys_volume->getNumVolumeFaces(); ++i)
                {
                    const LLVolumeFace& face = phys_volume->getVolumeFace(i);
                    if (index_offset + face.mNumVertices > 65535)
                    {
                        continue;
                    }

                    for (S32 j = 0; j < face.mNumVertices; ++j)
                    {
                        pos.push_back(LLVector3(face.mPositions[j].getF32ptr()));
                    }

                    for (S32 j = 0; j < face.mNumIndices; ++j)
                    {
                        index.push_back(face.mIndices[j]+index_offset);
                    }

                    index_offset += face.mNumVertices;
                }

                if (!pos.empty() && !index.empty())
                {
                    LLCDMeshData mesh;
                    mesh.mIndexBase = &index[0];
                    mesh.mVertexBase = pos[0].mV;
                    mesh.mNumVertices = static_cast<int>(pos.size());
                    mesh.mVertexStrideBytes = 12;
                    mesh.mIndexStrideBytes = 6;
                    mesh.mIndexType = LLCDMeshData::INT_16;

                    mesh.mNumTriangles = static_cast<int>(index.size())/3;

                    LLCDMeshData res;

                    const LLCDResult result = LLConvexDecomposition::getInstance()->generateSingleHullMeshFromMesh( &mesh, &res );

                    if (result == LLCD_OK && res.mNumVertices > 0 && res.mNumTriangles > 0)
                    { //copy res into phys_volume
                        phys_volume->mHullPoints = (LLVector4a*) ll_aligned_malloc_16(sizeof(LLVector4a)*res.mNumVertices);
                        phys_volume->mNumHullPoints = res.mNumVertices;

                        S32 idx_size = (res.mNumTriangles*3*2+0xF) & ~0xF;
                        phys_volume->mHullIndices = (U16*) ll_aligned_malloc_16(idx_size);
                        phys_volume->mNumHullIndices = res.mNumTriangles*3;

                        const F32* v = res.mVertexBase;

                        for (S32 i = 0; i < res.mNumVertices; ++i)
                        {
                            F32* p = (F32*) ((U8*)v+i*res.mVertexStrideBytes);
                            phys_volume->mHullPoints[i].load3(p);
                        }

                        if (res.mIndexType == LLCDMeshData::INT_16)
                        {
                            for (S32 i = 0; i < res.mNumTriangles; ++i)
                            {
                                U16* idx = (U16*) (((U8*)res.mIndexBase)+i*res.mIndexStrideBytes);

                                phys_volume->mHullIndices[i*3+0] = idx[0];
                                phys_volume->mHullIndices[i*3+1] = idx[1];
                                phys_volume->mHullIndices[i*3+2] = idx[2];
                            }
                        }
                        else
                        {
                            for (S32 i = 0; i < res.mNumTriangles; ++i)
                            {
                                U32* idx = (U32*) (((U8*)res.mIndexBase)+i*res.mIndexStrideBytes);

                                phys_volume->mHullIndices[i*3+0] = (U16) idx[0];
                                phys_volume->mHullIndices[i*3+1] = (U16) idx[1];
                                phys_volume->mHullIndices[i*3+2] = (U16) idx[2];
                            }
                        }
                    }
                    else
                    {
                        phys_volume->mNumHullPoints = -1;
                    }
                }
            }

            if (phys_volume->mHullPoints)
            {
                //render hull
                gDX.diffuseColor4fv(color.mV);

                DXVertexBuffer::unbind();
                DXVertexBuffer::drawElements(DXRender::TRIANGLES, phys_volume->mHullPoints, NULL, phys_volume->mNumHullIndices, phys_volume->mHullIndices);
            }
            else
            {
                gDX.diffuseColor4f(1,0,1,1);
                drawBoxOutline(center, size);
            }

            LLPrimitive::sVolumeManager->unrefVolume(phys_volume);
        }
    }
    else if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::BOX)
    {
        if (!wireframe)
        {
            LLVector3 center = physics_spec.getCenter();
            LLVector3 scale = physics_spec.getScale();
            LLVector3 vscale = volume->getScale() * 2.f;
            scale.set(scale[0] / vscale[0], scale[1] / vscale[1], scale[2] / vscale[2]);

            gDX.diffuseColor4fv(color.mV);
            drawBox(center, scale);
        }
    }
    else if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::SPHERE)
    {
        if (!wireframe)
        {
            LLVolumeParams volume_params;
            volume_params.setType(LL_PCODE_PROFILE_CIRCLE_HALF, LL_PCODE_PATH_CIRCLE);
            volume_params.setBeginAndEndS(0.f, 1.f);
            volume_params.setBeginAndEndT(0.f, 1.f);
            volume_params.setRatio(1, 1);
            volume_params.setShear(0, 0);
            LLVolume* sphere = LLPrimitive::sVolumeManager->refVolume(volume_params, 3);

            gDX.diffuseColor4fv(color.mV);
            pushVerts(sphere);
            LLPrimitive::sVolumeManager->unrefVolume(sphere);
        }
    }
    else if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::CYLINDER)
    {
        if (!wireframe)
        {
            LLVolumeParams volume_params;
            volume_params.setType(LL_PCODE_PROFILE_CIRCLE, LL_PCODE_PATH_LINE);
            volume_params.setBeginAndEndS(0.f, 1.f);
            volume_params.setBeginAndEndT(0.f, 1.f);
            volume_params.setRatio(1, 1);
            volume_params.setShear(0, 0);
            LLVolume* cylinder = LLPrimitive::sVolumeManager->refVolume(volume_params, 3);

            gDX.diffuseColor4fv(color.mV);
            pushVerts(cylinder);
            LLPrimitive::sVolumeManager->unrefVolume(cylinder);
        }
    }
    else if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::PRIM_MESH)
    {
        S32 detail = get_physics_detail(volume->getScale());

        LLVolume* phys_volume = LLPrimitive::sVolumeManager->refVolume(volume_params, detail);

        gDX.diffuseColor4fv(color.mV);
        pushVerts(phys_volume);

        LLPrimitive::sVolumeManager->unrefVolume(phys_volume);
    }
    else if (type == LLPhysicsShapeBuilderUtil::PhysicsShapeSpecification::SCULPT)
    {
        //TODO: implement sculpted prim physics display
    }
    else
    {
        LL_ERRS() << "Unhandled type" << LL_ENDL;
    }

    gDX.popMatrix();
}

// [LL] physics shapes of a group, descending into bridges
void renderPhysicsShapes(LLSpatialGroup* group, bool wireframe)
{
    for (OctreeNode::const_element_iter i = group->getDataBegin(); i != group->getDataEnd(); ++i)
    {
        LLDrawable* drawable = static_cast<LLDrawable*>((*i)->getDrawable());
        if (!drawable)
        {
            continue;
        }

        if (drawable->isSpatialBridge())
        {
            LLSpatialBridge* bridge = drawable->asPartition()->asBridge();

            if (bridge)
            {
                gDX.pushMatrix();
                gDX.multMatrix(&bridge->mDrawable->getRenderMatrix().mMatrix[0][0]);
                bridge->renderPhysicsShapes(wireframe);
                gDX.popMatrix();
            }
        }
        else
        {
            LLVOVolume* volume = drawable->getVOVolume();
            if (volume && !volume->isAttachment() && volume->getPhysicsShapeType() != LLViewerObject::PHYSICS_SHAPE_NONE )
            {
                if (!group->getSpatialPartition()->isBridge())
                {
                    gDX.pushMatrix();
                    LLVector3 trans = drawable->getRegion()->getOriginAgent();
                    gDX.translatef(trans.mV[0], trans.mV[1], trans.mV[2]);
                    renderPhysicsShape(volume, wireframe);
                    gDX.popMatrix();
                }
                else
                {
                    renderPhysicsShape(volume, wireframe);
                }
            }
        }
    }
}

// +-------------------------------------------------------------------------+
// | DEBUG OVERLAYS - BATCHES, TEXTURES AND LIGHTS                           |
// +-------------------------------------------------------------------------+

// [LL] face centres
void renderPoints(LLDrawable* drawablep)
{
    DXDepthTest depth(false, false);
    if (drawablep->getNumFaces())
    {
        gDX.begin(DXRender::POINTS);
        gDX.diffuseColor3f(1,1,1);
        for (S32 i = 0; i < drawablep->getNumFaces(); i++)
        {
            LLFace * face = drawablep->getFace(i);
            if (face)
            {
                gDX.vertex3fv(face->mCenterLocal.mV);
            }
        }
        gDX.end();
    }
}

// [LL] highlights animated textures
void renderTextureAnim(LLDrawInfo* params)
{
    if (!params->mTextureMatrix)
    {
        return;
    }

    DXStateEnable blend(DX_BLEND);
    gDX.diffuseColor4f(1,1,0,0.5f);
    pushVerts(params);
}

// [LL] colours each batch
void renderBatchSize(LLDrawInfo* params)
{
    DXStateEnable offset(DX_POLYGON_OFFSET_FILL);
    gDX.setPolygonOffset(-1.f, 1.f);
    DXShaderProgram* old_shader = DXShaderProgram::sCurBoundShaderPtr;
    bool bind = false;
    if (params->mAvatar)
    {
        gDX.pushMatrix();
        gDX.loadMatrix(gDXModelView);
        bind = true;
        old_shader->mRiggedVariant->bind();
        LLRenderPass::uploadMatrixPalette(*params);
    }

    gDX.diffuseColor4ubv(params->getDebugColor().mV);
    pushVerts(params);

    if (bind)
    {
        gDX.popMatrix();
        old_shader->bind();
    }
}

// [S24] checkerboard scaled to texture size
void renderTexelDensity(LLDrawable* drawable)
{
    if (LLViewerTexture::sDebugTexelsMode == LLViewerTexture::DEBUG_TEXELS_OFF
        || LLViewerTexture::sCheckerBoardImagep.isNull())
    {
        return;
    }

    DXStateEnable _(DX_BLEND);

    LLMatrix4 checkerboard_matrix;
    S32 discard_level = -1;

    for (S32 f = 0; f < drawable->getNumFaces(); f++)
    {
        LLFace* facep = drawable->getFace(f);
        DXVertexBuffer* buffer = facep->getVertexBuffer();
        LLViewerTexture* texturep = facep->getTexture();

        if (texturep == nullptr) continue;

        switch(LLViewerTexture::sDebugTexelsMode)
        {
        case LLViewerTexture::DEBUG_TEXELS_CURRENT:
            discard_level = -1;
            break;
        case LLViewerTexture::DEBUG_TEXELS_DESIRED:
            {
                LLViewerFetchedTexture* fetched_texturep = dynamic_cast<LLViewerFetchedTexture*>(texturep);
                discard_level = fetched_texturep ? fetched_texturep->getDesiredDiscardLevel() : -1;
                break;
            }
        default:
        case LLViewerTexture::DEBUG_TEXELS_FULL:
            discard_level = 0;
            break;
        }

        checkerboard_matrix.initScale(LLVector3((F32)texturep->getWidth(discard_level) / 8.f, (F32)texturep->getHeight(discard_level) / 8.f, 1.f));

        gDX.getTexUnit(0)->bind(LLViewerTexture::sCheckerBoardImagep, true);
        gDX.matrixMode(DXRender::MM_TEXTURE);
        gDX.loadMatrix(&checkerboard_matrix.mMatrix[0][0]);

        if (buffer && (facep->getGeomCount() >= 3))
        {
            buffer->setBuffer();
            U16 start = facep->getGeomStart();
            U16 end = start + facep->getGeomCount()-1;
            U32 count = facep->getIndicesCount();
            U32 offset = facep->getIndicesStart();
            buffer->drawRange(DXRender::TRIANGLES, start, end, count, offset);
        }

        gDX.loadIdentity();
        gDX.matrixMode(DXRender::MM_MODELVIEW);
    }
}

// [LL] light source, its box and radius
void renderLights(LLDrawable* drawablep)
{
    if (!drawablep->isLight())
    {
        return;
    }

    if (drawablep->getNumFaces())
    {
        DXStateEnable blend(DX_BLEND);
        gDX.diffuseColor4f(0,1,1,0.5f);

        for (S32 i = 0; i < drawablep->getNumFaces(); i++)
        {
            LLFace * face = drawablep->getFace(i);
            if (face)
            {
                pushVerts(face);
            }
        }

        const LLVector4a* ext = drawablep->getSpatialExtents();

        LLVector4a pos;
        pos.setAdd(ext[0], ext[1]);
        pos.mul(0.5f);
        LLVector4a size;
        size.setSub(ext[1], ext[0]);
        size.mul(0.5f);

        {
            DXDepthTest depth(false, true);
            gDX.diffuseColor4f(1,1,1,1);
            drawBoxOutline(pos, size);
        }

        gDX.diffuseColor4f(1,1,0,1);
        F32 rad = drawablep->getVOVolume()->getLightRadius();
        drawBoxOutline(pos, LLVector4a(rad));
    }
}

// +-------------------------------------------------------------------------+
// | DEBUG OVERLAYS - RAYCAST AND AVATARS                                    |
// +-------------------------------------------------------------------------+

class LLRenderOctreeRaycast : public LLOctreeTriangleRayIntersect
{
public:
    // [LL] ray walk over a volume face octree
    LLRenderOctreeRaycast(const LLVector4a& start, const LLVector4a& dir, F32* closest_t)
        : LLOctreeTriangleRayIntersect(start, dir, nullptr, closest_t, nullptr, nullptr, nullptr, nullptr)
    {

    }

    // [LL] draws a node box and its triangles
    void visit(const LLOctreeNode<LLVolumeTriangle, LLVolumeTriangle*>* branch) override
    {
        LLVolumeOctreeListener* vl = static_cast<LLVolumeOctreeListener*>(branch->getListener(0));

        LLVector3 center, size;

        if (branch->isEmpty())
        {
            gDX.diffuseColor3f(1.f,0.2f,0.f);
            center.set(branch->getCenter().getF32ptr());
            size.set(branch->getSize().getF32ptr());
        }
        else
        {
            gDX.diffuseColor3f(0.75f, 1.f, 0.f);
            center.set(vl->mBounds[0].getF32ptr());
            size.set(vl->mBounds[1].getF32ptr());
        }

        drawBoxOutline(center, size);

        for (U32 i = 0; i < 2; i++)
        {
            DXDepthTest depth(true, false, i == 1 ? DX_LEQUAL : DX_GREATER);

            if (i == 1)
            {
                gDX.diffuseColor4f(0,1,1,0.5f);
            }
            else
            {
                gDX.diffuseColor4f(0,0.5f,0.5f, 0.25f);
                drawBoxOutline(center, size);
            }

            gDX.begin(DXRender::TRIANGLES);
            for (LLOctreeNode<LLVolumeTriangle, LLVolumeTriangle*>::const_element_iter iter = branch->getDataBegin();
                    iter != branch->getDataEnd();
                    ++iter)
            {
                const LLVolumeTriangle* tri = *iter;

                gDX.vertex3fv(tri->mV[0]->getF32ptr());
                gDX.vertex3fv(tri->mV[1]->getF32ptr());
                gDX.vertex3fv(tri->mV[2]->getF32ptr());
            }
            gDX.end();
        }
    }
};

// [S24] walks the octree along start to end
void renderOctreeRaycast(const LLVector4a& start, const LLVector4a& end, const LLVolumeOctree* octree)
{
    F32 t = 1.f;
    LLVector4a dir;
    dir.setSub(end, start);
    LLRenderOctreeRaycast render(start, dir, &t);
    render.traverse(octree);
}

// [LL] ray test geometry and the hit point
void renderRaycast(LLDrawable* drawablep)
{
    if (drawablep->getNumFaces())
    {
        DXStateEnable blend(DX_BLEND);
        gDX.diffuseColor4f(0,1,1,0.5f);

        LLVOVolume* vobj = drawablep->getVOVolume();
        if (vobj && !vobj->isDead())
        {
            LLVolume* volume = vobj->getVolume();

            bool transform = true;
            if (drawablep->isState(LLDrawable::RIGGED))
            {
                volume = vobj->getRiggedVolume();
                transform = false;
            }

            if (volume)
            {
                LLVector3 trans = drawablep->getRegion()->getOriginAgent();

                for (S32 i = 0; i < volume->getNumVolumeFaces(); ++i)
                {
                    const LLVolumeFace& face = volume->getVolumeFace(i);

                    gDX.pushMatrix();
                    gDX.translatef(trans.mV[0], trans.mV[1], trans.mV[2]);
                    gDX.multMatrix(&vobj->getRelativeXform().mMatrix[0][0]);

                    LLVector4a start, end;
                    if (transform)
                    {
                        LLVector3 v_start(gDebugRaycastStart.getF32ptr());
                        LLVector3 v_end(gDebugRaycastEnd.getF32ptr());

                        v_start = vobj->agentPositionToVolume(v_start);
                        v_end = vobj->agentPositionToVolume(v_end);

                        start.load3(v_start.mV);
                        end.load3(v_end.mV);
                    }
                    else
                    {
                        start = gDebugRaycastStart;
                        end = gDebugRaycastEnd;
                    }

                    gDX.flush();

                    if (!volume->isUnique())
                    {
                        if (!face.getOctree())
                        {
                            const_cast<LLVolumeFace&>(face).createOctree();
                        }

                        renderOctreeRaycast(start, end, face.getOctree());
                    }

                    gDX.popMatrix();
                }
            }
        }
        else if (drawablep->isAvatar())
        {
            if (drawablep->getVObj() == gDebugRaycastObject)
            {
                DXDepthTest depth(false);
                LLVOAvatar* av = static_cast<LLVOAvatar*>(drawablep->getVObj().get());
                av->renderCollisionVolumes();
            }
        }

        if (drawablep->getVObj() == gDebugRaycastObject)
        {
            // draw intersection point
            gDX.pushMatrix();
            gDX.loadMatrix(gDXModelView);
            LLVector3 translate(gDebugRaycastIntersection.getF32ptr());
            gDX.translatef(translate.mV[0], translate.mV[1], translate.mV[2]);
            LLCoordFrame orient;
            LLVector4a debug_binormal;

            debug_binormal.setCross3(gDebugRaycastNormal, gDebugRaycastTangent);
            debug_binormal.mul(gDebugRaycastTangent.getF32ptr()[3]);

            LLVector3 normal(gDebugRaycastNormal.getF32ptr());
            LLVector3 binormal(debug_binormal.getF32ptr());

            orient.lookDir(normal, binormal);
            LLMatrix4 rotation;
            orient.getRotMatrixToParent(rotation);
            gDX.multMatrix(&rotation.mMatrix[0][0]);

            gDX.diffuseColor4f(1,0,0,0.5f);
            drawBox(LLVector3(0, 0, 0), LLVector3(0.1f, 0.022f, 0.022f));
            gDX.diffuseColor4f(0,1,0,0.5f);
            drawBox(LLVector3(0, 0, 0), LLVector3(0.021f, 0.1f, 0.021f));
            gDX.diffuseColor4f(0,0,1,0.5f);
            drawBox(LLVector3(0, 0, 0), LLVector3(0.02f, 0.02f, 0.1f));
            gDX.popMatrix();

            // draw bounding box of prim
            const LLVector4a* ext = drawablep->getSpatialExtents();

            LLVector4a pos;
            pos.setAdd(ext[0], ext[1]);
            pos.mul(0.5f);
            LLVector4a size;
            size.setSub(ext[1], ext[0]);
            size.mul(0.5f);

            DXDepthTest depth(false, true);
            gDX.diffuseColor4f(0,0.5f,0.5f,1);
            drawBoxOutline(pos, size);
        }
    }
}

// [LL] own avatar's position markers
void renderAgentTarget(LLVOAvatar* avatar)
{
    // render these for self only (why, i don't know)
    if (avatar->isSelf())
    {
        renderCrossHairs(avatar->getPositionAgent(), 0.2f, LLColor4(1, 0, 0, 0.8f));
        renderCrossHairs(avatar->mDrawable->getPositionAgent(), 0.2f, LLColor4(0, 1, 0, 0.8f));
        renderCrossHairs(avatar->mRoot->getWorldPosition(), 0.2f, LLColor4(1, 1, 1, 0.8f));
        renderCrossHairs(avatar->mPelvisp->getWorldPosition(), 0.2f, LLColor4(0, 0, 1, 0.8f));
    }
}

// [S24] floating text with the first face's texture areas
static void setTextureAreaDebugText(LLDrawable* drawablep)
{
    LLVOVolume* vobjp = drawablep->getVOVolume();

    if (vobjp)
    {
        if (drawablep->mDistanceWRTCamera < 32.f)
        {
            std::ostringstream str;

            LLFace* facep = drawablep->getNumFaces() > 0 ? drawablep->getFace(0) : nullptr;

            if (facep)
            {
                LLViewerTexture* imagep = facep->getTexture();

                if (imagep)
                {
                    str << llformat("D - %.2f", sqrtf(imagep->getMaxVirtualSize()));
                }

                imagep = vobjp->getTENormalMap(0);

                if (imagep && imagep != LLViewerFetchedTexture::sDefaultImagep)
                {
                    str << llformat("\nN - %.2f", sqrtf(imagep->getMaxVirtualSize()));
                }

                imagep = vobjp->getTESpecularMap(0);

                if (imagep && imagep != LLViewerFetchedTexture::sDefaultImagep)
                {
                    str << llformat("\nS - %.2f", sqrtf(imagep->getMaxVirtualSize()));
                }

                str << "\n\n";
            }

            vobjp->setDebugText(str.str());
        }
        else
        {
            vobjp->setDebugText(".");
        }
    }
}

// +-------------------------------------------------------------------------+
// | DEBUG TRAVERSALS                                                        |
// +-------------------------------------------------------------------------+

class LLOctreeRenderNonOccluded : public OctreeTraveler
{
public:
    LLCamera* mCamera;
    // [LL] per-drawable debug overlays
    LLOctreeRenderNonOccluded(LLCamera* camera): mCamera(camera) {}

    // [LL] frustum-culled walk, then the octree overlay
    virtual void traverse(const OctreeNode* node)
    {
        LLSpatialGroup* group = static_cast<LLSpatialGroup*>(node->getListener(0));

        const LLVector4a* bounds = group->getBounds();
        if (!mCamera || mCamera->AABBInFrustumNoFarClip(bounds[0], bounds[1]))
        {
            node->accept(this);

            for (U32 i = 0; i < node->getChildCount(); i++)
            {
                traverse(node->getChild(i));
            }

            //draw tight fit bounding boxes for spatial group
            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_OCTREE))
            {
                group->rebuildGeom();
                group->rebuildMesh();

                renderOctree(group);
            }
        }
    }

    // [S24] draws the enabled overlays for one node
    virtual void visit(const OctreeNode* branch)
    {
        LLSpatialGroup* group = static_cast<LLSpatialGroup*>(branch->getListener(0));
        if (group->hasState(LLSpatialGroup::GEOM_DIRTY)) // traverse() already did the frustum test
        {
            return;
        }

        group->rebuildGeom();
        group->rebuildMesh();

        if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_BBOXES))
        {
            if (!group->isEmpty())
            {
                gDX.diffuseColor3f(0,0,1);
                const LLVector4a* obj_bounds = group->getObjectBounds();
                drawBoxOutline(obj_bounds[0], obj_bounds[1]);
            }
        }

        for (OctreeNode::const_element_iter i = branch->getDataBegin(); i != branch->getDataEnd(); ++i)
        {
            LLDrawable* drawable = static_cast<LLDrawable*>((*i)->getDrawable());
            if (!drawable || drawable->isDead())
            {
                continue;
            }

            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_BBOXES))
            {
                renderBoundingBox(drawable);
            }

            static LLCachedControl<bool> show_tangent_basis(gSavedSettings, "ShowTangentBasis");
            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_NORMALS)
                || show_tangent_basis)
            {
                renderNormals(drawable);
            }

            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_TEXTURE_AREA))
            {
                setTextureAreaDebugText(drawable);
            }

            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_POINTS))
            {
                renderPoints(drawable);
            }

            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_LIGHTS))
            {
                renderLights(drawable);
            }

            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_RAYCAST))
            {
                renderRaycast(drawable);
            }
            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_UPDATE_TYPE))
            {
                renderUpdateType(drawable);
            }
            if(gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_TEXEL_DENSITY))
            {
                renderTexelDensity(drawable);
            }

            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_AVATAR_VOLUME |
                                             LLPipeline::RENDER_DEBUG_AVATAR_JOINTS |
                                             LLPipeline::RENDER_DEBUG_AGENT_TARGET))
            {
                if (LLVOAvatar* avatar = dynamic_cast<LLVOAvatar*>(drawable->getVObj().get()))
                {
                    if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_AVATAR_VOLUME))
                    {
                        avatar->renderCollisionVolumes();
                    }

                    if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_AVATAR_JOINTS))
                    {
                        avatar->renderBones();
                    }

                    if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_AGENT_TARGET))
                    {
                        renderAgentTarget(avatar);
                    }
                }
            }
        }

        const bool show_texture_anim = gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_TEXTURE_ANIM);
        const bool show_batch_size = gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_BATCH_SIZE);
        if (!show_texture_anim && !show_batch_size)
        {
            return;
        }

        for (LLSpatialGroup::draw_map_t::iterator i = group->mDrawMap.begin(); i != group->mDrawMap.end(); ++i)
        {
            LLSpatialGroup::drawmap_elem_t& draw_vec = i->second;
            for (LLSpatialGroup::drawmap_elem_t::iterator j = draw_vec.begin(); j != draw_vec.end(); ++j)
            {
                LLDrawInfo* draw_info = *j;
                if (show_texture_anim)
                {
                    renderTextureAnim(draw_info);
                }
                if (show_batch_size)
                {
                    renderBatchSize(draw_info);
                }
            }
        }
    }
};

class LLOctreeRenderXRay : public OctreeTraveler
{
public:
    LLCamera* mCamera;
    // [LL] occlusion overlay
    LLOctreeRenderXRay(LLCamera* camera): mCamera(camera) {}

    // [LL] frustum-culled walk drawing each group
    virtual void traverse(const OctreeNode* node)
    {
        LLSpatialGroup* group = static_cast<LLSpatialGroup*>(node->getListener(0));

        const LLVector4a* bounds = group->getBounds();
        if (!mCamera || mCamera->AABBInFrustumNoFarClip(bounds[0], bounds[1]))
        {
            node->accept(this);

            for (U32 i = 0; i < node->getChildCount(); i++)
            {
                traverse(node->getChild(i));
            }

            //render visibility wireframe
            if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_OCCLUSION))
            {
                group->rebuildGeom();
                group->rebuildMesh();

                gDX.flush();
                gDX.pushMatrix();
                gDXLastMatrix = NULL;
                gDX.loadMatrix(gDXModelView);
                renderXRay(group);
                gDXLastMatrix = NULL;
                gDX.popMatrix();
            }
        }
    }

    // [LL] required by the traveler; unused
    virtual void visit(const OctreeNode* node) {}

};

class LLOctreeRenderPhysicsShapes : public OctreeTraveler
{
public:
    LLCamera* mCamera;
    bool mWireframe;

    // [LL] physics shape overlay
    LLOctreeRenderPhysicsShapes(LLCamera* camera, bool wireframe): mCamera(camera), mWireframe(wireframe) {}

    // [LL] frustum-culled walk drawing shapes
    virtual void traverse(const OctreeNode* node)
    {
        LLSpatialGroup* group = static_cast<LLSpatialGroup*>(node->getListener(0));

        const LLVector4a* bounds = group->getBounds();
        if (!mCamera || mCamera->AABBInFrustumNoFarClip(bounds[0], bounds[1]))
        {
            node->accept(this);

            for (U32 i = 0; i < node->getChildCount(); i++)
            {
                traverse(node->getChild(i));
            }

            group->rebuildGeom();
            group->rebuildMesh();

            renderPhysicsShapes(group, mWireframe);
        }
    }

    // [LL] required by the traveler; unused
    virtual void visit(const OctreeNode* branch)
    {

    }
};

class LLOctreeStateCheck : public OctreeTraveler
{
public:
    U32 mInheritedMask[LLViewerCamera::NUM_CAMERAS];

    // [LL] starts with no inherited occlusion
    LLOctreeStateCheck()
    {
        for (U32 i = 0; i < LLViewerCamera::NUM_CAMERAS; i++)
        {
            mInheritedMask[i] = 0;
        }
    }

    // [LL] carries parent occlusion bits down the tree
    virtual void traverse(const OctreeNode* node)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) node->getListener(0);

        node->accept(this);

        U32 temp[LLViewerCamera::NUM_CAMERAS];

        for (U32 i = 0; i < LLViewerCamera::NUM_CAMERAS; i++)
        {
            temp[i] = mInheritedMask[i];
            mInheritedMask[i] |= group->mOcclusionState[i] & LLSpatialGroup::OCCLUDED;
        }

        for (U32 i = 0; i < node->getChildCount(); i++)
        {
            traverse(node->getChild(i));
        }

        for (U32 i = 0; i < LLViewerCamera::NUM_CAMERAS; i++)
        {
            mInheritedMask[i] = temp[i];
        }
    }

    // [LL] checks a node against its parents
    virtual void visit(const OctreeNode* state)
    {
        LLSpatialGroup* group = (LLSpatialGroup*) state->getListener(0);

        for (U32 i = 0; i < LLViewerCamera::NUM_CAMERAS; i++)
        {
            if (mInheritedMask[i] && !(group->mOcclusionState[i] & mInheritedMask[i]))
            {
                LL_ERRS() << "Spatial group failed inherited mask test." << LL_ENDL;
            }
        }

        if (group->hasState(LLSpatialGroup::DIRTY))
        {
            assert_parent_state(group, LLSpatialGroup::DIRTY);
        }
    }

    // [LL] every ancestor must have the state
    void assert_parent_state(LLSpatialGroup* group, U32 state)
    {
        LLSpatialGroup* parent = group->getParent();
        while (parent)
        {
            if (!parent->hasState(state))
            {
                LL_ERRS() << "Spatial group failed parent state check." << LL_ENDL;
            }
            parent = parent->getParent();
        }
    }
};

// [LL] physics shape pass for this partition
void LLSpatialPartition::renderPhysicsShapes(bool wireframe)
{
    LLSpatialBridge* bridge = asBridge();
    LLCamera* camera = LLViewerCamera::getInstance();

    if (bridge)
    {
        camera = NULL;
    }

    gDX.flush();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    LLOctreeRenderPhysicsShapes render_physics(camera, wireframe);
    render_physics.traverse(mOctree);
    gDX.flush();
}

// [LL] runs the enabled debug overlays
void LLSpatialPartition::renderDebug()
{
    if (!gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_OCTREE |
                                      LLPipeline::RENDER_DEBUG_OCCLUSION |
                                      LLPipeline::RENDER_DEBUG_LIGHTS |
                                      LLPipeline::RENDER_DEBUG_BATCH_SIZE |
                                      LLPipeline::RENDER_DEBUG_UPDATE_TYPE |
                                      LLPipeline::RENDER_DEBUG_BBOXES |
                                      LLPipeline::RENDER_DEBUG_NORMALS |
                                      LLPipeline::RENDER_DEBUG_POINTS |
                                      LLPipeline::RENDER_DEBUG_TEXTURE_AREA |
                                      LLPipeline::RENDER_DEBUG_TEXTURE_ANIM |
                                      LLPipeline::RENDER_DEBUG_RAYCAST |
                                      LLPipeline::RENDER_DEBUG_AVATAR_VOLUME |
                                      LLPipeline::RENDER_DEBUG_AVATAR_JOINTS |
                                      LLPipeline::RENDER_DEBUG_AGENT_TARGET |
                                      LLPipeline::RENDER_DEBUG_SHADOW_FRUSTA |
                                      LLPipeline::RENDER_DEBUG_TEXEL_DENSITY))
    {
        return;
    }

    gDebugProgram.bind();

    DXStateDisable cullface(DX_CULL_FACE);
    DXStateEnable blend(DX_BLEND);
    gDX.setSceneBlendType(DXRender::BT_ALPHA);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    DXPipeline::disableLights(gPipeline);

    LLSpatialBridge* bridge = asBridge();
    LLCamera* camera = LLViewerCamera::getInstance();

    if (bridge)
    {
        camera = NULL;
    }

    LLOctreeStateCheck checker;
    checker.traverse(mOctree);

    LLOctreeRenderNonOccluded render_debug(camera);
    render_debug.traverse(mOctree);

    if (gPipeline.hasRenderDebugMask(LLPipeline::RENDER_DEBUG_OCCLUSION))
    {
        {
            DXStateEnable cull(DX_CULL_FACE);

            DXStateEnable blend(DX_BLEND);
            DXDepthTest depth_under(true, false, DX_GREATER);
            gDX.diffuseColor4f(0.5f, 0.0f, 0, 0.25f);

            DXStateEnable offset(DX_POLYGON_OFFSET_LINE);
            // polygon offset keeps the occlusion overlay in front of the surfaces it covers
            gDX.setPolygonOffset(-1.f, -1.f);

            LLOctreeRenderXRay xray(camera);
            xray.traverse(mOctree);
        }
    }
    gDebugProgram.unbind();
}

// [LL] HUD partition test
bool LLSpatialPartition::isHUDPartition()
{
    return mPartitionType == LLViewerRegion::PARTITION_HUD ;
}

LL_ALIGN_PREFIX(16)
// +-------------------------------------------------------------------------+
// | PICKING                                                                 |
// +-------------------------------------------------------------------------+

class LLOctreeIntersect : public LLOctreeTraveler<LLViewerOctreeEntry, LLPointer<LLViewerOctreeEntry>>
{
public:
    LL_ALIGN_16(LLVector4a mStart);
    LL_ALIGN_16(LLVector4a mEnd);

    S32       *mFaceHit;
    LLVector4a *mIntersection;
    LLVector2 *mTexCoord;
    LLVector4a *mNormal;
    LLVector4a *mTangent;
    LLDrawable* mHit;
    bool mPickTransparent;
    bool mPickRigged;
    bool mPickUnselectable;
    bool mPickReflectionProbe;
    // for callers that need real geometry rather than what was recently on screen
    bool mIgnoreVisibility;

    // [LL] line segment pick
    LLOctreeIntersect(const LLVector4a& start, const LLVector4a& end, bool pick_transparent, bool pick_rigged, bool pick_unselectable, bool pick_reflection_probe,
                      S32* face_hit, LLVector4a* intersection, LLVector2* tex_coord, LLVector4a* normal, LLVector4a* tangent, bool ignore_visibility = false)
        : mStart(start),
          mEnd(end),
          mFaceHit(face_hit),
          mIntersection(intersection),
          mTexCoord(tex_coord),
          mNormal(normal),
          mTangent(tangent),
          mHit(NULL),
          mPickTransparent(pick_transparent),
          mPickRigged(pick_rigged),
          mPickUnselectable(pick_unselectable),
          mPickReflectionProbe(pick_reflection_probe),
          mIgnoreVisibility(ignore_visibility)
    {
    }

    // [LL] tests each entry in a node
    virtual void visit(const OctreeNode* branch)
    {
        for (OctreeNode::const_element_iter i = branch->getDataBegin(); i != branch->getDataEnd(); ++i)
        {
            check(*i);
        }
    }

    // [S24] descends into the children the segment crosses
    virtual LLDrawable* check(const OctreeNode* node)
    {
        node->accept(this);

        // children share the node's partition, so a bridge matrix is inverted once
        LLSpatialPartition* part = static_cast<LLSpatialGroup*>(node->getListener(0))->getSpatialPartition();
        const bool is_bridge = node->getChildCount() > 0 && part->isBridge();
        LLMatrix4a local_matrix4a;
        if (is_bridge)
        {
            LLMatrix4 local_matrix = part->asBridge()->mDrawable->getRenderMatrix();
            local_matrix.invert();
            local_matrix4a.loadu(local_matrix);
        }

        for (U32 i = 0; i < node->getChildCount(); i++)
        {
            const OctreeNode* child = node->getChild(i);

            LLSpatialGroup* group = static_cast<LLSpatialGroup*>(child->getListener(0));

            LLVector4a size;
            LLVector4a center;

            const LLVector4a* bounds = group->getBounds();
            size = bounds[1];
            center = bounds[0];

            LLVector4a local_start = mStart;
            LLVector4a local_end   = mEnd;

            if (is_bridge)
            {
                local_matrix4a.affineTransform(mStart, local_start);
                local_matrix4a.affineTransform(mEnd, local_end);
            }

            if (LLLineSegmentBoxIntersect(local_start, local_end, center, size))
            {
                check(child);
            }
        }

        return mHit;
    }

    // [LL] tests one drawable, shortening the segment on a hit
    virtual bool check(LLViewerOctreeEntry* entry)
    {
        LLDrawable* drawable = (LLDrawable*)entry->getDrawable();

        // mIgnoreVisibility skips the isVisible() check (reflection-probe ray-cast).
        // Terrain under opaque water is clip-culled but stays pickable.
        if (!drawable || !DXPipeline::hasRenderType(gPipeline, drawable->getRenderType()) ||
            (!mIgnoreVisibility && !drawable->isVisible() && drawable->getRenderType() != LLPipeline::RENDER_TYPE_TERRAIN))
        {
            return false;
        }

        if (drawable->isSpatialBridge())
        {
            LLSpatialPartition *part = drawable->asPartition();
            LLSpatialBridge* bridge = part->asBridge();
            if (bridge && DXPipeline::hasRenderType(gPipeline, bridge->mDrawableType))
            {
                check(part->mOctree);
            }
        }
        else
        {
            LLViewerObject* vobj = drawable->getVObj();

            if (vobj &&
                (!vobj->isReflectionProbe() || mPickReflectionProbe))
            {
                if (vobj->getClickAction() == CLICK_ACTION_IGNORE && !LLFloater::isVisible(gFloaterTools))
                {
                    return false;
                }

                LLVector4a intersection;
                bool skip_check = false;
                if (vobj->isAvatar())
                {
                    LLVOAvatar* avatar = (LLVOAvatar*) vobj;
                    if ((mPickRigged) || ((avatar->isSelf()) && (LLFloater::isVisible(gFloaterTools))))
                    {
                        LLViewerObject* hit = avatar->lineSegmentIntersectRiggedAttachments(mStart, mEnd, -1, mPickTransparent, mPickRigged, mPickUnselectable, mFaceHit, &intersection, mTexCoord, mNormal, mTangent);
                        if (hit)
                        {
                            mEnd = intersection;
                            if (mIntersection)
                            {
                                *mIntersection = intersection;
                            }

                            mHit = hit->mDrawable;
                            skip_check = true;
                        }

                    }
                }

                if (!skip_check && vobj->lineSegmentIntersect(mStart, mEnd, -1,
                    (mPickReflectionProbe && vobj->isReflectionProbe()) ? true : mPickTransparent, // always pick transparent when picking selection probe
                    mPickRigged, mPickUnselectable, mFaceHit, &intersection, mTexCoord, mNormal, mTangent))
                {
                    mEnd = intersection;  // shorten ray so we only find CLOSER hits
                    if (mIntersection)
                    {
                        *mIntersection = intersection;
                    }

                    mHit = vobj->mDrawable;
                }
            }
        }

        return false;
    }
} LL_ALIGN_POSTFIX(16);

// [LL] pick across the partition
LLDrawable* LLSpatialPartition::lineSegmentIntersect(const LLVector4a& start, const LLVector4a& end,
                                                     bool pick_transparent,
                                                     bool pick_rigged,
                                                     bool pick_unselectable,
                                                     bool pick_reflection_probe,
                                                     S32* face_hit,                   // return the face hit
                                                     LLVector4a* intersection,         // return the intersection point
                                                     LLVector2* tex_coord,            // return the texture coordinates of the intersection point
                                                     LLVector4a* normal,               // return the surface normal at the intersection point
                                                     LLVector4a* tangent,            // return the surface tangent at the intersection point
                                                     bool ignore_visibility
    )

{
    LLOctreeIntersect intersect(start, end, pick_transparent, pick_rigged, pick_unselectable, pick_reflection_probe, face_hit, intersection, tex_coord, normal, tangent, ignore_visibility);
    LLDrawable* drawable = intersect.check(mOctree);

    return drawable;
}

// [LL] pick within one group
LLDrawable* LLSpatialGroup::lineSegmentIntersect(const LLVector4a& start, const LLVector4a& end,
    bool pick_transparent,
    bool pick_rigged,
    bool pick_unselectable,
    bool pick_reflection_probe,
    S32* face_hit,                   // return the face hit
    LLVector4a* intersection,         // return the intersection point
    LLVector2* tex_coord,            // return the texture coordinates of the intersection point
    LLVector4a* normal,               // return the surface normal at the intersection point
    LLVector4a* tangent,         // return the surface tangent at the intersection point
    bool ignore_visibility
)

{
    LLOctreeIntersect intersect(start, end, pick_transparent, pick_rigged, pick_unselectable, pick_reflection_probe, face_hit, intersection, tex_coord, normal, tangent, ignore_visibility);
    LLDrawable* drawable = intersect.check(getOctreeNode());

    return drawable;
}

// +-------------------------------------------------------------------------+
// | DRAW INFO                                                               |
// +-------------------------------------------------------------------------+

// [LL] batch over a buffer range
LLDrawInfo::LLDrawInfo(U16 start, U16 end, U32 count, U32 offset,
                       LLViewerTexture* texture, DXVertexBuffer* buffer,
                       bool fullbright, U8 bump)
:   mVertexBuffer(buffer),
    mTexture(texture),
    mStart(start),
    mEnd(end),
    mCount(count),
    mOffset(offset),
    mFullbright(fullbright),
    mBump(bump),
    mBlendFuncSrc(DXRender::BF_SOURCE_ALPHA),
    mBlendFuncDst(DXRender::BF_ONE_MINUS_SOURCE_ALPHA),
    mHasGlow(false),
    mEnvIntensity(0.0f),
    mAlphaMaskCutoff(0.5f)
{
    mVertexBuffer->validateRange(mStart, mEnd, mCount, mOffset);
}

// [LL] reference check in debug runs
LLDrawInfo::~LLDrawInfo()
{
    if (DXDevice::sDebugDX)
    {
        DXPipeline::checkReferences(gPipeline, this);
    }
}

// [LL] colour hashed from the batch contents
LLColor4U LLDrawInfo::getDebugColor() const
{
    LLColor4U color;

    LLCRC hash;
    hash.update((U8*)this + sizeof(S32), sizeof(LLDrawInfo) - sizeof(S32));

    *((U32*) color.mV) = hash.getCRC();

    color.mV[3] = 200;

    return color;
}

// [LL] range check against the buffer
void LLDrawInfo::validate()
{
    mVertexBuffer->validateRange(mStart, mEnd, mCount, mOffset);
}

// [LL] skin hash, 0 without skin
U64 LLDrawInfo::getSkinHash()
{
    return mSkinInfo ? mSkinInfo->mHash : 0;
}

// +-------------------------------------------------------------------------+
// | CULL RESULT                                                             |
// +-------------------------------------------------------------------------+

// [LL] every list starts with a NULL sentinel
LLCullResult::LLCullResult()
{
    mVisibleGroupsAllocated = 0;
    mAlphaGroupsAllocated = 0;
    mRiggedAlphaGroupsAllocated = 0;
    mOcclusionGroupsAllocated = 0;
    mDrawableGroupsAllocated = 0;
    mVisibleListAllocated = 0;
    mVisibleBridgeAllocated = 0;

    mVisibleGroups.clear();
    mVisibleGroups.push_back(NULL);
    mVisibleGroupsEnd = &mVisibleGroups[0];
    mAlphaGroups.clear();
    mAlphaGroups.push_back(NULL);
    mAlphaGroupsEnd = &mAlphaGroups[0];
    mRiggedAlphaGroups.clear();
    mRiggedAlphaGroups.push_back(NULL);
    mRiggedAlphaGroupsEnd = &mRiggedAlphaGroups[0];
    mOcclusionGroups.clear();
    mOcclusionGroups.push_back(NULL);
    mOcclusionGroupsEnd = &mOcclusionGroups[0];
    mDrawableGroups.clear();
    mDrawableGroups.push_back(NULL);
    mDrawableGroupsEnd = &mDrawableGroups[0];
    mVisibleList.clear();
    mVisibleList.push_back(NULL);
    mVisibleListEnd = &mVisibleList[0];
    mVisibleBridge.clear();
    mVisibleBridge.push_back(NULL);
    mVisibleBridgeEnd = &mVisibleBridge[0];

    for (U32 i = 0; i < LLRenderPass::NUM_RENDER_TYPES; i++)
    {
        mRenderMap[i].clear();
        mRenderMap[i].push_back(NULL);
        mRenderMapEnd[i] = &mRenderMap[i][0];
        mRenderMapAllocated[i] = 0;
    }

    clear();
}

// [LL] grows a list, keeping the sentinel
template <class T, class V>
void LLCullResult::pushBack(T& head, U32& count, V* val)
{
    head[count] = val;
    head.push_back(NULL);
    count++;
}

// [LL] resets sizes; allocations are kept
void LLCullResult::clear()
{
    mVisibleGroupsSize = 0;
    mVisibleGroupsEnd = &mVisibleGroups[0];

    mAlphaGroupsSize = 0;
    mAlphaGroupsEnd = &mAlphaGroups[0];

    mRiggedAlphaGroupsSize = 0;
    mRiggedAlphaGroupsEnd = &mRiggedAlphaGroups[0];

    mOcclusionGroupsSize = 0;
    mOcclusionGroupsEnd = &mOcclusionGroups[0];

    mDrawableGroupsSize = 0;
    mDrawableGroupsEnd = &mDrawableGroups[0];

    mVisibleListSize = 0;
    mVisibleListEnd = &mVisibleList[0];

    mVisibleBridgeSize = 0;
    mVisibleBridgeEnd = &mVisibleBridge[0];

    for (U32 i = 0; i < LLRenderPass::NUM_RENDER_TYPES; i++)
    {
        drawinfo_list_t& render_map = mRenderMap[i];
        U32 render_map_size = llmin((U32)render_map.size(), mRenderMapSize[i]);
        for (U32 j = 0; j < render_map_size; j++)
        {
            render_map[j] = 0;
        }
        mRenderMapSize[i] = 0;
        mRenderMapEnd[i] = &render_map.front();
    }
}

// [LL] visible groups, first
LLCullResult::sg_iterator LLCullResult::beginVisibleGroups()
{
    return &mVisibleGroups[0];
}

// [LL] visible groups, end
LLCullResult::sg_iterator LLCullResult::endVisibleGroups()
{
    return mVisibleGroupsEnd;
}

// [LL] alpha groups, first
LLCullResult::sg_iterator LLCullResult::beginAlphaGroups()
{
    return &mAlphaGroups[0];
}

// [LL] alpha groups, end
LLCullResult::sg_iterator LLCullResult::endAlphaGroups()
{
    return mAlphaGroupsEnd;
}

// [LL] rigged alpha groups, first
LLCullResult::sg_iterator LLCullResult::beginRiggedAlphaGroups()
{
    return &mRiggedAlphaGroups[0];
}

// [LL] rigged alpha groups, end
LLCullResult::sg_iterator LLCullResult::endRiggedAlphaGroups()
{
    return mRiggedAlphaGroupsEnd;
}

// [LL] occlusion groups, first
LLCullResult::sg_iterator LLCullResult::beginOcclusionGroups()
{
    return &mOcclusionGroups[0];
}

// [LL] occlusion groups, end
LLCullResult::sg_iterator LLCullResult::endOcclusionGroups()
{
    return mOcclusionGroupsEnd;
}

// [LL] drawable groups, first
LLCullResult::sg_iterator LLCullResult::beginDrawableGroups()
{
    return &mDrawableGroups[0];
}

// [LL] drawable groups, end
LLCullResult::sg_iterator LLCullResult::endDrawableGroups()
{
    return mDrawableGroupsEnd;
}

// [LL] visible drawables, first
LLCullResult::drawable_iterator LLCullResult::beginVisibleList()
{
    return &mVisibleList[0];
}

// [LL] visible drawables, end
LLCullResult::drawable_iterator LLCullResult::endVisibleList()
{
    return mVisibleListEnd;
}

// [LL] visible bridges, first
LLCullResult::bridge_iterator LLCullResult::beginVisibleBridge()
{
    return &mVisibleBridge[0];
}

// [LL] visible bridges, end
LLCullResult::bridge_iterator LLCullResult::endVisibleBridge()
{
    return mVisibleBridgeEnd;
}

// [LL] batches of a pass, first
LLCullResult::drawinfo_iterator LLCullResult::beginRenderMap(U32 type)
{
    return &mRenderMap[type][0];
}

// [LL] batches of a pass, end
LLCullResult::drawinfo_iterator LLCullResult::endRenderMap(U32 type)
{
    return mRenderMapEnd[type];
}

// [S24] appends to a list, reusing allocated slots
template <class T>
void LLCullResult::pushResult(std::vector<T*>& list, U32& size, U32& allocated, T**& end, T* val)
{
    if (size < allocated)
    {
        list[size] = val;
    }
    else
    {
        pushBack(list, allocated, val);
    }
    ++size;
    end = &list[size];
}

// [LL] adds a visible group
void LLCullResult::pushVisibleGroup(LLSpatialGroup* group)
{
    pushResult(mVisibleGroups, mVisibleGroupsSize, mVisibleGroupsAllocated, mVisibleGroupsEnd, group);
}

// [LL] adds an alpha group
void LLCullResult::pushAlphaGroup(LLSpatialGroup* group)
{
    pushResult(mAlphaGroups, mAlphaGroupsSize, mAlphaGroupsAllocated, mAlphaGroupsEnd, group);
}

// [LL] adds a rigged alpha group
void LLCullResult::pushRiggedAlphaGroup(LLSpatialGroup* group)
{
    pushResult(mRiggedAlphaGroups, mRiggedAlphaGroupsSize, mRiggedAlphaGroupsAllocated, mRiggedAlphaGroupsEnd, group);
}

// [LL] adds an occlusion group
void LLCullResult::pushOcclusionGroup(LLSpatialGroup* group)
{
    pushResult(mOcclusionGroups, mOcclusionGroupsSize, mOcclusionGroupsAllocated, mOcclusionGroupsEnd, group);
}

// [LL] adds a drawable group
void LLCullResult::pushDrawableGroup(LLSpatialGroup* group)
{
#if LL_DEBUG_CULL_RESULT
    // group must NOT be in the drawble groups list already
    llassert(std::find(&mDrawableGroups[0], mDrawableGroupsEnd, group) == mDrawableGroupsEnd);
#endif
    pushResult(mDrawableGroups, mDrawableGroupsSize, mDrawableGroupsAllocated, mDrawableGroupsEnd, group);
}

// [LL] adds a visible drawable
void LLCullResult::pushDrawable(LLDrawable* drawable)
{
#if LL_DEBUG_CULL_RESULT
    // drawable must NOT be in the visible list already
    llassert(std::find(&mVisibleList[0], mVisibleListEnd, drawable) == mVisibleListEnd);
#endif
    pushResult(mVisibleList, mVisibleListSize, mVisibleListAllocated, mVisibleListEnd, drawable);
}

// [LL] adds a visible bridge
void LLCullResult::pushBridge(LLSpatialBridge* bridge)
{
    pushResult(mVisibleBridge, mVisibleBridgeSize, mVisibleBridgeAllocated, mVisibleBridgeEnd, bridge);
}

// [LL] adds a batch to a pass
void LLCullResult::pushDrawInfo(U32 type, LLDrawInfo* draw_info)
{
    pushResult(mRenderMap[type], mRenderMapSize[type], mRenderMapAllocated[type], mRenderMapEnd[type], draw_info);
}

// [LL] fatal if a pass still holds batches
void LLCullResult::assertDrawMapsEmpty()
{
    for (U32 i = 0; i < LLRenderPass::NUM_RENDER_TYPES; i++)
    {
        if (mRenderMapSize[i] != 0)
        {
            LL_ERRS() << "Stale LLDrawInfo's in LLCullResult!"
                << " (mRenderMapSize[" << i << "] = " << mRenderMapSize[i] << ")" << LL_ENDL;
        }
    }
}

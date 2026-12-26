/**
 * @file llvocache.cpp
 * @brief Cache of objects on the viewer.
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
#include "llvocache.h"
#include "llregionhandle.h"
#include "llviewercontrol.h"
#include "llviewerobjectlist.h"
#include "lldrawable.h"
#include "llviewerregion.h"
#include "llagentcamera.h"
#include "llsdserialize.h"
#include "dxpipeline.h"
#include "llworld.h" // For LLWorld::getInstance()

// +-------------------------------------------------------------------------+
// | LLVOCache - on-disk cache of region objects, and their culling          |
// |                                                                         |
// | [LL]  Linden code          [S24] written for S24                        |
// |                                                                         |
// | STATICS AND FILE I/O HELPERS    GLTF OVERRIDE ENTRY                     |
// | CACHE ENTRY                     VISIBILITY                              |
// | PARTITION AND CULLING           OBJECT CACHE - setup and removal        |
// | OBJECT CACHE - index and files  REGION READS                            |
// | REGION WRITES AND PURGING                                               |
// +-------------------------------------------------------------------------+

// +-------------------------------------------------------------------------+
// | STATICS AND FILE I/O HELPERS                                            |
// +-------------------------------------------------------------------------+

U32 LLVOCacheEntry::sMinFrameRange = 0;
F32 LLVOCacheEntry::sNearRadius = 1.0f;
F32 LLVOCacheEntry::sRearFarRadius = 1.0f;
F32 LLVOCacheEntry::sFrontPixelThreshold = 1.0f;
F32 LLVOCacheEntry::sRearPixelThreshold = 1.0f;
bool LLVOCachePartition::sNeedsOcclusionCheck = false;

const S32 ENTRY_HEADER_SIZE = 6 * sizeof(S32);
const S32 MAX_ENTRY_BODY_SIZE = 10000;

// [LL] Read exactly n_bytes; false on a short read.
bool check_read(LLAPRFile* apr_file, void* src, S32 n_bytes)
{
    return apr_file->read(src, n_bytes) == n_bytes ;
}

// [LL] Write exactly n_bytes; false on a short write.
bool check_write(LLAPRFile* apr_file, void* src, S32 n_bytes)
{
    return apr_file->write(src, n_bytes) == n_bytes ;
}

// +-------------------------------------------------------------------------+
// | GLTF OVERRIDE ENTRY - per-object material overrides, LLSD in and out    |
// +-------------------------------------------------------------------------+

const std::string LLGLTFOverrideCacheEntry::VERSION_LABEL = {"GLTFCacheVer"};
const int LLGLTFOverrideCacheEntry::VERSION = 1;

// [LL] Load an override entry; false without a local id and region handle.
bool LLGLTFOverrideCacheEntry::fromLLSD(const LLSD& data)
{
    llassert(data.has("local_id"));
    llassert(data.has("object_id"));
    llassert(data.has("region_handle_x") && data.has("region_handle_y"));

    if (!data.has("local_id"))
    {
        return false;
    }

    if (data.has("region_handle_x") && data.has("region_handle_y"))
    {
        U32 region_handle_y = data["region_handle_y"].asInteger();
        U32 region_handle_x = data["region_handle_x"].asInteger();
        mRegionHandle = to_region_handle(region_handle_x, region_handle_y);
    }
    else
    {
        return false;
    }

    mLocalId = data["local_id"].asInteger();
    mObjectId = data["object_id"];

    if (data.has("sides") && data.has("gltf_llsd"))
    {
        LLSD const& sides = data.get("sides");
        LLSD const& gltf_llsd = data.get("gltf_llsd");

        if (sides.isArray() && gltf_llsd.isArray() &&
            sides.size() != 0 &&
            sides.size() == gltf_llsd.size())
        {
            for (int i = 0; i < sides.size(); ++i)
            {
                S32 side_idx = sides[i].asInteger();
                mSides[side_idx] = gltf_llsd[i];
                LLGLTFMaterial* override_mat = new LLGLTFMaterial();
                override_mat->applyOverrideLLSD(gltf_llsd[i]);
                mGLTFMaterial[side_idx] = override_mat;
            }
        }
        else
        {
            LL_WARNS_IF(sides.size() != 0, "GLTF") << "broken override cache entry" << LL_ENDL;
        }
    }

    llassert(mSides.size() == mGLTFMaterial.size());
#ifdef SHOW_ASSERT
    for (auto const & side : mSides)
    {
        llassert(mGLTFMaterial.count(side.first) == 1);
    }
#endif

    return true;
}

// [LL] Serialise the entry for the extras file.
LLSD LLGLTFOverrideCacheEntry::toLLSD() const
{
    LLSD data;
    U32 region_handle_x, region_handle_y;
    from_region_handle(mRegionHandle, &region_handle_x, &region_handle_y);
    data["region_handle_y"] = LLSD::Integer(region_handle_y);
    data["region_handle_x"] = LLSD::Integer(region_handle_x);

    data["object_id"] = mObjectId;
    data["local_id"] = (LLSD::Integer) mLocalId;

    llassert(mSides.size() == mGLTFMaterial.size());
    for (auto const & side : mSides)
    {
        llassert(mGLTFMaterial.count(side.first) == 1);
        data["sides"].append(LLSD::Integer(side.first));
        data["gltf_llsd"].append(side.second);
    }

    return data;
}

// +-------------------------------------------------------------------------+
// | CACHE ENTRY - one cached object: data, state and children               |
// +-------------------------------------------------------------------------+

// [LL] New entry from an object update.
LLVOCacheEntry::LLVOCacheEntry(U32 local_id, U32 crc, LLDataPackerBinaryBuffer &dp)
:   LLViewerOctreeEntryData(LLViewerOctreeEntry::LLVOCACHEENTRY),
    mLocalID(local_id),
    mCRC(crc),
    mUpdateFlags(-1),
    mHitCount(0),
    mDupeCount(0),
    mCRCChangeCount(0),
    mState(INACTIVE),
    mSceneContrib(0.f),
    mValid(true),
    mParentID(0),
    mBSphereRadius(-1.0f)
{
    mBuffer = new U8[dp.getBufferSize()];
    mDP.assignBuffer(mBuffer, dp.getBufferSize());
    mDP = dp;
}

// [LL] Empty entry.
LLVOCacheEntry::LLVOCacheEntry()
:   LLViewerOctreeEntryData(LLViewerOctreeEntry::LLVOCACHEENTRY),
    mLocalID(0),
    mCRC(0),
    mUpdateFlags(-1),
    mHitCount(0),
    mDupeCount(0),
    mCRCChangeCount(0),
    mBuffer(NULL),
    mState(INACTIVE),
    mSceneContrib(0.f),
    mValid(true),
    mParentID(0),
    mBSphereRadius(-1.0f)
{
    mDP.assignBuffer(mBuffer, 0);
}

// [LL] Read an entry from a region cache file; local id 0 marks a bad read.
LLVOCacheEntry::LLVOCacheEntry(LLAPRFile* apr_file)
:   LLViewerOctreeEntryData(LLViewerOctreeEntry::LLVOCACHEENTRY),
    mBuffer(NULL),
    mUpdateFlags(-1),
    mState(INACTIVE),
    mSceneContrib(0.f),
    mValid(false),
    mParentID(0),
    mBSphereRadius(-1.0f)
{
    S32 size = -1;
    bool success;
    static U8 data_buffer[ENTRY_HEADER_SIZE];

    mDP.assignBuffer(mBuffer, 0);

    success = check_read(apr_file, (void *)data_buffer, ENTRY_HEADER_SIZE);
    if (success)
    {
        memcpy(&mLocalID, data_buffer, sizeof(U32));
        memcpy(&mCRC, data_buffer + sizeof(U32), sizeof(U32));
        memcpy(&mHitCount, data_buffer + (2 * sizeof(U32)), sizeof(S32));
        memcpy(&mDupeCount, data_buffer + (3 * sizeof(U32)), sizeof(S32));
        memcpy(&mCRCChangeCount, data_buffer + (4 * sizeof(U32)), sizeof(S32));
        memcpy(&size, data_buffer + (5 * sizeof(U32)), sizeof(S32));

        if ((size > MAX_ENTRY_BODY_SIZE) || (size < 1))
        {
            success = false;
        }
    }
    if(success && size > 0)
    {
        mBuffer = new U8[size];
        success = check_read(apr_file, mBuffer, size);

        if(success)
        {
            mDP.assignBuffer(mBuffer, size);
        }
        else
        {
            delete[] mBuffer ;
            mBuffer = NULL ;
        }
    }

    if(!success)
    {
        mLocalID = 0;
        mCRC = 0;
        mHitCount = 0;
        mDupeCount = 0;
        mCRCChangeCount = 0;
        mBuffer = NULL;
        mEntry = NULL;
        mState = INACTIVE;
    }
}

// [LL] Free the data buffer.
LLVOCacheEntry::~LLVOCacheEntry()
{
    mDP.freeBuffer();
}

// [LL] Replace the data and count CRC changes.
void LLVOCacheEntry::updateEntry(U32 crc, LLDataPackerBinaryBuffer &dp)
{
    if(mCRC != crc)
    {
        mCRC = crc;
        mCRCChangeCount++;
    }

    mDP.freeBuffer();

    llassert_always(dp.getBufferSize() > 0);
    mBuffer = new U8[dp.getBufferSize()];
    mDP.assignBuffer(mBuffer, dp.getBufferSize());
    mDP = dp;
}

// [LL] A new parent drops the current children.
void LLVOCacheEntry::setParentID(U32 id)
{
    if(mParentID != id)
    {
        removeAllChildren();
        mParentID = id;
    }
}

// [LL] Orphan every child.
void LLVOCacheEntry::removeAllChildren()
{
    if(mChildrenList.empty())
    {
        return;
    }

    for(vocache_entry_set_t::iterator iter = mChildrenList.begin(); iter != mChildrenList.end(); ++iter)
    {
        (*iter)->setParentID(0);
    }
    mChildrenList.clear();

    return;
}

// [LL] Share the live drawable's octree entry when the object exists.
void LLVOCacheEntry::setOctreeEntry(LLViewerOctreeEntry* entry)
{
    if(!entry && mDP.getBufferSize() > 0)
    {
        LLUUID fullid;
        LLViewerObject::unpackUUID(&mDP, fullid, "ID");

        LLViewerObject* obj = gObjectList.findObject(fullid);
        if(obj && obj->mDrawable)
        {
            entry = obj->mDrawable->getEntry();
        }
    }

    LLViewerOctreeEntryData::setOctreeEntry(entry);
}

// [LL] High bits accumulate, low bits replace; ACTIVE refreshes visibility.
void LLVOCacheEntry::setState(U32 state)
{
    if(state > LOW_BITS) //special states
    {
        mState |= (HIGH_BITS & state);
        return;
    }

    clearState(LOW_BITS);
    mState |= (LOW_BITS & state);

    if(getState() == ACTIVE)
    {
        const U32 MIN_INTERVAL = 64U + sMinFrameRange;
        U32 last_visible = getVisible();

        setVisible();

        U32 cur_visible = getVisible();
        if(cur_visible - last_visible > MIN_INTERVAL ||
            cur_visible < MIN_INTERVAL)
        {
            mLastCameraUpdated = 0; //reset
        }
        else
        {
            mLastCameraUpdated = LLViewerRegion::sLastCameraUpdated;
        }
    }
}

// [LL] Link a child and grow an inactive parent to cover it.
void LLVOCacheEntry::addChild(LLVOCacheEntry* entry)
{
    llassert(entry != NULL);
    llassert(entry->getParentID() == mLocalID);
    llassert(entry->getEntry() != NULL);

    if(!entry || !entry->getEntry() || entry->getParentID() != mLocalID)
    {
        return;
    }

    mChildrenList.insert(entry);

    if(getEntry() != NULL && isState(INACTIVE))
    {
        updateParentBoundingInfo(entry);
        resetVisible();
    }
}

// [LL] Unlink one child.
void LLVOCacheEntry::removeChild(LLVOCacheEntry* entry)
{
    entry->setParentID(0);

    vocache_entry_set_t::iterator iter = mChildrenList.find(entry);
    if(iter != mChildrenList.end())
    {
        mChildrenList.erase(iter);
    }
}

// [LL] Take the first child off the list.
LLVOCacheEntry* LLVOCacheEntry::getChild()
{
    LLVOCacheEntry* child = NULL;
    vocache_entry_set_t::iterator iter = mChildrenList.begin();
    if(iter != mChildrenList.end())
    {
        child = *iter;
        mChildrenList.erase(iter);
    }

    return child;
}

// [LL] The packed update data, or NULL if empty.
LLDataPackerBinaryBuffer *LLVOCacheEntry::getDP()
{
    if (mDP.getBufferSize() == 0)
    {
        return NULL;
    }

    return &mDP;
}

// [LL] Count a cache hit.
void LLVOCacheEntry::recordHit()
{
    mHitCount++;
}

// [LL] Debug dump, currently empty.
void LLVOCacheEntry::dump() const
{
}

// [LL] Pack header and body; returns 0 for an oversized entry.
S32 LLVOCacheEntry::writeToBuffer(U8 *data_buffer) const
{
    S32 size = mDP.getBufferSize();

	if (size > MAX_ENTRY_BODY_SIZE)
	{
		llassert(size <= MAX_ENTRY_BODY_SIZE); // Debug builds: catch programmer error
		return 0; // Production: silent rejection, entry will regenerate on next update
    }

    memcpy(data_buffer, &mLocalID, sizeof(U32));
    memcpy(data_buffer + sizeof(U32), &mCRC, sizeof(U32));
    memcpy(data_buffer + (2 * sizeof(U32)), &mHitCount, sizeof(S32));
    memcpy(data_buffer + (3 * sizeof(U32)), &mDupeCount, sizeof(S32));
    memcpy(data_buffer + (4 * sizeof(U32)), &mCRCChangeCount, sizeof(S32));
    memcpy(data_buffer + (5 * sizeof(U32)), &size, sizeof(S32));
    memcpy(data_buffer + ENTRY_HEADER_SIZE, (void*)mBuffer, size);

    return ENTRY_HEADER_SIZE + size;
}

// +-------------------------------------------------------------------------+
// | VISIBILITY - load thresholds, scene contribution and bounds             |
// +-------------------------------------------------------------------------+

// [LL] Once a second, scale the load radii and object lifetime to memory use.
#ifndef LL_TEST
void LLVOCacheEntry::updateDebugSettings()
{
    static LLFrameTimer timer;
    if(timer.getElapsedTimeF32() < 1.0f) //update frequency once per second.
    {
        return;
    }
    timer.reset();

    static LLCachedControl<F32> front_pixel_threshold(gSavedSettings,"SceneLoadFrontPixelThreshold");
    sFrontPixelThreshold = front_pixel_threshold;

    static LLCachedControl<F32> rear_pixel_threshold(gSavedSettings,"SceneLoadRearPixelThreshold");
    sRearPixelThreshold = rear_pixel_threshold;
    sRearPixelThreshold = llmax(sRearPixelThreshold, sFrontPixelThreshold); //can not be smaller than sFrontPixelThreshold.

    static LLCachedControl<U32> low_mem_bound_MB(gSavedSettings,"SceneLoadLowMemoryBound");
    static LLCachedControl<U32> high_mem_bound_MB(gSavedSettings,"SceneLoadHighMemoryBound");

    LLMemory::updateMemoryInfo() ;
    U32 allocated_mem = LLMemory::getAllocatedMemKB().value();
    static const F32 KB_to_MB = 1.f / 1024.f;
    U32 clamped_memory = (U32)llclamp(allocated_mem * KB_to_MB, (F32) low_mem_bound_MB, (F32) high_mem_bound_MB);
    const F32 adjust_range = (F32)(high_mem_bound_MB - low_mem_bound_MB);
    const F32 adjust_factor = (high_mem_bound_MB - clamped_memory) / adjust_range; // [0, 1]

    static LLCachedControl<F32> min_radius(gSavedSettings,"SceneLoadMinRadius");
    static const F32 MIN_RADIUS = 1.0f;

    F32 draw_radius = gAgentCamera.mDrawDistance;
    if (LLViewerTexture::getSystemMemoryBudgetFactor() > 1.f)
    {
        draw_radius = llmax(draw_radius / LLViewerTexture::getSystemMemoryBudgetFactor(), draw_radius / 2.f);
    }
    const F32 clamped_min_radius = llclamp((F32) min_radius, MIN_RADIUS, draw_radius); // [1, mDrawDistance]
    sNearRadius = MIN_RADIUS + ((clamped_min_radius - MIN_RADIUS) * adjust_factor);

    static LLCachedControl<F32> rear_max_radius_frac(gSavedSettings,"SceneLoadRearMaxRadiusFraction", .75f);
    const F32 min_radius_plus_one = sNearRadius + 1.f;
    const F32 max_radius = rear_max_radius_frac * draw_radius;
    const F32 clamped_max_radius = llclamp(max_radius, min_radius_plus_one, draw_radius); // [sNearRadius, mDrawDistance]
    sRearFarRadius = min_radius_plus_one + ((clamped_max_radius - min_radius_plus_one) * adjust_factor);

    static LLCachedControl<U32> inv_obj_time(gSavedSettings,"NonvisibleObjectsInMemoryTime");
    static const U32 MIN_FRAMES = 10;
    static const U32 MAX_FRAMES = 64;
    // [S24] 0 means never evict: a large frame count that stays below S32_MAX
    // for the +64/-1 arithmetic done on sMinFrameRange.
    static const U32 UNLIMITED_FRAMES = 100000000U;
    if (inv_obj_time == 0)
    {
        sMinFrameRange = UNLIMITED_FRAMES;
    }
    else
    {
        const U32 clamped_frames = llclamp((U32) inv_obj_time, MIN_FRAMES, MAX_FRAMES); // [10, 64]
        sMinFrameRange = MIN_FRAMES + (U32)((clamped_frames - MIN_FRAMES) * adjust_factor);
    }
}
#endif // LL_TEST

// [LL] Front or rear pixel threshold as a squared projection size.
F32 LLVOCacheEntry::getSquaredPixelThreshold(bool is_front)
{
    F32 threshold;
    if(is_front)
    {
        threshold = sFrontPixelThreshold;
    }
    else
    {
        threshold = sRearPixelThreshold;
    }

    F32 pixel_meter_ratio = LLViewerCamera::getInstance()->getPixelMeterRatio();
    F32 projection_threshold = pixel_meter_ratio > 0.f ? threshold / pixel_meter_ratio : 0.f;
    projection_threshold *= projection_threshold;

    return projection_threshold;
}

extern bool gCubeSnapshot;

// [LL] Rank the entry by apparent size; 0 beyond draw distance.
void LLVOCacheEntry::calcSceneContribution(const LLVector4a& camera_origin, bool needs_update, U32 last_update, F32 max_dist)
{
    if(!needs_update && getVisible() >= last_update)
    {
        return; //no need to update
    }

    LLVector4a lookAt;
    lookAt.setSub(getPositionGroup(), camera_origin);
    F32 distance = lookAt.getLength3().getF32();
    distance -= sNearRadius;

    if(distance <= 0.f)
    {
        const F32 LARGE_SCENE_CONTRIBUTION = 1000.f; //a large number to force to load the object.
        mSceneContrib = LARGE_SCENE_CONTRIBUTION;
    }
    else
    {
        F32 rad = getBinRadius();
        max_dist += rad;

        if(distance + sNearRadius < max_dist)
        {
            mSceneContrib = (rad * rad) / distance;
        }
        else
        {
            mSceneContrib = 0.f; //out of draw distance, not to load
        }
    }

    setVisible();
}

// [LL] Remember the current bounds as a sphere.
void LLVOCacheEntry::saveBoundingSphere()
{
    mBSphereCenter = getPositionGroup();
    mBSphereRadius = getBinRadius();
}

// [LL] Bounds from position and scale, or from the children.
void LLVOCacheEntry::setBoundingInfo(const LLVector3& pos, const LLVector3& scale)
{
    LLVector4a center, newMin, newMax;
    center.load3(pos.mV);
    LLVector4a size;
    size.load3(scale.mV);
    newMin.setSub(center, size);
    newMax.setAdd(center, size);

    setPositionGroup(center);
    setSpatialExtents(newMin, newMax);

    if(getNumOfChildren() > 0) //has children
    {
        updateParentBoundingInfo();
    }
    else
    {
        setBinRadius(llmin(size.getLength3().getF32() * 4.f, 256.f));
    }
}

// [LL] Grow the parent to cover all children.
void LLVOCacheEntry::updateParentBoundingInfo()
{
    if(mChildrenList.empty())
    {
        return;
    }

    for(vocache_entry_set_t::iterator iter = mChildrenList.begin(); iter != mChildrenList.end(); ++iter)
    {
        updateParentBoundingInfo(*iter);
    }
    resetVisible();
}

// [LL] Grow the parent to cover one child.
void LLVOCacheEntry::updateParentBoundingInfo(const LLVOCacheEntry* child)
{
    const LLVector4a* child_exts = child->getSpatialExtents();
    LLVector4a newMin, newMax;
    newMin = child_exts[0];
    newMax = child_exts[1];

    {
        const LLVector4a& parent_pos = getPositionGroup();
        newMin.add(parent_pos);
        newMax.add(parent_pos);
    }

    const LLVector4a* parent_exts = getSpatialExtents();
    update_min_max(newMin, newMax, parent_exts[0]);
    update_min_max(newMin, newMax, parent_exts[1]);
    for(S32 i = 0; i < 4; i++)
    {
        llclamp(newMin[i], 0.f, 256.f);
        llclamp(newMax[i], 0.f, 256.f);
    }
    setSpatialExtents(newMin, newMax);

    LLVector4a center;
    center.setAdd(newMin, newMax);
    center.mul(0.5f);
    setPositionGroup(center);

    LLVector4a size;
    size.setSub(newMax, newMin);
    size.mul(0.5f);
    setBinRadius(llmin(size.getLength3().getF32() * 4.f, 256.f));
}
// +-------------------------------------------------------------------------+
// | PARTITION AND CULLING - octree of cached objects, front and back cull   |
// +-------------------------------------------------------------------------+

// [LL] Leave the occluder set before destruction.
LLVOCacheGroup::~LLVOCacheGroup()
{
    if(mOcclusionState[LLViewerCamera::CAMERA_WORLD] & ACTIVE_OCCLUSION)
    {
        ((LLVOCachePartition*)mSpatialPartition)->removeOccluder(this);
    }
}

// [LL] Give a new octree node its group.
void LLVOCacheGroup::handleChildAddition(const OctreeNode* parent, OctreeNode* child)
{
    if (child->getListenerCount() == 0)
    {
        new LLVOCacheGroup(child, mSpatialPartition);
    }
    else
    {
        OCT_ERRS << "LLVOCacheGroup redundancy detected." << LL_ENDL;
    }

    unbound();

    ((LLViewerOctreeGroup*)child->getListener(0))->unbound();
}

// [LL] Set up the partition and its root group.
LLVOCachePartition::LLVOCachePartition(LLViewerRegion* regionp)
{
    mLODPeriod = 16;
    mRegionp = regionp;
    mPartitionType = LLViewerRegion::PARTITION_VO_CACHE;
    mBackSlectionEnabled = -1;
    mIdleHash = 0;

    for(S32 i = 0; i < LLViewerCamera::NUM_CAMERAS; i++)
    {
        mCulledTime[i] = 0;
    }
    mCullHistory = -1;

    new LLVOCacheGroup(mOctree, this);
}

// [LL] Destructor.
LLVOCachePartition::~LLVOCachePartition()
{
    // SL-17276: clean up while this is still an LLVOCachePartition.
    cleanup();
}

// [LL] Insert into the octree; false for non-finite bounds.
bool LLVOCachePartition::addEntry(LLViewerOctreeEntry* entry)
{
    llassert(entry->hasVOCacheEntry());

    if(!llfinite(entry->getBinRadius()) || !entry->getPositionGroup().isFinite3())
    {
        return false; //data corrupted
    }

    mOctree->insert(entry);

    return true;
}

// [LL] Detach the entry from its group.
void LLVOCachePartition::removeEntry(LLViewerOctreeEntry* entry)
{
    entry->getVOCacheEntry()->setGroup(NULL);

    llassert(!entry->getGroup());
}

// [LL] Front cull: view frustum, occlusion and projected size.
class LLVOCacheOctreeCull : public LLViewerOctreeCull
{
public:
    LLVOCacheOctreeCull(LLCamera* camera, LLViewerRegion* regionp,
        const LLVector3& shift, bool use_object_cache_occlusion, F32 pixel_threshold, LLVOCachePartition* part)
        : LLViewerOctreeCull(camera),
          mRegionp(regionp),
          mPartition(part),
          mPixelThreshold(pixel_threshold)
    {
        mLocalShift = shift;
        mUseObjectCacheOcclusion = use_object_cache_occlusion;
        mNearRadius = LLVOCacheEntry::sNearRadius;
    }

    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        if( mUseObjectCacheOcclusion &&
            base_group->getOctreeNode()->getParent()) //never occlusion cull the root node
        {
            LLOcclusionCullingGroup* group = (LLOcclusionCullingGroup*)base_group;
            if(group->needsUpdate())
            {
                return false;
            }

            group->checkOcclusion();

            if (group->isOcclusionState(LLOcclusionCullingGroup::OCCLUDED))
            {
                return true;
            }
        }

        return false;
    }

    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
#if 0
        S32 res = AABBInRegionFrustumGroupBounds(group);
#else
        S32 res = AABBInRegionFrustumNoFarClipGroupBounds(group);
        if (res != 0)
        {
            res = llmin(res, AABBRegionSphereIntersectGroupExtents(group, mLocalShift));
        }
#endif

        return res;
    }

    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
#if 0
        S32 res = AABBInRegionFrustumObjectBounds(group);
#else
        S32 res = AABBInRegionFrustumNoFarClipObjectBounds(group);
        if (res != 0)
        {
            res = llmin(res, AABBRegionSphereIntersectObjectExtents(group, mLocalShift));
        }
#endif

        if(res != 0)
        {
            const LLVector4a* exts = group->getObjectExtents();
            res = checkProjectionArea(exts[0], exts[1], mLocalShift, mPixelThreshold, mNearRadius);
        }

        return res;
    }

    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        if( !mUseObjectCacheOcclusion ||
            !base_group->getOctreeNode()->getParent())
        {
            if(mRegionp->addVisibleGroup(base_group))
            {
                base_group->setVisible();
            }
            return;
        }

        LLOcclusionCullingGroup* group = (LLOcclusionCullingGroup*)base_group;
        if(group->needsUpdate() || !group->isRecentlyVisible())//needs to issue new occlusion culling check.
        {
            mPartition->addOccluders(group);
            group->setVisible();
            return ; //wait for occlusion culling result
        }

        if(group->isOcclusionState(LLOcclusionCullingGroup::QUERY_PENDING) ||
            group->isOcclusionState(LLOcclusionCullingGroup::ACTIVE_OCCLUSION))
        {
            group->setVisible();
        }
        else
        {
            if(mRegionp->addVisibleGroup(base_group))
            {
                base_group->setVisible();
            }
        }
    }

private:
    LLVOCachePartition* mPartition;
    LLViewerRegion*     mRegionp;
    LLVector3           mLocalShift; //shift vector from agent space to local region space.
    F32                 mPixelThreshold;
    F32                 mNearRadius;
    bool                mUseObjectCacheOcclusion;
};

// [LL] Back cull: keep objects within a sphere around the camera.
class LLVOCacheOctreeBackCull : public LLViewerOctreeCull
{
public:
    LLVOCacheOctreeBackCull(LLCamera* camera, const LLVector3& shift, LLViewerRegion* regionp, F32 pixel_threshold, bool use_occlusion)
        : LLViewerOctreeCull(camera), mRegionp(regionp), mPixelThreshold(pixel_threshold), mUseObjectCacheOcclusion(use_occlusion)
    {
        mLocalShift = shift;
        mSphereRadius = LLVOCacheEntry::sRearFarRadius;
    }

    virtual bool earlyFail(LLViewerOctreeGroup* base_group)
    {
        if( mUseObjectCacheOcclusion &&
            base_group->getOctreeNode()->getParent()) //never occlusion cull the root node
        {
            LLOcclusionCullingGroup* group = (LLOcclusionCullingGroup*)base_group;

            if (group->getOcclusionState() > 0) //occlusion state is not clear.
            {
                return true;
            }
        }

        return false;
    }

    virtual S32 frustumCheck(const LLViewerOctreeGroup* group)
    {
        const LLVector4a* exts = group->getExtents();
        return backSphereCheck(exts[0], exts[1]);
    }

    virtual S32 frustumCheckObjects(const LLViewerOctreeGroup* group)
    {
        const LLVector4a* exts = group->getObjectExtents();
        if(backSphereCheck(exts[0], exts[1]))
        {
            const LLVector4a* exts = group->getObjectExtents();
            return checkProjectionArea(exts[0], exts[1], mLocalShift, mPixelThreshold, mSphereRadius);
        }
        return false;
    }

    virtual void processGroup(LLViewerOctreeGroup* base_group)
    {
        mRegionp->addVisibleGroup(base_group);
        return;
    }

private:
    S32 backSphereCheck(const LLVector4a& min, const LLVector4a& max)
    {
        return AABBSphereIntersect(min, max, mCamera->getOrigin() - mLocalShift, mSphereRadius);
    }

private:
    F32              mSphereRadius;
    LLViewerRegion*  mRegionp;
    LLVector3        mLocalShift; //shift vector from agent space to local region space.
    F32              mPixelThreshold;
    bool             mUseObjectCacheOcclusion;
};

// [LL] Run the back cull for a limited number of frames.
void LLVOCachePartition::selectBackObjects(LLCamera &camera, F32 pixel_threshold, bool use_occlusion)
{
    if(LLViewerCamera::sCurCameraID != LLViewerCamera::CAMERA_WORLD)
    {
        return;
    }

    if(mBackSlectionEnabled < 0)
    {
        mBackSlectionEnabled = LLVOCacheEntry::sMinFrameRange - 1;
        mBackSlectionEnabled = llmax(mBackSlectionEnabled, (S32)1);
    }

    if(!mBackSlectionEnabled)
    {
        return;
    }

    LLVector3 region_agent = mRegionp->getOriginAgent();

    LLVOCacheOctreeBackCull culler(&camera, region_agent, mRegionp, pixel_threshold, use_occlusion);
    culler.traverse(mOctree);

    mBackSlectionEnabled--;
    if(!mRegionp->getNumOfVisibleGroups())
    {
        mBackSlectionEnabled = 0;
    }

    return;
}

// [LL] World-camera cull, once per frame, less often while the view is static.
#ifndef LL_TEST
S32 LLVOCachePartition::cull(LLCamera &camera, bool do_occlusion)
{
    static LLCachedControl<bool> use_object_cache_occlusion(gSavedSettings,"UseObjectCacheOcclusion");

    if(!LLViewerRegion::sVOCacheCullingEnabled)
    {
        return 0;
    }
    // [S24] The HUD pass spoofs CAMERA_WORLD, which would disturb the world
    // camera's once-per-frame cull state.
    if (DXPipeline::sRenderingHUDs)
    {
        return 0;
    }

    ((LLViewerOctreeGroup*)mOctree->getListener(0))->rebound();

    if(LLViewerCamera::sCurCameraID != LLViewerCamera::CAMERA_WORLD)
    {
        return 0; //no need for those cameras.
    }

    if(mCulledTime[LLViewerCamera::sCurCameraID] == LLViewerOctreeEntryData::getCurrentFrame())
    {
        return 0; //already culled
    }
    mCulledTime[LLViewerCamera::sCurCameraID] = LLViewerOctreeEntryData::getCurrentFrame();

    if(!mCullHistory && LLViewerRegion::isViewerCameraStatic())
    {
        U32 seed = llmax(mLODPeriod >> 1, (U32)4);
        if(LLViewerCamera::sCurCameraID == LLViewerCamera::CAMERA_WORLD)
        {
            if(!(LLViewerOctreeEntryData::getCurrentFrame() % seed))
            {
                mIdleHash = (mIdleHash + 1) % seed;
            }
        }
        if(LLViewerOctreeEntryData::getCurrentFrame() % seed != mIdleHash)
        {
            mFrontCull = false;

            selectBackObjects(camera, LLVOCacheEntry::getSquaredPixelThreshold(mFrontCull),
                do_occlusion && use_object_cache_occlusion);
            return 0; //nothing changed, reduce frequency of culling
        }
    }
    else
    {
        mBackSlectionEnabled = -1; //reset it.
    }

    LLVector3 region_agent = mRegionp->getOriginAgent();
    camera.calcRegionFrustumPlanes(region_agent, gAgentCamera.mDrawDistance);

    mFrontCull = true;
    LLVOCacheOctreeCull culler(&camera, mRegionp, region_agent, do_occlusion && use_object_cache_occlusion,
        LLVOCacheEntry::getSquaredPixelThreshold(mFrontCull), this);
    culler.traverse(mOctree);

    if(!sNeedsOcclusionCheck)
    {
        sNeedsOcclusionCheck = !mOccludedGroups.empty();
    }
    return 1;
}
#endif // LL_TEST

// [LL] Shift in whether this frame added objects.
void LLVOCachePartition::setCullHistory(bool has_new_object)
{
    mCullHistory <<= 1;
    mCullHistory |= static_cast<U32>(has_new_object);
}

// [LL] Queue a group for an occlusion query.
void LLVOCachePartition::addOccluders(LLViewerOctreeGroup* gp)
{
    LLVOCacheGroup* group = (LLVOCacheGroup*)gp;

    if(!group->isOcclusionState(LLOcclusionCullingGroup::ACTIVE_OCCLUSION))
    {
        group->setOcclusionState(LLOcclusionCullingGroup::ACTIVE_OCCLUSION);
        mOccludedGroups.insert(group);
    }
}

// [LL] Issue the queued occlusion queries.
void LLVOCachePartition::processOccluders(LLCamera* camera)
{
    if(mOccludedGroups.empty())
    {
        return;
    }
    if(LLViewerCamera::sCurCameraID != LLViewerCamera::CAMERA_WORLD)
    {
        return; //no need for those cameras.
    }

    LLVector3 region_agent = mRegionp->getOriginAgent();
    LLVector4a shift(region_agent[0], region_agent[1], region_agent[2]);
    for(std::set<LLVOCacheGroup*>::iterator iter = mOccludedGroups.begin(); iter != mOccludedGroups.end(); ++iter)
    {
        LLVOCacheGroup* group = *iter;
        if(group->isOcclusionState(LLOcclusionCullingGroup::ACTIVE_OCCLUSION))
        {
            group->doOcclusion(camera, &shift);
            group->clearOcclusionState(LLOcclusionCullingGroup::ACTIVE_OCCLUSION);
        }
    }

    // Only the world camera uses this set.
    mOccludedGroups.clear();
    sNeedsOcclusionCheck = false;
}

// [LL] Drop queued queries.
void LLVOCachePartition::resetOccluders()
{
    if(mOccludedGroups.empty())
    {
        return;
    }

    for(std::set<LLVOCacheGroup*>::iterator iter = mOccludedGroups.begin(); iter != mOccludedGroups.end(); ++iter)
    {
        LLVOCacheGroup* group = *iter;
        group->clearOcclusionState(LLOcclusionCullingGroup::ACTIVE_OCCLUSION);
    }
    mOccludedGroups.clear();
    sNeedsOcclusionCheck = false;
}

// [LL] Remove one group from the queue.
void LLVOCachePartition::removeOccluder(LLVOCacheGroup* group)
{
    if(mOccludedGroups.empty())
    {
        return;
    }
    mOccludedGroups.erase(group);
}
// +-------------------------------------------------------------------------+
// | OBJECT CACHE - setup and removal                                        |
// +-------------------------------------------------------------------------+

static const char OBJECT_CACHE_FILENAME[] = "objects_%d_%d.slc";
static const char OBJECT_CACHE_EXTRAS_FILENAME[] = "objects_%d_%d_extras.slec";

const U32 MAX_NUM_OBJECT_ENTRIES = 128 ;
const U32 MIN_ENTRIES_TO_PURGE = 16 ;
const U32 INVALID_TIME = 0 ;
const char* object_cache_dirname = "objectcache";
const char* header_filename = "object.cache";

// [LL] A second instance runs read-only.
LLVOCache::LLVOCache(bool read_only) :
    mInitialized(false),
    mReadOnly(read_only),
    mNumEntries(0),
    mCacheSize(1),
    mEnabled(true)
{
#ifndef LL_TEST
    mEnabled = gSavedSettings.getBOOL("ObjectCacheEnabled");
#endif
    mLocalAPRFilePoolp = new LLVolatileAPRPool() ;
}

// [LL] Write the header and free the index.
LLVOCache::~LLVOCache()
{
    if(mEnabled)
	{
		writeCacheHeader();
        clearCacheInMemory();
    }
    delete mLocalAPRFilePoolp;
}

// [LL] Paths of the cache folder and header file.
void LLVOCache::setDirNames(ELLPath location)
{
    mHeaderFileName = gDirUtilp->getExpandedFilename(location, object_cache_dirname, header_filename);
    mObjectCacheDirName = gDirUtilp->getExpandedFilename(location, object_cache_dirname);
}

// [LL] Read the header; clear the cache on a version or address-size change.
void LLVOCache::initCache(ELLPath location, U32 size, U32 cache_version)
{
	if (!mEnabled)
	{
		return; // Cache disabled - silent return
	}

	if (mInitialized)
	{
		return; // Already initialized - silent return (idempotent operation)
	}
    mInitialized = true;

    setDirNames(location);
    if (!mReadOnly)
    {
        LLFile::mkdir(mObjectCacheDirName);
    }
    mCacheSize = llclamp(size, MIN_ENTRIES_TO_PURGE, MAX_NUM_OBJECT_ENTRIES);
    mMetaInfo.mVersion = cache_version;

#if defined(ADDRESS_SIZE)
    U32 expected_address = ADDRESS_SIZE;
#else
    U32 expected_address = 32;
#endif
    mMetaInfo.mAddressSize = expected_address;

    readCacheHeader();

	LL_DEBUGS("VOCache") << "Viewer Object Cache Versions - expected: " << cache_version << " found: " << mMetaInfo.mVersion << LL_ENDL;

    if( mMetaInfo.mVersion != cache_version
        || mMetaInfo.mAddressSize != expected_address)
    {
        mMetaInfo.mVersion = cache_version ;
        mMetaInfo.mAddressSize = expected_address;
        if(mReadOnly) //disable cache
        {
            clearCacheInMemory();
        }
		else //delete the current cache if the format does not match.
		{
			LL_DEBUGS("VOCache") << "Viewer Object Cache Versions unmatched. Clearing cache." << LL_ENDL;
			removeCache();
        }
    }
}

// [LL] Delete the cache folder, or empty it when already running.
void LLVOCache::removeCache(ELLPath location, bool started)
{
    // [S24] Without initCache() (cache disabled) no folder name is set, so
    // fall through to the location path.
    if(started && mInitialized)
    {
        removeCache();
        return;
    }

	if (mReadOnly)
	{
        return ;
    }

	LL_DEBUGS("VOCache") << "Removing object cache due to settings." << LL_ENDL;

	std::string mask = "*";
	std::string cache_dir = gDirUtilp->getExpandedFilename(location, object_cache_dirname);
	LL_DEBUGS("VOCache") << "Removing cache at " << cache_dir << LL_ENDL;
	gDirUtilp->deleteFilesInDir(cache_dir, mask); //delete all files
    LLFile::rmdir(cache_dir);

    clearCacheInMemory();
    mInitialized = false;
}

// [LL] Empty the initialised cache and write a fresh header.
void LLVOCache::removeCache()
{
	if (!mInitialized)
	{
	}

	if (mReadOnly)
	{
		return;
	}

	std::string mask = "*";
	LL_DEBUGS("VOCache") << "Removing object cache at " << mObjectCacheDirName << LL_ENDL;
	gDirUtilp->deleteFilesInDir(mObjectCacheDirName, mask);

    clearCacheInMemory() ;
    writeCacheHeader();
}

// +-------------------------------------------------------------------------+
// | OBJECT CACHE - region index, files and header                           |
// +-------------------------------------------------------------------------+

// [LL] Forget a region and delete its files and the region's copy.
void LLVOCache::removeEntry(HeaderEntryInfo* entry)
{
    llassert_always(mInitialized);
    if(mReadOnly)
    {
        return;
    }
    if(!entry)
    {
        return;
	}
	std::string filename;
	getObjectCacheFilename(entry->mHandle, filename);
	LL_DEBUGS("VOCache") << "Removing entry for region with filename " << filename << LL_ENDL;

    LLViewerRegion* regionp = LLWorld::instance().getRegionFromHandle(entry->mHandle);
    if (regionp)
    {
        regionp->clearVOCacheFromMemory();
    }

    header_entry_queue_t::iterator iter = mHeaderEntryQueue.find(entry);
    if(iter != mHeaderEntryQueue.end())
    {
        mHandleEntryMap.erase(entry->mHandle);
        mHeaderEntryQueue.erase(iter);
        removeFromCache(entry);
        delete entry;

        mNumEntries = static_cast<U32>(mHandleEntryMap.size());
    }
}

// [LL] Remove by region handle.
void LLVOCache::removeEntry(U64 handle)
{
    handle_entry_map_t::iterator iter = mHandleEntryMap.find(handle) ;
    if(iter == mHandleEntryMap.end()) //no cache
    {
        return ;
    }
    HeaderEntryInfo* entry = iter->second ;
    removeEntry(entry) ;
}

// [LL] Free the header index.
void LLVOCache::clearCacheInMemory()
{
    if(!mHeaderEntryQueue.empty())
    {
        for(header_entry_queue_t::iterator iter = mHeaderEntryQueue.begin(); iter != mHeaderEntryQueue.end(); ++iter)
        {
            delete *iter ;
        }
        mHeaderEntryQueue.clear();
        mHandleEntryMap.clear();
        mNumEntries = 0 ;
    }
}

// [LL] Region cache file path.
void LLVOCache::getObjectCacheFilename(U64 handle, std::string& filename)
{
    U32 region_x, region_y;

    grid_from_region_handle(handle, &region_x, &region_y);
	filename = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, object_cache_dirname,
		llformat(OBJECT_CACHE_FILENAME, region_x, region_y));
}

// [LL] Region extras file path.
std::string LLVOCache::getObjectCacheExtrasFilename(U64 handle)
{
    U32 region_x, region_y;

    grid_from_region_handle(handle, &region_x, &region_y);
    return gDirUtilp->getExpandedFilename(LL_PATH_CACHE, object_cache_dirname,
               llformat(OBJECT_CACHE_EXTRAS_FILENAME, region_x, region_y));
}

// [LL] Delete a region's files and blank its header slot.
void LLVOCache::removeFromCache(HeaderEntryInfo* entry)
{
    if(mReadOnly)
    {
        return ;
    }

	std::string filename;
	getObjectCacheFilename(entry->mHandle, filename);
	LL_DEBUGS("GLTF", "VOCache") << "Removing object cache for handle " << entry->mHandle << " Filename: " << filename << LL_ENDL;
	LLAPRFile::remove(filename, mLocalAPRFilePoolp);

	filename = getObjectCacheExtrasFilename(entry->mHandle);
	LL_DEBUGS("GLTF", "VOCache") << "Removing generic extras for handle " << entry->mHandle << " Filename: " << filename << LL_ENDL;
	// [S24] Not every region has an extras file.
	LLFile::remove(filename, ENOENT); // Suppress errno 2 (file not found)

	entry->mTime = INVALID_TIME;
	updateEntry(entry); //update the head file.
}

// [LL] Load the region index, clearing on failure and purging when full.
void LLVOCache::readCacheHeader()
{
	if (!mEnabled)
	{
		return; // Cache disabled - silent return
    }

    clearCacheInMemory();

    bool success = true ;
    if (LLAPRFile::isExist(mHeaderFileName, mLocalAPRFilePoolp))
    {
        LLAPRFile apr_file(mHeaderFileName, APR_READ|APR_BINARY, mLocalAPRFilePoolp);

        success = check_read(&apr_file, &mMetaInfo, sizeof(HeaderMetaInfo)) ;

        if(success)
        {
            HeaderEntryInfo* entry = NULL ;
            mNumEntries = 0 ;
            U32 num_read = 0 ;
            while(num_read++ < MAX_NUM_OBJECT_ENTRIES)
            {
                if(!entry)
                {
                    entry = new HeaderEntryInfo() ;
                }
                success = check_read(&apr_file, entry, sizeof(HeaderEntryInfo));

                if(!success) //failed
                {
                    delete entry ;
                    entry = NULL ;
                    break ;
                }
                else if(entry->mTime == INVALID_TIME)
                {
                    continue ; //an empty entry
                }

                entry->mIndex = mNumEntries++ ;
                mHeaderEntryQueue.insert(entry) ;
                mHandleEntryMap[entry->mHandle] = entry ;
                entry = NULL ;
            }
            if(entry)
            {
                delete entry ;
            }
        }
    }
    else
    {
        writeCacheHeader() ;
    }

    if(!success)
    {
        removeCache() ; //failed to read header, clear the cache
    }
    else if(mNumEntries >= mCacheSize)
    {
        purgeEntries(mCacheSize) ;
    }

    return ;
}

// [LL] Rewrite the index; a write failure turns the cache read-only.
void LLVOCache::writeCacheHeader()
{
    if (!mEnabled)
    {
        return;
    }

    if(mReadOnly)
    {
        return;
    }

    bool success = true ;
    {
        LLAPRFile apr_file(mHeaderFileName, APR_CREATE|APR_WRITE|APR_BINARY, mLocalAPRFilePoolp);

        success = check_write(&apr_file, &mMetaInfo, sizeof(HeaderMetaInfo)) ;

        mNumEntries = 0 ;
        for(header_entry_queue_t::iterator iter = mHeaderEntryQueue.begin() ; success && iter != mHeaderEntryQueue.end(); ++iter)
        {
            (*iter)->mIndex = mNumEntries++ ;
            success = check_write(&apr_file, (void*)*iter, sizeof(HeaderEntryInfo));
        }

        mNumEntries = static_cast<U32>(mHeaderEntryQueue.size());
        if(success && mNumEntries < MAX_NUM_OBJECT_ENTRIES)
        {
            HeaderEntryInfo* entry = new HeaderEntryInfo() ;
            entry->mTime = INVALID_TIME ;
            for(S32 i = mNumEntries ; success && i < MAX_NUM_OBJECT_ENTRIES ; i++)
            {
                success = check_write(&apr_file, entry, sizeof(HeaderEntryInfo)) ;
            }
            delete entry ;
        }
    }

    if(!success)
    {
        clearCacheInMemory() ;
        mReadOnly = true ; //disable the cache.
    }
    return ;
}

// [LL] Rewrite one header slot.
bool LLVOCache::updateEntry(const HeaderEntryInfo* entry)
{
    LLAPRFile apr_file(mHeaderFileName, APR_WRITE|APR_BINARY, mLocalAPRFilePoolp);
    apr_file.seek(APR_SET, entry->mIndex * sizeof(HeaderEntryInfo) + sizeof(HeaderMetaInfo)) ;

    return check_write(&apr_file, (void*)entry, sizeof(HeaderEntryInfo)) ;
}

// +-------------------------------------------------------------------------+
// | REGION READS - objects and GLTF extras                                  |
// +-------------------------------------------------------------------------+

// [LL] Load a region; false tells the caller the cache is dirty.
bool LLVOCache::readFromCache(U64 handle, const LLUUID& id, LLVOCacheEntry::vocache_entry_map_t& cache_entry_map)
{
    if(!mEnabled)
    {
        LL_WARNS() << "Not reading cache for handle " << handle << "): Cache is currently disabled." << LL_ENDL;
        return true; // no problem we're just read only
    }
    llassert_always(mInitialized);

	handle_entry_map_t::iterator iter = mHandleEntryMap.find(handle);
	if (iter == mHandleEntryMap.end()) //no cache
	{
		LL_DEBUGS() << "No handle map entry for " << handle << LL_ENDL;
		return false; // arguably not a problem, but we'll mark this as dirty anyway.
	}

	bool success = true;
	S32 num_entries = 0; // lifted out of inner loop.
	std::string filename; // lifted out of loop
	{
		LLUUID cache_id;
		getObjectCacheFilename(handle, filename);
		LLAPRFile apr_file(filename, APR_READ | APR_BINARY, mLocalAPRFilePoolp);

        success = check_read(&apr_file, cache_id.mData, UUID_BYTES);

        if(success)
        {
            if(cache_id != id)
            {
                LL_INFOS() << "Cache ID doesn't match for this region, discarding"<< LL_ENDL;
                success = false ;
            }

            if(success)
            {
                success = check_read(&apr_file, &num_entries, sizeof(S32)) ;

                if(success)
                {
                    for (S32 i = 0; i < num_entries && apr_file.eof() != APR_EOF; i++)
					{
						LLPointer<LLVOCacheEntry> entry = new LLVOCacheEntry(&apr_file);
						if (!entry->getLocalID())
						{
							LL_DEBUGS("VOCache") << "Aborting cache file load for " << filename << ", cache file corruption!" << LL_ENDL;
							success = false;
							break;
						}
                        cache_entry_map[entry->getLocalID()] = entry;
                    }
                }
            }
        }
    }

    if(!success)
    {
        if(cache_entry_map.empty())
        {
			removeEntry(iter->second);
		}
	}

	LL_DEBUGS("GLTF", "VOCache") << "Read " << cache_entry_map.size() << " entries from object cache " << filename << ", expected " << num_entries << ", success=" << (success ? "True" : "False") << LL_ENDL;
	return success;
}

// [LL] Load overrides for objects present in the main cache.
void LLVOCache::readGenericExtrasFromCache(U64 handle, const LLUUID& id, LLVOCacheEntry::vocache_gltf_overrides_map_t& cache_extras_entry_map, const LLVOCacheEntry::vocache_entry_map_t& cache_entry_map)
{
    int loaded= 0;
    int discarded = 0;
    LLViewerRegion* pRegion = LLWorld::getInstance()->getRegionFromHandle(handle);
    if(!mEnabled)
    {
        LL_WARNS() << "Not reading cache for handle " << handle << "): Cache is currently disabled." << LL_ENDL;
        return ;
    }
	llassert_always(mInitialized);

	handle_entry_map_t::iterator iter = mHandleEntryMap.find(handle);
	if (iter == mHandleEntryMap.end()) //no cache
	{
		LL_DEBUGS() << "No handle map entry for " << handle << LL_ENDL;
		return;
	}

	std::string filename(getObjectCacheExtrasFilename(handle));
	llifstream in(filename, std::ios::in | std::ios::binary);

	std::string line;
	std::getline(in, line);
	if (!in.good())
	{
		in.close();
		if (LLFile::isfile(filename))
		{
			LL_WARNS() << "Extras cache file exists but is corrupted for handle " << handle << " - removing" << LL_ENDL;
			removeGenericExtrasForHandle(handle);
		}
		return;
	}
    int versionNumber=0;
    if (line.compare(0, LLGLTFOverrideCacheEntry::VERSION_LABEL.length(), LLGLTFOverrideCacheEntry::VERSION_LABEL) == 0)
    {
        std::string versionStr = line.substr(LLGLTFOverrideCacheEntry::VERSION_LABEL.length()+1); // skip the version label and ':'
        versionNumber = std::stol(versionStr);
    }
    // Unversioned files count as version 0 and are removed.
    if(versionNumber != LLGLTFOverrideCacheEntry::VERSION)
    {
        LL_WARNS() << "Unexpected version number " << versionNumber << " for extras cache for handle " << handle << LL_ENDL;
        in.close();
        removeGenericExtrasForHandle(handle);
        return;
    }

    LL_DEBUGS("VOCache") << "Reading extras cache for handle " << handle << ", version " << versionNumber << LL_ENDL;
    std::getline(in, line);
    if(!LLUUID::validate(line))
    {
        LL_WARNS() << "Failed reading extras cache for handle" << handle << ". invalid uuid line: '" << line << "'" << LL_ENDL;
        in.close();
        removeGenericExtrasForHandle(handle);
        return;
    }

    LLUUID cache_id(line);
    if(cache_id != id)
    {
        LL_WARNS() << "Cache ID doesn't match for this region, deleting it" << LL_ENDL;
        in.close();
        removeGenericExtrasForHandle(handle);
        return;
    }

    U32 num_entries;  // if removal was enabled during write num_entries might be wrong
    std::getline(in, line);
    if(!in.good())
    {
        LL_WARNS() << "Failed reading extras cache for handle " << handle << LL_ENDL;
        in.close();
        removeGenericExtrasForHandle(handle);
        return;
    }
    try
    {
        num_entries = std::stol(line);
    }
    catch(std::logic_error&)  // either invalid_argument or out_of_range
    {
        LL_WARNS() << "Failed reading extras cache for handle " << handle << ". unreadable num_entries" << LL_ENDL;
        in.close();
        removeGenericExtrasForHandle(handle);
		return;
	}

	LL_DEBUGS("GLTF") << "Beginning reading extras cache for handle " << handle << " from " << filename << LL_ENDL;

	LLSD entry_llsd;
	for (U32 i = 0; i < num_entries && !in.eof(); i++)
	{
		static const U32 max_size = 4096;
		bool success = LLSDSerialize::deserialize(entry_llsd, in, max_size);
		if (!success || !in)
		{
			LL_WARNS() << "Failed reading extras cache for handle " << handle << ", entry number " << i << " cache patrtial load only." << LL_ENDL;
			in.close();
			removeGenericExtrasForHandle(handle);
			break;
		}

		LLGLTFOverrideCacheEntry entry;
		entry.fromLLSD(entry_llsd);
		U32 local_id = entry_llsd["local_id"].asInteger();
		// Skip entries the main cache no longer holds.
		if (cache_entry_map.count(local_id) > 0)
		{
			if (entry.mObjectId.isNull() && pRegion)
			{
                gObjectList.getUUIDFromLocal( entry.mObjectId, local_id, pRegion->getHost().getAddress(), pRegion->getHost().getPort() );
            }
            cache_extras_entry_map[local_id] = entry;
            loaded++;
        }
        else
        {
            discarded++;
        }
    }
    LL_DEBUGS("GLTF") << "Completed reading extras cache for handle " << handle << ", " << loaded << " loaded, " << discarded << " discarded" << LL_ENDL;
}

// +-------------------------------------------------------------------------+
// | REGION WRITES AND PURGING                                               |
// +-------------------------------------------------------------------------+

// [LL] Drop the oldest regions down to size.
void LLVOCache::purgeEntries(U32 size)
{
    LL_DEBUGS("VOCache","GLTF") << "Purging " << size << " entries from cache" << LL_ENDL;
    while(mHeaderEntryQueue.size() > size)
    {
        header_entry_queue_t::iterator iter = mHeaderEntryQueue.begin() ;
        HeaderEntryInfo* entry = *iter ;
        mHandleEntryMap.erase(entry->mHandle) ;
        mHeaderEntryQueue.erase(iter) ;
        removeFromCache(entry) ; // This now handles removing extras cache where appropriate.
        delete entry;
    }
    mNumEntries = static_cast<U32>(mHandleEntryMap.size());
}

// [LL] Refresh the access time and, if dirty, write the region file.
void LLVOCache::writeToCache(U64 handle, const LLUUID& id, const LLVOCacheEntry::vocache_entry_map_t& cache_entry_map, bool dirty_cache, bool removal_enabled)
{
	if (!mEnabled)
	{
		return; // Cache disabled - silent return
	}
	llassert_always(mInitialized);

	if (mReadOnly)
	{
		return; // Read-only mode - silent return
	}

	const U32 current_time = static_cast<U32>(time(NULL));

	HeaderEntryInfo* entry;
	handle_entry_map_t::iterator iter = mHandleEntryMap.find(handle);
	if (iter == mHandleEntryMap.end()) //new entry
	{
		if (mNumEntries >= mCacheSize - 1)
		{
			purgeEntries(mCacheSize - 1);
		}

		entry = new HeaderEntryInfo();
		entry->mHandle = handle;
		entry->mTime = current_time; // S24 VOCACHE PERF: Use cached time value
		entry->mIndex = mNumEntries++;
		mHeaderEntryQueue.insert(entry);
		mHandleEntryMap[handle] = entry;
	}
	else
	{
        entry = iter->second ;

		mHeaderEntryQueue.erase(entry);

		entry->mTime = current_time; // S24 VOCACHE PERF: Use cached time value
		mHeaderEntryQueue.insert(entry);
	}

	if (!updateEntry(entry))
	{
		std::string filename;
		getObjectCacheFilename(handle, filename);
		LL_WARNS_ONCE("VOCache") << "Failed to update cache header index " << entry->mIndex << ". " << filename << " handle = " << handle << LL_ENDL;
		return; //update failed.
	}

	if (!dirty_cache)
	{
		LL_DEBUGS("VOCache") << "Skipping write to cache for handle " << handle << ": cache not dirty" << LL_ENDL;
		return; //nothing changed, no need to update.
	}

    bool success = true ;
    {
	std::string filename;
	getObjectCacheFilename(handle, filename);
		LLAPRFile apr_file(filename, APR_CREATE | APR_WRITE | APR_BINARY | APR_TRUNCATE, mLocalAPRFilePoolp);

        success = check_write(&apr_file, (void*)id.mData, UUID_BYTES);

        if(success)
        {
            S32 num_entries = static_cast<S32>(cache_entry_map.size()); // if removal is enabled num_entries might be wrong
            success = check_write(&apr_file, &num_entries, sizeof(S32));
            if (success)
            {
                const S32 buffer_size = 32768; //should be large enough for couple MAX_ENTRY_BODY_SIZE
                U8 data_buffer[buffer_size]; // generaly entries are fairly small, so collect them and drop onto disk in one go
                S32 size_in_buffer = 0;

                for (LLVOCacheEntry::vocache_entry_map_t::const_iterator iter = cache_entry_map.begin(); success && iter != cache_entry_map.end(); ++iter)
                {
                    if (!removal_enabled || iter->second->isValid())
                    {
                        S32 size = iter->second->writeToBuffer(data_buffer + size_in_buffer);

                        if (size > ENTRY_HEADER_SIZE) // body is minimum of 1
                        {
                            size_in_buffer += size;
                        }
								else
								{
									LL_WARNS_ONCE("VOCache") << "Failed to write cache entry to buffer for " << filename << ", entry number " << iter->second->getLocalID() << LL_ENDL;
									success = false;
									break;
								}

								if (buffer_size - size_in_buffer < MAX_ENTRY_BODY_SIZE + ENTRY_HEADER_SIZE)
								{
									success = check_write(&apr_file, (void*)data_buffer, size_in_buffer);
									size_in_buffer = 0;
									if (!success)
									{
										LL_WARNS_ONCE("VOCache") << "Failed to write cache to disk " << filename << LL_ENDL;
										break;
									}
								}
							}
						}

						if (success && size_in_buffer > 0)
						{
							success = check_write(&apr_file, (void*)data_buffer, size_in_buffer);
							if (!success)
							{
								LL_WARNS_ONCE("VOCache") << "Failed to write cache entry to disk " << filename << LL_ENDL;
							}
					size_in_buffer = 0;
				}
				LL_DEBUGS("VOCache") << "Wrote " << num_entries << " entries to the primary VOCache file " << filename << ". success = " << (success ? "True" : "False") << LL_ENDL;
			}
		}
	}

    if(!success)
    {
        removeEntry(entry) ;
    }

    return ;
}

// [LL] Remove bad extras.
void LLVOCache::removeGenericExtrasForHandle(U64 handle)
{
	if (mReadOnly)
	{
		return; // Read-only mode - silent return
	}

	// The whole entry goes too, so the simulator resends the objects with
	// valid overrides.
	handle_entry_map_t::iterator iter = mHandleEntryMap.find(handle);
	if (iter != mHandleEntryMap.end())
	{
		LL_DEBUGS("GLTF", "VOCache") << "Removing generic extras for handle " << handle << " Filename: " << getObjectCacheExtrasFilename(handle) << LL_ENDL;
		removeEntry(iter->second);
	}
	else
	{
		LLFile::remove(getObjectCacheExtrasFilename(handle), ENOENT);
	}
}

// [LL] Write the override file; the entry count is filled in last.
void LLVOCache::writeGenericExtrasToCache(U64 handle, const LLUUID& id, const LLVOCacheEntry::vocache_gltf_overrides_map_t& cache_extras_entry_map, bool dirty_cache, bool removal_enabled)
{
	if (!mEnabled)
	{
		return; // Cache disabled - silent return
	}
	llassert_always(mInitialized);

	if (mReadOnly)
	{
		LL_DEBUGS("VOCache") << "Created RAM cache entry for extras only - handle " << handle << LL_ENDL;
		return;
	}

	std::string filename = getObjectCacheExtrasFilename(handle);
	llofstream out(filename, std::ios::out | std::ios::binary);
	if (!out.good())
	{
		LL_WARNS_ONCE("VOCache") << "Failed writing extras cache for handle " << handle << LL_ENDL;
		removeGenericExtrasForHandle(handle);
		return;
	}
	out << LLGLTFOverrideCacheEntry::VERSION_LABEL << ":" << LLGLTFOverrideCacheEntry::VERSION << '\n';

	out << id << '\n';
	if (!out.good())
    {
        LL_WARNS() << "Failed writing extras cache for handle " << handle << LL_ENDL;
        removeGenericExtrasForHandle(handle);
        return;
    }
    auto num_entries_placeholder = out.tellp();
    out << std::setw(10) << std::setfill('0') << 0 << '\n';
    if(!out.good())
    {
        LL_WARNS() << "Failed writing extras cache for handle " << handle << LL_ENDL;
        removeGenericExtrasForHandle(handle);
        return;
    }

    LLViewerRegion* pRegion = LLWorld::getInstance()->getRegionFromHandle(handle);

    U32 num_entries = 0;
    U32 skipped = 0;
    size_t inmem_entries = cache_extras_entry_map.size();
    for (auto [local_id, entry] : cache_extras_entry_map)
    {
        if(entry.mObjectId.isNull() && pRegion)
        {
            gObjectList.getUUIDFromLocal( entry.mObjectId, local_id, pRegion->getHost().getAddress(), pRegion->getHost().getPort() );
        }

        if( entry.mSides.size() > 0 &&
            entry.mSides.size() == entry.mGLTFMaterial.size()
          )
        {
            LLSD entry_llsd = entry.toLLSD();
            entry_llsd["local_id"] = (S32)local_id;
            LLSDSerialize::serialize(entry_llsd, out, LLSDSerialize::LLSD_XML);
            out << '\n';
            if(!out.good())
            {
                LL_WARNS() << "Failed writing extras cache for handle " << handle << ". Corrupted cache file " << filename << " removed." << LL_ENDL;
                removeGenericExtrasForHandle(handle);
                return;
            }
            num_entries++;
        }
        else
        {
            skipped++;
        }
    }
    out.seekp(num_entries_placeholder);
    out << std::setw(10) << std::setfill('0') << num_entries << '\n';
    if(!out.good())
    {
        LL_WARNS() << "Failed writing extras cache for handle " << handle << LL_ENDL;
        removeGenericExtrasForHandle(handle);
        return;
    }
    LL_DEBUGS("GLTF") << "Completed writing extras cache for handle " << handle << ", " << num_entries << " entries. Total in RAM: " << inmem_entries << " skipped (no persist): " << skipped << LL_ENDL;
}

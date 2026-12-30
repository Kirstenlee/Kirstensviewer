/**
 * @file kvautoheight.cpp
 * @brief See kvautoheight.h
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

#include "llviewerprecompiledheaders.h"

#include "kvautoheight.h"

#include "llagent.h"
#include "lldrawable.h"
#include "llmeshrepository.h"
#include "llskinningutil.h"
#include "llspatialpartition.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerjointattachment.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "llvovolume.h"
#include "llworld.h"

namespace
{
    constexpr F32 NONE = 1.0e9f;
    constexpr F32 SETTLE = 0.75f;       // still this long before measuring
    constexpr F32 INTERVAL = 0.6f;      // between measurements while the height is being found
    constexpr F32 SETTLED = 15.f;       // and once it is right, as measuring costs time on the main thread
    constexpr F32 AGREE = 0.01f;        // two measurements this close are believed
    constexpr F32 TOLERANCE = 0.005f;   // smaller errors are left alone
    constexpr F32 RAMP = 0.6f;          // seconds taken to move to a new height
    constexpr F32 SINK = 0.3f;          // a visible surface further below the one walked on is a miss

    struct Sole
    {
        LLVector3 point;                // lowest point found on one foot, agent space
        bool found = false;
        void take(const LLVector3& p)
        {
            if (!found || p.mV[VZ] < point.mV[VZ]) { point = p; found = true; }
        }
    };

    bool sActive = false;
    F64 sStillSince = 0.0;
    F64 sNextMeasure = 0.0;
    F32 sLastGap = NONE;
    F32 sLastTrim = 0.f;
    S32 sUnsteady = 0;
    bool sRamping = false;
    F64 sRampStart = 0.0;
    F32 sRampFrom = 0.f;
    F32 sRampTo = 0.f;

    // 0 left, 1 right, -1 not a foot: ankle, foot and toe bones and the fitted mesh foot volumes
    S32 footSide(const std::string& joint)
    {
        if (joint == "mAnkleLeft" || joint == "mFootLeft" || joint == "mToeLeft" || joint == "L_FOOT") { return 0; }
        if (joint == "mAnkleRight" || joint == "mFootRight" || joint == "mToeRight" || joint == "R_FOOT") { return 1; }
        if (joint == "LEFT_FOOT") { return 0; }
        if (joint == "RIGHT_FOOT") { return 1; }
        return -1;
    }

    bool visible(LLVOVolume* object, S32 face)
    {
        const LLTextureEntry* te = face < object->getNumTEs() ? object->getTE(face) : nullptr;
        return te && te->getColor().mV[VALPHA] > 0.01f && te->getID() != IMG_INVISIBLE;
    }

    // skins only the vertices that mostly follow a foot
    void rigged(LLVOVolume* object, Sole soles[2])
    {
        const LLMeshSkinInfo* skin = object->getSkinInfo();
        LLVolume* volume = object->getVolume();
        if (!skin || !volume) { return; }

        const U32 joints = LLSkinningUtil::getMeshJointCount(skin);
        std::vector<S32> side(joints, -1);
        bool any = false;
        for (U32 j = 0; j < joints && j < (U32)skin->mJointNames.size(); ++j)
        {
            side[j] = footSide(skin->mJointNames[j]);
            any |= side[j] >= 0;
        }
        if (!any) { return; }

        LLMatrix4a mat[LL_MAX_JOINTS_PER_MESH_OBJECT];
        LLSkinningUtil::initSkinningMatrixPalette(mat, joints, skin, gAgentAvatarp);
        const LLMatrix4a bind = skin->mBindShapeMatrix;
        const U32 max_joints = LLSkinningUtil::getMaxJointCount();

        for (S32 i = 0; i < volume->getNumVolumeFaces(); ++i)
        {
            const LLVolumeFace& face = volume->getVolumeFace(i);
            if (!face.mWeights || !visible(object, i)) { continue; }
            for (S32 v = 0; v < face.mNumVertices; ++v)
            {
                // each weight is a joint index and, after the point, its share
                const F32* weight = face.mWeights[v].getF32ptr();
                F32 share[2] = { 0.f, 0.f };
                F32 total = 0.f;
                for (S32 k = 0; k < 4; ++k)
                {
                    const F32 index = floorf(weight[k]);
                    const F32 part = weight[k] - index;
                    total += part;
                    const S32 joint = llclamp((S32)index, 0, (S32)joints - 1);
                    if (joint >= 0 && side[joint] >= 0) { share[side[joint]] += part; }
                }
                if (share[0] + share[1] <= total * 0.5f) { continue; }

                LLMatrix4a final_mat;
                LLSkinningUtil::getPerVertexSkinMatrix(face.mWeights[v].getF32ptr(), mat, false, final_mat, max_joints);
                LLVector4a bound, posed;
                bind.affineTransform(face.mPositions[v], bound);
                final_mat.affineTransform(bound, posed);
                soles[share[1] > share[0] ? 1 : 0].take(LLVector3(posed.getF32ptr()));
            }
        }
    }

    // old-style footwear: unrigged pieces worn on an ankle or foot point
    void rigid(LLVOVolume* object, Sole& sole)
    {
        LLVolume* volume = object->getVolume();
        if (!volume) { return; }
        const LLVector3 position = object->getRenderPosition();
        const LLQuaternion rotation = object->getRenderRotation();
        const LLVector3 scale = object->getScale();
        for (S32 i = 0; i < volume->getNumVolumeFaces(); ++i)
        {
            const LLVolumeFace& face = volume->getVolumeFace(i);
            if (!face.mPositions || !visible(object, i)) { continue; }
            for (S32 v = 0; v < face.mNumVertices; ++v)
            {
                LLVector3 p(face.mPositions[v].getF32ptr());
                p.scaleVec(scale);
                sole.take(position + p * rotation);
            }
        }
    }

    void findSoles(Sole soles[2])
    {
        for (const auto& [id, attachment] : gAgentAvatarp->mAttachmentPoints)
        {
            if (!attachment || attachment->getIsHUDAttachment()) { continue; }
            const LLJoint* parent = attachment->getParent();
            const S32 point_side = parent ? footSide(parent->getName()) : -1;

            for (const LLPointer<LLViewerObject>& root : attachment->mAttachedObjects)
            {
                if (!root) { continue; }
                std::vector<LLViewerObject*> linkset{ root.get() };
                for (const LLPointer<LLViewerObject>& child : root->getChildren()) { linkset.push_back(child.get()); }
                for (LLViewerObject* object : linkset)
                {
                    LLVOVolume* shape = dynamic_cast<LLVOVolume*>(object);
                    if (!shape) { continue; }
                    if (shape->isRiggedMesh()) { rigged(shape, soles); }
                    else if (point_side >= 0) { rigid(shape, soles[point_side]); }
                }
            }
        }

        // nothing worn on a foot: go by the bones
        for (S32 side = 0; side < 2; ++side)
        {
            if (soles[side].found) { continue; }
            if (LLJoint* toe = gAgentAvatarp->getJoint(side == 0 ? "mToeLeft" : "mToeRight"))
            {
                soles[side].take(toe->getWorldPosition() - LLVector3(0.f, 0.f, 0.03f));
            }
        }
    }

    // height of the visible surface under a point: land, or any object that is not part of an avatar
    bool floorUnder(const LLVector3& point, F32 from_z, F32& floor_z)
    {
        LLVector4a start, end;
        start.load3(LLVector3(point.mV[VX], point.mV[VY], from_z).mV);
        end.load3(LLVector3(point.mV[VX], point.mV[VY], point.mV[VZ] - 2.5f).mV);
        bool hit_any = false;

        static const U32 kPartitions[] = { LLViewerRegion::PARTITION_VOLUME, LLViewerRegion::PARTITION_BRIDGE, LLViewerRegion::PARTITION_TERRAIN };
        for (LLViewerRegion* region : LLWorld::getInstance()->getRegionList())
        {
            for (U32 index : kPartitions)
            {
                LLSpatialPartition* partition = region->getSpatialPartition(index);
                if (!partition) { continue; }
                LLVector4a hit;
                // ignoring visibility: a floor the camera is not looking at is still a floor
                if (partition->lineSegmentIntersect(start, end, false, false, true, false, nullptr, &hit, nullptr, nullptr, nullptr, true))
                {
                    end = hit;      // only something higher counts from here
                    hit_any = true;
                }
            }
        }
        floor_z = end.getF32ptr()[VZ];
        return hit_any;
    }

    // height of the surface the region is standing the avatar on, under a point
    bool walkedOn(const LLVector3& point, F32& walk_z)
    {
        const LLVector4& plane = gAgentAvatarp->mFootPlane;
        LLViewerRegion* region = gAgentAvatarp->getRegion();
        if (!region || plane.isExactlyClear() || plane.mV[VZ] < 0.5f) { return false; }
        const LLVector3 origin = region->getOriginAgent();
        const LLVector3 local = point - origin;
        // the reported plane sits about 5 cm high
        walk_z = (plane.mV[VW] - plane.mV[VX] * local.mV[VX] - plane.mV[VY] * local.mV[VY]) / plane.mV[VZ]
            - 0.05f + origin.mV[VZ];
        return true;
    }

    // how far the lower sole is above the floor, negative when sunk into it
    F32 measureGap()
    {
        Sole soles[2];
        findSoles(soles);
        LLJoint* pelvis = gAgentAvatarp->getJoint("mPelvis");
        if (!pelvis) { return NONE; }
        const F32 from = pelvis->getWorldPosition().mV[VZ];

        F32 gap = NONE;
        for (const Sole& sole : soles)
        {
            if (!sole.found) { continue; }
            F32 floor_z = 0.f;
            F32 walk_z = 0.f;
            bool found = floorUnder(sole.point, from, floor_z);
            // Invisible or click-through floors let the probe carry on to whatever lies below, which
            // would bury the avatar. The surface walked on is the limit.
            if (walkedOn(sole.point, walk_z) && (!found || floor_z < walk_z - SINK))
            {
                floor_z = walk_z;
                found = true;
            }
            if (found) { gap = llmin(gap, sole.point.mV[VZ] - floor_z); }
        }
        return gap;
    }

    void glideTo(F32 height)
    {
        sRampFrom = gAgentAvatarp->getHoverOffset().mV[VZ];
        sRampTo = llclamp(height, MIN_HOVER_Z, MAX_HOVER_Z);
        sRampStart = LLTimer::getElapsedSeconds();
        sRamping = true;
    }

    // eases in and out; the region is told once, on arrival
    void glide()
    {
        const F32 t = llclamp((F32)(((F64)LLTimer::getElapsedSeconds() - sRampStart) / RAMP), 0.f, 1.f);
        if (t < 1.f)
        {   // the base call: the self avatar's own logs every change
            const F32 eased = t * t * (3.f - 2.f * t);
            gAgentAvatarp->LLVOAvatar::setHoverOffset(LLVector3(0.f, 0.f, sRampFrom + (sRampTo - sRampFrom) * eased), false);
            return;
        }
        sRamping = false;
        gAgentAvatarp->setHoverOffset(LLVector3(0.f, 0.f, sRampTo), true);
    }
}

void KVAutoHeight::update()
{
    static LLCachedControl<bool> enabled(gSavedSettings, "KVAutoHeight", false);
    static LLCachedControl<F32> fine_tune(gSavedSettings, "KVAutoHeightTrim", 0.f);

    if (!isAgentAvatarValid()) { return; }

    if (!enabled)
    {
        if (sActive)
        {   // back to the height set by hand
            sActive = false;
            glideTo(gSavedPerAccountSettings.getF32("AvatarHoverOffsetZ"));
        }
        if (sRamping) { glide(); }
        return;
    }
    sActive = true;

    const F64 now = LLTimer::getElapsedSeconds();
    if (sRamping)
    {   // no measuring until the move is over
        glide();
        sNextMeasure = now + INTERVAL;
        sLastGap = NONE;
        return;
    }
    LLViewerRegion* region = gAgent.getRegion();
    const bool standing = region && region->avatarHoverHeightEnabled() && gAgentAvatarp->isFullyLoaded()
        && !gAgentAvatarp->isSitting() && !gAgent.getFlying() && !gAgentAvatarp->mInAir
        && gAgent.getVelocity().magVec() < 0.05f;
    if (!standing)
    {
        sStillSince = now;
        sNextMeasure = 0.0;     // measure as soon as still again
        sLastGap = NONE;
        return;
    }
    if (sLastTrim != (F32)fine_tune)
    {
        sLastTrim = fine_tune;
        sNextMeasure = 0.0;
    }
    if (now - sStillSince < SETTLE || now < sNextMeasure) { return; }
    sNextMeasure = now + INTERVAL;

    const F32 gap = measureGap();
    if (gap == NONE) { sLastGap = NONE; return; }
    const bool steady = sLastGap != NONE && fabsf(gap - sLastGap) < AGREE;
    sLastGap = gap;
    if (!steady)
    {   // still settling, or an animation is moving the feet: a few tries, then wait
        if (++sUnsteady >= 6)
        {
            sUnsteady = 0;
            sNextMeasure = now + SETTLED;
            sLastGap = NONE;
        }
        return;
    }
    sUnsteady = 0;

    const F32 error = gap - (F32)fine_tune;
    if (fabsf(error) > TOLERANCE)
    {
        glideTo(gAgentAvatarp->getHoverOffset().mV[VZ] - error);
    }
    else
    {
        sNextMeasure = now + SETTLED;
        sLastGap = NONE;    // two fresh readings before it moves again
    }
}

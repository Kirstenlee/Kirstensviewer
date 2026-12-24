/**
 * @file dxdrawpool.cpp
 * @brief LLDrawPool class implementation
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

#include "llviewerprecompiledheaders.h"

#include "dxdrawpool.h"
#include "DXRender.h"
#include "llfasttimer.h"
#include "llviewercontrol.h"

#include "lldrawable.h"
#include "dxdrawpoolalpha.h"
#include "dxdrawpoolavatar.h"
#include "dxdrawpoolbump.h"
#include "dxdrawpoolmaterials.h"
#include "dxdrawpoolpbropaque.h"
#include "dxdrawpoolsimple.h"
#include "dxdrawpooltree.h"
#include "dxdrawpoolterrain.h"
#include "dxdrawpoolwater.h"
#include "llface.h"
#include "llviewerobjectlist.h" // For debug listing.
#include "dxpipeline.h"
#include "DXStateCache.h" // KRLV_TOUCHPOINT: @camtextures stencil tagging, see krlv/README.md
#include "llspatialpartition.h"
#include "llviewercamera.h"
#include "dxdrawpoolwlsky.h"
#include "DXShaderProgram.h"
#include "llvoavatar.h"
#include "llviewershadermgr.h"

S32 LLDrawPool::sNumDrawPools = 0;

//=============================
// Draw Pool Implementation
//=============================
LLDrawPool *LLDrawPool::createPool(const U32 type, LLViewerTexture *tex0)
{
    LLDrawPool *poolp = NULL;
    switch (type)
    {
    case POOL_SIMPLE:
        poolp = new LLDrawPoolSimple();
        break;
    case POOL_GRASS:
        poolp = new LLDrawPoolGrass();
        break;
    case POOL_ALPHA_MASK:
        poolp = new LLDrawPoolAlphaMask();
        break;
    case POOL_FULLBRIGHT_ALPHA_MASK:
        poolp = new LLDrawPoolFullbrightAlphaMask();
        break;
    case POOL_FULLBRIGHT:
        poolp = new LLDrawPoolFullbright();
        break;
    case POOL_GLOW:
        poolp = new LLDrawPoolGlow();
        break;
    case POOL_ALPHA_PRE_WATER:
        poolp = new DXAlphaDrawPool(LLDrawPool::POOL_ALPHA_PRE_WATER);
        break;
    case POOL_ALPHA_POST_WATER:
        poolp = new DXAlphaDrawPool(LLDrawPool::POOL_ALPHA_POST_WATER);
        break;
    case POOL_AVATAR:
    case POOL_CONTROL_AV:
        poolp = new LLDrawPoolAvatar(type);
        break;
    case POOL_TREE:
        poolp = new LLDrawPoolTree(tex0);
        break;
    case POOL_TERRAIN:
        poolp = new LLDrawPoolTerrain(tex0);
        break;
    // S24: POOL_SKY (LLDrawPoolSky) retired - it was a `// DEPRECATED` no-op stub on both
    // backends (real sun/moon rendering has always happened directly in DXDrawPoolWLSky), and
    // its only caller (LLVOSky::createDrawable()) no longer requests a pool instance for it -
    // see that function's comment. If anything new calls getPool(POOL_SKY) again, the default
    // case's LL_ERRS() below will say so loudly rather than silently returning a stub.
    case POOL_VOIDWATER:
    case POOL_WATER:
        poolp = new LLDrawPoolWater();
        break;
    case POOL_BUMP:
        poolp = new LLDrawPoolBump();
        break;
    case POOL_MATERIALS:
        poolp = new LLDrawPoolMaterials();
        break;
    case POOL_WL_SKY:
        poolp = new LLDrawPoolWLSky();
        break;
    case POOL_GLTF_PBR:
        poolp = new LLDrawPoolGLTFPBR();
        break;
    case POOL_GLTF_PBR_ALPHA_MASK:
        poolp = new LLDrawPoolGLTFPBR(LLDrawPool::POOL_GLTF_PBR_ALPHA_MASK);
        break;
    // S24: POOL_WATEREXCLUSION (LLDrawPoolWaterExclusion) retired - dxdrawpoolwaterexclusion.h/.cpp
    // deleted outright, its render() inlined into DXPipeline::doWaterExclusionMask(). Nothing
    // requests this pool type through createPool() anymore; if anything new ever does, the
    // default case's LL_ERRS() below will say so loudly, same as the POOL_SKY retirement above.
    default:
        LL_ERRS() << "Unknown draw pool type!" << LL_ENDL;
        return NULL;
    }

    llassert(poolp->mType == type);
    return poolp;
}

LLDrawPool::LLDrawPool(const U32 type)
{
    mType = type;
    sNumDrawPools++;
    mId = sNumDrawPools;
    mShaderLevel = 0;
    mSkipRender = false;
}

LLDrawPool::~LLDrawPool()
{

}

LLViewerTexture *LLDrawPool::getDebugTexture()
{
    return NULL;
}

//virtual
void LLDrawPool::beginRenderPass( S32 pass )
{
}

//virtual
S32  LLDrawPool::getNumPasses()
{
    return 1;
}

//virtual
void LLDrawPool::beginDeferredPass(S32 pass)
{

}

//virtual
void LLDrawPool::endDeferredPass(S32 pass)
{

}

//virtual
S32 LLDrawPool::getNumDeferredPasses()
{
    return 0;
}

//virtual
void LLDrawPool::renderDeferred(S32 pass)
{

}

//virtual
void LLDrawPool::beginPostDeferredPass(S32 pass)
{

}

//virtual
void LLDrawPool::endPostDeferredPass(S32 pass)
{

}

//virtual
S32 LLDrawPool::getNumPostDeferredPasses()
{
    return 0;
}

//virtual
void LLDrawPool::renderPostDeferred(S32 pass)
{

}

//virtual
void LLDrawPool::endRenderPass( S32 pass )
{
    //make sure channel 0 is active channel
    gDX.getTexUnit(0)->activate();
}

//virtual
void LLDrawPool::beginShadowPass(S32 pass)
{

}

//virtual
void LLDrawPool::endShadowPass(S32 pass)
{

}

//virtual
S32 LLDrawPool::getNumShadowPasses()
{
    return 0;
}

//virtual
void LLDrawPool::renderShadow(S32 pass)
{

}

//=============================
// Face Pool Implementation
//=============================
LLFacePool::LLFacePool(const U32 type)
: LLDrawPool(type)
{
    resetDrawOrders();
}

LLFacePool::~LLFacePool()
{
    destroy();
}

void LLFacePool::destroy()
{
    if (!mReferences.empty())
    {
        LL_WARNS() << mReferences.size() << " references left on deletion of draw pool!" << LL_ENDL;
    }
}

void LLFacePool::dirtyTextures(const std::set<LLViewerFetchedTexture*>& textures)
{
}

void LLFacePool::enqueue(LLFace* facep)
{
    mDrawFace.push_back(facep);
}

// virtual
bool LLFacePool::addFace(LLFace *facep)
{
    addFaceReference(facep);
    return true;
}

// virtual
bool LLFacePool::removeFace(LLFace *facep)
{
    removeFaceReference(facep);

    vector_replace_with_last(mDrawFace, facep);

    return true;
}

// Not absolutely sure if we should be resetting all of the chained pools as well - djs
void LLFacePool::resetDrawOrders()
{
    mDrawFace.resize(0);
}

LLViewerTexture *LLFacePool::getTexture()
{
    return NULL;
}

void LLFacePool::removeFaceReference(LLFace *facep)
{
    if (facep->getReferenceIndex() != -1)
    {
        if (facep->getReferenceIndex() != (S32)mReferences.size())
        {
            LLFace *back = mReferences.back();
            mReferences[facep->getReferenceIndex()] = back;
            back->setReferenceIndex(facep->getReferenceIndex());
        }
        mReferences.pop_back();
    }
    facep->setReferenceIndex(-1);
}

void LLFacePool::addFaceReference(LLFace *facep)
{
    if (-1 == facep->getReferenceIndex())
    {
        facep->setReferenceIndex(static_cast<S32>(mReferences.size()));
        mReferences.push_back(facep);
    }
}

void LLFacePool::pushFaceGeometry()
{
    for (LLFace* const& face : mDrawFace)
    {
        face->renderIndexed();
    }
}

bool LLFacePool::verify() const
{
    bool ok = true;

    for (std::vector<LLFace*>::const_iterator iter = mDrawFace.begin();
         iter != mDrawFace.end(); iter++)
    {
        const LLFace* facep = *iter;
        if (facep->getPool() != this)
        {
            LL_WARNS() << "Face in wrong pool!" << LL_ENDL;
            facep->printDebugInfo();
            ok = false;
        }
        else if (!facep->verify())
        {
            ok = false;
        }
    }

    return ok;
}

void LLFacePool::printDebugInfo() const
{
    LL_WARNS() << "Pool " << this << " Type: " << getType() << LL_ENDL;
}

bool LLFacePool::LLOverrideFaceColor::sOverrideFaceColor = false;

void LLFacePool::LLOverrideFaceColor::setColor(const LLColor4& color)
{
    gDX.diffuseColor4fv(color.mV);
}

void LLFacePool::LLOverrideFaceColor::setColor(const LLColor4U& color)
{
    // Routed through gDX.diffuseColor4ubv(), like this class's other two
    // setColor() overloads - handles DX_RENDER internally, no #ifdef needed.
    gDX.diffuseColor4ubv(color.mV);
}

void LLFacePool::LLOverrideFaceColor::setColor(F32 r, F32 g, F32 b, F32 a)
{
    gDX.diffuseColor4f(r,g,b,a);
}


//=============================
// Render Pass Implementation
//=============================
LLRenderPass::LLRenderPass(const U32 type)
: LLDrawPool(type)
{

}

LLRenderPass::~LLRenderPass()
{

}

void LLRenderPass::renderGroup(LLSpatialGroup* group, U32 type, bool texture)
{
    LLSpatialGroup::drawmap_elem_t& draw_info = group->mDrawMap[type];

    for (LLSpatialGroup::drawmap_elem_t::iterator k = draw_info.begin(); k != draw_info.end(); ++k)
    {
        LLDrawInfo *pparams = *k;
        if (pparams)
        {
            pushBatch(*pparams, texture);
        }
    }
}

void LLRenderPass::renderRiggedGroup(LLSpatialGroup* group, U32 type, bool texture)
{
    LLSpatialGroup::drawmap_elem_t& draw_info = group->mDrawMap[type];
    const LLVOAvatar* lastAvatar = nullptr;
    U64 lastMeshId = 0;
    bool skipLastSkin = false;

    for (LLSpatialGroup::drawmap_elem_t::iterator k = draw_info.begin(); k != draw_info.end(); ++k)
    {
        LLDrawInfo* pparams = *k;
        if (pparams)
        {
            if (uploadMatrixPalette(pparams->mAvatar, pparams->mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
            {
                pushBatch(*pparams, texture);
            }
        }
    }
}

void LLRenderPass::pushBatches(U32 type, bool texture, bool batch_textures)
{
    if (texture)
    {
        auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
        auto* end = DXPipeline::endRenderMap(gPipeline, type);
        for (LLCullResult::drawinfo_iterator i = begin; i != end; )
        {
            LLDrawInfo* pparams = *i;
            LLCullResult::increment_iterator(i, end);

            llassert(pparams); // figure out how null got here, it shouldn't be happening
            if (pparams)
            {
            pushBatch(*pparams, texture, batch_textures);
            }
        }
    }
    else
    {
        pushUntexturedBatches(type);
    }
}

void LLRenderPass::pushUntexturedBatches(U32 type)
{
    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo* pparams = *i;
        LLCullResult::increment_iterator(i, end);

        if (pparams)
        {
        pushUntexturedBatch(*pparams);
        }
    }
}

void LLRenderPass::pushRiggedBatches(U32 type, bool texture, bool batch_textures)
{

    if (texture)
    {
        const LLVOAvatar* lastAvatar = nullptr;
        U64 lastMeshId = 0;
        bool skipLastSkin = false;
        auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
        auto* end = DXPipeline::endRenderMap(gPipeline, type);
        for (LLCullResult::drawinfo_iterator i = begin; i != end; )
        {
            LLDrawInfo* pparams = *i;
            LLCullResult::increment_iterator(i, end);

            if (pparams && uploadMatrixPalette(pparams->mAvatar, pparams->mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
            {
                pushBatch(*pparams, texture, batch_textures);
            }
        }
    }
    else
    {
        pushUntexturedRiggedBatches(type);
    }
}

void LLRenderPass::pushUntexturedRiggedBatches(U32 type)
{
    const LLVOAvatar* lastAvatar = nullptr;
    U64 lastMeshId = 0;
    bool skipLastSkin = false;
    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo* pparams = *i;
        LLCullResult::increment_iterator(i, end);

        if (pparams && uploadMatrixPalette(pparams->mAvatar, pparams->mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
        {
            pushUntexturedBatch(*pparams);
        }
    }
}

void LLRenderPass::pushMaskBatches(U32 type, bool texture, bool batch_textures)
{
    // S24 : consecutive draws very often share the same alpha-mask cutoff
    // (it's per-material, and draw order groups by material/pool) - skip
    // the uniform write when it hasn't actually changed from the last
    // draw's. Shared with non-shadow callers of this function too; the
    // cache is loop-local so that's safe regardless of caller.
    bool have_last_cutoff = false;
    F32 last_cutoff = 0.f;
    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo* pparams = *i;
        LLCullResult::increment_iterator(i, end);
        if (pparams)
        {
        if (!have_last_cutoff || pparams->mAlphaMaskCutoff != last_cutoff)
        {
            DXShaderProgram::sCurBoundShaderPtr->setMinimumAlpha(pparams->mAlphaMaskCutoff);
            last_cutoff = pparams->mAlphaMaskCutoff;
            have_last_cutoff = true;
        }
        pushBatch(*pparams, texture, batch_textures);
        }
    }
}

void LLRenderPass::pushRiggedMaskBatches(U32 type, bool texture, bool batch_textures)
{
    const LLVOAvatar* lastAvatar = nullptr;
    U64 lastMeshId = 0;
    bool skipLastSkin = false;
    // S24 : see pushMaskBatches()'s identical comment.
    bool have_last_cutoff = false;
    F32 last_cutoff = 0.f;
    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo* pparams = *i;

        LLCullResult::increment_iterator(i, end);

        llassert(pparams);

        if (pparams)
        {
            if (!have_last_cutoff || pparams->mAlphaMaskCutoff != last_cutoff)
            {
                DXShaderProgram::sCurBoundShaderPtr->setMinimumAlpha(pparams->mAlphaMaskCutoff);
                last_cutoff = pparams->mAlphaMaskCutoff;
                have_last_cutoff = true;
            }

        if (uploadMatrixPalette(pparams->mAvatar, pparams->mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
        {
            pushBatch(*pparams, texture, batch_textures);
            }
        }
    }
}

void LLRenderPass::applyModelMatrix(const LLDrawInfo& params)
{
    applyModelMatrix(params.mModelMatrix);
}

void LLRenderPass::applyModelMatrix(const LLMatrix4* model_matrix)
{
    if (model_matrix != gDXLastMatrix)
    {
        gDXLastMatrix = model_matrix;
        gDX.matrixMode(DXRender::MM_MODELVIEW);
        gDX.loadMatrix(gDXModelView);
        if (model_matrix)
        {
            gDX.multMatrix((F32*) model_matrix->mMatrix);
        }
        gPipeline.mMatrixOpCount++;
    }
}

void LLRenderPass::pushBatch(LLDrawInfo& params, bool texture, bool batch_textures)
{
    llassert(texture);

    if (!params.mCount)
    {
        return;
    }

    applyModelMatrix(params);

    bool tex_setup = false;

    {
        if (batch_textures && params.mTextureList.size() > 1)
        {
            // Mirrors DXShaderLibrary.cpp's kIndexedTexRegisterBase and
            // dxdrawpoolalpha.cpp's indexedTexRegisterBase() - keep all
            // three in lockstep. HLSL Texture2D tex0..texN-1 are fixed to
            // real t-registers at shader-compile time and shift to base t5
            // (not t0) whenever the bound shader also attaches
            // deferredUtil.hlsl (t0-t3).
            DXShaderProgram* cur_shader = DXShaderProgram::sCurBoundShaderPtr;
            const S32 indexed_base = (cur_shader && (cur_shader->mFeatures.isDeferred || cur_shader->mFeatures.hasReflectionProbes)) ? 5 : 0;
            for (U32 i = 0; i < params.mTextureList.size(); ++i)
            {
                if (params.mTextureList[i].notNull())
                {
                    gDX.getTexUnit(indexed_base + i)->bindFast(params.mTextureList[i]);
                }
            }
        }
        else
        { //not batching textures or batch has only 1 texture -- might need a texture matrix
            if (params.mTexture.notNull())
            {
                // S24: a shader with HAS_DIFFUSE_LOOKUP compiled in (mIndexedTextureChannels>0,
                // effectively every shader routed through the generic pushBatch()) samples via
                // diffuseLookup()'s tex0, which shifts to t5 whenever the shader also attaches
                // deferredUtil.hlsl (isDeferred||hasReflectionProbes) - same indexed_base formula
                // as the batched branch just above, mirrored in DXShaderLibrary.cpp's
                // kIndexedTexRegisterBase and dxdrawpoolalpha.cpp's indexedTexRegisterBase().
                // Diffuse-only shaders (e.g. diffuseF.hlsl) have neither flag set, so this
                // resolves to 0 for them.
                DXShaderProgram* cur_shader = DXShaderProgram::sCurBoundShaderPtr;
                const S32 indexed_base = (cur_shader && (cur_shader->mFeatures.isDeferred || cur_shader->mFeatures.hasReflectionProbes)) ? 5 : 0;
                gDX.getTexUnit(indexed_base)->bindFast(params.mTexture);
                if (params.mTextureMatrix)
                {
                    tex_setup = true;
                    gDX.getTexUnit(indexed_base)->activate();
                    gDX.matrixMode(DXRender::MM_TEXTURE);
                    gDX.loadMatrix((F32*) params.mTextureMatrix->mMatrix);
                    gPipeline.mTextureMatrixOps++;
                }
            }
            else
            {
                gDX.getTexUnit(0)->unbindFast(DXTexUnit::TT_TEXTURE);
            }
        }
    }

    // KRLV_TOUCHPOINT: @camtextures/@setcam_textures - tags this batch's
    // stencil plane so DXPipeline::presentDeferredScreen()'s fog-blind pass
    // can skip already-lit attachment pixels instead of blanking them. Only
    // costs anything when the restriction is actually active
    // (sTagAttachmentStencilActive, set once per frame) - see
    // DXStateCache::tagAttachmentStencil()'s own comment and
    // krlv/README.md's Camera section.
    if (DXStateCache::sTagAttachmentStencilActive)
    {
        DXStateCache::tagAttachmentStencil(params.mAttachedToAvatar.notNull());
    }

    params.mVertexBuffer->setBuffer();
    params.mVertexBuffer->drawRange(DXRender::TRIANGLES, params.mStart, params.mEnd, params.mCount, params.mOffset);

    if (tex_setup)
    {
        gDX.matrixMode(DXRender::MM_TEXTURE0);
        gDX.loadIdentity();
        gDX.matrixMode(DXRender::MM_MODELVIEW);
    }
}

void LLRenderPass::pushUntexturedBatch(LLDrawInfo& params)
{

    if (!params.mCount)
    {
        return;
    }

    applyModelMatrix(params);

    params.mVertexBuffer->setBuffer();
    params.mVertexBuffer->drawRange(DXRender::TRIANGLES, params.mStart, params.mEnd, params.mCount, params.mOffset);
}

// static
bool LLRenderPass::uploadMatrixPalette(LLDrawInfo& params)
{
    // upload matrix palette to shader
    return uploadMatrixPalette(params.mAvatar, params.mSkinInfo);
}

//static
bool LLRenderPass::uploadMatrixPalette(LLVOAvatar* avatar, const LLMeshSkinInfo* skinInfo)
{

    // S24 : llassert is compiled out in Release; a missing skin info must not be dereferenced
    if (!avatar || !skinInfo)
    {
        return false;
    }
    const LLVOAvatar::MatrixPaletteCache& mpc = avatar->updateSkinInfoMatrixPalette(skinInfo);
    U32 count = static_cast<U32>(mpc.mMatrixPalette.size());

    if (count == 0)
    {
        //skin info not loaded yet, don't render
        return false;
    }

    DXShaderProgram::sCurBoundShaderPtr->uniformMatrix3x4fv(LLViewerShaderMgr::AVATAR_MATRIX,
        count,
        false,
        (F32*)&(mpc.mGLMp[0]));

    return true;
}

// Returns true if rendering should proceed
//static
bool LLRenderPass::uploadMatrixPalette(LLVOAvatar* avatar, const LLMeshSkinInfo* skinInfo, const LLVOAvatar*& lastAvatar, U64& lastMeshId, bool& skipLastSkin)
{

    llassert(skinInfo);
    llassert(DXShaderProgram::sCurBoundShaderPtr);

    if (!avatar || !skinInfo) // S24 : see the 2-arg overload
    {
        return false;
    }

    if (avatar == lastAvatar && skinInfo->mHash == lastMeshId)
    {
        return !skipLastSkin;
    }

    const LLVOAvatar::MatrixPaletteCache& mpc = avatar->updateSkinInfoMatrixPalette(skinInfo);
    U32 count = static_cast<U32>(mpc.mMatrixPalette.size());
    // skipLastSkin -> skin info not loaded yet, don't render
    skipLastSkin = !bool(count);
    lastAvatar = avatar;
    lastMeshId = skinInfo->mHash;

    if (!skipLastSkin)
    {
        DXShaderProgram::sCurBoundShaderPtr->uniformMatrix3x4fv(LLViewerShaderMgr::AVATAR_MATRIX,
            count,
            false,
            (F32*)&(mpc.mGLMp[0]));
    }

    return !skipLastSkin;
}

// Returns true if rendering should proceed
//static
bool LLRenderPass::uploadMatrixPalette(LLVOAvatar* avatar, const LLMeshSkinInfo* skinInfo, const LLVOAvatar*& lastAvatar, U64& lastMeshId, const DXShaderProgram*& lastAvatarShader, bool& skipLastSkin)
{

    llassert(skinInfo);
    llassert(DXShaderProgram::sCurBoundShaderPtr);

    if (!avatar || !skinInfo) // S24 : see the 2-arg overload
    {
        return false;
    }

    if (avatar == lastAvatar && skinInfo->mHash == lastMeshId && lastAvatarShader == DXShaderProgram::sCurBoundShaderPtr)
    {
        return !skipLastSkin;
    }

    const LLVOAvatar::MatrixPaletteCache& mpc = avatar->updateSkinInfoMatrixPalette(skinInfo);
    U32 count = static_cast<U32>(mpc.mMatrixPalette.size());
    // skipLastSkin -> skin info not loaded yet, don't render
    skipLastSkin = !bool(count);
    lastAvatar = avatar;
    lastMeshId = skinInfo->mHash;
    lastAvatarShader = DXShaderProgram::sCurBoundShaderPtr;

    if (!skipLastSkin)
    {
        DXShaderProgram::sCurBoundShaderPtr->uniformMatrix3x4fv(LLViewerShaderMgr::AVATAR_MATRIX,
            count,
            false,
            (F32*)&(mpc.mGLMp[0]));
    }

    return !skipLastSkin;
}

void setup_texture_matrix(LLDrawInfo& params)
{
    if (params.mTextureMatrix)
    { //special case implementation of texture animation here because of special handling of textures for PBR batches
        gDX.getTexUnit(0)->activate();
        gDX.matrixMode(DXRender::MM_TEXTURE);
        gDX.loadMatrix((F32*)params.mTextureMatrix->mMatrix);
        gPipeline.mTextureMatrixOps++;
    }
}

void teardown_texture_matrix(LLDrawInfo& params)
{
    if (params.mTextureMatrix)
    {
        gDX.matrixMode(DXRender::MM_TEXTURE0);
        gDX.loadIdentity();
        gDX.matrixMode(DXRender::MM_MODELVIEW);
    }
}

void LLRenderPass::pushGLTFBatches(U32 type, bool textured)
{
    if (textured)
    {
        pushGLTFBatches(type);
    }
    else
    {
        pushUntexturedGLTFBatches(type);
    }
}

void LLRenderPass::pushGLTFBatches(U32 type)
{
    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo& params = **i;
        LLCullResult::increment_iterator(i, end);

        pushGLTFBatch(params);
    }
}

void LLRenderPass::pushUntexturedGLTFBatches(U32 type)
{
    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo& params = **i;
        LLCullResult::increment_iterator(i, end);

        pushUntexturedGLTFBatch(params);
    }
}

// static
void LLRenderPass::pushGLTFBatch(LLDrawInfo& params)
{
    auto& mat = params.mGLTFMaterial;

    if (mat.notNull())
    {
        mat->bind(params.mTexture);
    }

    DXStateDisable cull_face(mat.notNull() && mat->mDoubleSided ? DX_CULL_FACE : 0);

    setup_texture_matrix(params);

    applyModelMatrix(params);

    // KRLV_TOUCHPOINT: @camtextures/@setcam_textures - same tag as the
    // generic pushBatch()/dxdrawpoolalpha.cpp call sites (see their own
    // comments). Without this, a worn PBR-materialed attachment/skin/
    // clothing layer was left at the stencil buffer's per-frame clear
    // value (0, "not an attachment") and so was WRONGLY blanked right
    // alongside world geometry instead of being exempted - the opposite
    // of what the spec and krlvCamDrawFogF.hlsl's own header comment
    // claimed. PBR terrain/water/world-placed PBR prims are never
    // attachments either way, so they correctly stay blanked with no
    // change needed here.
    if (DXStateCache::sTagAttachmentStencilActive)
    {
        DXStateCache::tagAttachmentStencil(params.mAttachedToAvatar.notNull());
    }

    params.mVertexBuffer->setBuffer();
    params.mVertexBuffer->drawRange(DXRender::TRIANGLES, params.mStart, params.mEnd, params.mCount, params.mOffset);

    teardown_texture_matrix(params);
}

// static
void LLRenderPass::pushUntexturedGLTFBatch(LLDrawInfo& params)
{
    auto& mat = params.mGLTFMaterial;

    DXStateDisable cull_face(mat->mDoubleSided ? DX_CULL_FACE : 0);

    applyModelMatrix(params);

    // KRLV_TOUCHPOINT: @camtextures/@setcam_textures - see pushGLTFBatch()'s
    // own comment just above (the glow/untextured pass needs the same tag).
    if (DXStateCache::sTagAttachmentStencilActive)
    {
        DXStateCache::tagAttachmentStencil(params.mAttachedToAvatar.notNull());
    }

    params.mVertexBuffer->setBuffer();
    params.mVertexBuffer->drawRange(DXRender::TRIANGLES, params.mStart, params.mEnd, params.mCount, params.mOffset);
}

void LLRenderPass::pushRiggedGLTFBatches(U32 type, bool textured)
{
    if (textured)
    {
        pushRiggedGLTFBatches(type);
    }
    else
    {
        pushUntexturedRiggedGLTFBatches(type);
    }
}

void LLRenderPass::pushRiggedGLTFBatches(U32 type)
{
    const LLVOAvatar* lastAvatar = nullptr;
    U64 lastMeshId = 0;
    bool skipLastSkin = false;

    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo& params = **i;
        LLCullResult::increment_iterator(i, end);

        pushRiggedGLTFBatch(params, lastAvatar, lastMeshId, skipLastSkin);
    }
}

void LLRenderPass::pushUntexturedRiggedGLTFBatches(U32 type)
{
    const LLVOAvatar* lastAvatar = nullptr;
    U64 lastMeshId = 0;
    bool skipLastSkin = false;

    auto* begin = DXPipeline::beginRenderMap(gPipeline, type);
    auto* end = DXPipeline::endRenderMap(gPipeline, type);
    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo& params = **i;
        LLCullResult::increment_iterator(i, end);

        pushUntexturedRiggedGLTFBatch(params, lastAvatar, lastMeshId, skipLastSkin);
    }
}


// static
void LLRenderPass::pushRiggedGLTFBatch(LLDrawInfo& params, const LLVOAvatar*& lastAvatar, U64& lastMeshId, bool& skipLastSkin)
{
    if (uploadMatrixPalette(params.mAvatar, params.mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
    {
        pushGLTFBatch(params);
    }
}

// static
void LLRenderPass::pushUntexturedRiggedGLTFBatch(LLDrawInfo& params, const LLVOAvatar*& lastAvatar, U64& lastMeshId, bool& skipLastSkin)
{
    if (uploadMatrixPalette(params.mAvatar, params.mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
    {
        pushUntexturedGLTFBatch(params);
    }
}


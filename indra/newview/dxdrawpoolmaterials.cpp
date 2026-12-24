/**
 * @file dxdrawpoolmaterials.cpp
 * @brief LLDrawPoolMaterials class implementation plus its DX11-native
 * renderDeferred() implementation.
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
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
 *
 * Portions of this file derive from lldrawpoolmaterials.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2013, Linden Research, Inc.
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

#include "dxdrawpoolmaterials.h"

#include "llviewershadermgr.h"
#include "dxpipeline.h"
#include "DXRender.h"
#include "llspatialpartition.h"
#include "DXShaderProgram.h"
#include "DXShaderLibrary.h"

LLDrawPoolMaterials::LLDrawPoolMaterials()
:  LLRenderPass(LLDrawPool::POOL_MATERIALS)
{
}

void LLDrawPoolMaterials::prerender()
{
    mShaderLevel = LLViewerShaderMgr::instance()->getShaderLevel(LLViewerShaderMgr::SHADER_OBJECT);
}

S32 LLDrawPoolMaterials::getNumDeferredPasses()
{
    // 12 render passes times 2 (one for each rigged and non rigged)
    return 12*2;
}

namespace
{
    // S24 : the draw-info map type of a materials pass (0-11 plain, 12-23 rigged), shared by the
    // empty-pass check in beginDeferredPass() and the draw loop
    U32 materialsPassType(S32 pass)
    {
        static constexpr U32 type_list[] =
        {
            LLRenderPass::PASS_MATERIAL,
            LLRenderPass::PASS_MATERIAL_ALPHA_MASK,
            LLRenderPass::PASS_MATERIAL_ALPHA_EMISSIVE,
            LLRenderPass::PASS_SPECMAP,
            LLRenderPass::PASS_SPECMAP_MASK,
            LLRenderPass::PASS_SPECMAP_EMISSIVE,
            LLRenderPass::PASS_NORMMAP,
            LLRenderPass::PASS_NORMMAP_MASK,
            LLRenderPass::PASS_NORMMAP_EMISSIVE,
            LLRenderPass::PASS_NORMSPEC,
            LLRenderPass::PASS_NORMSPEC_MASK,
            LLRenderPass::PASS_NORMSPEC_EMISSIVE,
        };

        const bool rigged = pass >= 12;
        if (rigged)
        {
            pass -= 12;
        }
        llassert(pass < (S32)(sizeof(type_list) / sizeof(U32)));
        // PASS_X_RIGGED is always PASS_X's next enum value
        return type_list[pass] + (rigged ? 1 : 0);
    }
}

void LLDrawPoolMaterials::beginDeferredPass(S32 pass)
{
    // S24 : most of the 24 passes are empty in a typical scene, and binding the full deferred
    // shader for them costs far more than checking the draw-info map
    const U32 map_type = materialsPassType(pass);
    mSkipPass = DXPipeline::beginRenderMap(gPipeline, map_type) == DXPipeline::endRenderMap(gPipeline, map_type);
    if (mSkipPass)
    {
        return;
    }

    bool rigged = false;
    if (pass >= 12)
    {
        rigged = true;
        pass -= 12;
    }
    U32 shader_idx[] =
    {
        0, //LLRenderPass::PASS_MATERIAL,
        //1, //LLRenderPass::PASS_MATERIAL_ALPHA,
        2, //LLRenderPass::PASS_MATERIAL_ALPHA_MASK,
        3, //LLRenderPass::PASS_MATERIAL_ALPHA_GLOW,
        4, //LLRenderPass::PASS_SPECMAP,
        //5, //LLRenderPass::PASS_SPECMAP_BLEND,
        6, //LLRenderPass::PASS_SPECMAP_MASK,
        7, //LLRenderPass::PASS_SPECMAP_GLOW,
        8, //LLRenderPass::PASS_NORMMAP,
        //9, //LLRenderPass::PASS_NORMMAP_BLEND,
        10, //LLRenderPass::PASS_NORMMAP_MASK,
        11, //LLRenderPass::PASS_NORMMAP_GLOW,
        12, //LLRenderPass::PASS_NORMSPEC,
        //13, //LLRenderPass::PASS_NORMSPEC_BLEND,
        14, //LLRenderPass::PASS_NORMSPEC_MASK,
        15, //LLRenderPass::PASS_NORMSPEC_GLOW,
    };

    U32 idx = shader_idx[pass];

    mShader = &(gDeferredMaterialProgram[idx]);

    if (rigged)
    {
        llassert(mShader->mRiggedVariant != nullptr);
        mShader = mShader->mRiggedVariant;
    }

    DXPipeline::bindDeferredShader(gPipeline, *mShader);
}

void LLDrawPoolMaterials::endDeferredPass(S32 pass)
{
    if (!mSkipPass)
    {
        mShader->unbind();
    }

    LLRenderPass::endRenderPass(pass);
}

void LLDrawPoolMaterials::renderDeferred(S32 pass)
{
    if (mSkipPass)
    {
        return;
    }
    DXDrawPoolMaterials::renderDeferred(*this, pass);
}

// static
void DXDrawPoolMaterials::renderDeferred(LLDrawPoolMaterials& pool, S32 pass)
{
    (void)pool; // unused - mShader is private to LLDrawPoolMaterials; the shader is reached via
                // DXShaderProgram::sCurBoundShaderPtr instead (already bound by beginDeferredPass()'s
                // DXPipeline::bindDeferredShader() call, which calls shader.bind() at its own top -
                // same "use whatever's currently bound" pattern already established for DXUIBatch/
                // LLSelectNode::renderOneSilhouette()).

    // beginDeferredPass() (lldrawpoolmaterials.cpp) unconditionally selects
    // mShader's rigged variant and binds it before this runs (pass>=12 on both
    // backends), so DXShaderProgram::sCurBoundShaderPtr is already the correct
    // rigged variant here - no extra shader lookup needed.
    const bool rigged = pass >= 12;
    const U32 type = materialsPassType(pass);

    LLCullResult::drawinfo_iterator begin = DXPipeline::beginRenderMap(gPipeline, type);
    LLCullResult::drawinfo_iterator end = DXPipeline::endRenderMap(gPipeline, type);

    // Mirrors LLDrawPoolMaterials::renderDeferred()'s GL body, except: (1) skips
    // GL's getUniformLocation()+raw glUniform*() calls - unguarded null function
    // pointers under DX_RENDER; the uniformNf(U32,...) overloads used here resolve
    // by name and no-op safely if the bound variant doesn't declare that uniform;
    // (2) DX_RENDER's uniformNf() doesn't cache last-set values, so the per-batch
    // change-tracking below exists only to avoid redundant driver calls, not for
    // correctness.
    DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;
    if (!shader)
    {
        LL_WARNS_ONCE("DXDrawPool") << "DXDrawPoolMaterials::renderDeferred() with no bound shader - dropping batch." << LL_ENDL;
        return;
    }

    S32 diffuseChannel = shader->enableTexture(DXShaderLibrary::DIFFUSE_MAP);
    S32 specChannel = shader->enableTexture(DXShaderLibrary::SPECULAR_MAP);
    S32 normChannel = shader->enableTexture(DXShaderLibrary::BUMP_MAP);

    DXTextureBase* lastDiffuse = nullptr;
    DXTextureBase* lastSpecMap = nullptr;
    DXTextureBase* lastNormalMap = nullptr;
    // Sentinels outside each field's real range - forces a real uniform set
    // on the very first draw item regardless of its actual value.
    F32 lastIntensity = -1.f;
    F32 lastFullbright = -1.f;
    F32 lastMinimumAlpha = -1.f;
    LLVector4 lastSpecular(-1.f, -1.f, -1.f, -1.f);

    const LLVOAvatar* lastAvatar = nullptr;
    U64 lastMeshId = 0;
    bool skipLastSkin = false;

    for (LLCullResult::drawinfo_iterator i = begin; i != end; )
    {
        LLDrawInfo& params = **i;
        LLCullResult::increment_iterator(i, end);

        if (params.mSpecColor != lastSpecular)
        {
            lastSpecular = params.mSpecColor;
            shader->uniform4fv(DXShaderLibrary::SPECULAR_COLOR, 1, lastSpecular.mV);
        }

        if (lastIntensity != params.mEnvIntensity)
        {
            lastIntensity = params.mEnvIntensity;
            shader->uniform1f(DXShaderLibrary::ENVIRONMENT_INTENSITY, lastIntensity);
        }

        if (lastMinimumAlpha != params.mAlphaMaskCutoff)
        {
            lastMinimumAlpha = params.mAlphaMaskCutoff;
            shader->uniform1f(DXShaderLibrary::MINIMUM_ALPHA, lastMinimumAlpha);
        }

        F32 fullbright = params.mFullbright ? 1.f : 0.f;
        if (lastFullbright != fullbright)
        {
            lastFullbright = fullbright;
            shader->uniform1f(DXShaderLibrary::EMISSIVE_BRIGHTNESS, lastFullbright);
        }

        if (normChannel > -1 && params.mNormalMap != lastNormalMap)
        {
            lastNormalMap = params.mNormalMap;
            llassert(lastNormalMap);
            gDX.getTexUnit(normChannel)->bindFast(lastNormalMap);
        }

        if (specChannel > -1 && params.mSpecularMap != lastSpecMap)
        {
            lastSpecMap = params.mSpecularMap;
            llassert(lastSpecMap);
            gDX.getTexUnit(specChannel)->bindFast(lastSpecMap);
        }

        if (params.mTexture != lastDiffuse)
        {
            lastDiffuse = params.mTexture;
            if (lastDiffuse)
            {
                gDX.getTexUnit(diffuseChannel)->bindFast(lastDiffuse);
            }
            else
            {
                gDX.getTexUnit(diffuseChannel)->unbindFast(DXTexUnit::TT_TEXTURE);
            }
        }

        if (rigged)
        {
            if (!LLRenderPass::uploadMatrixPalette(params.mAvatar, params.mSkinInfo, lastAvatar, lastMeshId, skipLastSkin))
            {
                continue;
            }
        }

        LLRenderPass::applyModelMatrix(params);

        bool tex_setup = false;
        if (params.mTextureMatrix)
        {
            gDX.getTexUnit(0)->activate();
            gDX.matrixMode(DXRender::MM_TEXTURE);
            gDX.loadMatrix((F32*)params.mTextureMatrix->mMatrix);
            gPipeline.mTextureMatrixOps++;
            tex_setup = true;
        }

        params.mVertexBuffer->setBuffer();
        params.mVertexBuffer->drawRange(DXRender::TRIANGLES, params.mStart, params.mEnd, params.mCount, params.mOffset);

        if (tex_setup)
        {
            gDX.getTexUnit(0)->activate();
            gDX.loadIdentity();
            gDX.matrixMode(DXRender::MM_MODELVIEW);
        }
    }
}

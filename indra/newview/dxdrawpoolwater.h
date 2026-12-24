/**
 * @file dxdrawpoolwater.h
 * @brief LLDrawPoolWater class definition plus its DX11-native post-deferred
 * water surface render path - lldrawpoolwater.h/.cpp retired entirely,
 * 2026-10-13.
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
 * Portions of this file derive from lldrawpoolwater.h of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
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

#pragma once

#include "dxdrawpool.h"

class LLFace;
class DXShaderProgram;

class LLDrawPoolWater final: public LLFacePool
{
    // DXDrawPoolWater duplicates renderPostDeferred()'s DX_RENDER path (same
    // pattern as DXDrawPoolBump/DXDrawPoolAlpha) and needs mWaterNormp for
    // the wave normal-map blend - stays protected, nothing else needs it public.
    friend class DXDrawPoolWater;
protected:
    LLPointer<LLViewerTexture> mWaterImagep[2];
    LLPointer<LLViewerTexture> mWaterNormp[2];

    LLPointer<LLViewerTexture> mOpaqueWaterImagep;

public:
    static bool sSkipScreenCopy;
    static bool sNeedsReflectionUpdate;
    static bool sNeedsDistortionUpdate;

    enum
    {
        VERTEX_DATA_MASK =  DXVertexBuffer::MAP_VERTEX |
                            DXVertexBuffer::MAP_NORMAL |
                            DXVertexBuffer::MAP_TEXCOORD0
    };

    virtual U32 getVertexDataMask() override { return VERTEX_DATA_MASK; }

    LLDrawPoolWater();
    /*virtual*/ ~LLDrawPoolWater();

    S32 getNumPostDeferredPasses() override;
    void beginPostDeferredPass(S32 pass) override;
    void renderPostDeferred(S32 pass) override;

    void prerender() override;

    LLViewerTexture *getDebugTexture() override;
    LLColor3 getDebugColor() const; // For AGP debug display

    void setTransparentTextures(const LLUUID& transparentTextureId, const LLUUID& nextTransparentTextureId);
    void setOpaqueTexture(const LLUUID& opaqueTextureId);
    void setNormalMaps(const LLUUID& normalMapId, const LLUUID& nextNormalMapId);

    void pushWaterPlanes(int pass);
};

// Mirrors the DXDrawPoolBump/DXDrawPoolAlpha pattern: a dedicated DX-native
// pool class rather than #ifdef blocks in LLDrawPoolWater.
//
// WATER_SCREENTEX/WATER_EXCLUSIONTEX go through the DXShaderProgram::bindTexture
// (S32, DXRenderTarget*, ...) overload - see DXShaderProgram.cpp.
//
// mWaterExclusionMask (filled by DXPipeline::doWaterExclusionMask(), the
// retired LLDrawPoolWaterExclusion's render() inlined there) must be
// rendered every frame before this pool's WATER_EXCLUSIONTEX bind reads it -
// see DXPipeline::renderGeomPostDeferred().
class DXDrawPoolWater
{
public:
    static void beginPostDeferredPass(LLDrawPoolWater& pool, S32 pass);
    static void renderPostDeferred(LLDrawPoolWater& pool, S32 pass);
};

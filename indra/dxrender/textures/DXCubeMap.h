/**
 * @file DXCubeMap.h
 * @brief Legacy sky and shiny environment cubemap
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
 *
 * Portions of this file derive from llcubemap.h of the Second Life Viewer and remain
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

#include "DXImage.h"
#include "DXCubeTexture.h"

#include <vector>

// S24: DX_RENDER-native replacement for LLCubeMap. Composes the DXCubeTexture
// resource wrapper; this class adds only orchestration (per-face upload,
// face ordering, bind/texture-matrix state).
//
// Lives apart from the raw resource wrappers (DXCubeTexture): this is a GL-vocabulary
// orchestration/business-logic class (per-face upload, face ordering, bind/
// texture-matrix state) that composes the real D3D11 resource wrapper
// (DXCubeTexture) underneath - same shape as DXTextureBase/DXVertexBuffer/
// DXRenderTarget, all confirmed root-level by the dxrender-consolidation
// design's placement rule (resources/ is for the raw resource type itself,
// not the facade over it). A prior version of this comment cited a
// `friend class DXTexUnit` requirement as the reason - that friendship was
// confirmed dead (DXTexUnit only ever used this class's already-public
// interface) and removed; it was never the real reason to stay at root.
//
// Scope: the legacy sky/"shiny" environment-map cubemap (LLVOSky::mCubeMap),
// consumed by dxdrawpoolbump.cpp/pipeline.cpp for the
// bump/fullbright-shiny materials fallback path. See
// DXCubeArrayTexture for the separate, much larger multi-probe
// reflection system.
class DXCubeMap : public LLRefCount
{
public:
    DXCubeMap();

    // Uploads 6 raw face images (order: -X,+X,-Y,+Y,-Z,+Z, matching this
    // class's historical LLCubeMap-era face-slot convention - see
    // initRawData()'s FLIP_X/FLIP_Y/TRANSPOSE tables, which are keyed to
    // that exact order and must not be reordered independently of it) into
    // both the per-face 2D textures and the assembled D3D11 cube resource.
    void init(const std::vector<LLPointer<LLImageRaw>>& rawimages);

    // Allocates an undefined cubemap at the given resolution for
    // render-to-cubemap use (no LLImageRaw upload).
    void initReflectionMap(U32 resolution, U32 components = 3);

    void generateMipMaps();

    void bind();
    void enable(S32 stage);
    void enableTexture(S32 stage);
    S32  getStage(void) { return mTextureStage; }

    void disable(void);
    void disableTexture(void);
    void setMatrix(S32 stage);
    void restoreMatrix();

    U32 getResolution() { return mImages[0].notNull() ? mImages[0]->getWidth(0) : 0; }

    void destroy();

    // Real cubemap SRV, assembled from the 6 individually-uploaded mImages[]
    // faces. Used by DXTexUnit::bind(DXCubeMap*). Returns nullptr if this
    // cubemap hasn't been assembled yet (e.g. init() never called, or a face
    // failed to upload).
    ID3D11ShaderResourceView* getDXSRV() const { return mDXCubeTexture.getSRV(); }

public:
    static bool sUseCubeMaps;

protected:
    ~DXCubeMap();

    // Face-slot order of mImages[]/mRawImages[] and of the rawimages passed to
    // init(). NOT the D3D11 slice order - init() remaps when assembling the cube.
    enum EFaceSlot
    {
        FACE_NEG_X = 0,
        FACE_POS_X,
        FACE_NEG_Y,
        FACE_POS_Y,
        FACE_NEG_Z,
        FACE_POS_Z,
        FACE_SLOT_COUNT
    };

    LLPointer<DXImage> mImages[6];
    LLPointer<LLImageRaw> mRawImages[6];
    S32 mTextureStage;
    S32 mMatrixStage;
    DXCubeTexture mDXCubeTexture;

private:
    void initFaceTextures();
    void initRawData(const std::vector<LLPointer<LLImageRaw>>& rawimages);
    void initFaceData();
};

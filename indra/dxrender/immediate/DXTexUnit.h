/**
 * @file DXTexUnit.h
 * @brief DXTexUnit, one texture and sampler slot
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

#pragma once

#include "stdtypes.h"
#include <cstdint>

class DXCubeMap;
class DXCubeTexture;
class DXImage;
class DXRenderTarget;
class DXTexture;
class DXTextureBase;

constexpr U32 LL_NUM_TEXTURE_LAYERS = 32;

// [S24] PSSetShaderResources inside a guard for a destroyed texture. False means the bind was
// skipped, so the caller must not cache it. Shared with DXRenderTarget.
bool safeBindSRV(struct ID3D11DeviceContext* context, U32 slot, struct ID3D11ShaderResourceView* srv);

// +-------------------------------------------------------------------------+
// | TEXTURE UNIT                                                            |
// +-------------------------------------------------------------------------+
class DXTexUnit
{
    friend class DXRender;
public:
typedef enum
    {
        TT_TEXTURE = 0,         // Standard 2D Texture
        TT_RECT_TEXTURE,        // Non power of 2 texture
        TT_CUBE_MAP,            // 6-sided cube map texture
        TT_CUBE_MAP_ARRAY,      // Array of cube maps
        TT_MULTISAMPLE_TEXTURE, // see GL_ARB_texture_multisample
        TT_TEXTURE_3D,          // standard 3D Texture
        TT_NONE,                // No texture type is currently enabled
    } eTextureType;

    typedef enum
    {
        TAM_WRAP = 0,           // Standard 2D Texture
        TAM_MIRROR,             // Non power of 2 texture
        TAM_CLAMP               // No texture type is currently enabled
    } eTextureAddressMode;

    typedef enum
    {   // Note: If mipmapping or anisotropic are not enabled or supported it should fall back gracefully
        TFO_POINT = 0,          // Equal to: min=point, mag=point, mip=none.
        TFO_BILINEAR,           // Equal to: min=linear, mag=linear, mip=point.
        TFO_TRILINEAR,          // Equal to: min=linear, mag=linear, mip=linear.
        TFO_ANISOTROPIC         // Equal to: min=anisotropic, max=anisotropic, mip=linear.
    } eTextureFilterOptions;

    typedef enum
    {
        TB_REPLACE = 0,
        TB_ADD,
        TB_MULT,
        TB_MULT_X2,
        TB_ALPHA_BLEND,
        TB_COMBINE          // Doesn't need to be set directly, setTexture___Blend() set TB_COMBINE automatically
    } eTextureBlendType;

    typedef enum
    {
        TCS_LINEAR = 0,
        TCS_SRGB
    } eTextureColorSpace;

    // [S24] for_rendering, forceBind and usename are accepted and ignored.
    DXTexUnit(S32 index = -1);

    S32 getIndex(void) const { return mIndex; }

    void activate(void);

    void enable(eTextureType type);

    void disable(void);

    bool bind(DXImage* texture, bool for_rendering = false, bool forceBind = false, S32 usename = 0);
    bool bind(DXTextureBase* texture, bool for_rendering = false, bool forceBind = false);

    void bindFast(DXTextureBase* texture);

    bool bind(DXCubeMap* cubeMap);

    bool bindCubeArraySRV(void* srv);

    bool bind(DXCubeTexture* cubeTexture);

    // [S24] useComparisonSampler is for shadow maps; bindStencil (KRLV @camtextures) beats bindDepth.
    bool bind(DXRenderTarget * renderTarget, bool bindDepth = false, bool useComparisonSampler = false, bool bindStencil = false);

    bool bindManual(eTextureType type, U32 texture, bool hasMips = false);

    bool bind(DXTexture& tex, eTextureAddressMode address_mode, eTextureFilterOptions filter_option);

    // [S24] unbind() binds white and the default sampler; unbindFast() is an alias.
    void unbind(eTextureType type);

    void unbindFast(eTextureType type);

    void setTextureAddressMode(eTextureAddressMode mode);

    void setTextureFilteringOption(DXTexUnit::eTextureFilterOptions option);

    U32 getCurrTexture(void) { return mCurrTexture; }

    eTextureType getCurrType(void) { return mCurrTexType; }

    // [S24] Call after binding a view or sampler outside this class.
    void syncDXBindState(void* srv, void* sampler);

protected:
    friend class DXRender;

    S32                 mIndex;
    U32                 mCurrTexture;
    eTextureType        mCurrTexType;
    // [S24] Cache of what is bound. The generation stamp forces a rebind after any render
    // target change, because D3D11 unbinds a view whose resource becomes a target.
    void* mCurrDXSRV = nullptr;

    uint64_t mDXSRVGeneration = 0;

    void* mCurrDXSampler = nullptr;

    // [S24] Image bound, captured into recorded display lists.
    DXImage* mCurrBoundImageDX = nullptr;
};

/**
* @file DXTexUnit.cpp
* @brief texture unit implementation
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

#include "linden_common.h"

#include "DXRender.h"
#include "DXImage.h"
#include "DXRenderTarget.h"
#include "DXTextureBase.h"
#include "DXTexture.h"
#include "DXCubeMap.h"
#include "DXCubeTexture.h"
#include "DXSampler.h"
#include "DXStateCache.h"
#include "DXDevice.h"
#include "DXUIBatch.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// DXTexUnit: texture and sampler binding for one pixel shader slot.
// Tags: [LL] Linden behaviour, [S24] changed or added here.

// +-------------------------------------------------------------------------+
// | TEXTURE UNIT - state                                                    |
// +-------------------------------------------------------------------------+

// [LL] One pixel shader texture slot; -1 is the dummy unit.
DXTexUnit::DXTexUnit(S32 index)
	: mCurrTexType(TT_NONE),
	mCurrTexture(0),
mIndex(index)
{
	llassert_always(index < (S32)LL_NUM_TEXTURE_LAYERS);
}

// [S24] Nothing to do: every bind names its own slot.
void DXTexUnit::activate(void)
{
}

// +-------------------------------------------------------------------------+
// | WHITE FALLBACK AND GUARDED BIND                                         |
// +-------------------------------------------------------------------------+

namespace
{
    // [S24] 1x1 white, so untextured draws through a sampling shader are unaffected.
    ID3D11ShaderResourceView* getWhiteTextureSRV()
    {
        static DXTexture sWhiteDXTexture;
        static bool sInitialized = false;
        if (!sInitialized)
        {
            const uint8_t white_rgba[4] = { 255, 255, 255, 255 };
            sInitialized = sWhiteDXTexture.create(white_rgba, 1, 1, 4);
        }
        return sWhiteDXTexture.getSRV();
    }
}

// [S24] Separate so safeBindSRV() holds no objects that need unwinding (C2712).
static void logDanglingSRV(U32 slot)
{
    LL_WARNS_ONCE("DXRender") << "Caught access violation binding a shader resource view to slot "
        << slot << " - its texture was likely destroyed while still referenced. Skipped this bind." << LL_ENDL;
}

// [S24] Binds one SRV, catching the access violation a destroyed texture causes.
bool safeBindSRV(ID3D11DeviceContext* context, U32 slot, ID3D11ShaderResourceView* srv)
{
    bool caught = false;
    __try
    {
        context->PSSetShaderResources(slot, 1, &srv);
    }
    __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        caught = true;
    }
    if (caught)
    {
        logDanglingSRV(slot);
    }
    return !caught;
}

// +-------------------------------------------------------------------------+
// | TEXTURE UNIT - bind                                                     |
// +-------------------------------------------------------------------------+

// [S24] Texture type is not tracked under D3D11.
void DXTexUnit::enable(eTextureType type)
{
}

// [S24] Binds white.
void DXTexUnit::disable(void)
{
	unbind(DXTexUnit::TT_TEXTURE);
}

// [S24] Binds an image and its sampler; white if there is no texture yet.
void DXTexUnit::bindFast(DXTextureBase* texture)
{
	// [S24] The dummy unit (-1) has no slot to bind.
	if (mIndex < 0) return;

	DXImage* image = texture ? texture->getGLTexture() : nullptr;
	// [S24] A downscale frees the old view and its address can be reused, so compare the image too.
	bool bound_image_changed = (mCurrBoundImageDX != image);

	ID3D11ShaderResourceView* srv = image ? image->mDXTexture.getSRV() : nullptr;
	if (!srv)
	{
		srv = getWhiteTextureSRV();
	}
	bool srv_changed = bound_image_changed || mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		// [S24] Flush both queues before the cache moves, or queued vertices take the new texture.
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = image
		? DXSampler::getOrCreate((int)image->getAddressMode(), (int)image->getFilteringOption())
		: DXSampler::getOrCreate((int)DXTexUnit::TAM_WRAP, (int)DXTexUnit::TFO_BILINEAR);

	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	// [S24] Commit only on success, so a caught bind is retried.
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
		mCurrBoundImageDX = image;
		// [LL] Record the use: texture expiry and discard decisions read the last bind time.
		if (srv_changed && image && image->updateBindStats())
		{
			texture->setActive();
			texture->updateBindStatsForTester();
		}
	}
	// [S24] D3D11 has 16 sampler slots but 128 view slots.
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler)
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
}

// [LL] Checked form of bindFast().
// [S24] Binds a DXTexture owned by the caller.
bool DXTexUnit::bind(DXTextureBase* texture, bool for_rendering, bool forceBind)
{
	if (mIndex < 0 || !texture) return false;
	bindFast(texture);
	return true;
}

// [LL] Binds an image directly.
bool DXTexUnit::bind(DXImage* texture, bool for_rendering, bool forceBind, S32 usename)
{
	if (mIndex < 0 || !texture) return false;
	bool bound_image_changed = (mCurrBoundImageDX != texture);
	ID3D11ShaderResourceView* srv = texture->mDXTexture.getSRV();
	if (!srv)
	{
		srv = getWhiteTextureSRV();
	}
	bool srv_changed = bound_image_changed || mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = DXSampler::getOrCreate(
		(int)texture->getAddressMode(), (int)texture->getFilteringOption());
	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
		mCurrBoundImageDX = texture;
		if (srv_changed) texture->updateBindStats(); // [LL] record the use
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler) // S24: sampler slots cap at 16, SRV slots don't - see bindFast()
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
	return bind_ok;
}

// [S24] Cube map, clamped and trilinear; white until it is built.
bool DXTexUnit::bind(DXCubeMap* cubeMap)
{
	if (mIndex < 0 || !cubeMap || !DXCubeMap::sUseCubeMaps) return false;

	ID3D11ShaderResourceView* srv = cubeMap->getDXSRV();
	if (!srv)
	{
		srv = getWhiteTextureSRV();
	}
	bool srv_changed = mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = DXSampler::getOrCreate(2, 2);
	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler) // S24: sampler slots cap at 16, SRV slots don't - see bindFast()
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
	return bind_ok;
}

// [S24] Plain cube texture; the caller fills it first, so no white fallback.
bool DXTexUnit::bind(DXCubeTexture* cubeTexture)
{
	if (mIndex < 0 || !cubeTexture) return false;

	ID3D11ShaderResourceView* srv = cubeTexture->getSRV();
	if (!srv) return false;

	bool srv_changed = mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = DXSampler::getOrCreate(2, 2);
	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler)
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
	return bind_ok;
}

// [S24] Cube array view, anisotropic to stop striping in reflections near the horizon.
bool DXTexUnit::bindCubeArraySRV(void* srv_ptr)
{
	if (mIndex < 0) return false;

	ID3D11ShaderResourceView* srv = static_cast<ID3D11ShaderResourceView*>(srv_ptr);

	if (!srv)
	{
		srv = getWhiteTextureSRV();
	}
	bool srv_changed = mCurrDXSRV != (void*)srv;
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = DXSampler::getOrCreate(2, 3);
	// [S24] Always written: other paths change this slot without updating the cache.
	const bool bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	if (bind_ok)
	{
		mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler) // S24: sampler slots cap at 16, SRV slots don't - see bindFast()
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
	return bind_ok;
}

// [S24] Render target colour, depth or stencil; shadow maps take a comparison sampler.
bool DXTexUnit::bind(DXRenderTarget* renderTarget, bool bindDepth, bool useComparisonSampler, bool bindStencil)
{
	if (mIndex < 0 || !renderTarget) return false;

	ID3D11ShaderResourceView* srv = bindStencil ? renderTarget->getStencilSRV()
		: (bindDepth ? renderTarget->getDepthSRV() : renderTarget->getColorSRV(0));
	if (!srv)
	{
		return false;
	}
	bool srv_changed = mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = useComparisonSampler
		? DXSampler::getOrCreateComparison(D3D11_COMPARISON_GREATER_EQUAL)
		: DXSampler::getOrCreate(2, 1);
	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler) // S24: sampler slots cap at 16, SRV slots don't - see bindFast()
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
	return bind_ok;
}

// [S24] A raw texture name has no D3D11 object, so this binds nothing.
bool DXTexUnit::bindManual(eTextureType type, U32 texture, bool hasMips)
{
	if (mIndex < 0) return false;

	return false;
}

bool DXTexUnit::bind(DXTexture& tex, eTextureAddressMode address_mode, eTextureFilterOptions filter_option)
{
	if (mIndex < 0) return false;

	ID3D11ShaderResourceView* srv = tex.getSRV();
	if (!srv)
	{
		srv = getWhiteTextureSRV();
	}

	bool srv_changed = mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}

	ID3D11SamplerState* sampler = DXSampler::getOrCreate((int)address_mode, (int)filter_option);
	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler) // S24: sampler slots cap at 16, SRV slots don't - see bindFast()
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
	return bind_ok;
}

// [S24] Binds white, not null: a null view samples as zero and blanks untextured UI.
void DXTexUnit::unbind(eTextureType type)
{
	// [S24] Only 2D textures are unbound.
	if (mIndex < 0 || type != DXTexUnit::TT_TEXTURE)
	{
		return;
	}
	ID3D11ShaderResourceView* srv = getWhiteTextureSRV();
	bool srv_changed = mCurrDXSRV != (void*)srv;
	bool generation_stale = mDXSRVGeneration != DXStateCache::getRTVGeneration();
	if (srv_changed)
	{
		gDX.flush();
		gDXUIBatch.flushPending();
	}
	ID3D11SamplerState* sampler = DXSampler::getOrCreate(0, 0); // WRAP, POINT - matches a solid white texel regardless
	bool bind_ok = true;
	if (srv_changed || generation_stale)
	{
		bind_ok = safeBindSRV(gDXDevice.getContext(), mIndex, srv);
	}
	if (bind_ok)
	{
		if (srv_changed) mCurrDXSRV = (void*)srv;
		mDXSRVGeneration = DXStateCache::getRTVGeneration();
		mCurrBoundImageDX = nullptr;
	}
	if (mIndex < 16 && mCurrDXSampler != (void*)sampler) // S24: sampler slots cap at 16, SRV slots don't - see bindFast()
	{
		gDXDevice.getContext()->PSSetSamplers(mIndex, 1, &sampler);
	}
	mCurrDXSampler = (void*)sampler;
}

// [LL] Alias of unbind().
void DXTexUnit::unbindFast(eTextureType type)
{
	unbind(type);
}

// [S24] Records a bind made outside this class so later binds are not skipped.
void DXTexUnit::syncDXBindState(void* srv, void* sampler)
{
	mCurrDXSRV = srv;
	mCurrDXSampler = sampler;
	mDXSRVGeneration = DXStateCache::getRTVGeneration();
}

// [S24] No-op: the sampler is chosen at bind time from the image.
void DXTexUnit::setTextureAddressMode(eTextureAddressMode mode)
{
	return;
}

// [S24] No-op, as above.
void DXTexUnit::setTextureFilteringOption(DXTexUnit::eTextureFilterOptions option)
{
	return;
}

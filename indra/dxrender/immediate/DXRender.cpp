/**
* @file DXRender.cpp
* @brief gDX lifetime and render state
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
#include "DXVertexBuffer.h"
#include "DXState.h"
#include "DXStateCache.h"
#include "DXDevice.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// gDX, the immediate mode renderer over D3D11.
//   DXRender.cpp          - lifetime, blend and raster state
//   DXRenderMatrix.cpp    - matrix stacks, UI transform, shader constants
//   DXRenderImmediate.cpp - begin/vertex/flush, buffer cache, display lists
//   DXTexUnit.cpp         - texture units
//   DXLightState.cpp      - lights

// +-------------------------------------------------------------------------+
// | GLOBALS AND TABLES                                                      |
// +-------------------------------------------------------------------------+

// [S24] One immediate-mode renderer per thread.
thread_local DXRender gDX;

U32 DXRender::sUICalls = 0;
U32 DXRender::sUIVerts = 0;
bool DXRender::sNsightDebugSupport = false;
LLVector2 DXRender::sUIGLScaleFactor = LLVector2(1.f, 1.f);
bool DXRender::sClassicMode = false;

const U32 immediate_mask = DXVertexBuffer::MAP_VERTEX | DXVertexBuffer::MAP_COLOR | DXVertexBuffer::MAP_TEXCOORD0;

// [S24] Indexed by DXRender::eBlendFactor.
static const D3D11_BLEND sDXBlendFactor[] =
{
	D3D11_BLEND_ONE,
	D3D11_BLEND_ZERO,
	D3D11_BLEND_DEST_COLOR,
	D3D11_BLEND_SRC_COLOR,
	D3D11_BLEND_INV_DEST_COLOR,
	D3D11_BLEND_INV_SRC_COLOR,
	D3D11_BLEND_DEST_ALPHA,
	D3D11_BLEND_SRC_ALPHA,
	D3D11_BLEND_INV_DEST_ALPHA,
	D3D11_BLEND_INV_SRC_ALPHA,

	D3D11_BLEND_ZERO // 'BF_UNDEF'
};

// +-------------------------------------------------------------------------+
// | RENDERER LIFETIME                                                       |
// +-------------------------------------------------------------------------+

// [LL] Numbers the units and lights and clears the matrix stacks.
DXRender::DXRender()
	: mCount(0),
	mMode(DXRender::TRIANGLES),
	mCurrTextureUnitIndex(0),
	mLightHash(0),
	mMatrixMode(DXRender::MM_MODELVIEW),
	mCurrBlendColorSFactor(BF_UNDEF),
	mCurrBlendAlphaSFactor(BF_UNDEF),
	mCurrBlendColorDFactor(BF_UNDEF),
	mCurrBlendAlphaDFactor(BF_UNDEF)
{
	for (U32 i = 0; i < LL_NUM_TEXTURE_LAYERS; ++i)
		mTexUnits[i].mIndex = i;

	for (U32 i = 0; i < LL_NUM_LIGHT_UNITS; ++i)
		mLightState[i].mIndex = i;

	std::fill(std::begin(mCurrColorMask), std::end(mCurrColorMask), true);

	static const glm::mat4 IDENTITY = glm::identity<glm::mat4>();
	for (U32 mode = 0; mode < NUM_MATRIX_MODES; ++mode)
	{
		std::fill(std::begin(mMatrix[mode]), std::end(mMatrix[mode]), IDENTITY);
		mMatIdx[mode] = 0;
		mMatHash[mode] = 0;
		mMatOverflow[mode] = 0;
	}
}

// [LL] Releases the immediate vertex buffer.
DXRender::~DXRender()
{
	shutdown();
}

// [LL] Default blend and ambient; the buffer only on the render thread.
bool DXRender::init(bool needs_vertex_buffer)
{
	gDX.setSceneBlendType(DXRender::BT_ALPHA);
	gDX.setAmbientLightColor(LLColor4::black);

	if (needs_vertex_buffer)
	{
		initVertexBuffer();
	}
	return true;
}

// [LL] 4096 entry immediate buffer.
void DXRender::initVertexBuffer()
{
	llassert_always(mBuffer.isNull());
	mBuffer = new DXVertexBuffer(immediate_mask);
	mBuffer->allocateBuffer(4096, 0);
	mBuffer->getVertexStrider(mVerticesp);
	mBuffer->getTexCoord0Strider(mTexcoordsp);
	mBuffer->getColorStrider(mColorsp);
}

// [LL] Drops the buffer.
void DXRender::resetVertexBuffer()
{
	mBuffer = nullptr;
}

// [LL] Teardown.
void DXRender::shutdown()
{
	resetVertexBuffer();
}

// +-------------------------------------------------------------------------+
// | BLEND, RASTER AND LIGHT ACCESS                                          |
// +-------------------------------------------------------------------------+

// [LL] Colour and alpha write mask.
void DXRender::setColorWriteMask(bool writeColor, bool writeAlpha)
{
	setColorWriteMask(writeColor, writeColor, writeColor, writeAlpha);
}

// [LL] Per channel write mask.
void DXRender::setColorWriteMask(bool writeColorR, bool writeColorG, bool writeColorB, bool writeAlpha)
{
	flush();

	if (mCurrColorMask[0] != writeColorR ||
		mCurrColorMask[1] != writeColorG ||
		mCurrColorMask[2] != writeColorB ||
		mCurrColorMask[3] != writeAlpha)
	{
		mCurrColorMask[0] = writeColorR;
		mCurrColorMask[1] = writeColorG;
		mCurrColorMask[2] = writeColorB;
		mCurrColorMask[3] = writeAlpha;

		applyDXBlendState();
	}
}

// [LL] Named blend presets.
void DXRender::setSceneBlendType(eBlendType type)
{
	switch (type)
	{
	case BT_ALPHA:
		blendFunc(BF_SOURCE_ALPHA, BF_ONE_MINUS_SOURCE_ALPHA);
		break;
	case BT_ADD:
		blendFunc(BF_ONE, BF_ONE);
		break;
	case BT_ADD_WITH_ALPHA:
		blendFunc(BF_SOURCE_ALPHA, BF_ONE);
		break;
	case BT_MULT:
		blendFunc(BF_DEST_COLOR, BF_ZERO);
		break;
	case BT_MULT_ALPHA:
		blendFunc(BF_DEST_ALPHA, BF_ZERO);
		break;
	case BT_MULT_X2:
		blendFunc(BF_DEST_COLOR, BF_SOURCE_COLOR);
		break;
	case BT_REPLACE:
		blendFunc(BF_ONE, BF_ZERO);
		break;
	default:
		LL_ERRS() << "Unknown Scene Blend Type: " << type << LL_ENDL;
		break;
	}
}

// [LL] One factor pair for colour and alpha.
void DXRender::blendFunc(eBlendFactor sfactor, eBlendFactor dfactor)
{
	llassert(sfactor < BF_UNDEF);
	llassert(dfactor < BF_UNDEF);
	blendFunc(sfactor, dfactor, sfactor, dfactor);
}

// [LL] Separate colour and alpha factors.
void DXRender::blendFunc(eBlendFactor color_sfactor, eBlendFactor color_dfactor,
	eBlendFactor alpha_sfactor, eBlendFactor alpha_dfactor)
{
	llassert(color_sfactor < BF_UNDEF);
	llassert(color_dfactor < BF_UNDEF);
	llassert(alpha_sfactor < BF_UNDEF);
	llassert(alpha_dfactor < BF_UNDEF);

	if (mCurrBlendColorSFactor != color_sfactor || mCurrBlendColorDFactor != color_dfactor ||
		mCurrBlendAlphaSFactor != alpha_sfactor || mCurrBlendAlphaDFactor != alpha_dfactor)
	{
		mCurrBlendColorSFactor = color_sfactor;
		mCurrBlendAlphaSFactor = alpha_sfactor;
		mCurrBlendColorDFactor = color_dfactor;
		mCurrBlendAlphaDFactor = alpha_dfactor;
		flush();

		applyDXBlendState();
	}
}

// [S24] D3D11 wants enable, factors and write mask as one state object.
void DXRender::applyDXBlendState()
{
	uint8_t write_mask = 0;
	if (mCurrColorMask[0]) write_mask |= D3D11_COLOR_WRITE_ENABLE_RED;
	if (mCurrColorMask[1]) write_mask |= D3D11_COLOR_WRITE_ENABLE_GREEN;
	if (mCurrColorMask[2]) write_mask |= D3D11_COLOR_WRITE_ENABLE_BLUE;
	if (mCurrColorMask[3]) write_mask |= D3D11_COLOR_WRITE_ENABLE_ALPHA;

	bool enabled = DXState::isEnabled(DX_BLEND);
	D3D11_BLEND src = sDXBlendFactor[mCurrBlendColorSFactor];
	D3D11_BLEND dst = sDXBlendFactor[mCurrBlendColorDFactor];
	D3D11_BLEND alpha_src = sDXBlendFactor[mCurrBlendAlphaSFactor];
	D3D11_BLEND alpha_dst = sDXBlendFactor[mCurrBlendAlphaDFactor];

	ID3D11BlendState* bs = DXStateCache::getBlendState(enabled, src, dst, alpha_src, alpha_dst, write_mask);
	gDXDevice.getContext()->OMSetBlendState(bs, nullptr, 0xFFFFFFFF);
}

// [S24] Cull, scissor, depth clamp, offset and wireframe as one state object.
void DXRender::applyDXRasterizerState()
{
	bool offset_enabled = DXState::isEnabled(DX_POLYGON_OFFSET_FILL) || DXState::isEnabled(DX_POLYGON_OFFSET_LINE);
	ID3D11RasterizerState* rs = DXStateCache::getRasterizerState(
		DXState::isEnabled(DX_CULL_FACE),
		DXState::isEnabled(DX_SCISSOR_TEST),
		DXState::isEnabled(DX_DEPTH_CLAMP),
		offset_enabled ? mCurrPolygonOffsetFactor : 0.f,
		offset_enabled ? mCurrPolygonOffsetUnits : 0.f,
		DXStateCache::sWireframeScopeActive,
		DXState::getCullFace() == DX_CULL_FRONT);
	gDXDevice.getContext()->RSSetState(rs);
}

// [S24] Cull direction.
void DXRender::cullFace(DXenum face)
{
	DXState::setCullFace(face);
	applyDXRasterizerState();
}

// [S24] Depth bias.
void DXRender::setPolygonOffset(F32 factor, F32 units)
{
	mCurrPolygonOffsetFactor = factor;
	mCurrPolygonOffsetUnits = units;
	applyDXRasterizerState();
}

// [LL] Out of range (including -1) returns the dummy unit.
DXTexUnit* DXRender::getTexUnit(U32 index)
{
	if (index < mTexUnits.size())
	{
		return &mTexUnits[index];
	}
	else
	{
return &mDummyTexUnit;
	}
}

// [LL] Light slot.
DXLightState* DXRender::getLight(U32 index)
{
	if (index < mLightState.size())
	{
		return &mLightState[index];
	}

	return NULL;
}

// [LL] Scene ambient.
void DXRender::setAmbientLightColor(const LLColor4& color)
{
	if (color != mAmbientLightColor)
	{
		++mLightHash;
		mAmbientLightColor = color;
	}
}

/**
 * @file DXShaderProgram.cpp
 * @brief DXShaderProgram implementation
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
 * Portions of this file derive from llglslshader.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2005&license=viewerlgpl$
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

#include "DXShaderProgram.h"

#include "DXShaderLibrary.h"
#include "llfile.h"
#include "DXRender.h"
#include "DXVertexBuffer.h"
#include "DXStateCache.h"
#include "DXRenderTarget.h"
#include "llwindow.h"
#include "DXUIBatch.h"

#include "llsdserialize.h"

using std::vector;
using std::pair;
using std::make_pair;
using std::string;

// +--------------------------------------------------------------------------+
// | DXShaderProgram - one shader program: build, bind, textures, uniforms    |
// |                                                                          |
// | Origin tags:  [LL]  Linden logic or structure retained                   |
// |               [S24] S24-written, incl. DX versions of Linden functions   |
// | Sections:     STATE | LIFETIME | BUILD | BINDING | TEXTURES |            |
// |               UNIFORMS BY INDEX | UNIFORMS BY NAME                       |
// |               Source assembly: DXShaderSource.cpp.                       |
// |               Profiling: DXShaderProfile.cpp.                            |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE - statics and globals                                              |
// +--------------------------------------------------------------------------+

// [LL] the program made current by bind(); null after unbind()
DXShaderProgram* DXShaderProgram::sCurBoundShaderPtr = NULL;

// [LL] texture channels for indexed batching, the set of built programs, engine-wide defines
S32 DXShaderProgram::sIndexedTextureChannels = 0;
std::set<DXShaderProgram*> DXShaderProgram::sInstances;
DXShaderProgram::defines_map_t DXShaderProgram::sGlobalDefines;

// [LL] programs llui and llappearance need, defined here so those libraries link
DXShaderProgram    gUIProgram;
DXShaderProgram    gUIHueShiftProgram;
DXShaderProgram    gSolidColorProgram;
DXShaderProgram    gKVShapeProgram;    // [S24] drawn controls
DXShaderProgram    gKVFrameProgram;    // [S24] window frames

// [LL] define name and value for each eShaderConsts entry, in enum order
const std::string gShaderConstsKey[DXShaderProgram::NUM_SHADER_CONSTS] =
{
	  "LL_SHADER_CONST_CLOUD_MOON_DEPTH"
	, "LL_SHADER_CONST_STAR_DEPTH"
};

const std::string gShaderConstsVal[DXShaderProgram::NUM_SHADER_CONSTS] =
{
	  "0.99998"
	, "0.99999"
};

// +--------------------------------------------------------------------------+
// | LIFETIME - construction and release                                      |
// +--------------------------------------------------------------------------+

// [LL] empty program
DXShaderProgram::DXShaderProgram()
	: mAttributeMask(0),
	mShaderLevel(0),
	mShaderGroup(SG_DEFAULT),
	mFeatures(),
	mUniformsDirty(false)
{
	// [S24] Same rule for the light hash.
	mLightHash = UINT32_MAX;

	// UINT32_MAX never matches a real hash, so the first syncMatrices() always uploads.
	for (U32 i = 0; i < DXRender::NUM_MATRIX_MODES; ++i)
	{
		mMatHash[i] = UINT32_MAX;
	}
}

// [LL] members release themselves
DXShaderProgram::~DXShaderProgram()
{
}

// [LL] forgets the setup as well as the compiled shaders
void DXShaderProgram::unload()
{
	mEmissiveInColor0 = false;
	mShaderFiles.clear();
	mDefines.clear();
	mFeatures = DXShaderFeatures();

	unloadInternal();
}

// [S24] releases shaders, sources and queries
void DXShaderProgram::unloadInternal()
{
	sInstances.erase(this);

	mDXVertexShader.reset();
	mDXPixelShader.reset();
	mDXVertexSource.clear();
	mDXPixelSource.clear();
	mDXProfileQueries.reset();
}

// +--------------------------------------------------------------------------+
// | BUILD - permutations and compile                                         |
// +--------------------------------------------------------------------------+

// [LL] drops every define
void DXShaderProgram::clearPermutations()
{
	mDefines.clear();
}

// [LL] sets one define
void DXShaderProgram::addPermutation(std::string name, std::string value)
{
	mDefines[name] = value;
}

// [LL] sets the define for a shared constant
void DXShaderProgram::addConstant(const DXShaderProgram::eShaderConsts shader_const)
{
	addPermutation(gShaderConstsKey[shader_const], gShaderConstsVal[shader_const]);
}

// [S24] createShaderDX() with splash screen progress
bool DXShaderProgram::createShader()
{
	// update() would reopen a hidden splash window, so check first.
	if (LLSplashScreen::isVisible())
	{
		LLSplashScreen::update("Compiling shader: " + mName);
	}

	return createShaderDX();
}

// [S24] assembles both stages, compiles them, reflects attributes and textures
bool DXShaderProgram::createShaderDX()
{
	mDXVertexShader.reset();
	mDXPixelShader.reset();

	// [S24] The new constant buffers are empty: forget what was uploaded to the old ones.
	for (U32 i = 0; i < DXRender::NUM_MATRIX_MODES; ++i)
	{
		mMatHash[i] = UINT32_MAX;
	}
	mLightHash = UINT32_MAX;

	if (!buildDXSource())
	{
		return false;
	}

	bool success = true;
	if (!mDXVertexSource.empty())
	{
		bool vs_ok = mDXVertexShader.compileVertexShader(mDXVertexSource, mName);
		success = vs_ok && success;
		if (vs_ok)
		{
			mAttributeMask = mDXVertexShader.reflectVertexAttributeMask();
		}
	}
	if (!mDXPixelSource.empty())
	{
		success = mDXPixelShader.compilePixelShader(mDXPixelSource, mName) && success;
	}

	if (!success)
	{
		LL_SHADER_LOADING_WARNS() << "Failed to compile HLSL shader: " << mName << LL_ENDL;
	}
	else
	{
		mTexture.clear();
		mTexture.resize(DXShaderLibrary::instance()->mReservedUniforms.size(), -1);
		for (size_t i = 0; i < DXShaderLibrary::instance()->mReservedUniforms.size(); ++i)
		{
			UINT bind_point = 0;
			if (mDXPixelShader.getTextureBindPoint(DXShaderLibrary::instance()->mReservedUniforms[i], bind_point))
			{
				mTexture[i] = (S32)bind_point;
			}
		}
	}

	return success;
}

// +--------------------------------------------------------------------------+
// | BINDING - making a program current                                       |
// +--------------------------------------------------------------------------+

// [S24] binds the compiled shaders and applies pending uniforms
void DXShaderProgram::bind()
{
	// A failed compile leaves the later programs of its chain unbuilt. Skip and log rather than
	// assert: an assert does not stop the bind in this build, and binding null shaders crashed.
	if (!isComplete())
	{
		if (!mLoggedIncompleteBind)
		{
			mLoggedIncompleteBind = true;
			LL_WARNS("Shader") << "bind() skipped - \"" << mName << "\" never compiled successfully "
				"(see the D3DCompile failure earlier in the log for the real cause)" << LL_ENDL;
		}
		return;
	}

	// No "already bound" shortcut: DXUIBatch sets shaders without updating sCurBoundShaderPtr.
	gDXUIBatch.flushPending();
	gDXDevice.getContext()->VSSetShader(mDXVertexShader.getVS(), nullptr, 0);
	gDXDevice.getContext()->PSSetShader(mDXPixelShader.getPS(), nullptr, 0);
	DXStateCache::noteBoundShaderStages(mDXVertexShader.getVS(), mDXPixelShader.getPS());
	sCurBoundShaderPtr = this;

	// Only LLEnvironment sets the flag, so this cannot reach it before it has run.
	if (mUniformsDirty)
	{
		DXShaderLibrary::instance()->updateShaderUniforms(this);
		mUniformsDirty = false;
	}
}

// [LL] binds one of the GLTF variants
void DXShaderProgram::bind(U8 variant)
{
	llassert_always(mGLTFVariants.size() == DXShaderProgram::NUM_GLTF_VARIANTS);
	llassert_always(variant < DXShaderProgram::NUM_GLTF_VARIANTS);
	mGLTFVariants[variant].bind();
}

// [LL] binds the rigged variant when asked
void DXShaderProgram::bind(bool rigged)
{
	if (rigged)
	{
		llassert_always(mRiggedVariant);
		mRiggedVariant->bind();
	}
	else
	{
		bind();
	}
}

// [S24] leaves no program bound
void DXShaderProgram::unbind(void)
{
	// Flush before clearing sCurBoundShaderPtr, or the queued immediate-mode batch is dropped.
	gDX.flush();
	gDXUIBatch.flushPending();
	DXVertexBuffer::unbind();
	gDXDevice.getContext()->VSSetShader(nullptr, nullptr, 0);
	gDXDevice.getContext()->PSSetShader(nullptr, nullptr, 0);
	DXStateCache::noteBoundShaderStages(nullptr, nullptr);
	sCurBoundShaderPtr = nullptr;
}

// +--------------------------------------------------------------------------+
// | TEXTURES - reserved uniform to texture channel                           |
// +--------------------------------------------------------------------------+

// [S24] binds a texture; returns the channel or -1
S32 DXShaderProgram::bindTexture(S32 uniform, DXTextureBase* texture, DXTexUnit::eTextureType mode)
{
	if (uniform < 0 || uniform >= (S32)mTexture.size())
	{
		return -1;
	}

	uniform = mTexture[uniform];

	if (uniform > -1)
	{
		gDX.getTexUnit(uniform)->bindFast(texture);
	}

	return uniform;
}

// [S24] binds a render target; `mode` and `index` are unused (attachment 0, bilinear clamp)
S32 DXShaderProgram::bindTexture(S32 uniform, DXRenderTarget* texture, bool depth, DXTexUnit::eTextureFilterOptions mode, U32 index, bool stencil)
{
	S32 channel = getTextureChannel(uniform);
	if (channel > -1)
	{
		gDX.getTexUnit(channel)->bind(texture, depth, false, stencil);
	}
	return channel;
}

// [S24] binds a cube texture
S32 DXShaderProgram::bindTexture(S32 uniform, DXCubeTexture* cubeTexture)
{
	S32 channel = getTextureChannel(uniform);
	if (channel > -1)
	{
		gDX.getTexUnit(channel)->bind(cubeTexture);
	}
	return channel;
}

// [LL] channel of a reserved uniform, or -1
S32 DXShaderProgram::getTextureChannel(S32 uniform) const
{
	if (uniform < 0 || uniform >= (S32)mTexture.size())
	{
		return -1;
	}
	return mTexture[uniform];
}

// [LL] activates the channel and returns it
S32 DXShaderProgram::enableTexture(S32 uniform, DXTexUnit::eTextureType mode)
{
	if (uniform < 0 || uniform >= (S32)mTexture.size())
	{
		return -1;
	}

	S32 index = mTexture[uniform];
	if (index != -1)
	{
		gDX.getTexUnit(index)->activate();
		gDX.getTexUnit(index)->enable(mode);
	}
	return index;
}

// [LL] releases the channel
S32 DXShaderProgram::disableTexture(S32 uniform, DXTexUnit::eTextureType mode)
{
	if (uniform < 0 || uniform >= (S32)mTexture.size())
	{
		return -1;
	}

	S32 index = mTexture[uniform];
	if (index < 0)
	{
		return index;
	}

	DXTexUnit* tex_unit = gDX.getTexUnit(index);
	if (!tex_unit)
	{
		return index;
	}

	// Unconditional: the texture type stays TT_NONE, and a gate on it left SRVs bound.
	tex_unit->disable();

	return index;
}

// +--------------------------------------------------------------------------+
// | UNIFORMS BY INDEX - reserved uniforms (DXReservedUniforms.inl)           |
// +--------------------------------------------------------------------------+

// [S24] the int is copied bit for bit, as HLSL reads it
void DXShaderProgram::uniform1i(U32 index, S32 x)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		const float* v = reinterpret_cast<const float*>(&x);
		// Both stages are written; a stage that does not declare the name ignores it.
		mDXVertexShader.setUniformFloatArray(index, name, v, 1);
		mDXPixelShader.setUniformFloatArray(index, name, v, 1);
	}
}

// [S24] one float
void DXShaderProgram::uniform1f(U32 index, F32 x)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		const float v[1] = { x };
		// Both stages are written; a stage that does not declare the name ignores it.
		mDXVertexShader.setUniformFloatArray(index, name, v, 1);
		mDXPixelShader.setUniformFloatArray(index, name, v, 1);
	}
}

// [S24] two floats
void DXShaderProgram::uniform2f(U32 index, F32 x, F32 y)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		const float v[2] = { x, y };
		mDXVertexShader.setUniformFloatArray(index, name, v, 2);
		mDXPixelShader.setUniformFloatArray(index, name, v, 2);
	}
}

// [S24] three floats
void DXShaderProgram::uniform3f(U32 index, F32 x, F32 y, F32 z)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		const float v[3] = { x, y, z };
		mDXVertexShader.setUniformFloatArray(index, name, v, 3);
		mDXPixelShader.setUniformFloatArray(index, name, v, 3);
	}
}

// [S24] four floats
void DXShaderProgram::uniform4f(U32 index, F32 x, F32 y, F32 z, F32 w)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		const F32 v[4] = { x, y, z, w };
		mDXVertexShader.setUniformFloatArray(index, name, v, 4);
		mDXPixelShader.setUniformFloatArray(index, name, v, 4);
	}
}

// [S24] float array
void DXShaderProgram::uniform1fv(U32 index, U32 count, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		// HLSL gives every array element its own 16-byte slot, so float to float3 arrays are padded.
		mDXVertexShader.setUniformPaddedArray(index, name, v, 1, count);
		mDXPixelShader.setUniformPaddedArray(index, name, v, 1, count);
	}
}

// [S24] float2 array
void DXShaderProgram::uniform2fv(U32 index, U32 count, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		mDXVertexShader.setUniformPaddedArray(index, name, v, 2, count);
		mDXPixelShader.setUniformPaddedArray(index, name, v, 2, count);
	}
}

// [S24] float3 array
void DXShaderProgram::uniform3fv(U32 index, U32 count, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		mDXVertexShader.setUniformPaddedArray(index, name, v, 3, count);
		mDXPixelShader.setUniformPaddedArray(index, name, v, 3, count);
	}
}

// [S24] float4 array, contiguous as supplied
void DXShaderProgram::uniform4fv(U32 index, U32 count, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		mDXVertexShader.setUniformFloatArray(index, name, v, (size_t)count * 4);
		mDXPixelShader.setUniformFloatArray(index, name, v, (size_t)count * 4);
	}
}

// [S24] one or more 3x3 matrices; `transpose` means `v` is row major
void DXShaderProgram::uniformMatrix3fv(U32 index, U32 count, bool transpose, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (count == 1 && index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		float m[9];
		if (transpose)
		{
			for (int r = 0; r < 3; ++r)
			{
				for (int c = 0; c < 3; ++c)
				{
					m[c * 3 + r] = v[r * 3 + c];
				}
			}
		}
		else
		{
			memcpy(m, v, sizeof(m));
		}

		mDXVertexShader.setUniformMatrix3(index, name, m);
		mDXPixelShader.setUniformMatrix3(index, name, m);
	}
	else if (count > 1 && index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		std::vector<float> m(static_cast<size_t>(count) * 9);
		if (transpose)
		{
			for (U32 i = 0; i < count; ++i)
			{
				const F32* src = v + (size_t)i * 9;
				float* dst = m.data() + (size_t)i * 9;
				for (int r = 0; r < 3; ++r)
				{
					for (int c = 0; c < 3; ++c)
					{
						dst[c * 3 + r] = src[r * 3 + c];
					}
				}
			}
		}
		else
		{
			memcpy(m.data(), v, m.size() * sizeof(float));
		}

		mDXVertexShader.setUniformFloatArray(index, name, m.data(), m.size());
		mDXPixelShader.setUniformFloatArray(index, name, m.data(), m.size());
	}
}

// [S24] the rigged-mesh matrix palette
void DXShaderProgram::uniformMatrix3x4fv(U32 index, U32 count, bool transpose, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		// Already the layout of the shader's row_major float3x4; transpose is not supported.
		if (!transpose)
		{
			const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
			mDXVertexShader.setUniformFloatArray(index, name, v, (size_t)count * 12);
			mDXPixelShader.setUniformFloatArray(index, name, v, (size_t)count * 12);
		}
	}
}

// [S24] one or more 4x4 matrices; the shadow matrices are a count of 6
void DXShaderProgram::uniformMatrix4fv(U32 index, U32 count, bool transpose, const F32* v)
{
	llassert(sCurBoundShaderPtr == this);

	if (count == 1 && index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		float m[16];
		if (transpose)
		{
			for (int r = 0; r < 4; ++r)
			{
				for (int c = 0; c < 4; ++c)
				{
					m[c * 4 + r] = v[r * 4 + c];
				}
			}
		}
		else
		{
			memcpy(m, v, sizeof(m));
		}

		mDXVertexShader.setUniformMatrix4(index, name, m);
		mDXPixelShader.setUniformMatrix4(index, name, m);
	}
	else if (count > 1 && index < DXShaderLibrary::instance()->mReservedUniforms.size())
	{
		const std::string& name = DXShaderLibrary::instance()->mReservedUniforms[index];
		std::vector<float> m(static_cast<size_t>(count) * 16);
		if (transpose)
		{
			for (U32 i = 0; i < count; ++i)
			{
				const F32* src = v + (size_t)i * 16;
				float* dst = m.data() + (size_t)i * 16;
				for (int r = 0; r < 4; ++r)
				{
					for (int c = 0; c < 4; ++c)
					{
						dst[c * 4 + r] = src[r * 4 + c];
					}
				}
			}
		}
		else
		{
			memcpy(m.data(), v, m.size() * sizeof(float));
		}

		mDXVertexShader.setUniformFloatArray(index, name, m.data(), m.size());
		mDXPixelShader.setUniformFloatArray(index, name, m.data(), m.size());
	}
}

// [LL] replays the cached values on `shader`
void DXShaderUniforms::apply(DXShaderProgram* shader)
{
	for (auto& uniform : mIntegers)
	{
		shader->uniform1i(uniform.mUniform, uniform.mValue);
	}

	for (auto& uniform : mFloats)
	{
		shader->uniform1f(uniform.mUniform, uniform.mValue);
	}

	for (auto& uniform : mVectors)
	{
		shader->uniform4fv(uniform.mUniform, 1, uniform.mValue.mV);
	}

	for (auto& uniform : mVector3s)
	{
		shader->uniform3fv(uniform.mUniform, 1, uniform.mValue.mV);
	}
}

// [LL] alpha test threshold; flushes first so queued geometry keeps the old one
void DXShaderProgram::setMinimumAlpha(F32 minimum)
{
	gDX.flush();
	uniform1f(DXShaderLibrary::MINIMUM_ALPHA, minimum);
}

// +--------------------------------------------------------------------------+
// | UNIFORMS BY NAME - hashed strings                                        |
// +--------------------------------------------------------------------------+

// [S24] the int is copied bit for bit
void DXShaderProgram::uniform1i(const LLStaticHashedString& uniform, S32 v)
{
	const std::string& name = uniform.String();
	const float* fv = reinterpret_cast<const float*>(&v);
	mDXVertexShader.setUniformFloatArray(name, fv, 1);
	mDXPixelShader.setUniformFloatArray(name, fv, 1);
}

// [S24] one float
void DXShaderProgram::uniform1f(const LLStaticHashedString& uniform, F32 v)
{
	const std::string& name = uniform.String();
	const float v_arr[1] = { v };
	mDXVertexShader.setUniformFloatArray(name, v_arr, 1);
	mDXPixelShader.setUniformFloatArray(name, v_arr, 1);
}

// [S24] two floats
void DXShaderProgram::uniform2f(const LLStaticHashedString& uniform, F32 x, F32 y)
{
	const std::string& name = uniform.String();
	const float v_arr[2] = { x, y };
	mDXVertexShader.setUniformFloatArray(name, v_arr, 2);
	mDXPixelShader.setUniformFloatArray(name, v_arr, 2);
}

// [S24] three floats
void DXShaderProgram::uniform3f(const LLStaticHashedString& uniform, F32 x, F32 y, F32 z)
{
	const std::string& name = uniform.String();
	const float v_arr[3] = { x, y, z };
	mDXVertexShader.setUniformFloatArray(name, v_arr, 3);
	mDXPixelShader.setUniformFloatArray(name, v_arr, 3);
}

// [S24] four floats
void DXShaderProgram::uniform4f(const LLStaticHashedString& uniform, F32 x, F32 y, F32 z, F32 w)
{
	const std::string& name = uniform.String();
	const float v_arr[4] = { x, y, z, w };
	mDXVertexShader.setUniformFloatArray(name, v_arr, 4);
	mDXPixelShader.setUniformFloatArray(name, v_arr, 4);
}

// [S24] float array, padded
void DXShaderProgram::uniform1fv(const LLStaticHashedString& uniform, U32 count, const F32* v)
{
	const std::string& name = uniform.String();
	mDXVertexShader.setUniformPaddedArray(name, v, 1, count);
	mDXPixelShader.setUniformPaddedArray(name, v, 1, count);
}

// [S24] float2 array, padded
void DXShaderProgram::uniform2fv(const LLStaticHashedString& uniform, U32 count, const F32* v)
{
	const std::string& name = uniform.String();
	mDXVertexShader.setUniformPaddedArray(name, v, 2, count);
	mDXPixelShader.setUniformPaddedArray(name, v, 2, count);
}

// [S24] float3 array, padded
void DXShaderProgram::uniform3fv(const LLStaticHashedString& uniform, U32 count, const F32* v)
{
	const std::string& name = uniform.String();
	mDXVertexShader.setUniformPaddedArray(name, v, 3, count);
	mDXPixelShader.setUniformPaddedArray(name, v, 3, count);
}

// [S24] float4 array
void DXShaderProgram::uniform4fv(const LLStaticHashedString& uniform, U32 count, const F32* v)
{
	const std::string& name = uniform.String();
	mDXVertexShader.setUniformPaddedArray(name, v, 4, count);
	mDXPixelShader.setUniformPaddedArray(name, v, 4, count);
}

// [S24] uint4 array, copied bit for bit
void DXShaderProgram::uniform4uiv(const LLStaticHashedString& uniform, U32 count, const U32* v)
{
	const std::string& name = uniform.String();
	const float* fv = reinterpret_cast<const float*>(v);
	mDXVertexShader.setUniformPaddedArray(name, fv, 4, count);
	mDXPixelShader.setUniformPaddedArray(name, fv, 4, count);
}

// [S24] a single 4x4 matrix; arrays are not handled by name
void DXShaderProgram::uniformMatrix4fv(const LLStaticHashedString& uniform, U32 count, bool transpose, const F32* v)
{
	const std::string& name = uniform.String();
	if (count == 1)
	{
		float m[16];
		if (transpose)
		{
			for (int r = 0; r < 4; ++r)
			{
				for (int c = 0; c < 4; ++c)
				{
					m[c * 4 + r] = v[r * 4 + c];
				}
			}
		}
		else
		{
			memcpy(m, v, sizeof(m));
		}

		mDXVertexShader.setUniformMatrix4(name, m);
		mDXPixelShader.setUniformMatrix4(name, m);
	}
}

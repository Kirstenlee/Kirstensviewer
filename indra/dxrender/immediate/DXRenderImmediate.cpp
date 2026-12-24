/**
* @file DXRenderImmediate.cpp
* @brief gDX immediate geometry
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
#include "DXVertexBufferData.h"
#include "DXShaderProgram.h"
#include "DXShaderLibrary.h"
#include "DXUIBatch.h"
#include "hbxxh.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// begin()/vertex()/end() geometry: batching, flush, the vertex buffer cache and display lists.

// +-------------------------------------------------------------------------+
// | BUFFER CACHE                                                            |
// +-------------------------------------------------------------------------+

// [LL] Vertex buffers for immediate geometry, keyed by a hash of the vertex stream.
struct LLVBCache
{
	LLPointer<DXVertexBuffer> vb;
	std::chrono::steady_clock::time_point touched;
};

static std::unordered_map<U64, LLVBCache> sVBCache;
static thread_local std::list<DXVertexBufferData>* sBufferDataList = nullptr;

// +-------------------------------------------------------------------------+
// | DISPLAY LISTS                                                           |
// +-------------------------------------------------------------------------+

// [LL] Record flushes into a list for replay instead of the buffer cache.
void DXRender::beginList(std::list<DXVertexBufferData>* list)
{
	if (sBufferDataList)
	{
		LL_ERRS() << "beginList called while another list is open." << LL_ENDL;
	}
	llassert(DXShaderProgram::sCurBoundShaderPtr == &gUIProgram);
	flush();
	sBufferDataList = list;
}

// [LL] Flush and stop recording.
void DXRender::endList()
{
	if (sBufferDataList)
	{
		flush();
		sBufferDataList = nullptr;
	}
	else
	{
		llassert(false); // endList called without an open list
	}
}

// [S24] Lets UI code avoid the batcher while a list records.
bool DXRender::isRecording() const
{
	return sBufferDataList != nullptr;
}

// +-------------------------------------------------------------------------+
// | IMMEDIATE MODE - batching                                               |
// +-------------------------------------------------------------------------+

// [LL] Changing primitive type flushes list types.
void DXRender::begin(const U32& mode)
{
	if (mode != mMode)
	{
		if (mMode == DXRender::LINES ||
			mMode == DXRender::TRIANGLES ||
			mMode == DXRender::POINTS)
		{
			flush();
		}
		else if (mCount != 0)
		{
			LL_ERRS() << "gDX.begin() called redundantly." << LL_ENDL;
		}

		mMode = mode;
	}
}

// [LL] Strips, fans and loops draw at once; lists batch up to 2048.
void DXRender::end()
{
	if (mCount == 0)
	{
		return;
	}

	if ((mMode != DXRender::LINES &&
		mMode != DXRender::TRIANGLES &&
		mMode != DXRender::POINTS) ||
		mCount > 2048)
	{
		flush();
	}
}

// [S24] Draws the pending vertices, emulating line loops and triangle fans.
void DXRender::flush()
{
	if (mCount == 0)
	{
		return;
	}

	// [S24] The caller's live colour and UV sit after the last vertex; every exit puts them back.
	const LLColor4U live_color = mColorsp[mCount];
	const LLVector2 live_uv = mTexcoordsp[mCount];

	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;

	// [LL] No shader: drop the batch.
	if (LL_UNLIKELY(shader == nullptr))
	{
		static U32 warn_count = 0;
		if (warn_count < 5)
		{
			LL_WARNS("Render")
				<< "flush() called with no bound shader. Dropping batch. mode="
				<< mMode << " count=" << mCount
				<< LL_ENDL;
			++warn_count;
		}

		restoreLiveState(live_color, live_uv);
		return;
	}

	if (!mUIOffset.empty())
	{
		sUICalls++;
		sUIVerts += mCount;
	}

	U32 count = mCount;

	if (mMode == DXRender::TRIANGLES && (count % 3))
	{
		LL_WARNS("Render") << "Incomplete triangle requested." << LL_ENDL;
		count -= (count % 3);
	}
	else if (mMode == DXRender::LINES && (count % 2))
	{
		LL_WARNS("Render") << "Incomplete line requested." << LL_ENDL;
		count -= (count % 2);
	}

	// [S24] Nothing left to draw.
	if (count == 0 || (mMode == DXRender::TRIANGLE_FAN && count < 3))
	{
		restoreLiveState(live_color, live_uv);
		return;
	}

	U32 draw_mode = mMode;
	// [S24] Line loop: a strip with the first vertex repeated.
	if (mMode == DXRender::LINE_LOOP && count > 0)
	{
		mVerticesp[count] = mVerticesp[0];
		mColorsp[count] = mColorsp[0];
		mTexcoordsp[count] = mTexcoordsp[0];
		++count;
		draw_mode = DXRender::LINE_STRIP;
	}
	else if (mMode == DXRender::TRIANGLE_FAN && count >= 3)
	{
		// [S24] Fan: expanded to a list from a copy, as it cannot be done in place.
		U32 expanded_count = (count - 2) * 3;
		if (expanded_count <= 4095)
		{
			std::vector<LLVector4a> src_verts(count);
			std::vector<LLColor4U> src_colors(count);
			std::vector<LLVector2> src_uvs(count);
			for (U32 i = 0; i < count; ++i)
			{
				src_verts[i] = mVerticesp[i];
				src_colors[i] = mColorsp[i];
				src_uvs[i] = mTexcoordsp[i];
			}

			U32 out = 0;
			for (U32 i = 1; i + 1 < count; ++i)
			{
				mVerticesp[out] = src_verts[0];   mColorsp[out] = src_colors[0];   mTexcoordsp[out] = src_uvs[0];   ++out;
				mVerticesp[out] = src_verts[i];   mColorsp[out] = src_colors[i];   mTexcoordsp[out] = src_uvs[i];   ++out;
				mVerticesp[out] = src_verts[i+1]; mColorsp[out] = src_colors[i+1]; mTexcoordsp[out] = src_uvs[i+1]; ++out;
			}
			count = out;
			draw_mode = DXRender::TRIANGLES;
		}
		else
		{
			LL_WARNS_ONCE("Render") << "TRIANGLE_FAN too large to expand for DX_RENDER (count=" << count << "), dropping batch." << LL_ENDL;
			restoreLiveState(live_color, live_uv);
			return;
		}
	}

	mCount = 0;

	if (!mBuffer)
	{
		LL_ERRS("Render") << "flush() called outside main rendering thread" << LL_ENDL;
		return;
	}

	DXVertexBuffer* vb;
	U32 attribute_mask = shader->mAttributeMask;

	if (sBufferDataList)
	{
		vb = genBuffer(attribute_mask, count);
		auto& buffer_data = sBufferDataList->emplace_back(
			vb,
			draw_mode,
			count,
			gDX.getTexUnit(0)->mCurrTexture
);
		buffer_data.mDXImage = gDX.getTexUnit(0)->mCurrBoundImageDX;
		buffer_data.mDXShader = shader;
	}
	else
	{
		vb = bufferfromCache(attribute_mask, count);
	}

	// [S24] The UI batch queued earlier paints first.
	gDXUIBatch.flushPending();
	drawBuffer(vb, draw_mode, count);
	restoreLiveState(live_color, live_uv);
}

// [LL] Reuses a buffer for identical geometry, mostly repeated UI.
DXVertexBuffer* DXRender::bufferfromCache(U32 attribute_mask, U32 count)
{
	DXVertexBuffer* vb = nullptr;
	HBXXH64 hash;

	{
		hash.update((U8*)mVerticesp.get(), count * sizeof(LLVector4a));
		if (attribute_mask & DXVertexBuffer::MAP_TEXCOORD0)
		{
			hash.update((U8*)mTexcoordsp.get(), count * sizeof(LLVector2));
		}

		if (attribute_mask & DXVertexBuffer::MAP_COLOR)
		{
			hash.update((U8*)mColorsp.get(), count * sizeof(LLColor4U));
		}

		hash.finalize();
	}

	U64 vhash = hash.digest();

	std::unordered_map<U64, LLVBCache>::iterator cache = sVBCache.find(vhash);

	if (cache != sVBCache.end())
	{
		vb = cache->second.vb;
		cache->second.touched = std::chrono::steady_clock::now();
	}
	else
	{
		vb = genBuffer(attribute_mask, count);

		sVBCache[vhash] = { vb , std::chrono::steady_clock::now() };

		static U32 miss_count = 0;
		miss_count++;
		if (miss_count > 1024)
		{
			miss_count = 0;
			auto now = std::chrono::steady_clock::now();

			using namespace std::chrono_literals;
			for (std::unordered_map<U64, LLVBCache>::iterator iter = sVBCache.begin(); iter != sVBCache.end(); )
			{
				if (now - iter->second.touched > 1s)
				{
					iter = sVBCache.erase(iter);
				}
				else
				{
					++iter;
				}
			}
		}
	}
	return vb;
}

// [LL] Builds a buffer from the striders.
DXVertexBuffer* DXRender::genBuffer(U32 attribute_mask, S32 count)
{
	DXVertexBuffer* vb = new DXVertexBuffer(attribute_mask);
	vb->allocateBuffer(count, 0);

	vb->beginDataBatch();
	vb->setPositionData(mVerticesp.get());

	if (attribute_mask & DXVertexBuffer::MAP_TEXCOORD0)
	{
		vb->setTexCoord0Data(mTexcoordsp.get());
	}

	if (attribute_mask & DXVertexBuffer::MAP_COLOR)
	{
		vb->setColorData(mColorsp.get());
	}
	vb->endDataBatch();

	return vb;
}

// [LL] Bind and draw.
void DXRender::drawBuffer(DXVertexBuffer* vb, U32 mode, S32 count)
{
	vb->setBuffer();

	vb->drawArrays(mode, 0, count);
}

// [S24] Moves the live colour and UV to slot 0 and empties the batch.
void DXRender::restoreLiveState(const LLColor4U& color, const LLVector2& uv)
{
	mColorsp[0] = color;
	mTexcoordsp[0] = uv;
	mCount = 0;
}

// +-------------------------------------------------------------------------+
// | IMMEDIATE MODE - vertices, colour, texture coordinates                  |
// +-------------------------------------------------------------------------+

// [LL] Appends a vertex; the striders hold 4096 entries.
void DXRender::vertex3f(const F32& x, const F32& y, const F32& z)
{
	if (mCount > 2048)
	{ //break when buffer gets reasonably full to keep GL command buffers happy and avoid overflow below
		switch (mMode)
		{
		case DXRender::POINTS: flush(); break;
		case DXRender::TRIANGLES: if (mCount % 3 == 0) flush(); break;
		case DXRender::LINES: if (mCount % 2 == 0) flush(); break;
		}
	}

	if (mCount > 4094)
	{
		LL_WARNS_ONCE("Render") << "Immediate-mode overflow (4096-entry striders): geometry dropped, mode=" << mMode << LL_ENDL;
		return;
	}

	LLVector4a vert(x, y, z);
	transform(vert);
	mVerticesp[mCount] = vert;

	mCount++;
	mVerticesp[mCount] = mVerticesp[mCount - 1];
	mColorsp[mCount] = mColorsp[mCount - 1];
	mTexcoordsp[mCount] = mTexcoordsp[mCount - 1];
}

// [LL] Applies the UI offset and scale.
void DXRender::transform(LLVector4a& vert)
{
	if (!mUIOffset.empty())
	{
		vert.add(mUIOffset.back());
		vert.mul(mUIScale.back());
	}
}

// [LL] Append already transformed vertices.
void DXRender::vertexBatchPreTransformed(const LLVector4a* verts, S32 vert_count)
{
	if (mCount + vert_count > 4094)
	{
		LL_WARNS_ONCE("Render") << "Immediate-mode overflow (4096-entry striders): geometry dropped, mode=" << mMode << LL_ENDL;
		return;
	}

	for (S32 i = 0; i < vert_count; i++)
	{
		mVerticesp[mCount] = verts[i];

		mCount++;
		mTexcoordsp[mCount] = mTexcoordsp[mCount - 1];
		mColorsp[mCount] = mColorsp[mCount - 1];
	}

	if (mCount > 0) // ND: Guard against crashes if mCount is zero, yes it can happen
		mVerticesp[mCount] = mVerticesp[mCount - 1];
}

// [LL] With texture coordinates.
void DXRender::vertexBatchPreTransformed(const LLVector4a* verts, const LLVector2* uvs, S32 vert_count)
{
	if (mCount + vert_count > 4094)
	{
		LL_WARNS_ONCE("Render") << "Immediate-mode overflow (4096-entry striders): geometry dropped, mode=" << mMode << LL_ENDL;
		return;
	}

	for (S32 i = 0; i < vert_count; i++)
	{
		mVerticesp[mCount] = verts[i];
		mTexcoordsp[mCount] = uvs[i];

		mCount++;
		mColorsp[mCount] = mColorsp[mCount - 1];
	}

	if (mCount > 0)
	{
		mVerticesp[mCount] = mVerticesp[mCount - 1];
		mTexcoordsp[mCount] = mTexcoordsp[mCount - 1];
	}
}

// [LL] With texture coordinates and colours.
void DXRender::vertexBatchPreTransformed(const LLVector4a* verts, const LLVector2* uvs, const LLColor4U* colors, S32 vert_count)
{
	if (mCount + vert_count > 4094)
	{
		LL_WARNS_ONCE("Render") << "Immediate-mode overflow (4096-entry striders): geometry dropped, mode=" << mMode << LL_ENDL;
		return;
	}

	for (S32 i = 0; i < vert_count; i++)
	{
		mVerticesp[mCount] = verts[i];
		mTexcoordsp[mCount] = uvs[i];
		mColorsp[mCount] = colors[i];

		mCount++;
	}

	if (mCount > 0)
	{
		mVerticesp[mCount] = mVerticesp[mCount - 1];
		mTexcoordsp[mCount] = mTexcoordsp[mCount - 1];
		mColorsp[mCount] = mColorsp[mCount - 1];
	}
}

// [LL] 2D and pointer forms of vertex3f().
void DXRender::vertex2i(const S32& x, const S32& y)
{
	vertex3f((F32)x, (F32)y, 0);
}

void DXRender::vertex2f(const F32& x, const F32& y)
{
	vertex3f(x, y, 0);
}

void DXRender::vertex2fv(const F32* v)
{
	vertex3f(v[0], v[1], 0);
}

void DXRender::vertex3fv(const F32* v)
{
	vertex3f(v[0], v[1], v[2]);
}

// [LL] Texture coordinate for the next vertex.
void DXRender::texCoord2f(const F32& x, const F32& y)
{
	mTexcoordsp[mCount] = LLVector2(x, y);
}

void DXRender::texCoord2i(const S32& x, const S32& y)
{
	texCoord2f((F32)x, (F32)y);
}

void DXRender::texCoord2fv(const F32* tc)
{
	texCoord2f(tc[0], tc[1]);
}

// [LL] Vertex colour, or the diffuse uniform if the shader takes no vertex colour.
void DXRender::color4ub(const U8& r, const U8& g, const U8& b, const U8& a)
{
	if (!DXShaderProgram::sCurBoundShaderPtr || DXShaderProgram::sCurBoundShaderPtr->mAttributeMask & DXVertexBuffer::MAP_COLOR)
	{
		mColorsp[mCount] = LLColor4U(r, g, b, a);
	}
	else
	{ //not using shaders or shader reads color from a uniform
		diffuseColor4ub(r, g, b, a);
	}
}
void DXRender::color4ubv(const U8* c)
{
	color4ub(c[0], c[1], c[2], c[3]);
}

// [LL] Float colour forms.
void DXRender::color4f(const F32& r, const F32& g, const F32& b, const F32& a)
{
	color4ub((U8)(llclamp(r, 0.f, 1.f) * 255),
		(U8)(llclamp(g, 0.f, 1.f) * 255),
		(U8)(llclamp(b, 0.f, 1.f) * 255),
		(U8)(llclamp(a, 0.f, 1.f) * 255));
}

void DXRender::color4fv(const F32* c)
{
	color4f(c[0], c[1], c[2], c[3]);
}

void DXRender::color3f(const F32& r, const F32& g, const F32& b)
{
	color4f(r, g, b, 1);
}

void DXRender::color3fv(const F32* c)
{
	color4f(c[0], c[1], c[2], 1);
}

// [LL] The diffuse colour uniform.
void DXRender::diffuseColor3f(F32 r, F32 g, F32 b)
{
	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;
	llassert(shader != NULL);

	if (shader)
	{
		shader->uniform4f(DXShaderLibrary::DIFFUSE_COLOR, r, g, b, 1.f);
	}
}

void DXRender::diffuseColor4f(F32 r, F32 g, F32 b, F32 a)
{
	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;
	llassert(shader != NULL);

	if (shader)
	{
		shader->uniform4f(DXShaderLibrary::DIFFUSE_COLOR, r, g, b, a);
	}
}

void DXRender::diffuseColor4fv(const F32* c)
{
	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;
	llassert(shader != NULL);

	if (shader)
	{
		shader->uniform4fv(DXShaderLibrary::DIFFUSE_COLOR, 1, c);
	}
}

void DXRender::diffuseColor4ubv(const U8* c)
{
	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;
	llassert(shader != NULL);

	if (shader)
	{
		shader->uniform4f(DXShaderLibrary::DIFFUSE_COLOR, c[0] / 255.f, c[1] / 255.f, c[2] / 255.f, c[3] / 255.f);
	}
}

void DXRender::diffuseColor4ub(U8 r, U8 g, U8 b, U8 a)
{
	DXShaderProgram* shader = DXShaderProgram::sCurBoundShaderPtr;
	llassert(shader != NULL);

	if (shader)
	{
		shader->uniform4f(DXShaderLibrary::DIFFUSE_COLOR, r / 255.f, g / 255.f, b / 255.f, a / 255.f);
	}
}

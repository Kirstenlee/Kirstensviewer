/**
 * @file DXVertexBufferData.cpp
 * @brief DXVertexBufferData replay
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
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

#include "DXVertexBufferData.h"
#include "DXRender.h"
#include "DXShaderProgram.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Replays one recorded flush: rebinds its texture and shader, then draws its buffer.

// [S24] Replay with the texture and shader captured at record time.
void DXVertexBufferData::draw()
{
	if (!mVB)
	{
		llassert(false);
		// Not supposed to happen, check buffer generation
		return;
	}

	// S24: see DXVertexBufferData::mDXImage's comment - replay via a real
	// bind(DXImage*) instead of GL's raw-GLuint bindManual(mTexName).
	if (mDXImage)
	{
		gDX.getTexUnit(0)->bind(mDXImage.get());
	}
	else
	{
		gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
	}
	// S24: see DXVertexBufferData::mDXShader's comment.
	if (mDXShader)
	{
		mDXShader->bind();
	}

	mVB->setBuffer();
	mVB->drawArrays(mMode, 0, mCount);
}

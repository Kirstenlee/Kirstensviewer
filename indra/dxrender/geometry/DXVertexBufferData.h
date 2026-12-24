/**
 * @file DXVertexBufferData.h
 * @brief DXVertexBufferData: one recorded draw, replayed from a display list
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

#ifndef DX_DXVERTEXBUFFERDATA_H
#define DX_DXVERTEXBUFFERDATA_H

#include "DXVertexBuffer.h"
#include "DXImage.h"

class DXShaderProgram;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// A flush recorded into a list: buffer, mode, count, texture and shader. draw() replays it.

class DXVertexBufferData
{
public:
    DXVertexBufferData()
        : mVB(nullptr)
        , mMode(0)
        , mCount(0)
        , mTexName(0)
    {}
    DXVertexBufferData(DXVertexBuffer* buffer, U8 mode, U32 count, U32 tex_name)
        : mVB(buffer)
        , mMode(mode)
        , mCount(count)
        , mTexName(tex_name)
    {}
    void draw();
    LLPointer<DXVertexBuffer> mVB;
    U8 mMode;
    U32 mCount;
    U32 mTexName;
    // S24: DX-native counterpart to mTexName, captured by DXRender::flush()
    // from DXTexUnit::mCurrBoundImageDX when recording a display list. A
    // strong ref keeps the texture alive; draw() replays via
    // bind(DXImage*) instead of GL's bindManual(mTexName).
    LLPointer<DXImage> mDXImage;

    // S24: same rationale as mDXImage, for the shader stage - captured from
    // DXShaderProgram::sCurBoundShaderPtr. Without it, replay inherits whatever
    // VS/PS happen to be ambiently bound at replay time instead of the
    // shader this buffer was actually recorded under. Raw pointer: matches
    // how sCurBoundShaderPtr itself is held (DXShaderProgram instances are
    // process-lifetime singletons).
    DXShaderProgram* mDXShader = nullptr;
};
typedef std::list<DXVertexBufferData> buffer_data_list_t;

#endif // DX_DXVERTEXBUFFERDATA_H

/**
 * @file DXState.cpp
 * @brief DXState implementation: the enable and disable guard base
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

#include "DXState.h"
#include "DXRender.h"
#include "llplane.h"

#include "glm/glm.hpp"
#include <glm/gtc/matrix_access.hpp>
#include "glm/gtc/type_ptr.hpp"

#include "DXStateCache.h"
#include "DXDevice.h"
#include "DXUIBatch.h"

// Static members
std::unordered_map<DXenum, bool> DXState::sStateMap;
DXenum DXState::sCullFace = DX_CULL_BACK;

//static
void DXState::initClass()
{
}

// S24: resetTextureStates()/dumpStates()/checkStates() had zero real behavior (GL-context state
// validators with no D3D11 equivalent) - removed along with all ~25 call sites tree-wide, rather
// than left as a no-op stub forever.

///////////////////////////////////////////////////////////////////////

namespace
{
    // Scoped to DX_BLEND/DX_CULL_FACE/DX_SCISSOR_TEST/DX_DEPTH_CLAMP - see
    // DXStateCache.h for why (the only four states DXStateEnable/DXStateDisable
    // actually toggle in this codebase, confirmed by grep, not guessed).
    // DX_POLYGON_OFFSET_FILL/LINE join the rasterizer group below. Any other
    // key only updates sStateMap bookkeeping.
    void applyDXState(DXenum state, bool enabled)
    {
        ID3D11DeviceContext* ctx = gDXDevice.getContext();
        if (state == DX_BLEND)
        {
            // Blend enable is only one of the three pieces D3D11 bundles
            // into one ID3D11BlendState (see DXStateCache.h) - factors and
            // color write mask live on DXRender, not here. Route through
            // the shared chokepoint rather than building a partial state.
            gDX.applyDXBlendState();
        }
        else if (state == DX_CULL_FACE || state == DX_SCISSOR_TEST || state == DX_DEPTH_CLAMP
            || state == DX_POLYGON_OFFSET_FILL || state == DX_POLYGON_OFFSET_LINE)
        {
            // S24: DX_CULL_FACE/DX_SCISSOR_TEST/DX_DEPTH_CLAMP/
            // DX_POLYGON_OFFSET_FILL/LINE all bundle into the same D3D11
            // rasterizer-state object - toggling any one must read the
            // CURRENT value of the others too (via sStateMap, already
            // updated by setEnabled() above) so it doesn't silently clobber
            // them back to a default. Routed through applyDXRasterizerState()
            // (DXRender.cpp), which gathers all dimensions fresh each call,
            // rather than duplicating getRasterizerState()+RSSetState() inline.
            gDX.applyDXRasterizerState();
        }
    }
}

DXState::DXState(DXenum state, S32 enabled) :
    mState(state), mWasEnabled(false), mIsEnabled(false)
{

    if (mState)
    {
        mWasEnabled = sStateMap[state];
        setEnabled(enabled);
    }
}

void DXState::setEnabled(S32 enabled)
{
    if (!mState)
    {
        return;
    }
    if (enabled == CURRENT_STATE)
    {
        enabled = sStateMap[mState] ? ENABLED_STATE : DISABLED_STATE;
    }
    else if (enabled == ENABLED_STATE && !sStateMap[mState])
    {
        // S24: flush BEFORE the bookkeeping+state-apply, not after -
        // applyDXState() changes real D3D11 pipeline state immediately, and
        // without flushing first, already-queued CPU-side geometry would be
        // drawn with the new state instead of the one it was built under.
        // gDXUIBatch is a second, independent GPU-submission queue
        // gDX.flush() doesn't reach, so flush it too.
        gDX.flush();
        gDXUIBatch.flushPending();
        sStateMap[mState] = true;
        applyDXState(mState, true);
    }
    else if (enabled == DISABLED_STATE && sStateMap[mState])
    {
        // Same missing-flush issue as the ENABLED_STATE branch above -
        // also flush gDXUIBatch, see its comment there.
        gDX.flush();
        gDXUIBatch.flushPending();
        sStateMap[mState] = false;
        applyDXState(mState, false);
    }
    mIsEnabled = enabled;
}

DXState::~DXState()
{
    if (mState)
    {
#if LL_DEBUG_GL
        // S24: GL-context state validator (glIsEnabled read back against
        // driver state) with no D3D11 equivalent - removed.
#endif

        if (mIsEnabled != mWasEnabled)
        {
            // S24: must pair the sStateMap write with a real applyDXState()
            // call and a preceding flush, same as setEnabled() - otherwise
            // this restore path desyncs bookkeeping from real GPU state
            // (was the root cause of a black-world bug: blend state stuck
            // enabled, never actually toggled).
            gDX.flush();
            sStateMap[mState] = mWasEnabled;
            applyDXState(mState, mWasEnabled);
        }
    }
}

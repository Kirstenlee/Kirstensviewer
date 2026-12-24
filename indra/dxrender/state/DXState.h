/**
 * @file DXState.h
 * @brief RAII enable/disable pipeline-state bookkeeping (DXState and its
 * wrapper family), split out of dxrender's root llgl.h into core/ to sit
 * next to DXStateCache - both are fixed-function pipeline-state plumbing
 * subordinate to the per-frame bracket. See project_dxrender_consolidation
 * design notes.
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

#ifndef DX_DXSTATE_H
#define DX_DXSTATE_H

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <list>

#include "DXTypes.h"
#include "glm/mat4x4.hpp"

class LLPlane;

////////////////////////
//
// Note: U32's are GLEnum's...
//

/*
    GL STATE MANAGEMENT DESCRIPTION

    DXState and its two subclasses, DXStateEnable and DXStateDisable, manage the current
    enable/disable states of the GL to prevent redundant setting of state within a
    render path or the accidental corruption of what state the next path expects.

    Essentially, wherever you would call glEnable set a state and then
    subsequently reset it by calling glDisable (or vice versa), make an instance of
    DXStateEnable with the state you want to set, and assume it will be restored to its
    original state when that instance of DXStateEnable is destroyed.  It is good practice
    to exploit stack frame controls for optimal setting/unsetting and readability of
    code.  Further down this header there are a collection of helper classes that define groups
    of enables/disables that can cause multiple states to be set with the creation of
    one instance.

    Sample usage:

    //disable lighting for rendering hud objects
    //INCORRECT USAGE
    DXStateEnable blend(DX_BLEND);
    renderHUD();
    DXStateDisable blend(DX_BLEND);

    //CORRECT USAGE
    {
        DXStateEnable blend(DX_BLEND);
        renderHUD();
    }

    If a state is to be set on a conditional, the following mechanism
    is useful:

    {
        DXStateEnable blend(blend_hud ? DX_BLEND : 0);
        renderHUD();
    }

    A DXState initialized with a parameter of 0 does nothing.

    DXState works by maintaining a map of the current GL states, and ignoring redundant
    enables/disables.  If a redundant call is attempted, it becomes a noop, otherwise,
    it is set in the constructor and reset in the destructor.

    For debugging GL state corruption, running with debug enabled will trigger asserts
    if the existing GL state does not match the expected GL state.

*/

class DXState
{
public:
    static void initClass();

    // Needed to know "is DX_BLEND currently enabled" from outside this
    // class (DXRender::applyDXBlendState(), DXRender.cpp) - D3D11 bundles
    // blend-enable with the blend function into one state object, unlike
    // GL's two independent toggles, so whichever changes needs to read the
    // other to rebuild the combined state. sStateMap is kept accurate (see
    // setEnabled()); this is a plain accessor, not a friend declaration.
    static bool isEnabled(DXenum state) { return sStateMap[state]; }

    // S24: GL's glCullFace(GL_FRONT/GL_BACK) direction, tracked the same way sStateMap tracks
    // DX_CULL_FACE's enable/disable - D3D11 bundles cull direction into the same rasterizer-state
    // object as everything else applyDXRasterizerState() gathers (DXRender.cpp), so whoever calls
    // DXRender::cullFace() needs this readable from outside. Defaults to DX_CULL_BACK, matching GL's
    // own default and this codebase's prior assumption (glCullFace() was never called anywhere
    // before LLViewerJoint::render()'s hair/skirt "render inside" pass needed it) - see
    // DXStateCache::getRasterizerState()'s cull_front parameter.
    static DXenum getCullFace() { return sCullFace; }
    static void setCullFace(DXenum face) { sCullFace = face; }

    // Sets sStateMap[state] directly - NO flush, NO applyDXState() call. ONLY for
    // DXRasterizerScope below, which stages several rasterizer-bundled flags
    // together before applying them in one combined RSSetState via
    // DXRender::applyDXRasterizerState(). Never call this without immediately
    // following up with your own flush + state-apply, or sStateMap desyncs from
    // real GPU state - the exact bug class setEnabled()/~DXState() guard against.
    static void stageState(DXenum state, bool enabled) { sStateMap[state] = enabled; }

protected:
    // S24: bool - pure internal bookkeeping, never
    // passed to a real GL/D3D11 FFI call by pointer, so there's no ABI
    // reason to keep the GL-era storage width.
    static std::unordered_map<DXenum, bool> sStateMap;
    static DXenum sCullFace;

public:
    enum { CURRENT_STATE = -2, DISABLED_STATE = 0, ENABLED_STATE = 1 };
    DXState(DXenum state, S32 enabled = CURRENT_STATE);
    ~DXState();
    void setEnabled(S32 enabled);
    void enable() { setEnabled(ENABLED_STATE); }
    void disable() { setEnabled(DISABLED_STATE); }
protected:
    DXenum mState;
    bool mWasEnabled;
    bool mIsEnabled;
};

/// TODO: Being deprecated.
class DXStateEnable : public DXState
{
public:
    DXStateEnable(DXenum state) : DXState(state, ENABLED_STATE) {}
};

/// TODO: Being deprecated.
class DXStateDisable : public DXState
{
public:
    DXStateDisable(DXenum state) : DXState(state, DISABLED_STATE) {}
};

#endif // DX_DXSTATE_H

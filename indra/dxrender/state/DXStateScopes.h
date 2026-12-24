/**
 * @file DXStateScopes.h
 * @brief Scoped render state guards: rasterizer, wireframe, clip plane, depth test and the pipeline presets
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

#ifndef DX_DXSTATESCOPES_H
#define DX_DXSTATESCOPES_H

#include "DXState.h"
#include "glm/mat4x4.hpp"

class LLPlane;
class LLMatrix4;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Guards that set state on construction and restore it on destruction.
// The base DXState, DXStateEnable and DXStateDisable are in DXState.h.

// S24: coalesced multi-flag guard for the rasterizer-bundled states (DX_CULL_FACE,
// DX_SCISSOR_TEST, DX_DEPTH_CLAMP, DX_POLYGON_OFFSET_FILL/LINE). DXRender::
// applyDXRasterizerState() always rebuilds and rebinds the WHOLE bundled
// ID3D11RasterizerState from every one of these flags together (see its own
// body) - so N nested DXStateEnable/DXStateDisable guards toggling N of these
// flags in the same scope cost N separate flush+rebind round-trips for a result
// that only ever needs one. Does NOT cover DX_BLEND - it is
// not part of this bundle (see DXStateCache::getRasterizerState()); use
// DXStateEnable/DXStateDisable for it as before. A state of 0 is skipped,
// same convention as DXState. Up to 4 flags per instance - real usage so far
// never needs more than 2.
class DXRasterizerScope
{
public:
    DXRasterizerScope(DXenum state0, bool enabled0,
                       DXenum state1 = 0, bool enabled1 = false,
                       DXenum state2 = 0, bool enabled2 = false,
                       DXenum state3 = 0, bool enabled3 = false);
    ~DXRasterizerScope();

private:
    struct Entry { DXenum state; bool wasEnabled; };
    Entry mEntries[4];
    int mCount;
};

// S24: RAII guard for DXState::sCullFace (GL_FRONT/GL_BACK) - unlike GL's stateless per-call
// glCullFace(), this global has to be tracked explicitly under DX_RENDER (see DXState::
// getCullFace()'s own comment) and was being restored by hand with a second, un-guarded
// DXRender::cullFace(GL_BACK) call at the matching call site (llviewerjoint.cpp) - any early
// return/exception between the two calls would leave it stuck, silently corrupting the cull
// direction of every subsequent draw call that touches the rasterizer state (including
// unrelated objects' shadow-map rendering, via DXRender::setPolygonOffset()) until something
// else happened to call cullFace() again. Matches this file's own DXStateEnable/DXStateDisable
// pattern - always restores on scope exit, regardless of how the scope is left.
class DXCullFace
{
public:
    DXCullFace(DXenum face);
    ~DXCullFace();
private:
    DXenum mPrevFace;
};

// S24: RAII guard that draws wireframe for its scope - the D3D11 form of glPolygonMode(GL_FRONT_AND_BACK, GL_LINE)
// ... GL_FILL. Fill mode is part of the rasterizer state, so this sets DXStateCache::sWireframeScopeActive and
// rebuilds that state, then restores the previous value on exit. Flush pending immediate-mode geometry first.
class DXWireframeScope
{
public:
    DXWireframeScope();
    ~DXWireframeScope();
private:
    bool mPrevActive;
};

/*
  Store and modify projection matrix to create an oblique
  projection that clips to the specified plane.  Oblique
  projections alter values in the depth buffer, so this
  class should not be used mid-renderpass.

  Restores projection matrix on destruction.
  GL_MODELVIEW_MATRIX is active whenever program execution
  leaves this class.
  Does not stack.
  Caches inverse of projection matrix used in gDXObliqueProjectionInverse
*/
class DXUserClipPlane
{
public:

    DXUserClipPlane(const LLPlane& plane, const glm::mat4& modelview, const glm::mat4& projection, bool apply = true);
    ~DXUserClipPlane();

    void setPlane(F32 a, F32 b, F32 c, F32 d);
    void disable();

private:
    bool mApply;

    glm::mat4 mProjection;
    glm::mat4 mModelview;
    glm::mat4 mProjectionInverse;
};

/*
  Modify and load projection matrix to push depth values to far clip plane.

  Restores projection matrix on destruction.
  Saves/restores matrix mode around projection manipulation.
  Does not stack.
*/
class DXSquashToFarClip
{
public:
    DXSquashToFarClip();
    DXSquashToFarClip(const glm::mat4& projection, U32 layer = 0);

    void setProjectionMatrix(glm::mat4 projection, U32 layer);

    ~DXSquashToFarClip();
};

/*
    Interface for objects that need periodic GL updates applied to them.
    Used to synchronize GL updates with GL thread.
*/
class DXStateUpdate
{
public:

    static std::list<DXStateUpdate*> sGLQ;

    bool mInQ;
    DXStateUpdate()
        : mInQ(false)
    {
    }
    virtual ~DXStateUpdate()
    {
        if (mInQ)
        {
            std::list<DXStateUpdate*>::iterator iter = std::find(sGLQ.begin(), sGLQ.end(), this);
            if (iter != sGLQ.end())
            {
                sGLQ.erase(iter);
            }
        }
    }
    virtual void updateGL() = 0;
};

//----------------------------------------------------------------------------
// Scoped depth state, and the named state groups used by the render passes
//----------------------------------------------------------------------------

class DXDepthTest
{
    // Enabled by default
public:
    // S24: depth_func never reaches a real GL call under DX_RENDER -
    // glDepthFuncToDX() translates it to a D3D11 comparison enum instead.
    DXDepthTest(bool depth_enabled, bool write_enabled = true, DXenum depth_func = DX_LEQUAL);

    ~DXDepthTest();

    bool mPrevDepthEnabled;
    DXenum mPrevDepthFunc;
    bool mPrevWriteEnabled;
private:
    static bool sDepthEnabled; // defaults to false
    static DXenum sDepthFunc; // defaults to DX_LESS
    static bool sWriteEnabled; // defaults to true
};

//----------------------------------------------------------------------------

class DXDefaultState
{
protected:
    DXStateDisable mBlend, mCullFace;
public:
    DXDefaultState()
        :
        // Disable
        mBlend(DX_BLEND),
        mCullFace(DX_CULL_FACE)
    { }
};

//----------------------------------------------------------------------------

class DXUIDefault
{
protected:
    // S24: DXState directly, not the deprecated DXStateEnable/DXStateDisable wrappers -
    // both are just DXState(state, ENABLED_STATE/DISABLED_STATE) under the hood.
    DXState mBlend;
    DXState mCullFace;
    DXDepthTest mDepthTest;
public:
    DXUIDefault()
        : mBlend(DX_BLEND, DXState::ENABLED_STATE),
          mCullFace(DX_CULL_FACE, DXState::DISABLED_STATE),
          mDepthTest(false, true, DX_LEQUAL)
    {}
};

//----------------------------------------------------------------------------

class DXPipelineState
{
protected:
    DXStateEnable mCullFace;
    DXDepthTest mDepthTest;
public:
    DXPipelineState()
        : mCullFace(DX_CULL_FACE),
          mDepthTest(true, true, DX_LEQUAL)
    { }
};

class DXPipelineAlphaState
{
protected:
    DXStateEnable mBlend;
public:
    DXPipelineAlphaState()
        : mBlend(DX_BLEND)
    { }
};

class DXPipelineSelectionState
{
protected:
    DXStateDisable mCullFace;
public:
    DXPipelineSelectionState()
        : mCullFace(DX_CULL_FACE)
    {}
};

class DXPipelineSkyBoxState
{
protected:
    DXStateDisable mCullFace;
    DXSquashToFarClip mSquashClip;
public:
    DXPipelineSkyBoxState();
   ~DXPipelineSkyBoxState();
};

class DXPipelineDepthTestSkyBoxState : public DXPipelineSkyBoxState
{
public:
    DXPipelineDepthTestSkyBoxState(bool depth_test, bool depth_write);

    DXDepthTest mDepth;
};

class DXPipelineBlendSkyBoxState : public DXPipelineDepthTestSkyBoxState
{
public:
    DXPipelineBlendSkyBoxState(bool depth_test, bool depth_write);
    DXStateEnable mBlend;
};

class DXStateTracker
{
protected:
    DXStateEnable mCullFace, mBlend;
public:
    DXStateTracker() :
        mCullFace(DX_CULL_FACE),
        mBlend(DX_BLEND)
    { }
};

// S24: LLGLFence/LLGLSyncFence (GL-only fence sync) removed; DX_RENDER's
// equivalent is DXQuery (see llviewerstats.cpp's checkGPUFrameCompletion()).

extern LLMatrix4 gDXObliqueProjectionInverse;

#endif // DX_DXSTATESCOPES_H

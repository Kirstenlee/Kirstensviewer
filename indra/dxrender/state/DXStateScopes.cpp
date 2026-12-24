/**
 * @file DXStateScopes.cpp
 * @brief Scoped render state guards, implementation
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

#include "DXStateScopes.h"
#include "DXRender.h"
#include "llplane.h"

#include "glm/glm.hpp"
#include <glm/gtc/matrix_access.hpp>
#include "glm/gtc/type_ptr.hpp"

#include "DXStateCache.h"
#include "DXDevice.h"
#include "DXUIBatch.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Implementation of the guards declared in DXStateScopes.h.
// glDepthFuncToDX() maps depth functions for reversed-Z.

bool DXDepthTest::sDepthEnabled = false;
DXenum DXDepthTest::sDepthFunc = DX_LESS; // OpenGL default
bool DXDepthTest::sWriteEnabled = true;

LLMatrix4 gDXObliqueProjectionInverse;

std::list<DXStateUpdate*> DXStateUpdate::sGLQ;

namespace
{
    // DX_* depth-func constants -> D3D11_COMPARISON_FUNC. DX_NEVER is first in
    // both enumerations but the underlying values aren't contiguous/matching,
    // so this is a real lookup, not an arithmetic remap.
    //
    // S24: LESS/LEQUAL <-> GREATER/GEQUAL are swapped from the "obvious"
    // direct mapping - the depth buffer stores near=1.0/far=0.0 (reversed-Z,
    // see kGLtoDXDepthRemap in DXRenderMatrix.cpp), so "passes if closer"
    // (DX_LESS/DX_LEQUAL) needs D3D11's GREATER/GREATER_EQUAL to match.
    // EQUAL/NOTEQUAL/ALWAYS/NEVER are direction-independent.
    D3D11_COMPARISON_FUNC glDepthFuncToDX(DXenum depth_func)
    {
        switch (depth_func)
        {
        case DX_NEVER:    return D3D11_COMPARISON_NEVER;
        case DX_LESS:     return D3D11_COMPARISON_GREATER;
        case DX_EQUAL:    return D3D11_COMPARISON_EQUAL;
        case DX_LEQUAL:   return D3D11_COMPARISON_GREATER_EQUAL;
        case DX_GREATER:  return D3D11_COMPARISON_LESS;
        case DX_NOTEQUAL: return D3D11_COMPARISON_NOT_EQUAL;
        case DX_GEQUAL:   return D3D11_COMPARISON_LESS_EQUAL;
        case DX_ALWAYS:   return D3D11_COMPARISON_ALWAYS;
        default:
            LL_WARNS("RenderState") << "Unmapped depth func 0x" << std::hex << depth_func << std::dec << LL_ENDL;
            return D3D11_COMPARISON_GREATER_EQUAL;
        }
    }

    // Mirrors applyDXState() above but for DXDepthTest (DXState.h) -
    // depth-enable/write-enable/depth-func are three independently-set GL
    // toggles (glEnable(GL_DEPTH_TEST)/glDepthMask()/glDepthFunc()) that
    // D3D11 bundles into one ID3D11DepthStencilState (see DXStateCache.h).
    // DXDepthTest already tracks all three as one unit internally
    // (sDepthEnabled/sWriteEnabled/sDepthFunc), so unlike blend state there's
    // no separate DXRender-side chokepoint needed - this is called directly
    // from the constructor/destructor with the full combination in hand.
    void applyDXDepthStencilState(bool depth_enabled, bool write_enabled, DXenum depth_func)
    {
        ID3D11DeviceContext* ctx = gDXDevice.getContext();
        D3D11_COMPARISON_FUNC func = glDepthFuncToDX(depth_func);
        ID3D11DepthStencilState* ds = DXStateCache::getDepthStencilState(depth_enabled, write_enabled, func);
        ctx->OMSetDepthStencilState(ds, 0);
        // KRLV_TOUCHPOINT-adjacent: lets DXStateCache::tagAttachmentStencil()
        // (@camtextures) later derive a matching stencil-enabled variant of
        // THIS exact depth config instead of guessing - see its header
        // comment in DXStateCache.h.
        DXStateCache::recordAppliedDepthStencilState(depth_enabled, write_enabled, func);
    }
}

DXRasterizerScope::DXRasterizerScope(DXenum state0, bool enabled0,
                                      DXenum state1, bool enabled1,
                                      DXenum state2, bool enabled2,
                                      DXenum state3, bool enabled3) :
    mCount(0)
{
    DXenum states[4] = { state0, state1, state2, state3 };
    bool enabled[4] = { enabled0, enabled1, enabled2, enabled3 };
    bool any_change = false;
    for (int i = 0; i < 4; ++i)
    {
        if (!states[i]) continue;
        bool was = DXState::isEnabled(states[i]);
        mEntries[mCount].state = states[i];
        mEntries[mCount].wasEnabled = was;
        ++mCount;
        if (was != enabled[i]) any_change = true;
    }
    if (any_change)
    {
        // Same flush discipline as DXState::setEnabled() - once for the whole
        // batch, not once per flag (that's the whole point of this class).
        gDX.flush();
        gDXUIBatch.flushPending();
        for (int i = 0; i < 4; ++i)
        {
            if (!states[i]) continue;
            DXState::stageState(states[i], enabled[i]);
        }
        gDX.applyDXRasterizerState();
    }
}

DXRasterizerScope::~DXRasterizerScope()
{
    bool any_change = false;
    for (int i = 0; i < mCount; ++i)
    {
        if (DXState::isEnabled(mEntries[i].state) != mEntries[i].wasEnabled)
        {
            any_change = true;
            break;
        }
    }
    if (any_change)
    {
        // Matches ~DXState() - flush only, no gDXUIBatch.flushPending() on the
        // restore path (same asymmetry, same reasoning, as the class it mirrors).
        gDX.flush();
        for (int i = 0; i < mCount; ++i)
        {
            DXState::stageState(mEntries[i].state, mEntries[i].wasEnabled);
        }
        gDX.applyDXRasterizerState();
    }
}

DXCullFace::DXCullFace(DXenum face) :
    mPrevFace(DXState::getCullFace())
{
    gDX.cullFace(face);
}

DXCullFace::~DXCullFace()
{
    gDX.cullFace(mPrevFace);
}

DXWireframeScope::DXWireframeScope() :
    mPrevActive(DXStateCache::sWireframeScopeActive)
{
    DXStateCache::sWireframeScopeActive = true;
    gDX.applyDXRasterizerState();
}

DXWireframeScope::~DXWireframeScope()
{
    DXStateCache::sWireframeScopeActive = mPrevActive;
    gDX.applyDXRasterizerState();
}

DXUserClipPlane::DXUserClipPlane(const LLPlane& p, const glm::mat4& modelview, const glm::mat4& projection, bool apply)
{
    mApply = apply;

    if (mApply)
    {
        mModelview = modelview;
        mProjection = projection;

        //flip incoming LLPlane to get consistent behavior compared to frustum culling
        setPlane(-p[0], -p[1], -p[2], -p[3]);
    }
}

void DXUserClipPlane::disable()
{
    if (mApply)
    {
        gDX.matrixMode(DXRender::MM_PROJECTION);
        gDX.popMatrix();
        gDX.matrixMode(DXRender::MM_MODELVIEW);
    }
    mApply = false;
}

void DXUserClipPlane::setPlane(F32 a, F32 b, F32 c, F32 d)
{
    const glm::mat4& P = mProjection;
    const glm::mat4& M = mModelview;

    glm::mat4 invtrans_MVP = glm::transpose(glm::inverse(P * M));
    glm::vec4 oplane(a, b, c, d);
    glm::vec4 cplane = invtrans_MVP * oplane;

    cplane /= fabs(cplane[2]); // Normalize such that depth is not scaled
    cplane[3] -= 1;

    if (cplane[2] < 0)
        cplane *= -1;

    auto suffix = glm::mat4(1.0f);
    suffix[2] = cplane; // Replace the third row with `cplane`

    glm::mat4 newP = suffix * P;

    mProjection = newP;  // Replace gDX's projection matrix manipulation
    mProjectionInverse = glm::transpose(glm::inverse(newP)); // Store the inverse directly
}

DXUserClipPlane::~DXUserClipPlane()
{
    disable();
}

DXDepthTest::DXDepthTest(bool depth_enabled, bool write_enabled, DXenum depth_func)
: mPrevDepthEnabled(sDepthEnabled), mPrevDepthFunc(sDepthFunc), mPrevWriteEnabled(sWriteEnabled)
{
    // stop_glerror(); // S24: removed - GPU stall in a hot constructor path (created/destroyed hundreds of times per frame).
    if (!depth_enabled)
    { // always disable depth writes if depth testing is disabled
      // GL spec defines this as a requirement, but some implementations allow depth writes with testing disabled
      // The proper way to write to depth buffer with testing disabled is to enable testing and use a depth_func of DX_ALWAYS
        write_enabled = false;
    }

    // S24: applyDXDepthStencilState() calls OMSetDepthStencilState()
    // immediately - without a flush first, geometry already queued under the
    // OLD depth state would be rasterized with the NEW one once it flushes.
    // DXDepthTest backs DXUIDefault (nearly every UI draw call) and is
    // constructed/destroyed hundreds of times per frame, so this is a real,
    // frequent risk.
    if (depth_enabled != sDepthEnabled || depth_func != sDepthFunc || write_enabled != sWriteEnabled)
    {
        // S24: also flush gDXUIBatch's separate pending queue - same
        // missing-flush hazard. Also keeps depth-tested HUD content from
        // merging into the same batch as non-depth-tested screen-space UI.
        gDX.flush();
        gDXUIBatch.flushPending();
        applyDXDepthStencilState(depth_enabled, write_enabled, depth_func);
        sDepthEnabled = depth_enabled;
        sDepthFunc = depth_func;
        sWriteEnabled = write_enabled;
    }
}

DXDepthTest::~DXDepthTest()
{
    // Same missing-flush issue as the constructor above - see its comment.
    if (sDepthEnabled != mPrevDepthEnabled || sDepthFunc != mPrevDepthFunc || sWriteEnabled != mPrevWriteEnabled)
    {
        gDX.flush();
        gDXUIBatch.flushPending();
        applyDXDepthStencilState(mPrevDepthEnabled, mPrevWriteEnabled, mPrevDepthFunc);
        sDepthEnabled = mPrevDepthEnabled;
        sDepthFunc = mPrevDepthFunc;
        sWriteEnabled = mPrevWriteEnabled;
    }
}

DXSquashToFarClip::DXSquashToFarClip()
{
    glm::mat4 proj = get_current_projection();
    setProjectionMatrix(proj, 0);
}

DXSquashToFarClip::DXSquashToFarClip(const glm::mat4& P, U32 layer)
{
    setProjectionMatrix(P, layer);
}

void DXSquashToFarClip::setProjectionMatrix(glm::mat4 projection, U32 layer)
{
    F32 depth = 0.99999f - 0.0001f * layer;

    glm::vec4 P_row_3 = glm::row(projection, 3) * depth;
    projection = glm::row(projection, 2, P_row_3);

    DXRender::eMatrixMode last_matrix_mode = gDX.getMatrixMode();

    gDX.matrixMode(DXRender::MM_PROJECTION);
    gDX.pushMatrix();
    gDX.loadMatrix(glm::value_ptr(projection));

    gDX.matrixMode(last_matrix_mode);
}

DXSquashToFarClip::~DXSquashToFarClip()
{
    DXRender::eMatrixMode last_matrix_mode = gDX.getMatrixMode();

    gDX.matrixMode(DXRender::MM_PROJECTION);
    gDX.popMatrix();

    gDX.matrixMode(last_matrix_mode);
}

// Sky box pipeline states (declared in DXState.h)
DXPipelineSkyBoxState::DXPipelineSkyBoxState()
: mCullFace(DX_CULL_FACE)
, mSquashClip()
{
}

DXPipelineSkyBoxState::~DXPipelineSkyBoxState()
{
}

DXPipelineDepthTestSkyBoxState::DXPipelineDepthTestSkyBoxState(bool depth_test, bool depth_write)
: DXPipelineSkyBoxState()
, mDepth(depth_test, depth_write, DX_LEQUAL)
{

}

DXPipelineBlendSkyBoxState::DXPipelineBlendSkyBoxState(bool depth_test, bool depth_write)
: DXPipelineDepthTestSkyBoxState(depth_test, depth_write)
, mBlend(DX_BLEND)
{
    gDX.setSceneBlendType(DXRender::BT_ALPHA);
}

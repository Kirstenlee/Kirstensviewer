/**
 * @file DXStateCache.h
 * @brief Cache of D3D11 blend, depth and rasterizer state objects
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
 */

#pragma once
#include <d3d11.h>
#include <cstdint>

// Caches ID3D11BlendState/ID3D11RasterizerState/ID3D11DepthStencilState
// objects process-wide. Scoped to what this codebase actually toggles rather
// than the full generality GL exposes. SamplerState caching exists
// separately (see DXSampler) - this class only covers blend/rasterizer/
// depth-stencil.
class DXStateCache
{
public:
    // GL blend enable/disable is a separate, independently-toggled piece of
    // state from the blend function (glBlendFunc) in GL's model - D3D11
    // bundles both into one ID3D11BlendState object instead. Callers (see
    // DXRender::applyDXBlendState(), DXRender.cpp - the only caller) are
    // responsible for gathering the *current* combination of all three
    // pieces (enabled, factors, color write mask) and passing them together
    // here, since any one of them can change independently of the others.
    // src/dst use D3D11_BLEND directly (DXRender::eBlendFactor maps onto it
    // 1:1 - see DXRender.cpp). write_mask matches
    // D3D11_COLOR_WRITE_ENABLE_* bit values. alpha_src/alpha_dst carry the
    // real current alpha-channel factors (DXRender::blendFunc()'s 2-factor
    // overload sets these equal to the color factors; the 4-factor overload
    // - glBlendFuncSeparate() equivalent, used by dxdrawpoolalpha.cpp for
    // glow/highlight blend states - sets them independently), rather than
    // always deriving them from src/dst.
    static ID3D11BlendState* getBlendState(bool enabled, D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND alpha_src, D3D11_BLEND alpha_dst, uint8_t write_mask);

    // enabled=true: cull back faces (D3D11_CULL_BACK, matching GL's default
    // glCullFace(GL_BACK) - this codebase doesn't override cull direction
    // commonly, so front-face culling is a documented gap, not handled).
    // enabled=false: D3D11_CULL_NONE.
    //
    // scissor_enabled matches DX_SCISSOR_TEST; D3D11 bundles ScissorEnable
    // into the rasterizer state object the same way it bundles cull mode.
    //
    // depth_clamp_enabled matches DX_DEPTH_CLAMP (used by
    // LLPipeline::renderShadow()'s shadow-map pass). D3D11's DepthClipEnable
    // is the inverse-sense equivalent: TRUE (GL depth-clamp off, the
    // default) clips as usual; FALSE (GL depth-clamp on) clamps depth
    // instead of clipping.
    //
    // glPolygonOffset(factor, units) has NO effect under DX_RENDER (it's a
    // statically-linked core-GL symbol with no dispatch-table entry, so
    // calling it with no live GL context silently no-ops). D3D11's
    // DepthBias/SlopeScaledDepthBias fields are the exact equivalent of GL's
    // units/factor. polygon_offset_units maps to the integer DepthBias
    // (rounded - both already tick in "smallest resolvable depth increment"
    // units, D3D11's field is just int-typed); polygon_offset_factor maps
    // directly to SlopeScaledDepthBias. (0.f, 0.f) is a true no-op in D3D11,
    // matching GL's polygon-offset-disabled state.
    //
    // wireframe_enabled: glPolygonMode(GL_FRONT_AND_BACK, GL_LINE) has no
    // D3D11 per-draw equivalent either - fill mode is a rasterizer-state
    // creation-time field (D3D11_FILL_WIREFRAME vs D3D11_FILL_SOLID). Note
    // D3D11 wireframe has no line-width control (always 1px, unlike GL's
    // glLineWidth() at the same call sites) - a real, smaller residual
    // visual gap.
    //
    // cull_front: GL's glCullFace(GL_FRONT) vs the default glCullFace(GL_BACK) - only matters
    // when cull_enabled is true. Tracked via DXState::getCullFace() (core/DXState.h/.cpp), read by
    // DXRender::applyDXRasterizerState(). Used by LLViewerJoint::render()'s hair/skirt "render
    // inside" pass (llviewerjoint.cpp) - previously always culled back faces regardless under
    // DX_RENDER, silently losing that pass's front-face cull (see git history for the fix).
    static ID3D11RasterizerState* getRasterizerState(bool cull_enabled, bool scissor_enabled, bool depth_clamp_enabled = false, float polygon_offset_factor = 0.f, float polygon_offset_units = 0.f, bool wireframe_enabled = false, bool cull_front = false);

    // True only while Develop > Rendering > Wireframe's real DX11 render span is active
    // (LLPipeline::renderGeomDeferred()/renderGeomPostDeferred()'s DX_RENDER brackets in
    // dxpipeline.cpp) - NOT the same as gUseWireframe itself. DX_CULL_FACE/DX_SCISSOR_TEST/
    // DX_DEPTH_CLAMP/POLYGON_OFFSET_* toggle constantly during normal rendering (every
    // DXStateEnable/DXStateDisable), each one forcing a full rasterizer-state rebuild via
    // DXRender::applyDXRasterizerState() - D3D11 bundles fill mode into that same object, unlike
    // GL's independent glPolygonMode(). Without this scope flag, wireframe mode got silently
    // clobbered back to solid fill by the very first unrelated cull/scissor toggle after being
    // set (which happens almost immediately - the first drawpool), well before anything actually
    // drew with it - the root cause of wireframe mode appearing completely non-functional despite
    // gUseWireframe itself toggling correctly.
    static bool sWireframeScopeActive;

    // Mirrors DXDepthTest (DXState.h) - depth_enabled/
    // write_enabled/func together, since D3D11 bundles them into one
    // ID3D11DepthStencilState object the same way it bundles blend state.
    //
    // stencil_write_enabled (default false, every pre-existing call site
    // unaffected): KRLV_TOUCHPOINT-adjacent - when true, the returned state
    // also has StencilEnable on, an always-pass compare, REPLACE-on-pass for
    // both faces, and a full write mask. It does NOT bake in a specific
    // stencil value - callers pass their own per-draw StencilRef straight to
    // OMSetDepthStencilState(state, ref) themselves (same call shape
    // DXUIBatch.cpp already uses for its own, unrelated stencil clipping on
    // a completely separate depth-stencil resource) - reusing ONE cached
    // state object with a varying ref is the cheap, idiomatic D3D11 pattern
    // for per-draw tagging, not a new state object per tag value. See
    // krlv/README.md's Camera section (@camtextures) for the real caller.
    static ID3D11DepthStencilState* getDepthStencilState(bool depth_enabled, bool write_enabled, D3D11_COMPARISON_FUNC func, bool stencil_write_enabled = false);

    // Called ONLY from applyDXDepthStencilState() (llgl.cpp), right after it
    // issues its own OMSetDepthStencilState - records the depth config that
    // is now REALLY active, and bumps a generation counter (same purpose as
    // getRTVGeneration()/bumpRTVGeneration() below, for the same class of
    // staleness hazard). tagAttachmentStencil() below reads this back
    // instead of guessing, so it always derives a stencil-enabled variant
    // that matches whatever the CURRENT DXDepthTest scope actually set,
    // not a hardcoded assumption.
    static void recordAppliedDepthStencilState(bool depth_enabled, bool write_enabled, D3D11_COMPARISON_FUNC func);

    // S24 : for code that sets depth-stencil state directly (the UI batch): bumps the
    // generation WITHOUT touching the recorded scope config, so the next
    // tagAttachmentStencil() reapplies the scope's depth state instead of trusting its skip cache.
    static void noteExternalDepthStencilChange();

    // S24 : the VS/PS pair last bound to the context. DXShaderProgram::bind()/unbind() and the
    // places that call VSSetShader/PSSetShader directly report here, so the draw-time guard
    // in DXVertexBuffer only re-issues them on a real desync.
    static void noteBoundShaderStages(ID3D11VertexShader* vs, ID3D11PixelShader* ps);
    static ID3D11VertexShader* getNotedVS();
    static ID3D11PixelShader* getNotedPS();

    // KRLV_TOUCHPOINT-adjacent: true only while @camtextures/@setcam_textures
    // has an active source - set once per frame, at the top of the deferred
    // geometry pass (DXPipeline::renderGeomDeferred(), via
    // KRlv::isCamTexturesActive()), not read/written per-batch. Callers
    // (pushBatch()/dxdrawpoolalpha.cpp/the GLTF batch path) check this
    // themselves before ever calling tagAttachmentStencil() below, so the
    // whole mechanism costs nothing when the restriction isn't active - see
    // krlv/README.md's Camera section.
    static bool sTagAttachmentStencilActive;

    // KRLV_TOUCHPOINT-adjacent: tags the upcoming draw call's stencil plane
    // with 1 (isAttachment=true - exempt from @camtextures blanking) or 0
    // (world geometry - eligible to be blanked). Derives a stencil-enabled
    // depth-stencil state matching whatever depth enable/write/func the
    // CURRENT DXDepthTest scope already established (via
    // recordAppliedDepthStencilState() above), rather than a hardcoded
    // guess - see that function's comment for why this matters. Skips the
    // OMSetDepthStencilState call when the ref is unchanged since the last
    // call through THIS function specifically, but only when nothing else
    // has touched depth-stencil state since (checked via the same
    // generation counter recordAppliedDepthStencilState() bumps) - a nested
    // DXDepthTest scope opening/closing between two batches (both
    // attachments, say) would otherwise silently reset stencil back off
    // without this function ever finding out, and the stale "ref unchanged"
    // skip would leave the SECOND batch's geometry wrongly untagged.
    static void tagAttachmentStencil(bool isAttachment);

    // Skips the IASetPrimitiveTopology() driver call when `topology` already
    // matches what's currently bound - mirrors DXShaderProgram.cpp's
    // sLastBoundVS/sLastBoundPS shader-bind cache. This app uses exactly one
    // D3D11 context (no deferred contexts), so a single process-wide
    // last-value is correct, not per-context state.
    //
    // ALL real IASetPrimitiveTopology call sites must go through this, not
    // call it directly, or the cache silently desyncs and a later "looks
    // unchanged" skip submits geometry with the WRONG topology. Live sites:
    // dxrender/DXVertexBuffer.cpp (drawRange/drawRangeFast/drawArrays),
    // newview/dxpipeline.cpp, dxrender/ui/DXUIBatch.cpp.
    static void setPrimitiveTopology(ID3D11DeviceContext* ctx, D3D11_PRIMITIVE_TOPOLOGY topology);

    // Monotonic counter, bumped from every real OMSetRenderTargets() call
    // site (DXRenderTarget::bindTarget()/bindBackBuffer(),
    // DXContext::beginFrame() - grep for call sites before adding a new one,
    // and bump here too). DXTexUnit stamps this value alongside its cached
    // SRV pointer and forces a real rebind if the generation has moved on
    // since, even if the SRV pointer still matches - closes a hazard where
    // D3D11 auto-unbinds an SRV when the same resource becomes a render
    // target.
    static uint64_t getRTVGeneration() { return sRTVGeneration; }
    static void bumpRTVGeneration() { ++sRTVGeneration; }

    // Releases every cached state object, and resets the topology cache
    // above - call on full renderer shutdown/device rebuild, since neither
    // survives a device reset.
    static void clear();

private:
    static uint64_t sRTVGeneration;
};

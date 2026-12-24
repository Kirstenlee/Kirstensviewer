/**
 * @file kveffectsgpu.cpp
 * @brief KV Effects chain as in-engine GPU passes (replaces the OpenCL CPU round trip)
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

#include "llviewerprecompiledheaders.h"

#include "kveffectsgpu.h"

#include "DXRenderTarget.h"
#include "dxpipeline.h"
#include "llviewercontrol.h"
#include "llviewershadermgr.h"

#include <algorithm>
#include <random>

// +--------------------------------------------------------------------------+
// | KVEffectsGPU - the KV effects as pixel passes                            |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | PASS HELPERS | EFFECTS | CHAIN                     |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE - history and scratch targets                                      |
// +--------------------------------------------------------------------------+

namespace
{
    DXRenderTarget sMotionHistory; // the previous output frame; survives between frames
    DXRenderTarget sEdgeMap;       // edge glow: the edge value per pixel (32-bit float, whole numbers)
    DXRenderTarget sEdgeSums;      // edge glow: edge values summed along rows

    // [S24] makes sure a target exists at the size and format wanted; a new one is cleared when asked (motion blur
    // history starts black, like the old history buffer)
    bool ensureTarget(DXRenderTarget& rt, U32 width, U32 height, DXGI_FORMAT format, bool clear)
    {
        if (rt.isComplete() && rt.getWidth() == width && rt.getHeight() == height)
        {
            return true;
        }
        rt.release();
        if (!rt.allocate(width, height, format))
        {
            return false;
        }
        if (clear)
        {
            rt.bindTarget(false);
            rt.clear(true, false);
            rt.flush();
        }
        return true;
    }
}

// [S24] frees everything held between frames
void KVEffectsGPU::releaseTargets()
{
    sMotionHistory.release();
    sEdgeMap.release();
    sEdgeSums.release();
}

// +--------------------------------------------------------------------------+
// | PASS HELPERS                                                             |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] one full-screen pass: dst = program(src [, second]); setup runs with the program bound, for its uniforms
    template <typename Setup>
    void screenPass(LLPipeline& pipeline, DXShaderProgram& program, DXRenderTarget* src, DXRenderTarget* dst,
        DXRenderTarget* second, Setup setup)
    {
        dst->bindTarget(false);
        program.bind();
        program.bindTexture(DXShaderLibrary::DEFERRED_DIFFUSE, src, false, DXTexUnit::TFO_POINT);
        if (second)
        {
            program.bindTexture(DXShaderLibrary::ALTERNATE_DIFFUSE_MAP, second, false, DXTexUnit::TFO_POINT);
        }
        setup(program);

        pipeline.mScreenTriangleVB->setBuffer();
        pipeline.mScreenTriangleVB->drawArrays(DXRender::TRIANGLES, 0, 3);

        program.unbind();
        dst->flush();
    }

    // [S24] the common case: one input, no uniforms
    void plainPass(LLPipeline& pipeline, DXShaderProgram& program, DXRenderTarget* src, DXRenderTarget* dst)
    {
        screenPass(pipeline, program, src, dst, nullptr, [](DXShaderProgram&) {});
    }
}

// +--------------------------------------------------------------------------+
// | EFFECTS - the settings each one reads and the passes it takes            |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] 0.3 R + 0.59 G + 0.11 B
    void runDesaturate(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        plainPass(pipeline, gKVEffectProgram[KVFX_DESATURATE], src, dst);
    }

    // [S24] 255 - RGB
    void runInvert(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        plainPass(pipeline, gKVEffectProgram[KVFX_INVERT], src, dst);
    }

    // [S24] contrast, hue, saturation, gamma and per-channel gain
    void runRgbControl(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        static LLCachedControl<F32> red(gSavedSettings, "RedControlKV");
        static LLCachedControl<F32> green(gSavedSettings, "GreenControlKV");
        static LLCachedControl<F32> blue(gSavedSettings, "BlueControlKV");
        static LLCachedControl<F32> boost(gSavedSettings, "BoostMultiplierKV");
        static LLCachedControl<F32> hue(gSavedSettings, "HueRotationKV");
        static LLCachedControl<F32> saturation(gSavedSettings, "SaturationControlKV");
        static LLCachedControl<F32> contrast(gSavedSettings, "ContrastMultiplierKV");
        static LLCachedControl<F32> gamma(gSavedSettings, "GammaCorrectionKV");

        static LLStaticHashedString rgb_gain("rgb_gain");
        static LLStaticHashedString rgb_adjust("rgb_adjust");
        screenPass(pipeline, gKVEffectProgram[KVFX_RGB_CONTROL], src, dst, nullptr, [&](DXShaderProgram& p)
        {
            p.uniform4f(rgb_gain, red, green, blue, boost);
            p.uniform4f(rgb_adjust, hue, saturation, contrast, gamma);
        });
    }

    // [S24] posterise plus dark edges
    void runCelShade(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        static LLCachedControl<U32> interval(gSavedSettings, "CelshadeInterval");
        static LLCachedControl<U32> shades(gSavedSettings, "CelnumShades");

        const int safeInterval = std::clamp((U32)interval, 32U, 255U);
        const int safeShades = std::clamp((U32)shades, 1U, 128U);
        const int shadeInterval = std::max(1, safeInterval / std::max(1, safeShades));
        const F32 lowVarianceThreshold = 15.f;

        static LLStaticHashedString cel_param("cel_param");
        screenPass(pipeline, gKVEffectProgram[KVFX_CEL_SHADE], src, dst, nullptr, [&](DXShaderProgram& p)
        {
            p.uniform4f(cel_param, (F32)shadeInterval, lowVarianceThreshold, 0.f, 0.f);
        });
    }

    // [S24] radial darkening
    void runVignette(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        const F32 intensity = gSavedSettings.getF32("VignetteIntensity");

        static LLStaticHashedString vig_param("vig_param");
        screenPass(pipeline, gKVEffectProgram[KVFX_VIGNETTE], src, dst, nullptr, [&](DXShaderProgram& p)
        {
            p.uniform4f(vig_param, intensity, 0.f, 0.f, 0.f);
        });
    }

    // [S24] Sobel edges, box blur and additive glow in three passes: the edge map, row sums, then column sums with the
    // glow applied (see kvEffectEdgeGlowF.hlsl); the result is written to dst
    bool runEdgeGlow(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        static LLCachedControl<F32> edgeSensitivity(gSavedSettings, "edgeSensitivity");
        static LLCachedControl<F32> glowIntensity(gSavedSettings, "edgeGlowIntensity");
        static LLCachedControl<F32> blurRadiusSetting(gSavedSettings, "edgeBlurRadius");

        const int radius = std::clamp((int)blurRadiusSetting, 0, 10);
        const U32 w = src->getWidth();
        const U32 h = src->getHeight();
        if (!ensureTarget(sEdgeMap, w, h, DXGI_FORMAT_R32_FLOAT, false)
            || (radius > 0 && !ensureTarget(sEdgeSums, w, h, DXGI_FORMAT_R32_FLOAT, false)))
        {
            return false;
        }

        static LLStaticHashedString eg_param("eg_param");
        auto setup = [&](DXShaderProgram& p)
        {
            p.uniform4f(eg_param, edgeSensitivity, glowIntensity, (F32)radius, 0.f);
        };

        screenPass(pipeline, gKVEffectProgram[KVFX_EDGE_MAP], src, &sEdgeMap, nullptr, setup);
        DXRenderTarget* sums = &sEdgeMap;
        if (radius > 0)
        {
            screenPass(pipeline, gKVEffectProgram[KVFX_EDGE_BLUR], &sEdgeMap, &sEdgeSums, nullptr, setup);
            sums = &sEdgeSums;
        }
        screenPass(pipeline, gKVEffectProgram[KVFX_EDGE_GLOW], src, dst, sums, setup);
        return true;
    }

    // [S24] green monochrome with block noise; the noise changes every frame
    void runNightVision(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        static LLCachedControl<F32> greenIntensity(gSavedSettings, "greenIntensity");
        static LLCachedControl<F32> brightnessBoost(gSavedSettings, "brightnessBoost");
        static LLCachedControl<U32> noiseScaleSetting(gSavedSettings, "noiseScale");

        const F32 dimFactor = 0.2f;
        const U32 noiseScale = (U32)std::max(1, (int)noiseScaleSetting);

        static std::random_device rd;
        static std::mt19937 rng(rd());
        const U32 seed = (U32)rng();

        static LLStaticHashedString nv_f("nv_f");
        static LLStaticHashedString nv_u("nv_u");
        screenPass(pipeline, gKVEffectProgram[KVFX_NIGHT_VISION], src, dst, nullptr, [&](DXShaderProgram& p)
        {
            p.uniform4f(nv_f, greenIntensity, brightnessBoost, dimFactor, 0.f);
            const U32 nv[4] = { seed, noiseScale, 0, 0 };
            p.uniform4uiv(nv_u, 1, nv);
        });
    }

    // [S24] blend with the previous output; the result then becomes the next frame's history. src is the current
    // frame; the blurred result is written to dst and copied into the history.
    bool runMotionBlur(LLPipeline& pipeline, DXRenderTarget* src, DXRenderTarget* dst)
    {
        static LLCachedControl<F32> blendFactor(gSavedSettings, "MotionBlurBlend");

        if (!ensureTarget(sMotionHistory, src->getWidth(), src->getHeight(), DXGI_FORMAT_R8G8B8A8_UNORM, true))
        {
            return false;
        }

        static LLStaticHashedString mb_param("mb_param");
        screenPass(pipeline, gKVEffectProgram[KVFX_MOTION_BLUR], src, dst, &sMotionHistory, [&](DXShaderProgram& p)
        {
            p.uniform4f(mb_param, blendFactor, 0.f, 0.f, 0.f);
        });
        DXPipeline::copyRenderTarget(pipeline, dst, &sMotionHistory);
        return true;
    }
}

// +--------------------------------------------------------------------------+
// | CHAIN                                                                    |
// +--------------------------------------------------------------------------+

// [S24] every program the enabled effects need has built
bool KVEffectsGPU::ready(int effectsMask)
{
    auto built = [](int program) { return gKVEffectProgram[program].isComplete(); };

    if ((effectsMask & DESATURATION) && !built(KVFX_DESATURATE)) return false;
    if ((effectsMask & INVERT) && !built(KVFX_INVERT)) return false;
    if ((effectsMask & RGB_CONTROL) && !built(KVFX_RGB_CONTROL)) return false;
    if ((effectsMask & CEL_SHADING) && !built(KVFX_CEL_SHADE)) return false;
    if ((effectsMask & VIGNETTE) && !built(KVFX_VIGNETTE)) return false;
    if ((effectsMask & EDGE_GLOW) && !(built(KVFX_EDGE_MAP) && built(KVFX_EDGE_BLUR) && built(KVFX_EDGE_GLOW))) return false;
    if ((effectsMask & NIGHT_VISION) && !built(KVFX_NIGHT_VISION)) return false;
    if ((effectsMask & MOTION_BLUR) && !built(KVFX_MOTION_BLUR)) return false;
    return true;
}

// [S24] each enabled effect reads src and writes dst, then the two swap, so the next effect sees this one's output
void KVEffectsGPU::apply(LLPipeline& pipeline, DXRenderTarget*& src, DXRenderTarget*& dst, int effectsMask)
{
    if (effectsMask & DESATURATION)
    {
        runDesaturate(pipeline, src, dst);
        std::swap(src, dst);
    }
    if (effectsMask & INVERT)
    {
        runInvert(pipeline, src, dst);
        std::swap(src, dst);
    }
    if (effectsMask & RGB_CONTROL)
    {
        runRgbControl(pipeline, src, dst);
        std::swap(src, dst);
    }
    if (effectsMask & CEL_SHADING)
    {
        runCelShade(pipeline, src, dst);
        std::swap(src, dst);
    }
    if (effectsMask & VIGNETTE)
    {
        runVignette(pipeline, src, dst);
        std::swap(src, dst);
    }
    if ((effectsMask & EDGE_GLOW) && runEdgeGlow(pipeline, src, dst))
    {
        std::swap(src, dst);
    }
    if (effectsMask & NIGHT_VISION)
    {
        runNightVision(pipeline, src, dst);
        std::swap(src, dst);
    }
    if ((effectsMask & MOTION_BLUR) && runMotionBlur(pipeline, src, dst))
    {
        std::swap(src, dst);
    }
}

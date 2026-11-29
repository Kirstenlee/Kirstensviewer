/**
 * @file kveffectsgpu.h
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

#pragma once

#include "stdtypes.h"

class LLPipeline;
class DXRenderTarget;

// +--------------------------------------------------------------------------+
// | Effect flags, one bit per effect (updateEffectMask() in dxpipeline.cpp   |
// | builds the mask from the UseDesaturation/UseInvert/... settings)         |
// +--------------------------------------------------------------------------+
enum EffectsFlags
{
    DESATURATION = 1 << 0,  // greyscale
    INVERT = 1 << 1,        // colour inversion
    CEL_SHADING = 1 << 2,   // posterise with dark edges
    VIGNETTE = 1 << 3,      // radial darkening
    EDGE_GLOW = 1 << 5,     // edge detection with glow
    NIGHT_VISION = 1 << 6,  // green night vision
    RGB_CONTROL = 1 << 7,   // contrast, hue, saturation, gamma, gain
    MOTION_BLUR = 1 << 8    // blend with the previous frame
};

// +--------------------------------------------------------------------------+
// | KVEffectsGPU - the eight KV effects as pixel passes on the DX11 device   |
// |                                                                          |
// | The effects used to run through OpenCL, which meant reading the frame    |
// | back to the CPU, uploading it, running the kernels, downloading it and   |
// | writing it back every frame. Here the frame never leaves the GPU. The    |
// | order is unchanged: desaturate, invert, RGB control, cel shade,          |
// | vignette, edge glow, night vision, motion blur.                          |
// +--------------------------------------------------------------------------+
class KVEffectsGPU
{
public:
    // [S24] true when every program the enabled effects need has built; otherwise the caller uses the OpenCL chain
    static bool ready(int effectsMask);

    // [S24] runs the enabled effects between the two post ping-pong targets; src and dst are swapped as the chain
    // runs, and src holds the result when this returns
    static void apply(LLPipeline& pipeline, DXRenderTarget*& src, DXRenderTarget*& dst, int effectsMask);

    // [S24] frees the history and scratch targets (screen buffer release, resize, device restore)
    static void releaseTargets();
};

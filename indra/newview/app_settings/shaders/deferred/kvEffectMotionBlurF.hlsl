/**
 * @file kvEffectMotionBlurF.hlsl
 * @brief KV Effects, motion blur (blend with the previous output frame) as a GPU pixel pass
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

// Replaces the OpenCL "motionBlur" kernel: output = current * blend + history * (1 - blend), truncated to a byte, with
// the current frame's alpha. The history is the previous frame's output, kept by the caller.

Texture2D diffuseRect : register(t0); // the current frame
Texture2D altDiffuseMap : register(t1); // the previous output

uniform float4 mb_param; // blend factor

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

float4 main(PSInput IN) : SV_Target
{
    int3 q = int3(int2(IN.position.xy), 0);
    float4 cur = diffuseRect.Load(q);
    float4 hist = altDiffuseMap.Load(q);

    float blend = mb_param.x;
    float3 c = round(cur.rgb * 255.0);
    float3 h = round(hist.rgb * 255.0);

    float3 result = clamp(floor(c * blend + h * (1.0 - blend)), 0.0, 255.0);
    return float4(result / 255.0, cur.a);
}

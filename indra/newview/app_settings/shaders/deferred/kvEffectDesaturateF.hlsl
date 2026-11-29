/**
 * @file kvEffectDesaturateF.hlsl
 * @brief KV Effects, desaturation (grayscale) as a GPU pixel pass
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

// Replaces the OpenCL "grayscale" kernel (kvopencl.cpp), which needed the frame read back to the CPU, uploaded,
// processed, downloaded and written back. Same maths on the same bytes: the display-encoded post buffer's RGB is
// replaced by 0.3 R + 0.59 G + 0.11 B and alpha is forced opaque. Runs between the two post ping-pong targets, so the
// frame never leaves the GPU.

Texture2D diffuseRect : register(t0);
SamplerState diffuseRectSampler : register(s0);

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

float4 main(PSInput IN) : SV_Target
{
    // vary_fragcoord is bottom-up (GL-style); DX texture row 0 is the top. The source is bound point-filtered, so this
    // lands exactly on the pixel's own texel.
    float2 uv = float2(IN.vary_fragcoord.x, 1.0 - IN.vary_fragcoord.y);
    float3 c = diffuseRect.SampleLevel(diffuseRectSampler, uv, 0).rgb;

    float g = dot(c, float3(0.3, 0.59, 0.11));
    return float4(g, g, g, 1.0);
}

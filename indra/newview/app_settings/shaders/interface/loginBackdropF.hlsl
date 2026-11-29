/**
 * @file /interface/loginBackdropF.hlsl
 * @brief Login backdrop, the pass that paints the login panel's ground: the sky target plus stars, vignette and dither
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

// Drawn as an ordinary UI quad (uiV.hlsl), so the UI's own matrices, scale and clipping apply. The sky target
// (loginBackdropSkyF.hlsl) is smaller than the window and only redrawn a few times a second; the stars are worked out
// here per screen pixel so they stay sharp, and the dither hides the steps of an 8-bit back buffer in the dark sky.

Texture2D diffuseMap : register(t0);
SamplerState diffuseMapSampler : register(s0);

#include "varying/uiVarying.hlsli"

// SV_Position first, as in uiF.hlsl, or the VS/PS interpolant registers mismatch.
struct PSInput
{
    float4 position : SV_Position;
    UIVarying varying;
};

uniform float4 backdrop_param; // x = time in seconds, y = backdrop height in pixels

uint hashU(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

float4 main(PSInput IN) : SV_Target
{
    // the quad's texcoord is 0,0 at its bottom left; the sky target's first row is its top
    float2 uv = IN.varying.vary_texcoord0;
    float3 colour = diffuseMap.Sample(diffuseMapSampler, float2(uv.x, 1.0 - uv.y)).rgb;

    // stars: at most one per cell of a grid that scales with the height, centred on a pixel
    float height_px = max(backdrop_param.y, 1.0);
    float cell_px = max(height_px / 44.0, 12.0);
    float2 cell = floor(IN.position.xy / cell_px);
    uint h = hashU((uint)(int)cell.x * 0x9E3779B1u ^ hashU((uint)(int)cell.y + 0x51u));
    uint h2 = hashU(h ^ 0x68bc21ebu);

    float2 at = 0.12 + 0.76 * float2((float)(h & 1023u), (float)((h >> 10) & 1023u)) * (1.0 / 1023.0);
    float2 centre = floor((cell + at) * cell_px) + 0.5;
    float mag = (float)((h >> 20) & 1023u) * (1.0 / 1023.0);
    mag = mag * mag * mag;
    float present = step((float)(h2 & 255u), 87.0);

    float radius = (0.9 + 1.0 * mag) * max(height_px / 1200.0, 1.0);
    float fall = saturate(1.0 - length(IN.position.xy - centre) / radius);
    float rate = 0.5 + 1.8 * (float)((h2 >> 8) & 255u) * (1.0 / 255.0);
    float phase = 6.2831853 * (float)((h2 >> 16) & 255u) * (1.0 / 255.0);
    float twinkle = 0.74 + 0.26 * sin(backdrop_param.x * rate + phase);
    float star = present * fall * fall * (0.10 + 0.90 * mag) * twinkle;

    // fainter low in the sky and behind the bright parts of a curtain
    float luma = dot(colour, float3(0.2126, 0.7152, 0.0722));
    star *= (0.25 + 0.75 * smoothstep(0.0, 0.5, uv.y)) * saturate(1.0 - 2.2 * luma);
    float3 tint = lerp(float3(0.78, 0.86, 1.0), float3(1.0, 0.94, 0.84), (float)((h2 >> 24) & 255u) * (1.0 / 255.0));
    colour += tint * (0.9 * star);

    // edges a little darker, each axis on its own so a very wide window is not dimmed more
    float2 e = abs(uv * 2.0 - 1.0);
    e *= e;
    e *= e;
    colour *= (1.0 - 0.22 * e.x) * (1.0 - 0.18 * e.y);

    // half a step of ordered noise
    float n = frac(52.9829189 * frac(dot(IN.position.xy, float2(0.06711056, 0.00583715))));
    colour += (n - 0.5) * (1.0 / 255.0);

    return float4(saturate(colour), 1.0);
}

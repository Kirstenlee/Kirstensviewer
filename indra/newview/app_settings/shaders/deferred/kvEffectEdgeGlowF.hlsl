/**
 * @file kvEffectEdgeGlowF.hlsl
 * @brief KV Effects, edge glow (Sobel edges, box blur, additive glow) as three GPU pixel passes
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

// Replaces the OpenCL "edgeGlow" kernel. That kernel recomputed the Sobel edge value for every pixel of a
// (2r+1) x (2r+1) window around every pixel, up to 441 edge evaluations per pixel at the largest radius. The edge value
// is the same wherever it is used, so it is computed once per pixel (stage 0), summed along rows (stage 1) and then down
// columns while the glow is applied (stage 2). The sums are whole numbers in 32-bit floats, so the average, which the
// old kernel took with integer division, comes out identical.
//
// KV_EDGE_STAGE is injected per program: 0 edge map, 1 horizontal sum, 2 vertical sum and glow.

#ifndef KV_EDGE_STAGE
#define KV_EDGE_STAGE 0
#endif

Texture2D diffuseRect : register(t0); // stage 0 and 2: the image; stage 1: the edge map
Texture2D altDiffuseMap : register(t1); // stage 2: the row sums (or the edge map itself when there is no blur)

uniform float4 eg_param; // edge sensitivity, glow intensity, blur radius (whole number, 0 to 10)

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

#if KV_EDGE_STAGE == 0

int redByte(int2 q)
{
    return (int)round(diffuseRect.Load(int3(q, 0)).x * 255.0);
}

float4 main(PSInput IN) : SV_Target
{
    int2 p = int2(IN.position.xy);

    uint wu, hu;
    diffuseRect.GetDimensions(wu, hu);

    float edge = 0.0;
    if (p.x >= 1 && p.y >= 1 && p.x < (int)wu - 1 && p.y < (int)hu - 1)
    {
        int tl = redByte(p + int2(-1, -1));
        int tc = redByte(p + int2(0, -1));
        int tr = redByte(p + int2(1, -1));
        int ml = redByte(p + int2(-1, 0));
        int mr = redByte(p + int2(1, 0));
        int bl = redByte(p + int2(-1, 1));
        int bc = redByte(p + int2(0, 1));
        int br = redByte(p + int2(1, 1));

        int gx = -tl + tr - 2 * ml + 2 * mr - bl + br;
        int gy = -tl - 2 * tc - tr + bl + 2 * bc + br;

        int magnitude = (int)sqrt((float)(gx * gx + gy * gy));
        edge = (float)min(255, (int)(eg_param.x * (float)magnitude));
    }
    return float4(edge, 0.0, 0.0, 1.0);
}

#elif KV_EDGE_STAGE == 1

float4 main(PSInput IN) : SV_Target
{
    int2 p = int2(IN.position.xy);
    int m = (int)eg_param.z;

    float sum = 0.0;
    for (int dx = -m; dx <= m; ++dx)
    {
        sum += diffuseRect.Load(int3(p + int2(dx, 0), 0)).r;
    }
    return float4(sum, 0.0, 0.0, 1.0);
}

#else

float4 main(PSInput IN) : SV_Target
{
    int2 p = int2(IN.position.xy);
    float4 src = diffuseRect.Load(int3(p, 0));

    uint wu, hu;
    diffuseRect.GetDimensions(wu, hu);
    int m = (int)eg_param.z;
    int borderSize = m + 1;

    float4 outColor = src;

    // pixels within the blur radius of the border are left alone
    if (!(p.x < borderSize || p.y < borderSize || p.x >= (int)wu - borderSize || p.y >= (int)hu - borderSize))
    {
        float total = 0.0;
        for (int dy = -m; dy <= m; ++dy)
        {
            total += altDiffuseMap.Load(int3(p + int2(0, dy), 0)).r;
        }

        uint count = (uint)((2 * m + 1) * (2 * m + 1));
        int blurredEdge = (int)((uint)round(total) / count);
        int glowAmount = (int)(eg_param.y * (float)blurredEdge);

        int3 bytes = int3(round(src.rgb * 255.0));
        int3 result = min(int3(255, 255, 255), bytes + glowAmount) & 255;
        outColor = float4((float3)result / 255.0, src.a);
    }
    return outColor;
}

#endif

/**
 * @file kvEffectNightVisionF.hlsl
 * @brief KV Effects, night vision (green monochrome with block noise) as a GPU pixel pass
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

// Replaces the OpenCL "nightVision" kernel with the same byte arithmetic and the same integer hash for the block noise.

Texture2D diffuseRect : register(t0);

uniform float4 nv_f; // green intensity, brightness boost, dim factor
uniform uint4 nv_u;  // noise seed, noise block size

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

float4 main(PSInput IN) : SV_Target
{
    int2 p = int2(IN.position.xy);
    float4 src = diffuseRect.Load(int3(p, 0));
    float3 bytes = round(src.rgb * 255.0);

    // greyscale and green tint, each truncated to a byte as the old kernel's uchar stores did
    float grayscale = floor(0.3 * bytes.x + 0.59 * bytes.y + 0.11 * bytes.z);
    float greenTint = floor(clamp(nv_f.x * grayscale + nv_f.y, 0.0, 255.0));

    float3 rgb = float3(nv_f.z * greenTint, greenTint, nv_f.z * greenTint);

    // block noise from a spatial hash, wrapped every 256 blocks
    uint noiseScale = max(nv_u.y, 1u);
    uint blockX = ((uint)p.x / noiseScale) & 255u;
    uint blockY = ((uint)p.y / noiseScale) & 255u;

    uint hash = blockX;
    hash = hash * 1103515245u + blockY;
    hash = hash * 48271u + nv_u.x;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;

    float noise = (float)((int)(hash % 101u) - 50);

    float3 result = floor(clamp(rgb + noise, 0.0, 255.0));
    return float4(result / 255.0, src.a);
}

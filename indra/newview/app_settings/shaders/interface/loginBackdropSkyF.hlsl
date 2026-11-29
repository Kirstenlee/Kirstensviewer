/**
 * @file /interface/loginBackdropSkyF.hlsl
 * @brief Login backdrop, the night sky and its curtains of light, drawn into a reduced-size target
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

// Everything is laid out in units of the backdrop's height, with x measured from the middle, so a wider window shows
// more sky instead of a stretched one. The curtains come from lattice noise, which does not repeat across the width.
// Stars, vignette and dither are added at full size by loginBackdropF.hlsl.

uniform float4 sky_param; // x = time in seconds, y = width / height

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

uint hashU(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

// 0..1 at a whole number
float lattice(int i, uint seed)
{
    return (float)(hashU((uint)i * 0x9E3779B1u + seed) & 0xFFFFu) * (1.0 / 65535.0);
}

// smooth 0..1 noise along a line
float noise1(float x, uint seed)
{
    float cell = floor(x);
    float f = x - cell;
    int i = (int)cell;
    float u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    return lerp(lattice(i, seed), lattice(i + 1, seed), u);
}

// one curtain: a bright lower edge that sways, with rays fading upwards from it
float3 curtain(float x, float y, float t, float base, float strength, float3 low, float3 high, uint seed)
{
    float sway = noise1(x * 0.55 + t * 0.021, seed) + 0.5 * noise1(x * 1.3 - t * 0.034, seed + 1u);
    float edge = base + 0.20 * (sway / 1.5 - 0.5) + 0.03 * (noise1(x * 2.9 + t * 0.06, seed + 2u) - 0.5);

    // how active this stretch of the curtain is, and the fine vertical rays within it
    float k = noise1(x * 1.7 + t * 0.045, seed + 3u) * noise1(x * 0.6 - t * 0.027, seed + 4u);
    k = smoothstep(0.05, 0.55, k);
    float rays = lerp(0.6, 1.0, noise1(x * 30.0 + t * 0.09, seed + 5u)) * lerp(0.75, 1.0, noise1(x * 9.0 - t * 0.05, seed + 6u));

    float len = 0.16 + 0.34 * k;
    float d = y - edge;
    float up = saturate(1.0 - d / len);
    float profile = d >= 0.0 ? up * up * (0.35 + 0.65 * up) : smoothstep(-0.05, 0.0, d);

    float breathe = 0.85 + 0.15 * sin(t * 0.13 + (float)seed);
    float3 colour = lerp(low, high, saturate(d / len));
    return colour * (strength * breathe * (0.25 + 0.75 * k) * rays * profile);
}

float4 main(PSInput IN) : SV_Target
{
    // vary_fragcoord.y is 1 at the top of the target
    float2 uv = IN.vary_fragcoord;
    float x = (uv.x - 0.5) * sky_param.y;
    float y = uv.y;
    float t = sky_param.x;

    float3 colour = lerp(float3(0.027, 0.075, 0.122), float3(0.016, 0.031, 0.094), y);
    float low_sky = 1.0 - y;
    colour += float3(0.012, 0.045, 0.040) * (low_sky * low_sky * low_sky);

    float3 light = curtain(x, y, t, 0.52, 0.36, float3(0.20, 1.00, 0.52), float3(0.10, 0.55, 0.95), 11u);
    light += curtain(x + 7.3, y, t, 0.40, 0.24, float3(0.10, 0.90, 0.78), float3(0.30, 0.38, 1.00), 37u);
    light += curtain(x - 4.1, y, t, 0.62, 0.20, float3(0.55, 0.32, 1.00), float3(0.95, 0.25, 0.70), 71u);

    // overlapping curtains ease towards a ceiling instead of clipping
    colour += 1.0 - exp(-1.5 * light);

    return float4(colour, 1.0);
}

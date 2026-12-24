/**
 * @file /interface/loginBackdropF.hlsl
 * @brief Login backdrop for Eldr: an ember grid running to a horizon, with a striped sun, ridges, stars and sparks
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

// Drawn as an ordinary UI quad (uiV.hlsl), so the UI's own matrices, scale and clipping apply. Everything is worked
// out per screen pixel: the grid's lines are too fine for a smaller target. Sizes are laid out for a 700 pixel high
// window and grow with it.

#include "varying/uiVarying.hlsli"

// SV_Position first, as in uiF.hlsl, or the VS/PS interpolant registers mismatch.
struct PSInput
{
    float4 position : SV_Position;
    UIVarying varying;
};

uniform float4 backdrop_param; // x = time in seconds, y = backdrop height in pixels, z = width in pixels

static const float3 GROUND = float3(0.012, 0.020, 0.039);
static const float3 EMBER = float3(1.000, 0.541, 0.165);
static const float3 ROSE = float3(1.000, 0.176, 0.333);
static const float3 GOLD = float3(1.000, 0.827, 0.420);

uint hashU(uint x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

// 0..1 for a whole number
float chance(int i, uint seed)
{
    return (float)(hashU((uint)i * 0x9E3779B1u + seed) & 0xFFFFu) * (1.0 / 65535.0);
}

// coverage of a line of width w at distance d, both in pixels
float core(float d, float w)
{
    return saturate(w * 0.5 + 0.5 - d) * saturate(w + 0.25);
}

// a line with its two soft halos
float3 glowLine(float3 colour, float3 ink, float d, float w, float alpha)
{
    float a = alpha * (core(d, w) + 0.40 * core(d, w * 2.6) + 0.18 * core(d, w * 6.0));
    return lerp(colour, ink, saturate(a));
}

// height of a ridge above the horizon at x (0..1 across), and its slope in pixels per pixel
float2 ridge(float x, int layer, float2 size)
{
    float seg = x * 40.0;
    int i = (int)floor(seg);
    float h[2];
    for (int k = 0; k < 2; ++k)
    {
        float at = (float)(i + k) / 40.0;
        float edge = pow(abs(at - 0.5) * 2.0, 1.6);
        h[k] = chance(i + k + layer * 91, 7u) * edge * size.y * (0.20 - 0.07 * (float)layer);
    }
    return float2(lerp(h[0], h[1], frac(seg)), (h[1] - h[0]) * 40.0 / size.x);
}

float4 main(PSInput IN) : SV_Target
{
    // p is in pixels from the top left
    float2 uv = IN.varying.vary_texcoord0;
    float2 size = float2(max(backdrop_param.z, 1.0), max(backdrop_param.y, 1.0));
    float2 p = float2(uv.x, 1.0 - uv.y) * size;
    float t = backdrop_param.x;
    float px = max(size.y / 700.0, 1.0);
    float horizon = floor(size.y * 0.54) + 0.5;
    float mid = size.x * 0.5;

    float3 colour = GROUND;

    // stars above the horizon, one to a cell at most
    float cell_px = max(size.y / 12.0, 24.0);
    float2 cell = floor(p / cell_px);
    uint h = hashU((uint)(int)cell.x * 0x9E3779B1u ^ hashU((uint)(int)cell.y + 0x51u));
    float2 star_at = floor((cell + 0.15 + 0.7 * float2((float)(h & 1023u), (float)((h >> 10) & 1023u)) / 1023.0) * cell_px) + 0.5;
    if (star_at.y < horizon * 0.9)
    {
        float twinkle = 0.25 + 0.45 * abs(sin(t * 0.6 + (float)((h >> 20) & 255u)));
        colour = lerp(colour, float3(0.81, 0.89, 1.0), twinkle * core(length(p - star_at), 1.5 * px));
    }

    // the glow on the horizon
    float reach = length(p - float2(mid, horizon)) / (size.x * 0.45);
    if (reach < 1.0)
    {
        float k = saturate(reach / 0.35);
        float3 tint = lerp(EMBER, ROSE, k);
        float alpha = reach < 0.35 ? lerp(0.40, 0.133, k) : 0.133 * (1.0 - (reach - 0.35) / 0.65);
        colour = lerp(colour, tint, alpha);
    }

    // the sun, cut by stripes that drift and thicken towards its foot
    float radius = size.y * 0.17;
    float above = horizon - p.y;
    float disc = saturate(radius - length(p - float2(mid, horizon)) + 0.5) * step(0.0, above);
    if (disc > 0.0)
    {
        float3 face = lerp(GOLD, ROSE, saturate(1.0 - above / radius));
        for (int i = 0; i < 7; ++i)
        {
            float k = ((float)i + frac(t * 0.35)) / 7.0;
            float top = horizon - radius * (1.0 - k);
            float thick = (1.0 + k * 5.0) * px;
            face = lerp(face, GROUND, saturate(p.y - top + 0.5) * saturate(top + thick - p.y + 0.5));
        }
        colour = lerp(colour, face, disc);
    }

    // two ridges, the nearer one lower
    if (above > -8.0 * px)
    {
        for (int layer = 0; layer < 2; ++layer)
        {
            float2 r = ridge(uv.x, layer, size);
            float d = (above - r.x) / sqrt(1.0 + r.y * r.y);
            colour = lerp(colour, GROUND, saturate(0.5 - d) * step(0.0, above));
            colour = glowLine(colour, layer != 0 ? EMBER : ROSE, abs(d), px, layer != 0 ? 0.7 : 0.45);
        }
    }

    // the floor: depth z is 1 at the near edge, x counts lanes from the middle
    float below = p.y - horizon;
    if (below > 0.5)
    {
        float fall = size.y * 0.62;
        float lane_px = size.x * 0.256;
        float z = fall / below;
        float x = (p.x - mid) * z / lane_px;

        // lanes: distance to the nearest whole x, measured across the line on screen
        float nearest = round(x);
        if (abs(nearest) <= 14.0 && z <= 24.0 && z >= 1.0)
        {
            float2 slope = float2(z / lane_px, -x / below);
            colour = glowLine(colour, ROSE, abs(x - nearest) / length(slope), px, 0.55);
        }

        // cross lines rolling towards the viewer
        float off = frac(t * 2.2);
        float i0 = floor(z - 1.0 + off);
        for (int k = 0; k < 2; ++k)
        {
            float zl = 1.0 + i0 + (float)k - off;
            if (zl < 0.9 || zl > 24.0)
            {
                continue;
            }
            float d = abs(p.y - (horizon + fall / zl));
            colour = glowLine(colour, EMBER, d, max(0.6, 2.4 / zl) * px, min(1.0, 3.2 / zl));
        }
    }

    // haze where the floor meets the sky, with the horizon line over it
    float haze = saturate(1.0 - abs(p.y - (horizon + size.y * 0.02)) / (size.y * 0.045));
    colour = lerp(colour, GROUND, 0.95 * haze);
    colour = glowLine(colour, EMBER, abs(p.y - horizon), 1.2 * px, 0.9);

    // sparks rising, one to a column so that each pixel only has to look at its own
    float column_px = size.x / 70.0;
    int column = (int)floor(p.x / column_px);
    float life = frac(t * (0.05 + chance(column, 11u) * 0.08) + chance(column, 13u));
    float2 spark = float2(((float)column + 0.2 + 0.6 * chance(column, 17u) + 0.15 * sin(t + (float)column)) * column_px,
                          size.y * (1.0 - life));
    float2 half_size = float2(1.0, 1.0 + 1.5 * chance(column, 19u)) * px;
    float2 reach_px = saturate(half_size + 0.5 - abs(p - spark));
    colour = lerp(colour, (uint)column % 3u != 0u ? EMBER : GOLD, reach_px.x * reach_px.y * (1.0 - life) * 0.9);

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

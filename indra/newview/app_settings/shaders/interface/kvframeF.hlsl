/**
 * @file /interface/kvframeF.hlsl
 * @brief S24 window frame shader, pixel stage: ground, title strip, outline, shadow and glow (vertex stage: kvshapeV)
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

uniform float4 kvf_box;       // window half width, half height, corner size (pixels), 1 for a chamfer
uniform float4 kvf_place;     // quad centre from the window centre (pixels)
uniform float4 kvf_top;
uniform float4 kvf_middle;
uniform float4 kvf_bottom;
uniform float4 kvf_accent;    // rgb, glow strength
uniform float4 kvf_edge;      // outline, top left
uniform float4 kvf_edge2;     // outline, bottom right
uniform float4 kvf_shadow;    // offset right, offset down, softness, strength
uniform float4 kvf_mark;      // title strip height, top line height, rule strength

uniform float4 kvf_blur;      // uv per pixel x, y, 1 when frosted

Texture2D kvf_back : register(t8);
SamplerState kvf_sampler : register(s8);

// SV_Position first, to match the vertex stage's registers
struct PSInput
{
    float4 position : SV_Position;
    float2 local : TEXCOORD0;
};

float frame_distance(float2 p)
{
    float2 half_size = kvf_box.xy;
    float size = kvf_box.z;
    if (kvf_box.w > 0.5)
    {
        float2 q = abs(p) - half_size;
        float square = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
        return max(square, (q.x + q.y + size) * 0.7071);
    }
    float2 r = abs(p) - half_size + size;
    return length(max(r, 0.0)) + min(max(r.x, r.y), 0.0) - size;
}

// paint a colour over what is there, by how much of the pixel it covers
float4 over(float4 under, float4 colour, float coverage)
{
    float a = colour.a * coverage;
    float total = a + under.a * (1.0 - a);
    return float4((colour.rgb * a + under.rgb * under.a * (1.0 - a)) / max(total, 0.0001), total);
}

// the screen behind, softened: two rings of taps in a small mip, dimmed so it stays behind the window
float3 frosted(float2 pixel)
{
    float2 uv = pixel * kvf_blur.xy;
    float3 sum = kvf_back.SampleLevel(kvf_sampler, uv, 3.5).rgb * 2.0;
    for (int i = 0; i < 8; ++i)
    {
        float angle = 0.785398 * i;
        sum += kvf_back.SampleLevel(kvf_sampler, uv + float2(cos(angle), sin(angle)) * 10.0 * kvf_blur.xy, 3.5).rgb;
        sum += kvf_back.SampleLevel(kvf_sampler, uv + float2(cos(angle + 0.3927), sin(angle + 0.3927)) * 22.0 * kvf_blur.xy, 4.0).rgb;
    }
    return sum / 18.0 * 0.6;
}

float4 main(PSInput IN) : SV_Target
{
    float2 p = IN.local + kvf_place.xy;
    float d = frame_distance(p);
    float inside = saturate(0.5 - d);

    // outside the window: the shadow, then the glow
    float cast = frame_distance(p - float2(kvf_shadow.x, -kvf_shadow.y));
    float4 colour = float4(0.0, 0.0, 0.0, kvf_shadow.w * (1.0 - smoothstep(-kvf_shadow.z, kvf_shadow.z, cast)) * (1.0 - inside));
    colour = over(colour, float4(kvf_accent.rgb, kvf_accent.a), exp(-max(d, 0.0) / 5.0) * (1.0 - inside));

    // the ground: tinted at the top and bottom, darkest through the middle
    float up = saturate((p.y + kvf_box.y) / (2.0 * kvf_box.y));
    float4 ground = up < 0.3 ? lerp(kvf_bottom, kvf_middle, up / 0.3)
        : up > 0.7 ? lerp(kvf_middle, kvf_top, (up - 0.7) / 0.3) : kvf_middle;
    float depth = kvf_box.y - p.y;    // pixels below the top edge
    if (depth < kvf_mark.x)
    {
        ground.rgb = lerp(ground.rgb, float3(0.45, 0.55, 0.75), 0.09);
        if (kvf_blur.z > 0.5) { ground.rgb = lerp(ground.rgb, kvf_accent.rgb, 0.14); }
    }
    if (kvf_mark.x > 0.0 && abs(depth - kvf_mark.x) < 0.5)
    {
        ground = over(ground, float4(kvf_accent.rgb, 1.0), kvf_mark.z);
    }
    if (depth < kvf_mark.y)
    {
        ground = float4(kvf_accent.rgb, max(ground.a, kvf_edge.a > 0.0 ? 1.0 : 0.9));
    }
    if (kvf_blur.z > 0.5)
    {
        colour = over(colour, float4(frosted(IN.position.xy), 1.0), inside);
        // see-through levels still tell, within a range that keeps the window colour and its text
        ground.rgb = lerp(ground.rgb, kvf_accent.rgb, 0.05);
        ground.a = lerp(0.6, 0.82, saturate(ground.a));
        if (depth < kvf_mark.x) { ground.a = 0.86; }
    }
    colour = over(colour, ground, inside);

    float across = saturate(0.5 + 0.5 * (p.x / kvf_box.x - p.y / kvf_box.y) * 0.5);
    float4 edge = lerp(kvf_edge, kvf_edge2, across);
    colour = over(colour, edge, saturate(1.0 - abs(d + 0.5)));

    clip(colour.a - 0.001);
    return colour;
}

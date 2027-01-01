/**
 * @file /deferred/blurLightF.hlsl
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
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

/*[EXTRA_CODE_HERE]*/

struct PSInput
{
    // S24: needs explicit SV_Position, or VS/PS register binding shifts - see uiF.hlsl.
    float4 position : SV_Position;

    float2 vary_fragcoord : TEXCOORD0;
};

// t0-t3/s0-s3 reserved by deferredUtil.hlsl (attached below) - moved this
// file's own texture to t7/s7, same free-slot convention established for
// the point/spot-light shader family (pointLightF/spotLightF/etc.).
uniform Texture2D lightMap : register(t7);
uniform SamplerState lightMapSampler : register(s7);

uniform float dist_factor;
uniform float blur_size;
uniform float2 delta;

// screen_res is also declared (and used) by deferredUtil.hlsl, grouped
// there with inv_proj under one guard - this file never references
// inv_proj by name, but getPosition() (called below, implemented in
// deferredUtil.hlsl) uses it internally, so it's still genuinely needed
// by this shader instance. Must declare BOTH names here under the same
// guard, matching the paired set exactly - guarding only screen_res would
// let this block's #define silently skip deferredUtil.hlsl's later
// declaration of inv_proj too, leaving it completely undeclared (the
// exact self-inflicted split-guard mistake from earlier this session).
#ifndef LL_INV_PROJ_DECLARED
#define LL_INV_PROJ_DECLARED
uniform float2 screen_res;
uniform float4x4 inv_proj;
#endif
uniform float3 kern[4];
uniform float kern_scale;

// S24 : temporal resolve, second (vertical) pass only. calcAmbientOcclusion()'s noise is screen
// locked, so last frame's value is blended into the AO channel (green); shadows pass through.
// The history is held to the range of this frame's accepted samples, or it trails behind movers.
Texture2D historyMap : register(t8);
SamplerState historyMapSampler : register(s8);
uniform float temporal_weight; // history share; 0 in the first pass
uniform float4x4 inv_modelview_delta;
uniform float4x4 last_projection_matrix;

float4 getPosition(float2 pos_screen);
float4 getNorm(float2 pos_screen);

float4 main(PSInput IN) : SV_Target
{
    float2 tc = IN.vary_fragcoord.xy;
    float4 norm = getNorm(tc);
    float3 pos = getPosition(tc).xyz;
    // S24: tc must stay unflipped - getNorm()/getPosition() expect raw
    // screen-space input and do their own internal GL-vs-D3D11 flip;
    // lightMap.Sample() needs the flip applied inline at each call site.
    float4 ccol = lightMap.Sample(lightMapSampler, float2(tc.x, 1.0 - tc.y)).rgba;

    float2 dlt = kern_scale * delta / (1.0 + norm.xy * norm.xy);
    dlt /= max(-pos.z * dist_factor, 1.0);

    float2 defined_weight = kern[0].xy;
    float4 col = float4(defined_weight.xyxx * ccol);
    float ao_min = ccol.g;
    float ao_max = ccol.g;

    float pointplanedist_tolerance_pow2 = pos.z * pos.z * 0.00005;

    tc *= screen_res;
    float tc_mod = 0.5 * (tc.x + tc.y);
    tc_mod -= floor(tc_mod);
    tc_mod *= 2.0;
    tc += ((tc_mod - 0.5) * kern[1].z * dlt * 0.5);

    float3 k[7];
    k[0] = kern[0];
    k[2] = kern[1];
    k[4] = kern[2];
    k[6] = kern[3];
    k[1] = (k[0] + k[2]) * 0.5f;
    k[3] = (k[2] + k[4]) * 0.5f;
    k[5] = (k[4] + k[6]) * 0.5f;

    for (int i = 1; i < 7; i++)
    {
        float2 samptc = tc + k[i].z * dlt * 2.0;
        samptc /= screen_res;
        float3 samppos = getPosition(samptc).xyz;
        float d = dot(norm.xyz, samppos.xyz - pos.xyz);
        // S24: position-distance alone isn't enough to reject a back-face sample on thin
        // geometry - a point just behind a thin wall can land within pointplanedist_tolerance_pow2
        // of the front face's own position even though it's a different surface facing the
        // opposite way, leaking that surface's shadow/AO value through. Require the sample's
        // normal to roughly face the same way as the center pixel's too.
        float3 sampnorm = getNorm(samptc).xyz;
        if (d * d <= pointplanedist_tolerance_pow2 && dot(norm.xyz, sampnorm) > 0.0)
        {
            float4 s = lightMap.Sample(lightMapSampler, float2(samptc.x, 1.0 - samptc.y));
            col += s * k[i].xyxx;
            defined_weight += k[i].xy;
            ao_min = min(ao_min, s.g);
            ao_max = max(ao_max, s.g);
        }
    }

    // S24: renamed loop variable (was also "i") - HLSL's for-loop variable
    // scope leaks into the enclosing block (unlike C++'s own for-scope),
    // so reusing "i" here conflicted with the loop above (warning X3078).
    for (int j = 1; j < 7; j++)
    {
        float2 samptc = tc - k[j].z * dlt * 2.0;
        samptc /= screen_res;
        float3 samppos = getPosition(samptc).xyz;
        float d = dot(norm.xyz, samppos.xyz - pos.xyz);
        // S24: same back-face rejection as the loop above - see its comment.
        float3 sampnorm = getNorm(samptc).xyz;
        if (d * d <= pointplanedist_tolerance_pow2 && dot(norm.xyz, sampnorm) > 0.0)
        {
            float4 s = lightMap.Sample(lightMapSampler, float2(samptc.x, 1.0 - samptc.y));
            col += s * k[j].xyxx;
            defined_weight += k[j].xy;
            ao_min = min(ao_min, s.g);
            ao_max = max(ao_max, s.g);
        }
    }

    col /= float4(defined_weight.xyxx);

    if (temporal_weight > 0.0)
    {
        // where this surface was on screen last frame
        float4 clip_last = mul(last_projection_matrix, mul(inv_modelview_delta, float4(pos, 1.0)));
        if (clip_last.w > 0.0)
        {
            float2 uv_last = (clip_last.xy / clip_last.w) * 0.5 + 0.5;
            if (all(uv_last >= 0.0) && all(uv_last <= 1.0))
            {
                float history = historyMap.SampleLevel(historyMapSampler, float2(uv_last.x, 1.0 - uv_last.y), 0).g;
                col.g = lerp(col.g, clamp(history, ao_min, ao_max), temporal_weight);
            }
        }
    }

    return max(col, float4(0, 0, 0, 0));
}

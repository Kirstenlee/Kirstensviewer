/**
 * @file /deferred/pointLightF.hlsl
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

// t0-t3/s0-s3 reserved by deferredUtil.hlsl, t4-t6/s4-s6 by
// gbufferUtil.hlsl (moved there - see its own comment, it used to
// collide with deferredUtil.hlsl at t0-t2 until this was found),
// t10-t15/s10-s15 by shadowUtil.hlsl - t7/s7 confirmed free.
Texture2D lightFunc : register(t7);
SamplerState lightFuncSampler : register(s7);

// color/size are also declared by deferredUtil.hlsl ("light params",
// used there by its own projected-light helper functions) - genuinely the
// same "current light's color/size" uniform, set once per draw regardless
// of which light-type helper ends up reading it, not a rename candidate
// since C++ likely binds this uniform by this exact name. Include-guarded,
// same reasoning as classic_mode.
#ifndef LL_LIGHT_COLOR_SIZE_DECLARED
#define LL_LIGHT_COLOR_SIZE_DECLARED
uniform float3 color;
uniform float size;
#endif
uniform float falloff;

// S24: RenderLocalLightMinRadius fix - `size` above is the FLOORED reach bound (also what
// sizes the drawn box mesh, see pointLightV.hlsl), used only for the outer discard/box extent.
// `falloff_radius` is the light's TRUE authored radius, used for the real falloff curve so a
// small light's near-field brightness is no longer distorted by the floor. Between the two, a
// soft two-ended "reach glow" tail (zero at both ends, see main() below) lets the light's glow
// genuinely extend out to the floor distance without touching its authored intensity.
uniform float falloff_radius;
uniform float reach_glow_strength;

// S24: real-time point/omni light shadow - uploaded by
// DXPipeline::setupPointLightShadow() per-light (idx>=0 only when this
// specific light currently holds the 1 shadow slot). sampleCubeShadow() is
// defined in shadowUtil.hlsl (POINT_SHADOW-guarded - compiles to an always-1.0
// stub when RenderPointLightShadows is off, see llviewershadermgr.cpp).
uniform int point_shadow_idx;
uniform float point_shadow_fade;
float sampleCubeShadow(float3 pos, float3 light_center, float2 pos_screen);

// screen_res/inv_proj are also declared by deferredUtil.hlsl, grouped
// together there under the same guard - reuse it here.
#ifndef LL_INV_PROJ_DECLARED
#define LL_INV_PROJ_DECLARED
uniform float2 screen_res;
uniform float4x4 inv_proj;
#endif
uniform float4 viewport;

// classic_mode is also declared by deferredUtil.hlsl/atmosphericsFuncs.hlsl
// (independent attach conditions, neither implies the other) - same
// include-guard reasoning as every other classic_mode fix this session.
#ifndef LL_CLASSIC_MODE_DECLARED
#define LL_CLASSIC_MODE_DECLARED
uniform int classic_mode;
#endif

void calcHalfVectors(float3 lv, float3 n, float3 v, out float3 h, out float3 l, out float nh, out float nl, out float nv, out float vh, out float lightDist);
float calcLegacyDistanceAttenuation(float distance, float falloff_val);
float4 getNorm(float2 screenpos);
float4 getPosition(float2 pos_screen);
float2 getScreenCoord(float4 clip);
float3 srgb_to_linear(float3 c);
void pbrPunctual(float3 diffuseColor, float3 specularColor,
                    float perceptualRoughness,
                    float metallic,
                    float3 n,
                    float3 v,
                    float3 l,
                    out float nl,
                    out float3 diff,
                    out float3 spec);

// GBufferInfo is defined for real in gbufferUtil.hlsl (attached AFTER this
// file, per the fixed concatenation order) - this forward declaration
// needs the type visible already, same shape as PBRMix/TerrainMix.
#ifndef LL_GBUFFERINFO_DECLARED
#define LL_GBUFFERINFO_DECLARED
struct GBufferInfo
{
    float4 albedo;
    float3 normal;
    float4 specular;
    float envIntensity;
    float gbufferFlag;
    float4 emissive;
};
#endif

GBufferInfo getGBuffer(float2 screenpos);

#include "varying/pointLightVarying.hlsli"

// S24: SV_Position semantic required here, or every subsequent VS/PS interpolant register
// shifts (see uiF.hlsl) - applies to every bare-Varying PS input, not just this one.
struct PSInput
{
    float4 position : SV_Position;
    PointLightVarying varying;
};

float4 main(PSInput IN) : SV_Target
{
    float3 final_color = float3(0, 0, 0);
    float2 tc = getScreenCoord(IN.varying.vary_fragcoord);
    float3 pos = getPosition(tc).xyz;
    GBufferInfo gb = getGBuffer(tc);
    float3 n = gb.normal;
    float3 diffuse = gb.albedo.rgb;
    float4 spec = gb.specular;
    float3 lv = IN.varying.trans_center.xyz - pos;
    float3 h, l, v = -normalize(pos);
    float nh, nl, nv, vh, lightDist;
    calcHalfVectors(lv, n, v, h, l, nh, nl, nv, vh, lightDist);
    if (lightDist >= size) discard;

    // S24: RenderLocalLightMinRadius fix - inside the light's TRUE radius, the real legacy
    // falloff curve (unchanged, now keyed on falloff_radius instead of the floored `size`).
    // Beyond it and out to `size` (today's floored reach bound), a soft two-ended bump -
    // zero at falloff_radius, zero again at size, peaking in between - adds a tasteful glow
    // extension without ever changing the light's authored near-field brightness. When
    // size==falloff_radius (floor <= true radius) the band is empty and this is a no-op,
    // identical to today's unfloored behavior.
    float dist_atten;
    if (lightDist <= falloff_radius)
    {
        float dist = lightDist / falloff_radius;
        dist_atten = calcLegacyDistanceAttenuation(dist, falloff);
    }
    else
    {
        float band = max(size - falloff_radius, 1e-4);
        float t = saturate((lightDist - falloff_radius) / band);
        float bump = 4.0 * t * (1.0 - t);
        float center_atten = calcLegacyDistanceAttenuation(0.0, falloff);
        dist_atten = bump * center_atten * reach_glow_strength;
    }

    // S24: real-time point/omni light shadow - same "shadow += fade, clamp"
    // convention as spotLightF.hlsl's "shadow" term (crossfades toward fully-lit
    // as this light's slot fades out/in rather than popping).
    if (point_shadow_idx >= 0)
    {
        float shadow = sampleCubeShadow(pos, IN.varying.trans_center.xyz, tc);
        shadow = clamp(shadow + point_shadow_fade, 0.0, 1.0);
        dist_atten *= shadow;
    }

    if (GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_HAS_PBR))
    {
        float3 orm = spec.rgb;
        float perceptualRoughness = orm.g;
        float metallic = orm.b;
        float3 f0 = float3(0.04, 0.04, 0.04);
        float3 baseColor = diffuse.rgb;
        // S24: *(1.0-f0) term required to match GLSL - see spotLightF.hlsl's copy.
        float3 diffuseColor = baseColor.rgb * (float3(1.0, 1.0, 1.0) - f0);
        diffuseColor *= 1.0 - metallic;
        float3 specularColor = lerp(f0, baseColor.rgb, metallic);
        float3 intensity = dist_atten * color * 3.25;
        float nl2 = 0; float3 diffPunc, specPunc;
        pbrPunctual(diffuseColor, specularColor, perceptualRoughness, metallic, n.xyz, v, normalize(lv), nl2, diffPunc, specPunc);
        final_color += intensity * clamp(nl2 * (diffPunc + specPunc), 0.0, 10.0);
    }
    else
    {
        // S24: dead code - calcHalfVectors() above already clamps nl to [1e-6, 1.0], so
        // this can never be true. Kept as documentation; see multiPointLightF.hlsl for the
        // analogous hard-cutoff popping issue this path happens not to have.
        if (nl < 0.0) discard;
        diffuse = srgb_to_linear(diffuse);
        spec.rgb = srgb_to_linear(spec.rgb);
        float lit = nl * dist_atten;
        final_color = color.rgb * lit * diffuse;
        if (spec.a > 0.0)
        {
            lit = min(nl * 6.0, 1.0) * dist_atten;
            // S24 : x^5 as three multiplies, not pow()
            float fres_base = abs(1 - vh);
            float fres_base2 = fres_base * fres_base;
            float fres = fres_base2 * fres_base2 * fres_base * 0.4 + 0.5;
            float gtdenom = 2 * nh;
            float gt = max(0, min(gtdenom * nv / vh, gtdenom * nl / vh));
            if (nh > 0.0)
            {
                float scol = fres * lightFunc.SampleLevel(lightFuncSampler, float2(nh, spec.a), 0).r * gt / (nh * nl);
                final_color += lit * scol * color.rgb * spec.rgb;
            }
        }
        if (dot(final_color, final_color) <= 0.0) discard;
    }
    float final_scale = (classic_mode > 0) ? 0.9 : 1.0;
    return float4(max(final_color * final_scale, 0.0), 0.0);
}

/**
 * @file /deferred/softenLightF.hlsl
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

#define FLT_MAX 3.402823466e+38

// M_PI is also declared (and actually used) by deferredUtil.hlsl, always
// attached alongside this file - this copy was unused here (only ever
// referenced at its own declaration), same dead-code shape as
// spotLightF.hlsl's copy - deleted, not guarded.

// t0-t3/s0-s3 reserved by deferredUtil.hlsl, t4-t6/s4-s6 by
// gbufferUtil.hlsl (both attached here via isDeferred+hasFullGBuffer) -
// moved this file's own textures to t7/t8, same reasoning as the other
// light shaders' register moves.
#if defined(HAS_SUN_SHADOW) || defined(HAS_SSAO)
Texture2D lightMap : register(t7);
SamplerState lightMapSampler : register(s7);
#endif

Texture2D lightFunc : register(t8);
SamplerState lightFuncSampler : register(s8);

uniform float blur_size;
uniform float blur_fidelity;

#if defined(HAS_SSAO)
uniform float ssao_irradiance_scale;
uniform float ssao_irradiance_max;
#endif

// Inputs
// clipPlane is also declared (and actually used) by globalF.hlsl, always
// attached alongside this file - this copy was unused here (only ever
// referenced at its own declaration), same dead-code shape as this
// session's other cleanups - deleted, not guarded.
// env_mat is also declared (and actually used) by reflectionProbeF.hlsl
// (via applyGlossEnv()/applyLegacyEnv()) - this copy is dead in both the
// original GLSL and this port (declared, never referenced) - confirmed
// via grep of both softenLightF.glsl and this file. Deleted, not guarded.
uniform float3x3  ssao_effect_mat;

// sun_dir/moon_dir are also declared (and actually used) by shadowUtil.hlsl
// - unlike clipPlane/waterPlane above/below, THIS copy is genuinely used too
// (main()'s light_dir selection), so this is a real dual-use duplicate like
// color/size, not dead code - include-guarded instead of deleted.
#ifndef LL_SUN_MOON_DIR_DECLARED
#define LL_SUN_MOON_DIR_DECLARED
uniform float3 sun_dir;
uniform float3 moon_dir;
#endif

// sun_up_factor/classic_mode are also declared by atmosphericsFuncs.hlsl/
// deferredUtil.hlsl (both attached here via hasAtmospherics/isDeferred) -
// include-guarded, same reasoning as every other classic_mode/
// sun_up_factor fix this session.
#ifndef LL_SUN_UP_FACTOR_DECLARED
#define LL_SUN_UP_FACTOR_DECLARED
uniform int sun_up_factor;
#endif
#ifndef LL_CLASSIC_MODE_DECLARED
#define LL_CLASSIC_MODE_DECLARED
uniform int classic_mode;
#endif

struct PSInput
{
    // SV_Position must be declared first in PSInput to match VS output register order - see uiF.hlsl.
    float4 position : SV_Position;

    float2 vary_fragcoord : TEXCOORD0;
};

// inv_proj/screen_res are also declared by deferredUtil.hlsl (grouped
// together there under one guard) - reuse it here.
#ifndef LL_INV_PROJ_DECLARED
#define LL_INV_PROJ_DECLARED
uniform float4x4 inv_proj;
uniform float2 screen_res;
#endif

float4 getNorm(float2 pos_screen);
float4 getPositionWithDepth(float2 pos_screen, float depth);

void calcAtmosphericVarsLinear(float3 inPositionEye, float3 norm, float3 light_dir, out float3 sunlit, out float3 amblit, out float3 atten, out float3 additive);
float3  atmosFragLightingLinear(float3 l, float3 additive, float3 atten);
float3  scaleSoftClipFragLinear(float3 l);

// reflection probe interface
void sampleReflectionProbes(inout float3 ambenv, inout float3 glossenv,
    float2 tc, float3 pos, float3 norm, float glossiness, float metallic, bool transparent, float3 amblit_linear);
void sampleReflectionProbesLegacy(inout float3 ambenv, inout float3 glossenv, inout float3 legacyenv,
        float2 tc, float3 pos, float3 norm, float glossiness, float envIntensity, bool transparent, float3 amblit_linear);
void applyGlossEnv(inout float3 color, float3 glossenv, float4 spec, float3 pos, float3 norm);
void applyLegacyEnv(inout float3 color, float3 legacyenv, float4 spec, float3 pos, float3 norm, float envIntensity);
float getDepth(float2 pos_screen);

float3 linear_to_srgb(float3 c);
float3 srgb_to_linear(float3 c);

// waterPlane is also declared (and used) by deferredUtil.hlsl (already
// guarded there via LL_WATERPLANE_DECLARED, from the earlier Water Shader
// fix) - this copy was unused here (only ever referenced at its own
// declaration), dead code - deleted, not guarded.

// Guarded: reflectionProbeF.hlsl (always co-attached here) also declares this.
#ifndef LL_CUBE_SNAPSHOT_DECLARED
#define LL_CUBE_SNAPSHOT_DECLARED
uniform int cube_snapshot;
#endif

// sky_hdr_scale is also declared (and actually used) by atmosphericsF.hlsl -
// genuinely dual-use (this file's own body reads it directly at the
// SKIP_ATMOS branch below), same reasoning as sun_dir/moon_dir above -
// include-guarded rather than left bare.
#ifndef LL_SKY_HDR_SCALE_DECLARED
#define LL_SKY_HDR_SCALE_DECLARED
uniform float sky_hdr_scale;
#endif

void calcHalfVectors(float3 lv, float3 n, float3 v, out float3 h, out float3 l, out float nh, out float nl, out float nv, out float vh, out float lightDist);
void calcDiffuseSpecular(float3 baseColor, float metallic, inout float3 diffuseColor, inout float3 specularColor);

float3 pbrBaseLight(float3 diffuseColor,
                  float3 specularColor,
                  float metallic,
                  float3 pos,
                  float3 norm,
                  float perceptualRoughness,
                  float3 light_dir,
                  float3 sunlit,
                  float scol,
                  float3 radiance,
                  float3 irradiance,
                  float3 colorEmissive,
                  float ao,
                  float3 additive,
                  float3 atten);

// See pointLightF.hlsl's comment - GBufferInfo is also defined for real in
// gbufferUtil.hlsl, attached after this file's own text. Include guarded
// so whichever copy concatenates first wins.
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
float3 clampHDRRange(float3 color);

void adjustIrradiance(inout float3 irradiance, float ambocc)
{
    // use sky settings ambient or irradiance map sample, whichever is brighter
    //irradiance = max(amblit_linear, irradiance);

#if defined(HAS_SSAO)
    irradiance = lerp(mul(ssao_effect_mat, min(irradiance.rgb*ssao_irradiance_scale, float3(ssao_irradiance_max, ssao_irradiance_max, ssao_irradiance_max))), irradiance.rgb, ambocc);
#endif
}

float4 main(PSInput IN) : SV_Target
{
    float2  tc           = IN.vary_fragcoord.xy;
    float depth        = getDepth(tc.xy);
    float4  pos          = getPositionWithDepth(tc, depth);

    GBufferInfo gb = getGBuffer(tc);

    float3 colorEmissive = gb.emissive.rgb;
    float envIntensity = gb.envIntensity;
    float3  light_dir   = (sun_up_factor == 1) ? sun_dir : moon_dir;

    float4 baseColor     = gb.albedo;
    float4 spec        = gb.specular; // NOTE: PBR linear Emissive

    // S24 : only the PBR and legacy branches below use the shadow/AO sample and the atmospherics; the HDRI and WL-sky
    // branches (sky pixels) never read them, so they are fetched only for pixels that need them. A gradient Sample
    // cannot sit inside a dynamic branch, hence SampleLevel at mip 0 (lightMap is a screen-sized target with one mip).
    const bool needs_lighting = GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_HAS_PBR)
        || !(GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_HAS_HDRI) || GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_SKIP_ATMOS));

    float2 scol_ambocc = float2(1.0, 1.0);
    float3 sunlit = float3(0, 0, 0);
    float3 amblit = float3(0, 0, 0);
    float3 additive = float3(0, 0, 0);
    float3 atten = float3(0, 0, 0);

    [branch]
    if (needs_lighting)
    {
#if defined(HAS_SUN_SHADOW) || defined(HAS_SSAO)
        // Same texture-origin flip as getGBuffer()/getDepth() (gbufferUtil.hlsl/deferredUtil.hlsl).
        scol_ambocc = lightMap.SampleLevel(lightMapSampler, float2(IN.vary_fragcoord.x, 1.0 - IN.vary_fragcoord.y), 0).rg;
#endif
        calcAtmosphericVarsLinear(pos.xyz, gb.normal, light_dir, sunlit, amblit, additive, atten);

        if (classic_mode > 0)
            sunlit *= 1.35;
    }

#if defined(HAS_SUN_SHADOW)
    float scol       = scol_ambocc.r;
#else
    float scol = 1.0;
#endif
#if defined(HAS_SSAO)
    float ambocc     = scol_ambocc.g;
#else
    float ambocc = 1.0;
#endif

    float3  color = float3(0, 0, 0);
    float bloom = 0.0;

    float3 sunlit_linear = sunlit;
    float3 amblit_linear = amblit;

    float3  radiance  = float3(0, 0, 0);

    float4 frag_color;

    if (GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_HAS_PBR))
    {
        float3 orm = spec.rgb;
        float perceptualRoughness = orm.g;
        float metallic = orm.b;
        float ao = orm.r;

        float3  irradiance = amblit_linear;

        // PBR IBL
        float gloss      = 1.0 - perceptualRoughness;

        sampleReflectionProbes(irradiance, radiance, tc, pos.xyz, gb.normal, gloss, metallic, false, amblit_linear);

        adjustIrradiance(irradiance, ambocc);

        float3 diffuseColor;
        float3 specularColor;
        calcDiffuseSpecular(baseColor.rgb, metallic, diffuseColor, specularColor);

        float3 v = -normalize(pos.xyz);
        color = pbrBaseLight(diffuseColor, specularColor, metallic, v, gb.normal, perceptualRoughness, light_dir, sunlit_linear, scol, radiance, irradiance, colorEmissive, ao, additive, atten);
    }
    else if (GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_HAS_HDRI))
    {
        // actual HDRI sky, just copy color value
        color = colorEmissive.rgb;
    }
    else if (GET_GBUFFER_FLAG(gb.gbufferFlag, GBUFFER_FLAG_SKIP_ATMOS))
    {
        //should only be true of WL sky, port over base color value and scale for fake HDR
#if defined(HAS_EMISSIVE)
        color = colorEmissive.rgb;
#else
        color = baseColor.rgb;
#endif
        color = srgb_to_linear(color);
        color *= sky_hdr_scale;
    }
    else
    {
        // legacy shaders are still writng sRGB to gbuffer
        baseColor.rgb = srgb_to_linear(baseColor.rgb);

        // For legacy surfaces, baseColor.a indicates fullbright (skip shadows)
        scol = max(scol, baseColor.a);

        spec.rgb = srgb_to_linear(spec.rgb);

        float da          = clamp(dot(gb.normal, light_dir.xyz), 0.0, 1.0);

        float3 irradiance = amblit;
        float3 glossenv = float3(0, 0, 0);
        float3 legacyenv = float3(0, 0, 0);

        sampleReflectionProbesLegacy(irradiance, glossenv, legacyenv, tc, pos.xyz, gb.normal, spec.a, envIntensity, false, amblit_linear);

        adjustIrradiance(irradiance, ambocc);

        // apply lambertian IBL only (see pbrIbl)
        color.rgb = irradiance;

        if (classic_mode > 0)
        {
            da = pow(abs(da),1.2);
            float3 sun_contrib = float3(min(da, scol), min(da, scol), min(da, scol));

            color.rgb = srgb_to_linear(color.rgb * 0.9 + (linear_to_srgb(sun_contrib) * sunlit_linear * 0.7));
            sunlit_linear = srgb_to_linear(sunlit_linear);
        }
        else
        {
            float3 sun_contrib = min(da, scol) * sunlit_linear;
            color.rgb += sun_contrib;
        }

        color.rgb *= baseColor.rgb;

        float3 refnormpersp = reflect(pos.xyz, gb.normal);

        if (spec.a > 0.0)
        {
            float3  lv = light_dir.xyz;
            float3  h, l, v = -normalize(pos.xyz);
            float nh, nl, nv, vh, lightDist;
            float3 n = gb.normal;
            calcHalfVectors(lv, n, v, h, l, nh, nl, nv, vh, lightDist);

            if (nl > 0.0 && nh > 0.0)
            {
                float lit = min(nl*6.0, 1.0);

                float sa = nh;
                // S24 : x^5 as three multiplies, not pow()
                float fres_base = abs(1 - vh);
                float fres_base2 = fres_base * fres_base;
                float fres = fres_base2 * fres_base2 * fres_base * 0.4+0.5;
                float gtdenom = 2 * nh;
                float gt = max(0,(min(gtdenom * nv / vh, gtdenom * nl / vh)));

                scol *= fres*lightFunc.SampleLevel(lightFuncSampler, float2(nh, spec.a), 0).r*gt/(nh*nl);
                color.rgb += lit*scol*sunlit_linear.rgb*spec.rgb;
            }

            // add radiance map
            applyGlossEnv(color, glossenv, spec, pos.xyz, gb.normal);

        }

        color.rgb = lerp(color.rgb, baseColor.rgb, baseColor.a);

        if (envIntensity > 0.0)
        {  // add environment map
            applyLegacyEnv(color, legacyenv, spec, pos.xyz, gb.normal, envIntensity);
        }
   }

    //color.r = classic_mode > 0 ? 1.0 : 0.0;
    float final_scale = 1;
    if (classic_mode > 0)
        final_scale = 1.1;

    frag_color.rgb = clampHDRRange(color.rgb * final_scale); //output linear since local lights will be added to this shader's results
    frag_color.a = 0.0;

    return frag_color;
}

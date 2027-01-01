/**
 * @file /deferred/reflectionProbeF.hlsl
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

// S24: per-pixel multi-probe blend, ported from /deferred/reflectionProbeF.glsl -
// nearest-probe bucket search (refBucket, depth-indexed), box/sphere influence-volume
// intersection, distance+angular attenuation weighting, automatic-vs-manual probe
// blending, neighbor-probe blending. SSR (doProbeSample()/sampleReflectionProbesLegacy()'s
// #ifdef SSR blocks, tapScreenSpaceReflection() body in screenSpaceReflUtil.hlsl) included.
//
// Still NOT ported (unrelated features):
//   - Hero probes (#if defined(HERO_PROBES) - mirrors) - tapHeroProbe() is
//     kept as the original's own unconditional empty-body fallback (matches
//     the GLSL's own "#else" branch when HERO_PROBES isn't defined), so the
//     call sites in doProbeSample()/sampleReflectionProbesLegacy() don't
//     need touching if hero probes are added later - the cbuffer's own
//     heroBox/heroSphere/heroShape/heroMipCount/heroProbeCount fields ARE
//     still declared (layout must match llsphereprobes.h's
//     ReflectionProbeData struct exactly - this is a direct byte-level
//     constant-buffer upload, not name-based reflection), just never read.
//   - Debug volume visualization (sphereIntersectDebug/boxIntersectDebug/
//     debugTapRefMap/the real sampleReflectionProbesDebug body) - kept as
//     the existing "show nothing" stub, a decorative debug-overlay feature,
//     not the actual reflection math.
//
// S24: register(b1), not b0 - b0 is always the auto-generated $Globals cbuffer for this
// shader's top-level "uniform" declarations (LLRender's hardcoded
// VSSetConstantBuffers(0,...)/PSSetConstantBuffers(0,...), llrender.cpp). This cbuffer's
// field order/types must byte-match llsphereprobes.h's ReflectionProbeData struct
// exactly - float4x4/float4/int4 pack the same as std140 mat4/vec4/ivec4.

#define FLT_MAX 3.402823466e+38
#define MAX_REFMAP_COUNT 256

TextureCube environmentMap : register(t9);
SamplerState environmentMapSampler : register(s9);

// S24: t16/t17 SRV slots (ps_5_0 SRV slots go up to t127, so plenty of room). Both textures
// reuse environmentMapSampler (s9) rather than declaring their own s16/s17 - unlike SRV
// slots, D3D11 pixel-shader SAMPLER slots are hard-capped at 16 (s0-s15), so s16/s17 don't
// exist. Safe to share since all three are cubemap-shaped, bound CLAMP+TRILINEAR
// (DXSampler::getOrCreate(2,2)) - same fix as pbrterrainF.hlsl's identical bug class.
TextureCubeArray reflectionProbes : register(t16);
TextureCubeArray irradianceProbes : register(t17);

// S24: tapScreenSpaceReflection()'s body lives in screenSpaceReflUtil.hlsl (always
// co-attached whenever SSR is defined). sceneMap reuses environmentMapSampler (s9) rather
// than a new sampler slot - same D3D11 s0-s15 cap reasoning as reflectionProbes/
// irradianceProbes above; t19 is the next free SRV slot after t16/t17.
#ifdef SSR
float tapScreenSpaceReflection(int totalSamples, float2 tc, float3 viewPos, float3 n, inout float4 collectedColor, Texture2D source, SamplerState sourceSampler, float glossiness);
Texture2D sceneMap : register(t19);

// S24: tunable, not a hardcoded `glossiness >= 0.9` literal.
// screenSpaceReflUtil.hlsl's own vignette (`clamp(glossiness*3-1.7,0,1)`) already fades
// SSR out below ~0.567.
#ifndef LL_SSR_GLOSS_DECLARED
#define LL_SSR_GLOSS_DECLARED
uniform float ssrGlossThreshold;
#endif
uniform float ssr_miss_fill;

// [S24] SSR runs from where screenSpaceReflUtil.hlsl's soft gate starts (full strength at max(threshold, 0.70), fading over the 0.15
// beneath it). A hard `glossiness >= threshold` test here cut pixels off before that fade could act, so at a high threshold SSR
// flickered on and off texel to texel.
bool ssrGlossGate(float glossiness) { return glossiness >= max(ssrGlossThreshold, 0.70) - 0.15; }

// Deferred lighting reads the SSR pass result (/deferred/ssrF.hlsl) from ssrBuffer instead
// of tracing inline. softenLight sets ssr_from_buffer per frame; forward programs leave it at 0
// and keep the inline trace below.
uniform int ssr_from_buffer;
Texture2D ssrBuffer : register(t21);
#endif

// S24: also declared by softenLightF.hlsl (co-attached for the deferred lighting combine)
// - guarded since this file is also attached standalone to forward/alpha shaders
// (pbralphaF.hlsl, alphaF.hlsl, materialF.hlsl) that never include softenLightF.hlsl.
#ifndef LL_CUBE_SNAPSHOT_DECLARED
#define LL_CUBE_SNAPSHOT_DECLARED
uniform int cube_snapshot;
#endif

uniform float reflection_probe_ambiance;
uniform float max_probe_lod;
// S24: classic_mode also declared (guarded, same macro name) by deferredUtil.hlsl, always
// co-attached with this file.
#ifndef LL_CLASSIC_MODE_DECLARED
#define LL_CLASSIC_MODE_DECLARED
uniform int classic_mode;
#endif
uniform int probes_enabled; // S24: Toggle to disable probe reflections entirely

// S24: Runtime reflection probe tweaking uniforms
uniform float probe_intensity;          // Overall reflection strength (0.0-2.0, default 1.0)
uniform float probe_saturation;         // Color saturation (0.0-2.0, default 1.0)
uniform float probe_contrast;           // Contrast adjustment (0.0-2.0, default 1.0)
uniform float probe_blur_spread;        // Direction-space blur/smudge radius (0.0-1.0, default 0.12) - see sampleRefCube()
uniform float probe_auto_parallax;      // 1 = automatic probes use their own radius for parallax, 0 = direction only
uniform float probe_ambient_multiplier; // Ambient contribution (0.0-2.0, default 1.0)
uniform float master_ambient_share;     // how much of the ambient light the nearby cube supplies; 1 when it is not in use
uniform float probe_equalize;           // Blend toward this probe's own fully-averaged top mip (0.0-1.0, default 0.0) - see sampleRefCube()
uniform float probe_opacity;            // Dedicated visibility blend: 1.0=fully visible, 0.0=fully transparent (default 1.0)

// S24: material accept/reject gate for reflections. 0 at or below reject, 1 at or above accept, a smooth ramp
// between. Both pairs default to 0/0, which always evaluates to 1 (no-op): see materialReflectionGate() below.
uniform float reflection_gate_gloss_reject;     // roughness/gloss is one value in this codebase (gloss = 1 - roughness)
uniform float reflection_gate_gloss_accept;
uniform float reflection_gate_metallic_reject;  // PBR materials only - legacy materials have no metallic channel
uniform float reflection_gate_metallic_accept;

// S24: water's own gloss gate, independent of the shared one above - water has no metallic
// channel (same as legacy materials) so only needs a gloss pair. Separate from the shared gate
// because water's gloss is driven by the active water preset's Blur Multiplier (waterF.hlsl),
// not a fixed near-1.0 constant like most other surfaces - a choppy preset can legitimately push
// it below a gate tuned for everything else, killing the reflection outright since reject==accept
// collapses materialReflectionGate() to a hard step(), not a ramp. See sampleReflectionProbesWater().
uniform float water_reflection_gate_gloss_reject;
uniform float water_reflection_gate_gloss_accept;

// Accept/reject window for one material property. reject > accept collapses to a hard cutoff at reject
// instead of an inverted or undefined smoothstep.
float materialReflectionGate(float value, float rejectAt, float acceptAt)
{
    float lo = min(rejectAt, acceptAt);
    float hi = max(rejectAt, acceptAt);
    return (hi > lo) ? smoothstep(lo, hi, value) : step(lo, value);
}

// S24: must byte-match llsphereprobes.h's ReflectionProbeData struct exactly -
// same field order and types (float4x4~LLMatrix4, float4~LLVector4, int4~GLint[4]).
cbuffer ReflectionProbes : register(b1)
{
    float4x4 heroBox;

    // for sphere probes, origin (xyz) and radius (w) of refmaps in clip space
    float4 refSphere[MAX_REFMAP_COUNT];

    // extra parameters
    //  x - irradiance scale
    //  y - radiance scale
    //  z - fade in
    //  w - znear
    float4 refParams[MAX_REFMAP_COUNT];

    float4 heroSphere;

    // indices used by probe:
    //  [i].x - cubemap array index for this probe
    //  [i].y - index into refNeighbor for probes that intersect this probe
    //  [i].z - number of probes that intersect this probe, or -1 for no neighbors
    //  [i].w - priority (probe type stored in sign bit - positive for spheres, negative for boxes)
    int4 refIndex[MAX_REFMAP_COUNT];

    // list of neighbor indices
    int4 refNeighbor[1024];

    // lookup table for which index to start with for the given Z depth
    int4 refBucket[256];

    // number of active refmaps
    int refmapCount;

    int heroShape;
    int heroMipCount;
    int heroProbeCount;
};

// Box-volume probes (LLBoxProbes). Must byte-match llboxprobes.h's LLBoxProbes::Data.
cbuffer BoxProbes : register(b2)
{
    // camera space -> unit box of each probe's volume
    float4x4 boxRefBox[MAX_REFMAP_COUNT];

    // xyz: probe origin in camera space, w: radius
    float4 boxRefOrigin[MAX_REFMAP_COUNT];

    // x: unused, y: radiance scale, z: fade in
    float4 boxRefParams[MAX_REFMAP_COUNT];

    // [i].x: cubemap array index for this probe
    int4 boxRefIndex[MAX_REFMAP_COUNT];

    // [i].x: first boxRefIndex entry that can influence depth bucket i
    int4 boxRefBucket[256];

    int boxCount;
};

// Inputs
#ifndef LL_ENV_MAT_DECLARED
#define LL_ENV_MAT_DECLARED
uniform float3x3 env_mat;
#endif

float3 srgb_to_linear(float3 c);
float3 linear_to_srgb(float3 c);

// list of probeIndexes shader will actually use after "preProbeSample" is called
// (stores refIndex/refSphere indices, NOT reflectionProbes layer)
static int probeIndex[REF_SAMPLE_COUNT];

// number of probes stored in probeIndex
static int probeInfluences = 0;

// S24: HLSL globals default to implicitly-const unless marked static -
// see waterF.hlsl's own comment on this same GLSL-vs-HLSL difference.
static bool sample_automatic = true;

// return true if sphere probe at index i influences position pos
bool shouldSampleProbe(int i, float3 pos)
{
    if (refIndex[i].w == 0 && !sample_automatic)
    {
        return false;
    }

    float3 delta = pos.xyz - refSphere[i].xyz;
    float d = dot(delta, delta);
    float r2 = refSphere[i].w;
    r2 *= r2;

    // outside bounding sphere
    return d <= r2;
}

int getStartIndex(float3 pos)
{
    int idx = clamp((int)floor(-pos.z), 0, 255);
    return clamp(refBucket[idx].x, 1, refmapCount + 1);
}

// box probes that influence the current pixel (see preBoxProbeSample)
static int boxIndex[REF_SAMPLE_COUNT];
static int boxInfluences = 0;

// first box that can influence pos, from the depth buckets
int getBoxStartIndex(float3 pos)
{
    int idx = clamp((int)floor(-pos.z), 0, 255);
    return clamp(boxRefBucket[idx].x, 0, boxCount);
}

// Collects every box volume that contains pos. A box containing pos suppresses automatic
// probes for this pixel, so the result does not depend on the order probes are visited in.
void preBoxProbeSample(float3 pos)
{
    boxInfluences = 0;
#if REFMAP_LEVEL > 0
    for (int i = getBoxStartIndex(pos); i < boxCount && boxInfluences < REF_SAMPLE_COUNT; ++i)
    {
        float4 v = mul(boxRefBox[i], float4(pos, 1.0));
        if (abs(v.x) <= 1 && abs(v.y) <= 1 && abs(v.z) <= 1)
        {
            boxIndex[boxInfluences++] = i;
        }
    }

    if (boxInfluences > 0)
    {
        sample_automatic = false;
    }
#endif
}

// call before sampleProbes/sampleProbeAmbient
// populate "probeIndex" with N probe indices that influence pos where N is REF_SAMPLE_COUNT
void preProbeSample(float3 pos)
{
    preBoxProbeSample(pos);

#if REFMAP_LEVEL > 0

    int start = getStartIndex(pos);

    // S24 WONTFIX (already done) : getStartIndex() skips ahead using a per-depth bucket and the loop stops at REF_SAMPLE_COUNT.
    for (int i = start; i < refmapCount && probeInfluences < REF_SAMPLE_COUNT; ++i)
    {
        // found an influencing probe
        if (shouldSampleProbe(i, pos))
        {
            probeIndex[probeInfluences] = i;
            ++probeInfluences;

            int neighborIdx = refIndex[i].y;
            if (neighborIdx != -1)
            {
                int neighborCount = refIndex[i].z;

                int count = 0;
                while (count < neighborCount && probeInfluences < REF_SAMPLE_COUNT)
                {
                    // check up to REF_SAMPLE_COUNT-1 neighbors (neighborIdx is int4 index)

                    // sample refNeighbor[neighborIdx].x
                    int idx = refNeighbor[neighborIdx].x;
                    if (shouldSampleProbe(idx, pos))
                    {
                        probeIndex[probeInfluences++] = idx;
                        if (probeInfluences == REF_SAMPLE_COUNT)
                        {
                            break;
                        }
                    }
                    count++;
                    if (count == neighborCount)
                    {
                        break;
                    }

                    // sample refNeighbor[neighborIdx].y
                    idx = refNeighbor[neighborIdx].y;
                    if (shouldSampleProbe(idx, pos))
                    {
                        probeIndex[probeInfluences++] = idx;
                        if (probeInfluences == REF_SAMPLE_COUNT)
                        {
                            break;
                        }
                    }
                    count++;
                    if (count == neighborCount)
                    {
                        break;
                    }

                    // sample refNeighbor[neighborIdx].z
                    idx = refNeighbor[neighborIdx].z;
                    if (shouldSampleProbe(idx, pos))
                    {
                        probeIndex[probeInfluences++] = idx;
                        if (probeInfluences == REF_SAMPLE_COUNT)
                        {
                            break;
                        }
                    }
                    count++;
                    if (count == neighborCount)
                    {
                        break;
                    }

                    // sample refNeighbor[neighborIdx].w
                    idx = refNeighbor[neighborIdx].w;
                    if (shouldSampleProbe(idx, pos))
                    {
                        probeIndex[probeInfluences++] = idx;
                        if (probeInfluences == REF_SAMPLE_COUNT)
                        {
                            break;
                        }
                    }
                    count++;

                    ++neighborIdx;
                }

                break;
            }
        }
    }

    if (sample_automatic && probeInfluences < REF_SAMPLE_COUNT)
    { // probe at index 0 is a special probe for smoothing out automatic probes
        probeIndex[probeInfluences++] = 0;
    }
#else
    probeIndex[probeInfluences++] = 0;
#endif
}

// adapted -- assume that origin is inside sphere, return intersection of ray with edge of sphere
float3 sphereIntersect(float3 origin, float3 dir, float3 center, float radius2)
{
    float t0, t1; // solutions for t if the ray intersects

    float3 L = center - origin;
    float tca = dot(L, dir);

    float d2 = dot(L, L) - tca * tca;

    float thc = sqrt(radius2 - d2);
    t0 = tca - thc;
    t1 = tca + thc;

    float3 v = origin + dir * t1;
    return v;
}

// get point of intersection with given probe's box influence volume
// origin - ray origin in clip space
// dir - ray direction in clip space
// i - probe's box matrix
// d - distance to nearest wall in clip space
// scale - scale of box, default 1.0
float3 boxIntersect(float3 origin, float3 dir, float4x4 i, out float d, float scale)
{
    // Intersection with OBB convert to unit box space
    // Transform in local unit parallax cube space (scaled and rotated)
    float4x4 clipToLocal = i;

    float3 RayLS = mul((float3x3)clipToLocal, dir);
    float3 PositionLS = mul(clipToLocal, float4(origin, 1.0)).xyz;

    d = 1.0 - max(max(abs(PositionLS.x), abs(PositionLS.y)), abs(PositionLS.z));

    float3 Unitary = float3(scale, scale, scale);
    float3 FirstPlaneIntersect = (Unitary - PositionLS) / RayLS;
    float3 SecondPlaneIntersect = (-Unitary - PositionLS) / RayLS;
    float3 FurthestPlane = max(FirstPlaneIntersect, SecondPlaneIntersect);
    float Distance = min(FurthestPlane.x, min(FurthestPlane.y, FurthestPlane.z));

    // Use Distance in CS directly to recover intersection
    float3 IntersectPositionCS = origin + dir * Distance;

    return IntersectPositionCS;
}

float3 boxIntersect(float3 origin, float3 dir, float4x4 i, out float d)
{
    return boxIntersect(origin, dir, i, d, 1.0);
}

// get the weight of a sphere probe
//  pos - position to be weighted
//  dir - normal to be weighted
//  origin - center of sphere probe
//  r - radius of probe influence volume
//  i - refParams entry for this probe
//  dw - distance weight
float sphereWeight(float3 pos, float3 dir, float3 origin, float r, float4 i, out float dw)
{
    float r1 = r * 0.5; // 50% of radius (outer sphere to start interpolating down)
    float3 delta = pos.xyz - origin;
    float d2 = max(length(delta), 0.001);

    float atten = 1.0 - max(d2 - r1, 0.0) / max((r - r1), 0.001);
    float w = 1.0 / d2;

    w *= i.z;

    dw = w * atten * max(r, 1.0) * 4;

    w *= atten;

    return w;
}

// S24: golden-angle step for sampleRefCube()'s direction-space smudge - see there.
static const float kProbeBlurGoldenAngle = 2.39996323;
static const int kProbeBlurTapCount = 16;

// Sample a probe's radiance cube at view-space direction v, relative to the probe origin.
// cube - slot in the radiance array
// radscale - radiance scale (capture scale and fade)
float3 sampleRefCube(float3 v, int cube, float lod, float radscale)
{
    v = mul(env_mat, v);

    // S24: lod must be clamped before SampleLevel()'s EXPLICIT LOD param - unlike Sample()'s
    // automatic LOD, SampleLevel() does not clamp an out-of-range level to the texture's
    // real mip count, so an unclamped bias reads past max_probe_lod and comes back black.
    float adjusted_lod = clamp(lod, 0.0, max_probe_lod);

    float4 ret;
    if (probe_blur_spread <= 0.0)
    {
        ret = reflectionProbes.SampleLevel(environmentMapSampler, float4(v.xyz, (float)cube), adjusted_lod) * radscale;
    }
    else
    {
        // S24: direction-space smudge, NOT a higher GGX-prefiltered mip bias (the old
        // RenderReflectionProbeBlurLODBias) - that mip chain has a known sparse-sample
        // correctness bug at high roughness. Averages jittered taps at the same lod instead.
        // v is not unit length (position-relative-to-probe-origin), so tap offsets must build
        // from a normalized direction or the blur radius would warp with distance/parallax.
        float3 n = normalize(v.xyz);
        float3 up = abs(n.z) < 0.999 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
        float3 tangentX = normalize(cross(up, n));
        float3 tangentY = cross(n, tangentX);

        float4 sum = reflectionProbes.SampleLevel(environmentMapSampler, float4(v.xyz, (float)cube), adjusted_lod);
        float wsum = 1.0;
        for (int t = 0; t < kProbeBlurTapCount; ++t)
        {
            // S24: Vogel/golden-angle disc, not fixed cardinal taps (which ghost sharp features
            // like a sun disc) - sqrt(i) radius keeps samples evenly spaced by area.
            float r = sqrt(((float)t + 0.5) / (float)kProbeBlurTapCount) * probe_blur_spread;
            float a = (float)t * kProbeBlurGoldenAngle;
            float s, c;
            sincos(a, s, c);

            float3 dir = normalize(n + (tangentX * c + tangentY * s) * r);
            sum += reflectionProbes.SampleLevel(environmentMapSampler, float4(dir, (float)cube), adjusted_lod);
            wsum += 1.0;
        }
        ret = (sum / wsum) * radscale;
    }

    // S24: probe_equalize blends toward a second sample at this same probe's own top mip
    // (max_probe_lod) - the fully GGX-convolved, whole-hemisphere average (see
    // radianceGenF.hlsl's prefilterEnvMap()) - to even out per-face brightness/color using
    // this probe's own real averaged tone, unlike probe_saturation/probe_contrast which
    // pull toward an arbitrary neutral. Default 0.0 preserves full detail/hue.
    if (probe_equalize > 0.0)
    {
        float4 equalized = reflectionProbes.SampleLevel(environmentMapSampler, float4(v.xyz, (float)cube), max_probe_lod) * radscale;
        ret = lerp(ret, equalized, saturate(probe_equalize));
    }

    return ret.rgb;
}

// Coverage of a sphere probe at distance d from its origin: 1 inside half its radius, falling
// linearly to 0 at its radius. Every probe fades over the same proportion of its own volume,
// so the blend does not depend on the probe's size in metres.
float probeCoverage(float d, float r)
{
    float r1 = r * 0.5;
    return saturate(1.0 - max(d - r1, 0.0) / max(r - r1, 0.001));
}

// S24 probe tweaks (intensity, saturation, opacity, contrast) applied to a resolved probe colour
float3 applyProbeTweaks(float3 result)
{
    result *= probe_intensity;

    if (probe_saturation != 1.0)
    {
        float luma = dot(result, float3(0.299, 0.587, 0.114));
        result = lerp(float3(luma, luma, luma), result, probe_saturation);
    }

    result *= saturate(probe_opacity);

    if (probe_contrast != 1.0)
    {
        result = (result - 0.5) * probe_contrast + 0.5;
        result = max(result, float3(0.0, 0.0, 0.0));
    }

    return result;
}

// Blend of the four candidate taps of one lod: see sampleProbesDual()
float3 resolveProbeTaps(float3 c0, float3 c1, float3 c2, float3 c3, bool on1, bool on3, bool have_auto, bool have_manual,
                        float cov0, float cov0b, float cov1, float cov1b)
{
    float3 result = float3(0, 0, 0);
    float3 auto_result = c0;
    if (on1)
    {
        auto_result = lerp(c1, c0, cov0 / max(cov0 + cov0b, 0.001));
    }

    if (have_manual)
    {
        float3 manual_result = c2;
        if (on3)
        {
            manual_result = lerp(c3, c2, cov1 / max(cov1 + cov1b, 0.001));
        }

        result = manual_result;

        if (have_auto && cov1 < 1.0)
        {
            result = lerp(auto_result, manual_result, cov1);
        }
    }
    else if (have_auto)
    {
        result = auto_result;
    }
    return result;
}

// Probe radiance at up to two lods (A and B) from one probe selection. wantA/wantB pick which are sampled;
// an unsampled output is zero.
void sampleProbesDual(float3 pos, float3 dir, float lodA, float lodB, bool wantA, bool wantB, out float3 colA, out float3 colB)
{
    colA = float3(0, 0, 0);
    colB = float3(0, 0, 0);

    if (probes_enabled != 0 && (wantA || wantB))
    {

    // S24: REVERTED to winner-take-all (2026-10-18) - the top-2 margin-band blend attempt
    // triggered a D3D11 shader compile failure (X4019: "multiple variables found with the same
    // user-specified location") on several Material Shader permutations specifically under
    // RenderReflectionProbeLevel=0 ("Sky Only"), causing a CTD, and separately read as
    // "multiple levels of reflection... blending together" even where it did compile - likely
    // the margin-band logic itself misbehaving, not just a cosmetic side effect. A standalone
    // fxc recompile of the exact failing dumped source did NOT reproduce the X4019 (suggesting
    // something context/permutation-dependent rather than a flat syntax bug), so the real
    // mechanism isn't pinned down yet. Reverting the whole mechanism rather than keep guessing
    // at a live, user-facing crash. The hard-edge artifact this was meant to fix is still open -
    // needs a safer redesign before retrying, not just a smaller band.
    //
    // Top-2 per class, nothing more: the champion is the probe with the highest coverage at this
    // pixel, with the smaller radius winning ties; the runner-up (if any) is kept too, purely so
    // a same-class boundary (two manual probes, or two automatic probes) can fade between them
    // instead of hard-cutting - see the result-resolution block below. Class 0 is automatic,
    // class 1 is manual (spheres and boxes). All of wType/wIdx/wCov/wRad/wType2/wIdx2/wCov2 are
    // plain function-locals, never a cbuffer member or register()-bound resource - deliberate,
    // see this function's own header comment on why the prior "margin-band" attempt's X4019 CTD
    // is believed to trace to a NEW uniform, not to tracking extra candidate state as such. The
    // runner-up needs no radius tiebreak (unlike the champion): it never wins outright, only
    // contributes a fractional blend weight, so there's no "smaller probe is more authoritative"
    // case to resolve for it.
    int wType[2];
    int wIdx[2];
    float wCov[2];
    float wRad[2];
    wType[0] = -1; wType[1] = -1;
    wIdx[0] = -1;  wIdx[1] = -1;
    wCov[0] = 0.0; wCov[1] = 0.0;
    wRad[0] = 1e30; wRad[1] = 1e30;

    int wType2[2];
    int wIdx2[2];
    float wCov2[2];
    wType2[0] = -1; wType2[1] = -1;
    wIdx2[0] = -1;  wIdx2[1] = -1;
    wCov2[0] = 0.0; wCov2[1] = 0.0;

    for (int idx = 0; idx < probeInfluences; ++idx)
    {
        int i = probeIndex[idx];
        int p = clamp(abs(refIndex[i].w), 0, 1);

        if (p == 0 && !sample_automatic)
        {
            continue;
        }

        float r = refSphere[i].w;
        float cov = probeCoverage(length(pos - refSphere[i].xyz), r) * refParams[i].z;
        if (cov > 0.0)
        {
            if (cov > wCov[p] + 1e-4 || (abs(cov - wCov[p]) <= 1e-4 && r < wRad[p]))
            {
                // Displacing the champion - demote it to runner-up rather than discard it.
                if (wIdx[p] >= 0)
                {
                    wType2[p] = wType[p];
                    wIdx2[p] = wIdx[p];
                    wCov2[p] = wCov[p];
                }
                wType[p] = 0;
                wIdx[p] = i;
                wCov[p] = cov;
                wRad[p] = r;
            }
            else if (cov > wCov2[p])
            {
                wType2[p] = 0;
                wIdx2[p] = i;
                wCov2[p] = cov;
            }
        }
    }

    for (int bidx = 0; bidx < boxInfluences; ++bidx)
    {
        int i = boxIndex[bidx];
        float d = 0.0;
        boxIntersect(pos, dir, boxRefBox[i], d);
        // S24: fade-in damping, matching the sphere competition loop's * refParams[i].z above - without it a box
        // probe mid-recapture competed at full strength the instant it was re-selected, with no grace period to
        // mask a torn irradiance/radiance pair.
        float cov = saturate(d * 6.0) * boxRefParams[i].z;
        float r = boxRefOrigin[i].w;
        if (cov > 0.0)
        {
            if (cov > wCov[1] + 1e-4 || (abs(cov - wCov[1]) <= 1e-4 && r < wRad[1]))
            {
                if (wIdx[1] >= 0)
                {
                    wType2[1] = wType[1];
                    wIdx2[1] = wIdx[1];
                    wCov2[1] = wCov[1];
                }
                wType[1] = 1;
                wIdx[1] = i;
                wCov[1] = cov;
                wRad[1] = r;
            }
            else if (cov > wCov2[1])
            {
                wType2[1] = 1;
                wIdx2[1] = i;
                wCov2[1] = cov;
            }
        }
    }

    // Automatic-class result: champion, faded toward its own runner-up if a second automatic
    // probe is also competing here. Automatic candidates are always spheres (the box loop above
    // only ever writes class 1), so no wType2[0] branch is needed on the tap call itself.
    bool have_auto = (wType[0] >= 0);
    bool have_manual = (wType[1] >= 0);

    // The four candidate taps (auto champion, auto runner-up, manual champion, manual runner-up)
    // go through one loop, so sampleRefCube() is expanded once instead of once per candidate.
    int tType[4];
    int tIdx[4];
    bool tOn[4];
    float3 tCol[8];
    tType[0] = 0;         tIdx[0] = wIdx[0];  tOn[0] = have_auto && !(have_manual && wCov[1] >= 1.0);
    // [S24] A smaller runner-up under a fully covering champion (the master cube inside the sky
    // probe) is laid over it by its own coverage, instead of being cut off at half its radius.
    bool nested = wIdx2[0] >= 0 && wCov[0] >= 1.0 && refSphere[max(wIdx2[0], 0)].w < refSphere[max(wIdx[0], 0)].w;
    tType[1] = 0;         tIdx[1] = wIdx2[0]; tOn[1] = tOn[0] && wIdx2[0] >= 0 && (wCov[0] < 1.0 || nested);
    if (nested)
    {
        wCov[0] = 1.0 - wCov2[0]; // resolveProbeTaps() then weights the runner-up by wCov2[0]
    }
    tType[2] = wType[1];  tIdx[2] = wIdx[1];  tOn[2] = have_manual;
    tType[3] = wType2[1]; tIdx[3] = wIdx2[1]; tOn[3] = have_manual && wIdx2[1] >= 0 && wCov[1] < 1.0;
    tCol[0] = float3(0, 0, 0);
    tCol[1] = float3(0, 0, 0);
    tCol[2] = float3(0, 0, 0);
    tCol[3] = float3(0, 0, 0);
    tCol[4] = float3(0, 0, 0);
    tCol[5] = float3(0, 0, 0);
    tCol[6] = float3(0, 0, 0);
    tCol[7] = float3(0, 0, 0);
    int tapFirst = wantA ? 0 : 4;
    int tapLast = wantB ? 8 : 4;

    [loop]
    for (int tapn = tapFirst; tapn < tapLast; ++tapn)
    {
        int tap = tapn & 3;
        if (tOn[tap])
        {
            int i = tIdx[tap];
            float3 v = float3(0, 0, 1);
            int cube = 0;
            float radscale = 0.0;
            if (tType[tap] == 1)
            {
                float d = 0.0;
                v = boxIntersect(pos, dir, boxRefBox[i], d) - boxRefOrigin[i].xyz;
                cube = boxRefIndex[i].x;
                radscale = boxRefParams[i].y;
            }
            else
            {
                float r = refSphere[i].w;
                bool no_parallax = (refIndex[i].w < 1) && (probe_auto_parallax < 0.5);
                float3 c = refSphere[i].xyz;
                v = sphereIntersect(pos, dir, c, no_parallax ? 4096.0 * 4096.0 : r * r) - c;
                cube = refIndex[i].x;
                radscale = refParams[i].y;
            }
            tCol[tapn] = sampleRefCube(v, cube, (tapn < 4) ? lodA : lodB, radscale);
        }
    }

    if (wantA)
    {
        colA = applyProbeTweaks(resolveProbeTaps(tCol[0], tCol[1], tCol[2], tCol[3], tOn[1], tOn[3], have_auto, have_manual, wCov[0], wCov2[0], wCov[1], wCov2[1]));
    }
    if (wantB)
    {
        colB = applyProbeTweaks(resolveProbeTaps(tCol[4], tCol[5], tCol[6], tCol[7], tOn[1], tOn[3], have_auto, have_manual, wCov[0], wCov2[0], wCov[1], wCov2[1]));
    }
    }
}

float3 sampleProbes(float3 pos, float3 dir, float lod)
{
    float3 colA;
    float3 colB;
    sampleProbesDual(pos, dir, lod, 0.0, true, false, colA, colB);
    return colA;
}

// Tap a sphere probe's irradiance map - parallels the radiance sphere tap in sampleProbesDual() but samples
// irradianceProbes (mip 0 always - irradiance is already a convolved, low-frequency signal,
// no LOD concept) instead of reflectionProbes.
float3 tapSphereIrradiance(float3 pos, float3 dir, out float w, out float dw, float3 c, int i, float3 amblit)
{
    float r = refSphere[i].w;
    float rr = r * r;
    bool no_parallax = (refIndex[i].w < 1) && (probe_auto_parallax < 0.5);
    float3 v = sphereIntersect(pos, dir, c, no_parallax ? 4096.0 * 4096.0 : rr);

    w = sphereWeight(pos, dir, c, r, refParams[i], dw);

    v -= c;
    v = mul(env_mat, v);

    // S24: refParams[i].x ("ambiance scale") is llmax(minimum_ambiance, probe's own
    // getAmbiance()) * ambscale - see llsphereprobes.cpp's updateUniforms(). minimum_ambiance is
    // the CURRENT SKY's own ambiance-floor setting (psky->getReflectionProbeAmbiance()), which
    // genuinely varies by time of day/windlight preset (many skies raise this floor at night to
    // avoid pure black, lower it at midday since direct sun already provides light) - and via
    // that max(), the sky's floor gets written into EVERY probe's .x, not just the sky/default
    // probe's. For probe 0 (the default/sky probe) that's correct - .x genuinely IS that one
    // probe's own live sky setting, so using it both as the irradiance multiplier and as how
    // much to trust this capture vs falling back to amblit was the original, working behavior.
    // For every OTHER (local/manual/box) probe, a room's own ambient trustworthiness has nothing
    // to do with the sky's ambiance floor - using .x there made indoor brightness track the
    // sky's setting inversely (a raised night-time floor made rooms read brighter, a lowered
    // midday floor made them read darker, regardless of the room's own lighting). Local probes
    // use their fade-in (refParams[i].z) instead - the same freshness signal already used for
    // the specular IBL weight above (sphereWeight()'s own i.z) and for box probes' irradiance
    // below - zero trust in a torn/just-reassigned capture, full trust once settled, nothing to
    // do with the sky.
    // S24: single return point, not two early returns - the real cause of the X4000
    // "potentially uninitialized" warning turned out to be FXC's inliner mishandling
    // functions with out-parameters that have multiple return paths (tapBoxIrradiance
    // below has the same out-params but only one return and never warns). Renaming the
    // locals alone didn't fix it; collapsing to one return does.
    float3 col = irradianceProbes.SampleLevel(environmentMapSampler, float4(v, (float)refIndex[i].x), 0).rgb;
    float trust;
    if (i == 0)
    {
        col *= refParams[i].x;
        trust = refParams[i].x;
    }
    else
    {
        trust = refParams[i].z;
    }
    return lerp(amblit, col, saturate(trust));
}

// Tap a box probe's irradiance map - parallels the radiance box tap in sampleProbesDual(). Box probes have no separate
// irradiance-scale parameter (boxRefParams[i].x is unused - see the BoxProbes cbuffer
// comment), so this reuses the fade-in (boxRefParams[i].z) as both the IBL weight damping
// AND the blend-toward-amblit amount - same fade-in-driven trust signal tapSphereIrradiance()
// now uses for every sphere probe except the default/sky one (see its own comment for why).
float3 tapBoxIrradiance(float3 pos, float3 dir, out float w, out float dw, int i, float3 amblit)
{
    float d = 0.0;
    float3 v = boxIntersect(pos, dir, boxRefBox[i], d, 3.0);
    w = max(d, 0.001) * boxRefParams[i].z;
    dw = 0.0;

    v -= boxRefOrigin[i].xyz;
    v = mul(env_mat, v);
    float3 col = irradianceProbes.SampleLevel(environmentMapSampler, float4(v, (float)boxRefIndex[i].x), 0).rgb;
    return lerp(amblit, col, saturate(boxRefParams[i].z));
}

// S24: restored local-probe ambient contribution. This USED to only ever sample the single
// default sky probe (cube slot 0) - box, manual-sphere, and automatic-sphere probes never
// contributed ambient at all, by design, per this function's own prior comment. That meant a
// room lit mainly by its own local probe got only the outdoor sky's ambient term and never its
// own bounced light - the likely cause of ambient reading as flat/wrong indoors. Restored to
// upstream's real multi-probe weighted-accumulate model (reflectionProbeF.glsl's own
// sampleProbeAmbient()), split across our existing sphere/box cbuffers same as sampleProbes().
// Lower risk than the specular margin-band fix: irradiance is already a low-frequency,
// heavily-convolved signal (no sharp image content to visibly tear), and every weight here is
// damped by each probe's own fade-in, so a probe that's mid-recapture contributes
// proportionally less rather than popping in/out. Still genuinely new exposure (local ambient
// was never sampled before at all) - worth watching specifically during live testing, same as
// any other newly-enabled blend in this file.
float3 sampleProbeAmbient(float3 pos, float3 dir, float3 amblit)
{
    if (probes_enabled == 0 || refIndex[0].x != 0)
    {
        return amblit * probe_ambient_multiplier;
    }

    float wsum[2];
    wsum[0] = 0.0; wsum[1] = 0.0;
    float dwsum[2];
    dwsum[0] = 0.0; dwsum[1] = 0.0;
    float3 col[2];
    col[0] = float3(0, 0, 0); col[1] = float3(0, 0, 0);

    for (int idx = 0; idx < probeInfluences; ++idx)
    {
        int i = probeIndex[idx];
        int p = clamp(abs(refIndex[i].w), 0, 1);

        if (p == 0 && !sample_automatic)
        {
            continue;
        }

        float w = 0, dw = 0;
        float3 refcol = tapSphereIrradiance(pos, dir, w, dw, refSphere[i].xyz, i, amblit);

        col[p] += refcol * w;
        wsum[p] += w;
        dwsum[p] += dw;
    }

    for (int bidx = 0; bidx < boxInfluences; ++bidx)
    {
        int i = boxIndex[bidx];
        float w = 0, dw = 0;
        float3 refcol = tapBoxIrradiance(pos, dir, w, dw, i, amblit);

        col[1] += refcol * w;
        wsum[1] += w;
        dwsum[1] += dw;
    }

    float3 result = amblit;

    if (sample_automatic && wsum[0] > 0.0)
    {
        col[0] *= 1.0 / wsum[0];
        if (wsum[1] > 0.0)
        {
            col[1] *= 1.0 / wsum[1];
            col[1] = lerp(col[0], col[1], min(dwsum[1], 1.0));
            col[0] = float3(0, 0, 0);
        }
        result = col[1] + col[0];
    }
    else if (wsum[1] > 0.0)
    {
        col[1] *= 1.0 / wsum[1];
        result = col[1];
    }

    // S24: the cube around the avatar sees mostly ground out in the open, so taking all the ambient from it
    // draws a dark circle at its radius. It keeps the reflections; the ambient is mostly the sky's.
    if (master_ambient_share < 1.0)
    {
        float w = 0, dw = 0;
        float3 sky = tapSphereIrradiance(pos, dir, w, dw, refSphere[0].xyz, 0, amblit);
        result = lerp(sky, result, saturate(master_ambient_share));
    }

    return result * probe_ambient_multiplier;
}

// S24: this is the original GLSL's own "#else" (HERO_PROBES not defined) fallback stub,
// kept unconditional since this file never declares HERO_PROBES itself.
//
#if defined(HERO_PROBES)

// S24: heroProbes reuses environmentMapSampler (s9), same convention as every other
// cubemap-shaped texture in this file; register t20 is the next free slot after t16-t19.
//
// S24: named `heroClipPlane`, NOT `clipPlane` (GLSL's name) - collides with Water Shader's
// own unrelated `clipPlane` uniform (water-plane clipping) when both are concatenated,
// causing an X3003 redefinition. LLHeroProbeManager::mCurrentClipPlane is tracked in C++
// but not currently uploaded to any shader; until wired up this falls back to clipDist=0
// (handled safely below, just without real edge falloff).
uniform float4 heroClipPlane;
TextureCubeArray heroProbes : register(t20);

void tapHeroProbe(inout float3 glossenv, float3 pos, float3 norm, float glossiness)
{
    // S24: perf - the lerp below always collapses to w=0 (no-op) for glossiness<=0.75 (only a
    // quarter of the mips are generated for hero probes, so anything below that threshold gets
    // zero weight regardless of clipDist/box/sphere result) - skip the box/sphere intersect and
    // cubemap sample entirely rather than computing and discarding them every pixel.
    if (glossiness <= 0.75)
    {
        return;
    }

    float clipDist = dot(pos.xyz, heroClipPlane.xyz) + heroClipPlane.w;
    float w = 0;
    float dw = 0;
    float falloffMult = 10;
    float3 refnormpersp = reflect(pos.xyz, norm.xyz);
    if (heroShape < 1)
    {
        float d = 0;
        boxIntersect(pos, norm, heroBox, d, 1.0);

        w = max(d, 0);
    }
    else
    {
        float r = heroSphere.w;

        w = sphereWeight(pos, refnormpersp, heroSphere.xyz, r, float4(1, 1, 1, 1), dw);
    }

    clipDist = clipDist * 0.95 + 0.05;
    clipDist = clamp(clipDist * falloffMult, 0, 1);
    w = clamp(w * falloffMult * clipDist, 0, 1);
    w = lerp(0, w, clamp(glossiness - 0.75, 0, 1) * 4); // We only generate a quarter of the mips for the hero probes.  Linearly interpolate between normal probes and hero probes based upon glossiness.
    // Only the first floor(heroMipCount/4) mips are written for hero probes (llmirrorprobes.cpp, the
    // generate loop). Clamp the lookup to the last written level so trilinear filtering never blends
    // into an unwritten, stale mip.
    float heroMaxLod = floor(heroMipCount * 0.25) - 1.0;
    float heroLod = min((1.0 - glossiness) * heroMipCount, max(heroMaxLod, 0.0));
    float3 heroSample = heroProbes.SampleLevel(environmentMapSampler, float4(mul(env_mat, refnormpersp), 0), heroLod).xyz;
    glossenv = lerp(glossenv, heroSample, w);
}

#else

// CORRECTION (fixed a real, persistent X3508 compile failure): two earlier
// attempts kept `glossenv` as an `inout` output parameter and tried to
// satisfy FXC's completeness check with a no-op body (first a literal
// `glossenv = glossenv;`, then a read-into-temp/write-back-from-temp
// version) - both still errored at the exact same location. Root cause:
// this function is a genuine, provable no-op, so FXC's dead-code
// elimination strips any such assignment back out before the
// completeness check runs, leaving nothing for the checker to see no
// matter how the no-op is phrased. Since the stub never actually needs
// to write anything (hero probes aren't implemented FOR THIS permutation -
// see the #if defined(HERO_PROBES) branch above for the real one), the real
// fix is to stop declaring `glossenv` as an output at all - pass it by
// value instead of `inout`. No output parameter, no completeness check, and
// call sites are unaffected since this function never modified their
// value anyway.
void tapHeroProbe(float3 glossenv, float3 pos, float3 norm, float glossiness)
{
}

#endif

void doProbeSample(inout float3 ambenv, inout float3 glossenv,
        float2 tc, float3 pos, float3 norm, float glossiness, bool transparent, float3 amblit)
{
    // S24 WONTFIX (already done) : the LOD count comes from the max_probe_lod uniform.
    float reflection_lods = max_probe_lod;

    float3 refnormpersp = reflect(pos.xyz, norm.xyz);

    ambenv = amblit;

    if (classic_mode == 0)
        ambenv = sampleProbeAmbient(pos, norm, amblit);

    float lod = (1.0 - glossiness) * reflection_lods;
    glossenv = sampleProbes(pos, normalize(refnormpersp), lod);

    // S24: cube_snapshot != 1 avoids recursively sampling the screen during a reflection-
    // probe capture itself.
#ifdef SSR
    if (cube_snapshot != 1 && ssrGlossGate(glossiness))
    {
        // Cube sample scale before the SSR blend. A hit (ssr.a -> 1) replaces it; a miss keeps
        // this fraction of the probe reflection (RenderSSRMissFill).
        glossenv *= ssr_miss_fill;

        float4 ssr = float4(0, 0, 0, 0);
        if (ssr_from_buffer != 0)
        {
            // buffer is in the texture orientation of the gbuffer (flipped at the sample, as getDepth())
            ssr = ssrBuffer.SampleLevel(environmentMapSampler, float2(tc.x, 1.0 - tc.y), 0);
        }
        else if (transparent)
        {
            tapScreenSpaceReflection(1, tc, pos, norm, ssr, sceneMap, environmentMapSampler, 1);
            ssr.a *= glossiness;
        }
        else
        {
            tapScreenSpaceReflection(1, tc, pos, norm, ssr, sceneMap, environmentMapSampler, glossiness);
        }

        glossenv = lerp(glossenv, ssr.rgb, ssr.a);
    }
#endif

    tapHeroProbe(glossenv, pos, norm, glossiness);
}

void sampleReflectionProbes(inout float3 ambenv, inout float3 glossenv,
        float2 tc, float3 pos, float3 norm, float glossiness, float metallic, bool transparent, float3 amblit_linear)
{
    preProbeSample(pos);
    doProbeSample(ambenv, glossenv, tc, pos, norm, glossiness, transparent, amblit_linear);

    glossenv *= materialReflectionGate(glossiness, reflection_gate_gloss_reject, reflection_gate_gloss_accept)
              * materialReflectionGate(metallic, reflection_gate_metallic_reject, reflection_gate_metallic_accept);
}

void sampleReflectionProbesWater(inout float3 ambenv, inout float3 glossenv,
        float2 tc, float3 pos, float3 norm, float glossiness, float3 amblit_linear)
{
    float3 refnormpersp = reflect(pos.xyz, norm.xyz);
    bool legacy = (probes_enabled == 0);

    if (!legacy)
    {
        sample_automatic = false;
        preProbeSample(pos);
        sample_automatic = true;
        if (probeInfluences < REF_SAMPLE_COUNT) // S24: never write past the influence list
        {
            probeIndex[probeInfluences++] = 0;
        }
    }

    ambenv = amblit_linear;
    if (classic_mode == 0)
        ambenv = sampleProbeAmbient(pos, norm, amblit_linear);

    if (legacy)
    {
        float3 env_vec = mul(env_mat, normalize(refnormpersp));
        glossenv = srgb_to_linear(environmentMap.Sample(environmentMapSampler, env_vec).rgb);
    }
    else
    {
        float lod = (1.0 - glossiness) * max_probe_lod;
        glossenv = sampleProbes(pos, normalize(refnormpersp), lod);
    }

#ifdef SSR
    if (cube_snapshot != 1 && ssrGlossGate(glossiness))
    {
        float4 ssr = float4(0, 0, 0, 0);
        if (!legacy)
        {
            glossenv *= ssr_miss_fill;
        }
        if (!legacy && ssr_from_buffer != 0)
        {
            ssr = ssrBuffer.SampleLevel(environmentMapSampler, float2(tc.x, 1.0 - tc.y), 0);
        }
        else
        {
            tapScreenSpaceReflection(1, tc, pos, norm, ssr, sceneMap, environmentMapSampler, glossiness);
        }
        glossenv = lerp(glossenv, ssr.rgb, ssr.a);
    }
#endif
    tapHeroProbe(glossenv, pos, norm, glossiness);
    glossenv *= materialReflectionGate(glossiness, water_reflection_gate_gloss_reject, water_reflection_gate_gloss_accept);
}

float4 sampleReflectionProbesDebug(float3 pos)
{
    // S24: debug volume visualization (sphereIntersectDebug/boxIntersectDebug/
    // debugTapRefMap) not ported - decorative RENDER_DEBUG_REFLECTION_PROBES overlay only.
    return float4(0, 0, 0, 0);
}

void sampleReflectionProbesLegacy(inout float3 ambenv, inout float3 glossenv, inout float3 legacyenv,
        float2 tc, float3 pos, float3 norm, float glossiness, float envIntensity, bool transparent, float3 amblit_linear)
{
    float reflection_lods = max_probe_lod;
    preProbeSample(pos);

    float3 refnormpersp = reflect(pos.xyz, norm.xyz);

    ambenv = amblit_linear;

    if (classic_mode == 0)
        ambenv = sampleProbeAmbient(pos, norm, amblit_linear);

    bool wantGloss = glossiness > 0.0;
    bool wantEnv = envIntensity > 0.0 && probes_enabled != 0;
    float3 probeGloss;
    float3 probeEnv;
    sampleProbesDual(pos, normalize(refnormpersp), (1.0 - glossiness) * reflection_lods, 0.0, wantGloss, wantEnv, probeGloss, probeEnv);
    if (wantGloss)
    {
        glossenv = probeGloss;
    }

    if (envIntensity > 0.0)
    {
        // S24: probes_enabled==0 samples environmentMap (t9) directly instead of the probe
        // array, which is uncaptured/stale in that state - environmentMap is still bound
        // every frame by the legacy branch in LLPipeline::bindDeferredShader().
        if (probes_enabled == 0)
        {
            float3 env_vec = mul(env_mat, normalize(refnormpersp));
            legacyenv = environmentMap.Sample(environmentMapSampler, env_vec).rgb;
        }
        else
        {
            legacyenv = probeEnv;
        }
    }

    // S24: no glossiness threshold here, unlike doProbeSample()'s SSR block above - the
    // legacy/bump-shiny path taps SSR for any glossiness, matching the GL reference.
#ifdef SSR
    if (cube_snapshot != 1)
    {
        float4 ssr = float4(0, 0, 0, 0);

        if (ssr_from_buffer != 0)
        {
            ssr = ssrBuffer.SampleLevel(environmentMapSampler, float2(tc.x, 1.0 - tc.y), 0);
        }
        else if (transparent)
        {
            tapScreenSpaceReflection(1, tc, pos, norm, ssr, sceneMap, environmentMapSampler, 1);
            ssr.a *= glossiness;
        }
        else
        {
            tapScreenSpaceReflection(1, tc, pos, norm, ssr, sceneMap, environmentMapSampler, glossiness);
        }

        glossenv = lerp(glossenv, ssr.rgb, ssr.a);
        // S24: GLSL also blends SSR into legacyenv here, not just glossenv - legacyenv
        // feeds applyLegacyEnv() (legacy/bump-shiny materials).
        legacyenv = lerp(legacyenv, ssr.rgb, ssr.a);
    }
#endif

    tapHeroProbe(glossenv, pos, norm, glossiness);
    // S24: perf - hardcoding glossiness=1.0 here defeated tapHeroProbe()'s own <=0.75 early-out,
    // paying a full box/sphere-intersect + cubemap sample every pixel even though legacyenv is
    // only ever consumed downstream when envIntensity>0 (applyLegacyEnv() callers all gate on it).
    // Match that same gate here instead of always tapping.
    if (envIntensity > 0.0)
    {
        tapHeroProbe(legacyenv, pos, norm, 1.0);
    }

    // S24: legacyenv feeds applyLegacyEnv() directly (its lerp does not clamp the blend
    // target) - built from the same probe/SSR/hero-probe samples as glossenv just below,
    // but was missing the equivalent clamp. fullbrightShinyF.hlsl's applyLegacyEnv() call
    // (old texture + Fullbright + any legacy Shininess) has no direct-specular term to
    // dilute this against - it's the color, full stop - so an unclamped HDR sample there
    // (SSR/reflection probe catching the sun, an overexposed sky patch) blows straight to
    // white. Matches user-observed repro: old texture + Fullbright + Shiny = white face.
    glossenv = clamp(glossenv, float3(0, 0, 0), float3(10, 10, 10));
    legacyenv = clamp(legacyenv, float3(0, 0, 0), float3(10, 10, 10));

    // legacy materials have no metallic channel - gloss/roughness only
    float gate = materialReflectionGate(glossiness, reflection_gate_gloss_reject, reflection_gate_gloss_accept);
    glossenv *= gate;
    legacyenv *= gate;
}

void applyGlossEnv(inout float3 color, float3 glossenv, float4 spec, float3 pos, float3 norm)
{
    glossenv *= 0.5; // fudge darker
    float fresnel = clamp(1.0 + dot(normalize(pos.xyz), norm.xyz), 0.3, 1.0);
    fresnel *= fresnel;
    fresnel *= spec.a;
    glossenv *= spec.rgb * fresnel;
    glossenv *= float3(1.0, 1.0, 1.0) - color; // fake energy conservation
    color.rgb += glossenv * 0.5;
}

void applyLegacyEnv(inout float3 color, float3 legacyenv, float4 spec, float3 pos, float3 norm, float envIntensity)
{
    // S24: must match GLSL exactly - real Fresnel term (grazing angles reflect more,
    // head-on less), *0.5 blend, no srgb round-trip.
    float3 reflected_color = legacyenv;
    float3 lookAt = normalize(pos);
    float fresnel = 1.0 + dot(lookAt, norm.xyz);
    fresnel *= fresnel;
    fresnel = min(fresnel + envIntensity, 1.0);
    reflected_color *= (envIntensity * fresnel);
    color = lerp(color.rgb, reflected_color * 0.5, envIntensity);
}

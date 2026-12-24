/**
 * @file /deferred/screenSpaceReflUtil.hlsl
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

// Only consumer is reflectionProbeF.hlsl's doProbeSample()/
// sampleReflectionProbesLegacy(). The standalone screenSpaceReflPostV/F.hlsl
// program, and screenSpaceReflTraceF/FilterF/AlphaV/F/WaterF.hlsl, are not
// wired to any registered shader program and don't feed this.

Texture2D sceneDepth : register(t18);
// sceneDepth reuses deferredUtil.hlsl's depthMapSampler (s1) rather than
// declaring a new one - D3D11 pixel-shader sampler slots are hard-capped at
// 16 (s0-s15). deferredUtil.hlsl is always co-attached wherever this file is,
// so depthMapSampler is guaranteed present; guarded via its own
// LL_DEPTHMAP_DECLARED macro to avoid an X3003 redefinition.
#ifndef LL_DEPTHMAP_DECLARED
#define LL_DEPTHMAP_DECLARED
uniform SamplerState depthMapSampler : register(s1);
#endif

// inv_proj/screen_res are also declared, as a pair, by deferredUtil.hlsl
// under LL_INV_PROJ_DECLARED - reused here under the same guard to avoid
// an X3003 redefinition.
#ifndef LL_INV_PROJ_DECLARED
#define LL_INV_PROJ_DECLARED
uniform float4x4 inv_proj;
uniform float2 screen_res;
#endif
uniform float4x4 projection_matrix;
// last_projection_matrix: same dedicated uniform temporalResolveSSAOF.hlsl
// uses for projecting a position already moved into last-frame view space.
// Uploaded by LLPipeline::bindReflectionProbes() (pipeline.cpp).
uniform float4x4 last_projection_matrix;
uniform float4x4 modelview_delta;    // transform from last camera space to current camera space
uniform float4x4 inv_modelview_delta;

float4 getPositionWithDepth(float2 pos_screen, float depth);

float random(float2 uv)
{
    return frac(sin(dot(uv, float2(12.9898, 78.233))) * 43758.5453123); //simple random function
}

// Based off of https://github.com/RoundedGlint585/ScreenSpaceReflection/
// A few tweaks here and there to suit our needs.

// Low-level forward-projection primitive: view-space position + an explicit
// projection matrix -> screen UV. Guards w<=0 before the perspective divide
// (unconditional divide produces wild/inverted UVs once w is small or
// negative) and returns sentinel float2(-1,-1) on failure, which fails the
// [0,1] bounds check at every call site. Returns UNFLIPPED UV, matching
// getScreenCoord()/getPositionWithNDC() convention - Y-flip is applied only
// at the actual .Sample() call sites that need it (getDepth()'s pattern).
bool ssrProject(float3 pos, float4x4 proj, out float2 uv)
{
    float4 clip = mul(proj, float4(pos, 1.f));
    if (clip.w <= 0.0)
    {
        uv = float2(-1, -1);
        return false;
    }
    uv = (clip.xy / clip.w) * 0.5 + 0.5;
    return true;
}

// Projects a CURRENT-frame view-space position using projection_matrix.
// Called externally by pbralphaF.hlsl - only for flip-invariant purposes
// (vignette falloff, jitter seed), never a direct texture sample, so the
// unflipped return convention is safe there.
float2 generateProjectedPosition(float3 pos)
{
    float2 uv;
    ssrProject(pos, projection_matrix, uv);
    return uv;
}

uniform float iterationCount;
#ifndef LL_SSR_GLOSS_DECLARED
#define LL_SSR_GLOSS_DECLARED
uniform float ssrGlossThreshold;   // also declared by reflectionProbeF.hlsl, whichever comes first
#endif
uniform float distanceBias;
uniform float depthRejectBias;

// [S24] look and shape controls, packed (uploaded by DXPipeline::bindSSRUniforms from the RenderSSR* settings):
//   a = reach (m), reach fade power, thickness, roughness blur
//   b = brightness, saturation, highlight pop, unused
//   c = edge hold, grazing hold, unused, valid flag (0 = never uploaded: use the shipped defaults below)
uniform float4 ssr_shape_a;
uniform float4 ssr_shape_b;
uniform float4 ssr_shape_c;
//   d = march blend step, march blend softness, dissolve gap fill, dissolve blur
//   e = dissolve start step, dissolve range (steps), neighbour fill radius (pixels), unused (valid when ssr_shape_c.w > 0.5)
uniform float4 ssr_shape_d;
uniform float4 ssr_shape_e;

float4 ssrShapeA() { return ssr_shape_c.w > 0.5 ? ssr_shape_a : float4(30.0, 2.0, 8.0, 1.4); }
float4 ssrShapeB() { return ssr_shape_c.w > 0.5 ? ssr_shape_b : float4(0.8, 1.2, 0.5, 0.0); }
float2 ssrShapeC() { return ssr_shape_c.w > 0.5 ? ssr_shape_c.xy : float2(16.0, 5.5); }
float4 ssrShapeD() { return ssr_shape_c.w > 0.5 ? ssr_shape_d : float4(15.0, 45.0, 1.0, 0.2); }
float3 ssrShapeE() { return ssr_shape_c.w > 0.5 ? ssr_shape_e.xyz : float3(5.0, 20.0, 5.0); }
// distance dissolve ramp: 0 before the start step, 1 a range later, smooth between
float ssrDissolveRamp(float notch, float3 se) { float f = saturate((notch - se.x) / max(se.y, 1.0)); return f * f * (3.0 - 2.0 * f); }

static const float selfPlaneTolerance = 0.02;
// [S24] screen-space march: one pixel per step along the ray's screen line, two pixels after the first
// kSSRFineSteps. iterationCount x kSSRPxPerIter bounds the samples.
static const float kSSRPxPerIter = 4;
static const float kSSRNear = 0.15;        // view-space distance where a ray heading at the camera is clipped
static const int kSSRFineSteps = 48;

// [S24] Walks the ray's screen line one pixel per sample (two after kSSRFineSteps). 1/w is affine along that line, so the
// ray's view depth at every pixel is exact. A hit is the pixel whose scene depth lies inside the ray's depth interval over
// that pixel, so a one-pixel object cannot be stepped over. Depth is read with Load (no filtering across silhouettes).
bool traceScreenRay(float3 position, float3 reflection, out float4 hitColor, out float hitDepth, float depth, float3 normal, Texture2D textureFrame, SamplerState textureFrameSampler, float lobeTan, float hintDepth, float hintTol, out bool wentBehind)
{
    wentBehind = false;
    hitColor = float4(0, 0, 0, 0);
    hitDepth = 0.0;

    const float4 shapeA = ssrShapeA();
    const float maxReflectionDepth = shapeA.x;   // reach: ray length from the surface (m)
    const float slopeK = shapeA.z;               // surface continuity limit, pixel footprints of depth change per pixel

    // into last frame's view space, where the depth copy and the lit scene copy live
    reflection += position;
    position = mul(inv_modelview_delta, float4(position, 1)).xyz;
    reflection = mul(inv_modelview_delta, float4(reflection, 1)).xyz;
    reflection -= position;
    normal = normalize(mul(inv_modelview_delta, float4(normal, 0)).xyz);

    float originDepth = -position.z;
    if (originDepth <= depthRejectBias)
        return false;

    // ray extent from the depth travel cap, clipped at the near plane when heading at the camera
    float rayLen = maxReflectionDepth;   // the ray is cut at the reach, whichever way it points
    if (reflection.z > 0.0)
        rayLen = min(rayLen, (originDepth - kSSRNear) / reflection.z);
    if (rayLen <= 0.01)
        return false;

    float4 h0 = mul(last_projection_matrix, float4(position, 1));
    float4 h1 = mul(last_projection_matrix, float4(position + reflection * rayLen, 1));
    uint texW, texH;
    sceneDepth.GetDimensions(texW, texH);
    float2 res = float2(texW, texH);

    float k0 = 1.0 / h0.w, k1 = 1.0 / h1.w;
    float2 s0 = float2(h0.x * k0 * 0.5 + 0.5, 0.5 - h0.y * k0 * 0.5) * res;
    float2 s1 = float2(h1.x * k1 * 0.5 + 0.5, 0.5 - h1.y * k1 * 0.5) * res;
    float2 dS = s1 - s0;
    float major = max(abs(dS.x), abs(dS.y));
    if (major < 2.0)
        return false;
    float invMajor = 1.0 / major;
    dS *= invMajor;
    float dk = (k1 - k0) * invMajor;
    float pixWorld = 2.0 / (res.y * last_projection_matrix[1][1]);   // world size of one pixel per metre of depth
    int maxSteps = (int)(iterationCount * kSSRPxPerIter);

    bool behind = false;
    float prevZs = 0.0;
    bool prevFront = false;
    float hitP = 0.0;
    float hitZs = 0.0;
    float3 hitSp = 0.0;
    bool hit = false;
    float hitNotch = 0.0;
    float hitConf = 1.0;      // 1 for an exact crossing; a hit accepted only by the distance bias fades with how far behind it was
    float hitSampP = -1.0;    // march position the colour is read at; < 0 = the hit pixel centre
    float prevP = 0.0;
    const float4 mb = ssrShapeD();
    const float3 dissolveSE = ssrShapeE();

    [loop]
    for (int i = 1; i <= maxSteps; i++)
    {
        int st = i <= kSSRFineSteps ? 1 : 2;
        float p = (float)(i <= kSSRFineSteps ? i : 2 * i - kSSRFineSteps);   // pixels travelled along the major axis
        if (p > major)
            break;
        float2 s = s0 + dS * p;
        int2 tx = int2(floor(s));
        if (tx.x < 0 || tx.y < 0 || tx.x >= (int)texW || tx.y >= (int)texH)
            break;
        float k = k0 + dk * p;
        float wa = 1.0 / max(k - 0.5 * dk * st, 1.0e-6);
        float wb = 1.0 / max(k + 0.5 * dk * st, 1.0e-6);
        float lo = min(wa, wb), hi = max(wa, wb);       // ray depth range over this pixel

        float d = sceneDepth.Load(int3(tx, 0)).r;
        float2 uv = (float2(tx) + 0.5) / res;
        uv.y = 1.0 - uv.y;
        float4 sp = getPositionWithDepth(uv, d);
        float zs = -sp.z;

        bool front = zs >= hi;
        if (!front && dot(sp.xyz - position, normal) < selfPlaneTolerance)
            front = true;                                // the origin's own surface cannot be reflected

        if (front)
        {
            behind = false;
        }
        else if (zs >= lo)
        {
            hit = true; hitP = p; hitZs = zs; hitSp = sp.xyz; hitNotch = (float)i / kSSRPxPerIter;            // the surface lies inside this pixel's ray interval: exact crossing
            break;
        }
        else if (!behind)
        {
            // the ray went behind a surface that was continuous with the last pixel: the crossing fell between two centres
            float dz = abs(zs - prevZs);
            // [S24] gap fill acts along the surface slope, not in raw depth: a continuous surface is accepted over a wider window and
            // a longer run behind it (grazing planes such as seats and slats close up), while steep or isolated edges stay as thin as before
            const float gapFill = 1.0 + 4.0 * mb.z * ssrDissolveRamp((float)i / kSSRPxPerIter, dissolveSE);
            float continuity = (prevFront && dz < slopeK * gapFill * pixWorld * zs * (float)st) ? dz * gapFill : 0.0;
            // hintDepth: surface depth a neighbour's reflection hit on, accepted here even past the normal tolerance (neighbour fill)
            // a surface that runs on from the previous pixel, however grazing (a table top seen edge-on changes depth a lot per pixel);
            // wires and rails jump by metres to what lies behind them and fail this
            const bool runsOn = prevFront && dz < 64.0 * pixWorld * zs * (float)st;
            if (lo - zs <= distanceBias + continuity || (hintDepth > 0.0 && runsOn && abs(zs - hintDepth) < hintTol))
            {
                // [S24] redraw at the crossing: the ray went behind this surface somewhere between the previous step and this one.
                // Reading the colour at that point (not at the pixel the bias happened to accept) stops a biased hit smearing the
                // same pixel along the ray path. A hit accepted by the bias alone, with no continuous surface under it, also fades
                // with how far behind the surface the ray was.
                if (prevFront && runsOn)
                {
                    float gapPrev = max(prevZs - 1.0 / max(k0 + dk * prevP, 1.0e-6), 0.0);
                    float gapCur = max(1.0 / max(k0 + dk * p, 1.0e-6) - zs, 0.0);
                    hitSampP = prevP + (p - prevP) * saturate(gapPrev / max(gapPrev + gapCur, 1.0e-6));
                }
                else if (continuity <= 0.0 && distanceBias > 1.0e-6)
                {
                    hitConf = 1.0 - smoothstep(0.5 * distanceBias, distanceBias, lo - zs);
                }
                hit = true; hitP = p; hitZs = zs; hitSp = sp.xyz; hitNotch = (float)i / kSSRPxPerIter;
                break;
            }
            behind = true;
            // only a surface continuous with its neighbour pixel counts: wires, rails and other thin objects jump in depth
            // to what lies behind them, so their real gaps are never offered to the neighbour fill
            if (runsOn)
                wentBehind = true;
        }
        prevZs = zs;
        prevFront = front;
        prevP = p;
    }

    if (hit)
    {
        float2 hs = hitSampP >= 0.0 ? s0 + dS * hitSampP : floor(s0 + dS * hitP) + 0.5;
        // [S24] ray cone: the roughness lobe at the hit (lobeTan x distance travelled, in pixels) selects the mip, a deterministic
        // filter instead of a per-pixel random ray. lobeTan 0 (mirror) stays at mip 0.
        float footPx = lobeTan * length(hitSp - position) / max(pixWorld * hitZs, 1.0e-6);
        hitColor = textureFrame.SampleLevel(textureFrameSampler, hs / res, log2(max(max(shapeA.w * footPx, mb.w * 0.25 * ssrDissolveRamp(hitNotch, dissolveSE) * hitP), 1.0)));
        hitDepth = hitZs;
        // reach fade: the further along the ray the hit is, the more the probe shows through (blend, not darkening)
        float t = saturate(length(hitSp - position) / maxReflectionDepth);
        hitConf *= 1.0 - pow(t, shapeA.y);
        // march blend: hits found past the blend step fade toward the probe; alpha carries the weight to the caller
        hitColor.a = hitConf * (mb.y > 0.001 ? 1.0 - smoothstep(mb.x - 0.5 * mb.y, mb.x + 0.5 * mb.y, hitNotch) : (hitNotch <= mb.x ? 1.0 : 0.0));
    }
    return hit;
}

// 128-entry Poisson-disc sample table, ported verbatim from the GLSL source.
static const float3 POISSON3D_SAMPLES[128] =
{
    float3(0.5433144, 0.1122154, 0.2501391),
    float3(0.6575254, 0.721409, 0.16286),
    float3(0.02888453, 0.05170321, 0.7573566),
    float3(0.06635678, 0.8286457, 0.07157445),
    float3(0.8957489, 0.4005505, 0.7916042),
    float3(0.3423355, 0.5053263, 0.9193521),
    float3(0.9694794, 0.9461077, 0.5406441),
    float3(0.9975473, 0.02789414, 0.7320132),
    float3(0.07781899, 0.3862341, 0.918594),
    float3(0.4439073, 0.9686955, 0.4055861),
    float3(0.9657035, 0.6624081, 0.7082613),
    float3(0.7712346, 0.07273269, 0.3292839),
    float3(0.2489169, 0.2550394, 0.1950516),
    float3(0.7249326, 0.9328285, 0.3352458),
    float3(0.6028461, 0.4424961, 0.5393377),
    float3(0.2879795, 0.7427881, 0.6619173),
    float3(0.3193627, 0.0486145, 0.08109283),
    float3(0.1233155, 0.602641, 0.4378719),
    float3(0.9800708, 0.211729, 0.6771586),
    float3(0.4894537, 0.3319927, 0.8087631),
    float3(0.4802743, 0.6358885, 0.814935),
    float3(0.2692913, 0.9911493, 0.9934899),
    float3(0.5648789, 0.8553897, 0.7784553),
    float3(0.8497344, 0.7870212, 0.02065313),
    float3(0.7503014, 0.2826185, 0.05412734),
    float3(0.8045461, 0.6167251, 0.9532926),
    float3(0.04225039, 0.2141281, 0.8678675),
    float3(0.07116079, 0.9971236, 0.3396397),
    float3(0.464099, 0.480959, 0.2775862),
    float3(0.6346927, 0.31871, 0.6588384),
    float3(0.449012, 0.8189669, 0.2736875),
    float3(0.452929, 0.2119148, 0.672004),
    float3(0.01506042, 0.7102436, 0.9800494),
    float3(0.1970513, 0.4713539, 0.4644522),
    float3(0.13715, 0.7253224, 0.5056525),
    float3(0.9006432, 0.5335414, 0.02206874),
    float3(0.9960898, 0.7961011, 0.01468861),
    float3(0.3386469, 0.6337739, 0.9310676),
    float3(0.1745718, 0.9114985, 0.1728188),
    float3(0.6342545, 0.5721557, 0.4553517),
    float3(0.1347412, 0.1137158, 0.7793725),
    float3(0.3574478, 0.3448052, 0.08741581),
    float3(0.7283059, 0.4753885, 0.2240275),
    float3(0.8293507, 0.9971212, 0.2747005),
    float3(0.6501846, 0.000688076, 0.7795712),
    float3(0.01149416, 0.4930083, 0.792608),
    float3(0.666189, 0.1875442, 0.7256873),
    float3(0.8538797, 0.2107637, 0.1547532),
    float3(0.5826825, 0.9750752, 0.9105834),
    float3(0.8914346, 0.08266425, 0.5484225),
    float3(0.4374518, 0.02987111, 0.7810078),
    float3(0.2287418, 0.1443802, 0.1176908),
    float3(0.2671157, 0.8929081, 0.8989366),
    float3(0.5425819, 0.5524959, 0.6963879),
    float3(0.3515188, 0.8304397, 0.0502702),
    float3(0.3354864, 0.2130747, 0.141169),
    float3(0.9729427, 0.3509927, 0.6098799),
    float3(0.7585629, 0.7115368, 0.9099342),
    float3(0.0140543, 0.6072157, 0.9436461),
    float3(0.9190664, 0.8497264, 0.1643751),
    float3(0.1538157, 0.3219983, 0.2984214),
    float3(0.8854713, 0.2968667, 0.8511457),
    float3(0.1910622, 0.03047311, 0.3571215),
    float3(0.2456353, 0.5568692, 0.3530164),
    float3(0.6927255, 0.8073994, 0.5808484),
    float3(0.8089353, 0.8969175, 0.3427134),
    float3(0.194477, 0.7985603, 0.8712182),
    float3(0.7256182, 0.5653068, 0.3985921),
    float3(0.9889427, 0.4584851, 0.8363391),
    float3(0.5718582, 0.2127113, 0.2950557),
    float3(0.5480209, 0.0193435, 0.2992659),
    float3(0.6598953, 0.09478426, 0.92187),
    float3(0.1385615, 0.2193868, 0.205245),
    float3(0.7623423, 0.1790726, 0.1508465),
    float3(0.7569032, 0.3773386, 0.4393887),
    float3(0.5842971, 0.6538072, 0.5224424),
    float3(0.9954313, 0.5763943, 0.9169143),
    float3(0.001311183, 0.340363, 0.1488652),
    float3(0.8167927, 0.4947158, 0.4454727),
    float3(0.3978434, 0.7106082, 0.002727509),
    float3(0.5459411, 0.7473233, 0.7062873),
    float3(0.4151598, 0.5614617, 0.4748358),
    float3(0.4440694, 0.1195122, 0.9624678),
    float3(0.1081301, 0.4813806, 0.07047641),
    float3(0.2402785, 0.3633997, 0.3898734),
    float3(0.2317942, 0.6488295, 0.4221864),
    float3(0.01145542, 0.9304277, 0.4105759),
    float3(0.3563728, 0.9228861, 0.3282344),
    float3(0.855314, 0.6949819, 0.3175117),
    float3(0.730832, 0.01478493, 0.5728671),
    float3(0.9304829, 0.02653277, 0.712552),
    float3(0.4132186, 0.4127623, 0.6084146),
    float3(0.7517329, 0.9978395, 0.1330464),
    float3(0.5210338, 0.4318751, 0.9721575),
    float3(0.02953994, 0.1375937, 0.9458942),
    float3(0.1835506, 0.9896691, 0.7919457),
    float3(0.3857062, 0.2682322, 0.1264563),
    float3(0.6319699, 0.8735335, 0.04390657),
    float3(0.5630485, 0.3339024, 0.993995),
    float3(0.90701, 0.1512893, 0.8970422),
    float3(0.3027443, 0.1144253, 0.1488708),
    float3(0.9149003, 0.7382028, 0.7914025),
    float3(0.07979286, 0.6892691, 0.2866171),
    float3(0.7743186, 0.8046008, 0.4399814),
    float3(0.3128662, 0.4362317, 0.6030678),
    float3(0.1133721, 0.01605821, 0.391872),
    float3(0.5185481, 0.9210006, 0.7889017),
    float3(0.8217013, 0.325305, 0.1668191),
    float3(0.8358996, 0.1449739, 0.3668382),
    float3(0.1778213, 0.5599256, 0.1327691),
    float3(0.06690693, 0.5508637, 0.07212365),
    float3(0.9750564, 0.284066, 0.5727578),
    float3(0.4350255, 0.8949825, 0.03574753),
    float3(0.8931149, 0.9177974, 0.8123496),
    float3(0.9055127, 0.989903, 0.813235),
    float3(0.2897243, 0.3123978, 0.5083504),
    float3(0.1519223, 0.3958645, 0.2640327),
    float3(0.6840154, 0.6463035, 0.2346607),
    float3(0.986473, 0.8714055, 0.3960275),
    float3(0.6819352, 0.4169535, 0.8379834),
    float3(0.9147297, 0.6144146, 0.7313942),
    float3(0.6554981, 0.5014008, 0.9748477),
    float3(0.9805915, 0.1318207, 0.2371372),
    float3(0.5980836, 0.06796348, 0.9941338),
    float3(0.6836596, 0.9917196, 0.2319056),
    float3(0.5276511, 0.2745509, 0.5422578),
    float3(0.829482, 0.03758276, 0.1240466),
    float3(0.2698198, 0.0002266169, 0.3449324)
};

float3 getPoissonSample(int i)
{
    return POISSON3D_SAMPLES[i] * 2 - 1;
}

float tapScreenSpaceReflection(int totalSamples, float2 tc, float3 viewPos, float3 n, inout float4 collectedColor, Texture2D source, SamplerState sourceSampler, float glossiness)
{
#ifdef TRANSPARENT_SURFACE
    collectedColor = float4(1, 0, 1, 1);
    return 0.f;
#endif
    collectedColor = float4(0, 0, 0, 0);
    int hits = 0;

    float depth = -viewPos.z;

    float3 rayDirection = normalize(reflect(viewPos, normalize(n)));

    // The GLSL original also computes a `jitter` value here that is never
    // read anywhere in the function - omitted rather than carried over dead.
    //
    // The 3 geometric falloff terms below (screen-position, viewing angle,
    // far-distance) are sqrt()'d - keeps 0->0 and 1->1 but lifts mid-range
    // values so a decent-but-not-perfect angle/position isn't crushed as hard.
    // A 4th hardcoded glossiness-gate term from the original is removed:
    // redundant with (and stricter than) reflectionProbeF.hlsl's exposed,
    // user-tunable ssrGlossThreshold, which every caller already clears.
    float2 screenpos = 1 - abs(tc * 2 - 1);
    const float2 shapeC = ssrShapeC();
    float vignette = sqrt(clamp((abs(screenpos.x) * abs(screenpos.y)) * shapeC.x, 0, 1));
    // [S24] glancing-angle fade. The inherited term, (dot * 0.5 + 0.5) * k - 0.8, was zero for a surface seen face-on, so looking down
    // at a floor cut SSR out in a round patch around the camera. facing is 1 face-on and 0 edge-on; only the glancing end fades.
    float facing = abs(dot(normalize(viewPos), n));
    vignette *= sqrt(saturate(facing * shapeC.y));

    float zFar = 128.0;
    vignette *= sqrt(clamp(1.0 + (viewPos.z / zFar), 0.0, 1.0));

    float4 hitpoint;
    float hitBlend = 1.0;
    const float4 shapeB = ssrShapeB();

    glossiness = 1 - glossiness;

    // [S24] one steady ray per pixel; the roughness lobe is a mip filter at the hit (see traceScreenRay), not a random direction
    totalSamples = 1;

    // [S24] soft gate: legacy glossiness is a per-texel specular alpha, so a hard cut flipped SSR on and off pixel to pixel.
    // Full strength from the gloss threshold (never below 0.70), fading out over the 0.15 of gloss beneath it.
    const float gateHi = max(ssrGlossThreshold, 0.70);
    float gate = smoothstep(gateHi - 0.15, gateHi, 1.0 - glossiness);
    if (gate > 0.0)
    {
        if (vignette > 0)
        {
            {
                bool wentBehind;
                bool hit = traceScreenRay(viewPos, rayDirection, hitpoint, depth, depth, n, source, sourceSampler, glossiness, 0.0, 0.0, wentBehind);

                // [S24] neighbour fill: a ray that passed behind a surface and found nothing asks a coplanar neighbour (above, below,
                // left, right) what it hits. The neighbour only supplies the DEPTH of that surface; this pixel's own ray is then
                // traced again accepting a surface at that depth, so the reflection lands in its own place and does not drift.
                const float nbrR = ssrShapeE().z;
                if (!hit && wentBehind && nbrR > 0.5)
                {
                    uint nw, nh;
                    sceneDepth.GetDimensions(nw, nh);
                    const float2 nbrOff[4] = { float2(0, 1), float2(0, -1), float2(1, 0), float2(-1, 0) };
                    [unroll]
                    for (int ni = 0; ni < 4; ni++)
                    {
                        float2 tcN = tc + nbrOff[ni] * nbrR / float2(nw, nh);
                        if (hit || any(tcN < 0.0) || any(tcN > 1.0))
                            continue;
                        float3 posN = getPositionWithDepth(tcN, getDepth(tcN)).xyz;
                        float3 nN = normalize(getNorm(tcN).xyz);
                        if (dot(nN, n) > 0.98 && abs(dot(posN - viewPos, n)) < 0.02 + 0.004 * (-viewPos.z))
                        {
                            float4 hp;
                            float hdN;
                            bool wb;
                            if (traceScreenRay(posN, normalize(reflect(posN, nN)), hp, hdN, -viewPos.z, nN, source, sourceSampler, glossiness, 0.0, 0.0, wb))
                            {
                                float4 own;
                                float hdOwn;
                                if (traceScreenRay(viewPos, rayDirection, own, hdOwn, -viewPos.z, n, source, sourceSampler, glossiness, hdN, (0.1 + 0.05 * nbrR) * (1.0 + 0.1 * hdN), wb))
                                {
                                    hit = true;
                                    hitpoint = own;
                                    hitpoint.a *= 0.85;
                                }
                            }
                        }
                    }
                }

                if (hit && dot(hitpoint.rgb, float3(0.333, 0.334, 0.333)) < 0.0008)
                {
                    hit = false;
                }

                hitBlend = hitpoint.a;
                hitpoint.a = 0;

                float hitLuminance = dot(hitpoint.rgb, float3(0.2126, 0.7152, 0.0722));
                if (hitLuminance > 4.0)   // firefly guard: no single bright pixel may exceed this
                {
                    hitpoint.rgb *= 4.0 / hitLuminance;
                }

                if (hit)
                {
                    ++hits;
                    collectedColor += hitpoint;
                    collectedColor.a += 1;
                }
            }

            if (hits > 0)
            {
                collectedColor /= hits;
                // Tunable color/luminosity boost (not physically derived):
                // lifts saturation slightly then overall brightness, since raw
                // SSR hits otherwise look dark/desaturated.
                float luminance = dot(collectedColor.rgb, float3(0.2126, 0.7152, 0.0722));
                collectedColor.rgb = lerp(float3(luminance, luminance, luminance), collectedColor.rgb, shapeB.y) * shapeB.x;
                // Light-source boost: bright pixels (lamps, screens, windows)
                // get an extra lift above the flat boost above via a smooth
                // quadratic ramp, so they visibly pop in the reflection.
                float highlight = saturate((luminance - 0.25) / 0.5);
                collectedColor.rgb += collectedColor.rgb * highlight * highlight * shapeB.z;
            }
            else
            {
                collectedColor = float4(0, 0, 0, 0);
            }
        }
    }
    float hitAlpha = hits * hitBlend;
    hitAlpha /= totalSamples;
    // Final combined weight boosted 2x so a real hit reaches closer to a full
    // override of the cube probe. hitAlpha=0 on zero hits, so this only
    // strengthens a real hit, never manufactures one.
    collectedColor.a = saturate(hitAlpha * vignette * 2.0 * gate);
    return (float)hits;
}

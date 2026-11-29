/**
 * @file kvmapfx.cpp
 * @brief S24 Map effects: relief, contours, water depth, extruded buildings with sun shadows, and the screen effects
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

#include "llviewerprecompiledheaders.h"

#include "kvmapfx.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llenvironment.h"
#include "llfontdx.h"
#include "llimage.h"
#include "llquaternion.h"
#include "llsurface.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llworld.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

// +--------------------------------------------------------------------------+
// | S24 Map effects                                                          |
// |                                                                          |
// | Everything here is drawn from what the viewer already holds: the        |
// | heights of the regions around you (relief, contours, water depth), the   |
// | objects it knows (buildings, with sun shadows) and the sun of the world. |
// | Far regions come as a flat picture and get none of it.                   |
// +--------------------------------------------------------------------------+

namespace
{
    // the relief picture is made from the south row up, as the land picture is read; flip it here if a map ever shows mirrored
    constexpr bool kReliefFlipV = false;
    constexpr S32 kReliefSize = 256;

    struct Sun
    {
        F32 x = 0.5f;
        F32 y = 0.5f;
        F32 z = 0.7f;
        bool night = false;
    };

    // the direction to the sun in region axes (east, north, up), from the world or from the settings
    Sun currentSun()
    {
        Sun s;
        LLVector3 d;
        if (gSavedSettings.getBOOL("KVMapSunFollow"))
        {
            d = LLEnvironment::instance().getSunDirection();
            if (d.mV[VZ] < 0.03f)
            {
                // the sun is down: a dim light from a fixed low angle so the land keeps its shape
                s.night = true;
                d.set(0.5f, 0.5f, 0.28f);
            }
        }
        else
        {
            const F32 az = gSavedSettings.getF32("KVMapSunAz") * DEG_TO_RAD;
            const F32 el = llclamp(gSavedSettings.getF32("KVMapSunEl"), 5.f, 88.f) * DEG_TO_RAD;
            d.set(cosf(el) * sinf(az), cosf(el) * cosf(az), sinf(el));
        }
        d.normalize();
        s.x = d.mV[VX];
        s.y = d.mV[VY];
        s.z = std::max(0.12f, d.mV[VZ]);
        return s;
    }

    struct Px
    {
        F32 r = 0.f, g = 0.f, b = 0.f, a = 0.f;
    };

    // source over, non-premultiplied
    void over(Px& d, F32 r, F32 g, F32 b, F32 a)
    {
        if (a <= 0.f) { return; }
        const F32 oa = a + d.a * (1.f - a);
        if (oa <= 0.f) { return; }
        d.r = (r * a + d.r * d.a * (1.f - a)) / oa;
        d.g = (g * a + d.g * d.a * (1.f - a)) / oa;
        d.b = (b * a + d.b * d.a * (1.f - a)) / oa;
        d.a = oa;
    }

    // the settings and look that make a relief picture: when any changes the picture is made again
    U32 reliefKey(const Sun& sun, const LLColor4& accent)
    {
        U32 key = 17;
        auto mixin = [&key](U32 v) { key = key * 1000003u ^ v; };
        mixin(gSavedSettings.getBOOL("KVMapRelief") ? 1u : 0u);
        mixin(gSavedSettings.getBOOL("KVMapContours") ? 1u : 0u);
        mixin(gSavedSettings.getBOOL("KVMapWater") ? 1u : 0u);
        mixin((U32)(gSavedSettings.getF32("KVMapHill") * 100.f));
        mixin((U32)(gSavedSettings.getF32("KVMapContourStep") * 10.f));
        mixin((U32)(accent.mV[0] * 255.f) | ((U32)(accent.mV[1] * 255.f) << 8) | ((U32)(accent.mV[2] * 255.f) << 16));
        // two degrees of sun movement
        mixin((U32)(std::lround(atan2f(sun.y, sun.x) * RAD_TO_DEG / 2.f) + 1000));
        mixin((U32)(std::lround(asinf(llclamp(sun.z, 0.f, 1.f)) * RAD_TO_DEG / 2.f)));
        return key;
    }

    void buildRelief(LLViewerRegion* regionp, LLPointer<LLImageRaw>& out_raw, LLPointer<LLViewerTexture>& out_tex, const Sun& sun, const LLColor4& accent)
    {
        const S32 N = kReliefSize;
        const F32 R = regionp->getWidth();
        const F32 step = R / (F32)N;
        const LLSurface& land = regionp->getLand();
        const F32 water = regionp->getWaterHeight();
        const bool hill = gSavedSettings.getBOOL("KVMapRelief");
        const bool cont = gSavedSettings.getBOOL("KVMapContours");
        const bool deep = gSavedSettings.getBOOL("KVMapWater");
        const F32 hs = llclamp(gSavedSettings.getF32("KVMapHill"), 0.f, 1.f);
        const F32 ci = llclamp(gSavedSettings.getF32("KVMapContourStep"), 1.f, 40.f);

        // one ring more than the picture, so every pixel has all its neighbours
        const S32 W2 = N + 2;
        std::vector<F32> h((size_t)W2 * W2);
        for (S32 j = -1; j <= N; ++j)
        {
            for (S32 i = -1; i <= N; ++i)
            {
                const F32 x = llclamp((F32)i * step, 0.f, R - 0.01f);
                const F32 y = llclamp((F32)j * step, 0.f, R - 0.01f);
                h[(size_t)(j + 1) * W2 + (i + 1)] = land.resolveHeightRegion(x, y);
            }
        }

        if (out_raw.isNull() || out_raw->getWidth() != N) { out_raw = new LLImageRaw(N, N, 4); }
        {
            LLImageDataLock lock(out_raw);
            U8* data = out_raw->getData();
            for (S32 y = 0; y < N; ++y)
            {
                for (S32 x = 0; x < N; ++x)
                {
                    const size_t i = (size_t)(y + 1) * W2 + (x + 1);
                    const F32 hc = h[i];
                    const F32 dzdx = (h[i + 1] - h[i - 1]) * 0.5f / step;
                    const F32 dzdy = (h[i + W2] - h[i - W2]) * 0.5f / step;
                    Px px;
                    if (hc < water)
                    {
                        if (deep)
                        {
                            const F32 dep = llclamp((water - hc) / 22.f, 0.f, 1.f);
                            over(px, 0.05f + 0.07f * (1.f - dep), 0.20f + 0.14f * (1.f - dep), 0.32f + 0.12f * (1.f - dep), 0.28f + 0.5f * dep);
                        }
                    }
                    else if (hill)
                    {
                        // the slope of the ground against the sun: shade on the side away from it, a lift on the side towards it
                        const F32 k = 2.2f;
                        const F32 nx = -dzdx * k, ny = -dzdy * k, nz = 1.f;
                        const F32 len = sqrtf(nx * nx + ny * ny + nz * nz);
                        const F32 diff = std::max(0.f, (nx * sun.x + ny * sun.y + nz * sun.z) / len);
                        const F32 m = 1.f - hs + hs * (0.45f + 0.85f * diff);
                        if (m < 1.f) { over(px, 0.f, 0.f, 0.f, (1.f - m) * 0.85f); }
                        else { over(px, 1.f, 1.f, 1.f, std::min(0.45f, (m - 1.f) * 0.7f)); }
                    }
                    if (cont && hc >= water)
                    {
                        const F32 v = hc / ci;
                        const F32 fr = v - floorf(v);
                        const F32 grad = std::max(0.18f, sqrtf(dzdx * dzdx + dzdy * dzdy));
                        const F32 dist = std::min(fr, 1.f - fr) * ci / grad;
                        if (dist < 1.f)
                        {
                            const bool strong = ((S32)std::lround(v)) % 5 == 0;
                            over(px, accent.mV[0], accent.mV[1], accent.mV[2], (1.f - dist) * (strong ? 0.75f : 0.38f));
                        }
                    }
                    const S32 row = kReliefFlipV ? (N - 1 - y) : y;
                    U8* p = data + ((size_t)row * N + x) * 4;
                    p[0] = (U8)llclamp(px.r * 255.f, 0.f, 255.f);
                    p[1] = (U8)llclamp(px.g * 255.f, 0.f, 255.f);
                    p[2] = (U8)llclamp(px.b * 255.f, 0.f, 255.f);
                    p[3] = (U8)llclamp(px.a * 255.f, 0.f, 255.f);
                }
            }
        }
        out_tex = LLViewerTextureManager::getLocalTexture(out_raw.get(), false);
    }
}

// +--------------------------------------------------------------------------+
// | RELIEF                                                                   |
// +--------------------------------------------------------------------------+

namespace
{
    struct ReliefPicture
    {
        LLPointer<LLImageRaw> raw;
        LLPointer<LLViewerTexture> tex;
        U32 key = 0;
        S32 builds = 0;
        F64 builtAt = 0.0;
    };
    std::map<U64, ReliefPicture> sRelief;
}

void KVMapFx::drawRelief(LLViewerRegion* regionp, F32 left, F32 bottom, F32 right, F32 top, const LLColor4& accent)
{
    if (!regionp || !regionp->getLand().hasZData()) { return; }
    if (!gSavedSettings.getBOOL("KVMapRelief") && !gSavedSettings.getBOOL("KVMapContours") && !gSavedSettings.getBOOL("KVMapWater")) { return; }

    const Sun sun = currentSun();
    const U32 key = reliefKey(sun, accent);
    ReliefPicture& relief = sRelief[regionp->getHandle()];
    const F64 now = LLTimer::getElapsedSeconds();
    // the heights of a region arrive in patches: the first picture is made again a few times while they come in
    const bool stale = relief.builds < 3 && now - relief.builtAt > 8.0;
    static U32 s_frame = 0;
    static S32 s_built = 0;
    if (s_frame != LLFrameTimer::getFrameCount()) { s_frame = LLFrameTimer::getFrameCount(); s_built = 0; }
    if ((relief.tex.isNull() || relief.key != key || stale) && s_built < 1)
    {
        ++s_built;
        buildRelief(regionp, relief.raw, relief.tex, sun, accent);
        relief.key = key;
        relief.builtAt = now;
        ++relief.builds;
    }
    if (relief.tex.isNull()) { return; }

    gDX.getTexUnit(0)->bind(relief.tex);
    gDX.color4f(1.f, 1.f, 1.f, 1.f);
    gDX.begin(LLRender::TRIANGLES);
    {
        gDX.texCoord2f(0.f, 1.f); gDX.vertex2f(left, top);
        gDX.texCoord2f(0.f, 0.f); gDX.vertex2f(left, bottom);
        gDX.texCoord2f(1.f, 0.f); gDX.vertex2f(right, bottom);

        gDX.texCoord2f(0.f, 1.f); gDX.vertex2f(left, top);
        gDX.texCoord2f(1.f, 0.f); gDX.vertex2f(right, bottom);
        gDX.texCoord2f(1.f, 1.f); gDX.vertex2f(right, top);
    }
    gDX.end();
    gDX.flush();

    // pictures of regions that are gone
    static U32 s_prune = 0;
    if ((++s_prune % 600) == 0)
    {
        for (auto it = sRelief.begin(); it != sRelief.end();)
        {
            if (LLWorld::getInstance()->getRegionFromHandle(it->first)) { ++it; } else { it = sRelief.erase(it); }
        }
    }
}

// +--------------------------------------------------------------------------+
// | BUILDINGS                                                                |
// +--------------------------------------------------------------------------+

namespace
{
    struct MapBox
    {
        LLVector3d center;
        F32 hx = 0.f;
        F32 hy = 0.f;
        F32 h = 0.f;
        F32 cosy = 1.f;
        F32 siny = 0.f;
        F32 dist = 0.f;
    };
    std::vector<MapBox> sBoxes;
    F64 sBoxesAt = -10.0;
    LLVector3d sBoxesCentre;

    // the objects near a point as boxes: where, how big, how turned. Twice a second, or when the point moves far.
    void collectBoxes(const LLVector3d& centre, F32 radius_m)
    {
        const F64 now = LLTimer::getElapsedSeconds();
        if (now - sBoxesAt < 0.5 && (centre - sBoxesCentre).length() < radius_m * 0.25) { return; }
        sBoxesAt = now;
        sBoxesCentre = centre;
        sBoxes.clear();
        gObjectList.forEachMapObject([&](LLViewerObject* o)
        {
            if (!o || o->isDead() || !o->getRegion() || o->isOrphaned() || o->isAttachment() || o->isAvatar()) { return; }
            if (o->getPCode() != LL_PCODE_VOLUME) { return; }
            const LLVector3& s = o->getScale();
            const F32 big = std::max(s.mV[VX], s.mV[VY]);
            if (big < 2.f || big > 128.f || s.mV[VZ] < 0.4f || s.mV[VZ] > 400.f) { return; }
            const LLVector3d pos = o->getPositionGlobal();
            const F32 d = (F32)(pos - centre).length();
            if (d > radius_m) { return; }
            F32 roll, pitch, yaw;
            o->getRotationRegion().getEulerAngles(&roll, &pitch, &yaw);
            MapBox b;
            b.center = pos;
            b.hx = s.mV[VX] * 0.5f;
            b.hy = s.mV[VY] * 0.5f;
            b.h = s.mV[VZ];
            b.cosy = cosf(yaw);
            b.siny = sinf(yaw);
            b.dist = d;
            sBoxes.push_back(b);
        });
        const size_t kMax = 1200;
        if (sBoxes.size() > kMax)
        {
            std::nth_element(sBoxes.begin(), sBoxes.begin() + kMax, sBoxes.end(), [](const MapBox& a, const MapBox& b) { return a.dist < b.dist; });
            sBoxes.resize(kMax);
        }
    }

    struct P2 { F32 x, y; };

    // the convex outline of a few points, for a shadow
    std::vector<P2> convexHull(std::vector<P2> pts)
    {
        std::sort(pts.begin(), pts.end(), [](const P2& a, const P2& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
        auto cross = [](const P2& o, const P2& a, const P2& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
        std::vector<P2> hull;
        for (const P2& p : pts)
        {
            while (hull.size() >= 2 && cross(hull[hull.size() - 2], hull.back(), p) <= 0.f) { hull.pop_back(); }
            hull.push_back(p);
        }
        const size_t lower = hull.size() + 1;
        for (S32 i = (S32)pts.size() - 2; i >= 0; --i)
        {
            const P2& p = pts[(size_t)i];
            while (hull.size() >= lower && cross(hull[hull.size() - 2], hull.back(), p) <= 0.f) { hull.pop_back(); }
            hull.push_back(p);
        }
        if (!hull.empty()) { hull.pop_back(); }
        return hull;
    }
}

void KVMapFx::drawBuildings(const std::function<LLVector3(const LLVector3d&)>& to_view, const LLVector3d& centre, F32 ppm,
                            S32 W, S32 H, F32 lift_factor, const LLColor4& accent)
{
    if (!gSavedSettings.getBOOL("KVMapBuildings")) { return; }
    // zoomed far out a building is a speck
    if (ppm < 0.45f) { return; }
    const F32 radius_m = llclamp(0.75f * (F32)std::max(W, H) / ppm + 30.f, 40.f, 360.f);
    collectBoxes(centre, radius_m);
    if (sBoxes.empty()) { return; }

    const Sun sun = currentSun();
    const F32 scale = llclamp(gSavedSettings.getF32("KVMapBuildingScale"), 0.3f, 3.f);
    const bool shadows = gSavedSettings.getBOOL("KVMapShadows");
    const bool glow = gSavedSettings.getBOOL("KVMapGlow");
    const F32 light = sun.night ? 0.38f : 1.f;

    struct Item
    {
        const MapBox* box;
        P2 base[4];
        F32 lift;
        F32 key;
    };
    std::vector<Item> items;
    items.reserve(sBoxes.size());
    for (const MapBox& b : sBoxes)
    {
        Item it;
        it.box = &b;
        const F32 sx[4] = { -1.f, 1.f, 1.f, -1.f };
        const F32 sy[4] = { -1.f, -1.f, 1.f, 1.f };
        F32 minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
        for (S32 k = 0; k < 4; ++k)
        {
            const F32 lx = sx[k] * b.hx, ly = sy[k] * b.hy;
            LLVector3d c = b.center;
            c.mdV[VX] += lx * b.cosy - ly * b.siny;
            c.mdV[VY] += lx * b.siny + ly * b.cosy;
            const LLVector3 v = to_view(c);
            it.base[k] = { v.mV[VX], v.mV[VY] };
            minx = std::min(minx, v.mV[VX]); maxx = std::max(maxx, v.mV[VX]);
            miny = std::min(miny, v.mV[VY]); maxy = std::max(maxy, v.mV[VY]);
        }
        it.lift = llclamp(b.h * scale * ppm * lift_factor, 0.f, 500.f);
        if (maxx < -40.f || minx > W + 40.f || maxy + it.lift < -40.f || miny > H + 40.f) { continue; }
        it.key = (it.base[0].y + it.base[2].y) * 0.5f;
        items.push_back(it);
    }
    if (items.empty()) { return; }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.key > b.key; });

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    // shadows first, on the ground
    if (shadows && !sun.night)
    {
        for (const Item& it : items)
        {
            const MapBox& b = *it.box;
            const F32 len = std::min(b.h * scale, 90.f);
            const F32 shx = -(sun.x / sun.z) * len, shy = -(sun.y / sun.z) * len;
            std::vector<P2> pts;
            const F32 sx[4] = { -1.f, 1.f, 1.f, -1.f };
            const F32 sy[4] = { -1.f, -1.f, 1.f, 1.f };
            for (S32 k = 0; k < 4; ++k)
            {
                const F32 lx = sx[k] * b.hx, ly = sy[k] * b.hy;
                for (S32 s = 0; s < 2; ++s)
                {
                    LLVector3d c = b.center;
                    c.mdV[VX] += lx * b.cosy - ly * b.siny + (s ? shx : 0.f);
                    c.mdV[VY] += lx * b.siny + ly * b.cosy + (s ? shy : 0.f);
                    const LLVector3 v = to_view(c);
                    pts.push_back({ v.mV[VX], v.mV[VY] });
                }
            }
            const std::vector<P2> hull = convexHull(pts);
            if (hull.size() < 3) { continue; }
            gDX.begin(LLRender::TRIANGLES);
            gDX.color4f(0.f, 0.f, 0.f, 0.32f);
            for (size_t k = 1; k + 1 < hull.size(); ++k)
            {
                gDX.vertex2f(hull[0].x, hull[0].y);
                gDX.vertex2f(hull[k].x, hull[k].y);
                gDX.vertex2f(hull[k + 1].x, hull[k + 1].y);
            }
            gDX.end();
        }
    }

    // the buildings, far to near
    const F32 opacity = llclamp(gSavedSettings.getF32("KVMapBuildingOpacity"), 0.1f, 1.f);
    const LLColor4 wall = kvui::mix(LLColor4(0.50f, 0.58f, 0.70f, 1.f), accent, 0.16f);
    for (const Item& it : items)
    {
        const MapBox& b = *it.box;
        P2 top[4];
        for (S32 k = 0; k < 4; ++k) { top[k] = { it.base[k].x, it.base[k].y + it.lift }; }
        // the four walls; a wall faces us when its edge runs to the right on the screen
        const F32 nlx[4] = { 0.f, 1.f, 0.f, -1.f };
        const F32 nly[4] = { -1.f, 0.f, 1.f, 0.f };
        gDX.begin(LLRender::TRIANGLES);
        for (S32 e = 0; e < 4; ++e)
        {
            const S32 e2 = (e + 1) & 3;
            if (it.base[e2].x - it.base[e].x <= 0.f || it.lift < 0.5f) { continue; }
            const F32 nx = nlx[e] * b.cosy - nly[e] * b.siny;
            const F32 ny = nlx[e] * b.siny + nly[e] * b.cosy;
            const F32 sh = (std::max(0.f, nx * sun.x + ny * sun.y) * 0.9f + 0.22f) * (0.6f + 0.4f * sun.z) * light;
            gDX.color4f(wall.mV[0] * sh, wall.mV[1] * sh, wall.mV[2] * sh, opacity);
            gDX.vertex2f(it.base[e].x, it.base[e].y);
            gDX.vertex2f(it.base[e2].x, it.base[e2].y);
            gDX.vertex2f(top[e2].x, top[e2].y);
            gDX.vertex2f(it.base[e].x, it.base[e].y);
            gDX.vertex2f(top[e2].x, top[e2].y);
            gDX.vertex2f(top[e].x, top[e].y);
        }
        // the roof, a little lighter than the walls
        const F32 rs = (0.55f + 0.45f * sun.z) * 1.1f * light;
        gDX.color4f(wall.mV[0] * rs, wall.mV[1] * rs, wall.mV[2] * rs, opacity * 0.85f);
        gDX.vertex2f(top[0].x, top[0].y); gDX.vertex2f(top[1].x, top[1].y); gDX.vertex2f(top[2].x, top[2].y);
        gDX.vertex2f(top[0].x, top[0].y); gDX.vertex2f(top[2].x, top[2].y); gDX.vertex2f(top[3].x, top[3].y);
        gDX.end();

        if (glow && (b.h > 12.f || it.lift > 14.f))
        {
            const LLColor4 edge(accent.mV[0], accent.mV[1], accent.mV[2], 0.85f);
            for (S32 e = 0; e < 4; ++e)
            {
                const S32 e2 = (e + 1) & 3;
                dx_line_2d((S32)top[e].x, (S32)top[e].y, (S32)top[e2].x, (S32)top[e2].y, edge);
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | SCREEN EFFECTS                                                           |
// +--------------------------------------------------------------------------+

void KVMapFx::drawScreenFx(S32 W, S32 H)
{
    if (!gSavedSettings.getBOOL("KVMapFx")) { return; }
    if (W < 40 || H < 40) { return; }
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    // fine dark lines, a scan screen
    for (S32 y = 1; y < H; y += 3)
    {
        dx_rect_2d(LLRect(0, y + 1, W, y), LLColor4(0.f, 0.f, 0.f, 0.10f), true);
    }

    // a vignette: each edge fades from dark to nothing
    const F32 depth = 0.16f * (F32)std::min(W, H);
    const F32 a = 0.5f;
    auto edge = [&](F32 x0, F32 y0, F32 x1, F32 y1, F32 x2, F32 y2, F32 x3, F32 y3)
    {
        // (x0,y0)-(x1,y1) is the dark edge, (x2,y2)-(x3,y3) the clear one
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4f(0.f, 0.f, 0.f, a); gDX.vertex2f(x0, y0);
        gDX.color4f(0.f, 0.f, 0.f, a); gDX.vertex2f(x1, y1);
        gDX.color4f(0.f, 0.f, 0.f, 0.f); gDX.vertex2f(x2, y2);
        gDX.color4f(0.f, 0.f, 0.f, a); gDX.vertex2f(x0, y0);
        gDX.color4f(0.f, 0.f, 0.f, 0.f); gDX.vertex2f(x2, y2);
        gDX.color4f(0.f, 0.f, 0.f, 0.f); gDX.vertex2f(x3, y3);
        gDX.end();
    };
    edge(0.f, (F32)H, (F32)W, (F32)H, (F32)W, (F32)H - depth, 0.f, (F32)H - depth);   // top
    edge(0.f, 0.f, (F32)W, 0.f, (F32)W, depth, 0.f, depth);                           // bottom
    edge(0.f, 0.f, 0.f, (F32)H, depth, (F32)H, depth, 0.f);                           // left
    edge((F32)W, 0.f, (F32)W, (F32)H, (F32)W - depth, (F32)H, (F32)W - depth, 0.f);  // right
}

void KVMapFx::drawCompass(F32 x, F32 y, F32 radius, const LLColor4& accent)
{
    if (radius < 40.f) { return; }
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    // the ring itself
    const S32 segs = 96;
    for (S32 i = 0; i < segs; ++i)
    {
        const F32 a0 = F_TWO_PI * (F32)i / (F32)segs, a1 = F_TWO_PI * (F32)(i + 1) / (F32)segs;
        dx_line_2d((S32)(x + cosf(a0) * radius), (S32)(y + sinf(a0) * radius), (S32)(x + cosf(a1) * radius), (S32)(y + sinf(a1) * radius),
            LLColor4(accent.mV[0], accent.mV[1], accent.mV[2], 0.35f));
    }
    // ticks every 5 degrees: longer every 15, longest every 90
    for (S32 deg = 0; deg < 360; deg += 5)
    {
        const F32 a = (F32)deg * DEG_TO_RAD;
        const F32 len = deg % 90 == 0 ? 16.f : (deg % 15 == 0 ? 9.f : 4.f);
        const F32 al = deg % 90 == 0 ? 0.9f : (deg % 15 == 0 ? 0.6f : 0.35f);
        const F32 c = cosf(a), sn = sinf(a);
        dx_line_2d((S32)(x + c * radius), (S32)(y + sn * radius), (S32)(x + c * (radius - len)), (S32)(y + sn * (radius - len)),
            LLColor4(accent.mV[0], accent.mV[1], accent.mV[2], al));
    }
    // the pointer at north (up on the screen)
    gDX.begin(LLRender::TRIANGLES);
    gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], 0.9f);
    gDX.vertex2f(x, y + radius + 12.f);
    gDX.vertex2f(x - 6.f, y + radius + 1.f);
    gDX.vertex2f(x + 6.f, y + radius + 1.f);
    gDX.end();
    // a small cross at the middle
    const LLColor4 mid(accent.mV[0], accent.mV[1], accent.mV[2], 0.5f);
    dx_line_2d((S32)x - 8, (S32)y, (S32)x + 8, (S32)y, mid);
    dx_line_2d((S32)x, (S32)y - 8, (S32)x, (S32)y + 8, mid);
}

void KVMapFx::drawGlow(F32 cx, F32 cy, F32 radius, F32 strength, const LLColor4& accent)
{
    const S32 segs = 18;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gDX.begin(LLRender::TRIANGLES);
    for (S32 i = 0; i < segs; ++i)
    {
        const F32 a0 = F_TWO_PI * (F32)i / (F32)segs, a1 = F_TWO_PI * (F32)(i + 1) / (F32)segs;
        gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], strength);
        gDX.vertex2f(cx, cy);
        gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], 0.f);
        gDX.vertex2f(cx + cosf(a0) * radius, cy + sinf(a0) * radius);
        gDX.vertex2f(cx + cosf(a1) * radius, cy + sinf(a1) * radius);
    }
    gDX.end();
}

/**
 * @file kvbuttonpaint.cpp
 * @brief S24 drawn buttons: one painter for the shape, state and role of a button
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

#include "linden_common.h"

#include "kvbuttonpaint.h"
#include "kvpalette.h"

#include "llcontrol.h"
#include "llui.h"
#include "lluicolortable.h"
#include "dxrender.h"

#include <cmath>

namespace
{
    kvbutton::ThemeFunc sThemeFunc = nullptr;

    // every shape has the same number of points at any inset, so two loops join up into a ring
    constexpr int kCornerSteps = 10;
    constexpr int kMaxPoints = 4 * (kCornerSteps + 1);

    struct Loop
    {
        F32 x[kMaxPoints];
        F32 y[kMaxPoints];
        int count = 0;
        void add(F32 px, F32 py) { x[count] = px; y[count] = py; ++count; }
    };

    // the outline of a button, shrunk by inset pixels; a joined side keeps square corners
    Loop makeLoop(const LLRect& r, S32 style, F32 radius, F32 inset, bool join_left = false, bool join_right = false)
    {
        const F32 L = r.mLeft + inset, R = r.mRight - inset, T = r.mTop - inset, B = r.mBottom + inset;
        // corners clockwise from the top right
        const bool square[4] = { join_right, join_right, join_left, join_left };
        Loop loop;
        if (style == kvbutton::STYLE_KEY)
        {
            F32 k[4];
            for (int i = 0; i < 4; ++i) { k[i] = square[i] ? 0.f : llmax(radius - inset * 0.586f, 0.f); }
            loop.add(L + k[3], T); loop.add(R - k[0], T); loop.add(R, T - k[0]); loop.add(R, B + k[1]);
            loop.add(R - k[1], B); loop.add(L + k[2], B); loop.add(L, B + k[2]); loop.add(L, T - k[3]);
            return loop;
        }
        const F32 from[4] = { F_PI_BY_TWO, 0.f, -F_PI_BY_TWO, -F_PI };
        for (int corner = 0; corner < 4; ++corner)
        {
            const F32 k = square[corner] ? 0.f : llmax(radius - inset, 0.f);
            const F32 cx = corner < 2 ? R - k : L + k;
            const F32 cy = (corner == 0 || corner == 3) ? T - k : B + k;
            for (int i = 0; i <= kCornerSteps; ++i)
            {
                const F32 a = from[corner] - F_PI_BY_TWO * (F32)i / (F32)kCornerSteps;
                loop.add(cx + cosf(a) * k, cy + sinf(a) * k);
            }
        }
        return loop;
    }

    // shade(y) gives the colour at a height, so a loop can carry a vertical gradient
    template <typename Outer, typename Inner>
    void ring(const Loop& outer, const Outer& outer_shade, const Loop& inner, const Inner& inner_shade)
    {
        auto point = [](const Loop& loop, int i, const auto& shade)
        {
            const LLColor4 c = shade(loop.y[i]);
            gDX.color4fv(c.mV);
            gDX.vertex2f(loop.x[i], loop.y[i]);
        };
        gDX.begin(DXRender::TRIANGLES);
        for (int i = 0; i < outer.count; ++i)
        {
            const int j = (i + 1) % outer.count;
            point(outer, i, outer_shade);
            point(outer, j, outer_shade);
            point(inner, j, inner_shade);
            point(outer, i, outer_shade);
            point(inner, j, inner_shade);
            point(inner, i, inner_shade);
        }
        gDX.end();
    }

    template <typename Shade>
    void fill(const Loop& loop, F32 cx, F32 cy, const Shade& shade)
    {
        const LLColor4 middle = shade(cy);
        gDX.begin(DXRender::TRIANGLES);
        for (int i = 0; i < loop.count; ++i)
        {
            const int j = (i + 1) % loop.count;
            const LLColor4 a = shade(loop.y[i]);
            const LLColor4 b = shade(loop.y[j]);
            gDX.color4fv(middle.mV); gDX.vertex2f(cx, cy);
            gDX.color4fv(a.mV); gDX.vertex2f(loop.x[i], loop.y[i]);
            gDX.color4fv(b.mV); gDX.vertex2f(loop.x[j], loop.y[j]);
        }
        gDX.end();
    }

    LLColor4 blend(const LLColor4& under, const LLColor4& over, F32 amount)
    {
        LLColor4 c = lerp(under, over, amount);
        c.mV[3] = 1.f;
        return c;
    }

    void triangle(F32 x0, F32 y0, F32 x1, F32 y1, F32 x2, F32 y2)
    {
        gDX.vertex2f(x0, y0);
        gDX.vertex2f(x1, y1);
        gDX.vertex2f(x2, y2);
    }

    void quad(F32 left, F32 bottom, F32 right, F32 top, const LLColor4& low, const LLColor4& high)
    {
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(low.mV); gDX.vertex2f(left, bottom);
        gDX.color4fv(low.mV); gDX.vertex2f(right, bottom);
        gDX.color4fv(high.mV); gDX.vertex2f(right, top);
        gDX.color4fv(low.mV); gDX.vertex2f(left, bottom);
        gDX.color4fv(high.mV); gDX.vertex2f(right, top);
        gDX.color4fv(high.mV); gDX.vertex2f(left, top);
        gDX.end();
    }

    // a chevron: centred on a narrow arrow button, at the right end of a wide one
    // [S24] on_dark: the plate under it is dark whatever the theme
    void arrow(const LLRect& r, kvbutton::EArrow direction, bool enabled, F32 alpha, bool on_dark)
    {
        const F32 cx = r.getWidth() <= 24 ? r.mLeft + r.getWidth() * 0.5f : r.mRight - 12.f;
        const F32 cy = r.mBottom + r.getHeight() * 0.5f;
        const F32 dy = direction == kvbutton::ARROW_UP ? 2.5f : -2.5f;
        LLColor4 ink = kvpalette::light() && !on_dark ? kvpalette::tone(kvpalette::T_TEXT) : LLColor4(0.93f, 0.95f, 1.f, 1.f);
        ink.mV[3] = alpha * (enabled ? 0.9f : 0.35f);
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(ink.mV);
        for (const F32 side : { -4.f, 4.f })
        {
            triangle(cx + side, cy - dy, cx, cy + dy, cx, cy + dy * 0.2f);
            triangle(cx + side, cy - dy, cx, cy + dy * 0.2f, cx + side * 0.75f, cy - dy);
        }
        gDX.end();
    }

    LLColor4 roleColor(kvbutton::ERole role)
    {
        const bool danger = role == kvbutton::ROLE_DANGER;
        if (kvpalette::light()) { return kvpalette::tone(danger ? kvpalette::T_BAD : kvpalette::T_WARN); }
        return danger ? LLColor4(1.f, 0.36f, 0.43f, 1.f) : LLColor4(1.f, 0.72f, 0.24f, 1.f);
    }

    // the skin's button as it looked in pictures: a near square plate with a gloss on the upper half. The colours
    // are the skin's (colors.xml), so the theme tints them as it does the rest of the skin.
    void paintClassic(const LLRect& rect, const kvbutton::State& state)
    {
        LLUIColorTable& table = LLUIColorTable::instance();
        const char* name = !state.enabled ? "KVButtonClassic"
            : state.pressed ? "KVButtonClassicDown"
            : state.on ? "KVButtonClassicOn"
            : state.hover ? "KVButtonClassicHover"
            : "KVButtonClassic";
        LLColor4 base = table.getColor(name, LLColor4(0.07f, 0.16f, 0.21f, 0.9f)).get();
        LLColor4 gloss = table.getColor("KVButtonClassicGloss", LLColor4(1.f, 1.f, 1.f, 0.3f)).get();
        if (state.flash) { base = blend(base, state.flashColor, 0.6f); }
        if (state.enabled && state.role != kvbutton::ROLE_NORMAL)
        {
            base = blend(base, roleColor(state.role), state.hover ? 0.55f : 0.4f);
        }
        if (!state.enabled)
        {
            base = LLColor4(0.3f, 0.3f, 0.3f, 0.32f);
            gloss.mV[3] *= 0.3f;
        }
        base.mV[3] *= state.alpha;
        gloss.mV[3] *= state.alpha;

        LLColor4 edge(0.f, 0.f, 0.f, 0.55f * state.alpha);
        if (state.enabled && (state.focus || state.primary)) { edge = LLColor4(1.f, 1.f, 1.f, (state.focus ? 0.9f : 0.45f) * state.alpha); }

        const F32 radius = llmin(3.f, rect.getHeight() / 3.f);
        const Loop outer = makeLoop(rect, kvbutton::STYLE_SOFT, radius, 0.f, state.joinLeft, state.joinRight);
        const Loop inner = makeLoop(rect, kvbutton::STYLE_SOFT, radius, 1.f, state.joinLeft, state.joinRight);
        auto edged = [&](F32) { return edge; };
        auto plated = [&](F32) { return base; };
        ring(outer, edged, inner, edged);
        fill(inner, rect.mLeft + rect.getWidth() * 0.5f, rect.mBottom + rect.getHeight() * 0.5f, plated);

        const F32 middle = rect.mBottom + rect.getHeight() * 0.5f;
        LLColor4 faint = gloss;
        faint.mV[3] *= 0.45f;
        quad(rect.mLeft + 2.f, middle, rect.mRight - 2.f, rect.mTop - 2.f, faint, gloss);

        // the lit line a chosen button carried near its foot
        if (state.on && state.enabled)
        {
            const LLColor4 lit(0.8f, 1.f, 1.f, 0.75f * state.alpha);
            quad(rect.mLeft + 3.f, rect.mBottom + 2.f, rect.mRight - 3.f, rect.mBottom + 3.f, lit, lit);
        }
    }
}

void kvbutton::setThemeFunc(ThemeFunc func) { sThemeFunc = func; }

static kvbutton::SecondFunc sSecondFunc = nullptr;

void kvbutton::setSecondFunc(SecondFunc func) { sSecondFunc = func; }

LLColor4 kvbutton::second()
{
    return sSecondFunc ? sSecondFunc() : LLUIColorTable::instance().getColor("EmphasisColor").get();
}

void kvbutton::theme(LLColor4& accent, LLColor4& ground)
{
    accent = LLColor4(0.38f, 0.68f, 0.89f, 1.f);
    ground = LLColor4(0.043f, 0.067f, 0.114f, 1.f);
    if (sThemeFunc)
    {
        sThemeFunc(accent, ground);
    }
    else
    {
        accent = LLUIColorTable::instance().getColor("EmphasisColor").get();
    }
}

S32 kvbutton::style()
{
    static LLCachedControl<S32> setting(*LLUI::getInstance()->mSettingGroups["config"], "KVButtonStyle", STYLE_PILL);
    return llclamp((S32)setting, (S32)STYLE_CLASSIC, (S32)STYLE_SOFT);
}

void kvbutton::paint(const LLRect& rect, S32 style, const State& state)
{
    const F32 w = (F32)rect.getWidth();
    const F32 h = (F32)rect.getHeight();
    if (w < 2.f || h < 2.f) { return; }

    if (style == STYLE_CLASSIC)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        paintClassic(rect, state);
        if (state.arrow != ARROW_NONE) { arrow(rect, state.arrow, state.enabled, state.alpha, true); }
        return;
    }

    LLColor4 accent(0.38f, 0.68f, 0.89f, 1.f);
    LLColor4 ground(0.043f, 0.067f, 0.114f, 1.f);
    if (sThemeFunc)
    {
        sThemeFunc(accent, ground);
    }
    else
    {
        accent = LLUIColorTable::instance().getColor("EmphasisColor").get();
    }
    if (state.accent.mV[3] > 0.f) { accent = state.accent; }
    const bool toned = state.role != ROLE_NORMAL;
    if (toned) { accent = roleColor(state.role); }
    accent.mV[3] = 1.f;
    // a role keeps its colour at rest, or it would look like any other button
    const bool primary = state.primary || toned;

    // the plate is solid; the edge is laid over it
    // [S24] a plate stands off the ground towards white on a dark theme, towards ink on a light one
    const bool pale = kvpalette::light();
    const LLColor4 raise = pale ? kvpalette::tone(kvpalette::T_OVERLAY) : LLColor4::white;
    LLColor4 plate = blend(blend(ground, raise, 0.09f), accent, 0.15f);
    LLColor4 edge = blend(plate, raise, 0.18f);
    bool bar = state.on && !state.solid;
    if (!state.enabled)
    {
        plate = blend(ground, raise, 0.05f);
        edge = blend(plate, raise, 0.08f);
    }
    else if (state.solid)
    {
        plate = state.pressed ? blend(accent, LLColor4::black, 0.18f) : state.hover ? blend(accent, LLColor4::white, 0.14f) : accent;
        edge = blend(accent, LLColor4::white, 0.4f);
    }
    else if (state.pressed)
    {
        plate = blend(ground, accent, 0.52f);
        edge = accent;
    }
    else if (state.flash)
    {
        plate = blend(ground, state.flashColor, 0.55f);
        edge = blend(plate, state.flashColor, 0.9f);
    }
    else if (state.hover && state.lit < 0.f)
    {
        plate = blend(ground, accent, state.on ? 0.46f : 0.33f);
        edge = blend(plate, accent, 0.9f);
    }
    else if (state.on)
    {
        plate = blend(ground, accent, 0.38f);
        edge = blend(plate, accent, 0.8f);
    }
    else if (primary)
    {
        plate = blend(ground, accent, 0.28f);
        edge = blend(plate, accent, 0.6f);
    }
    // [S24] ease between rest and hover
    if (state.lit > 0.f && state.enabled && !state.pressed && !state.flash)
    {
        const F32 t = llmin(state.lit, 1.f);
        const LLColor4 hover_plate = state.solid ? blend(accent, LLColor4::white, 0.14f) : blend(ground, accent, state.on ? 0.46f : 0.33f);
        const LLColor4 hover_edge = state.solid ? edge : blend(hover_plate, accent, 0.9f);
        plate = blend(plate, hover_plate, t);
        edge = blend(edge, hover_edge, t);
    }
    if (state.enabled && state.focus) { edge = pale ? kvpalette::tone(kvpalette::T_TEXT) : LLColor4::white; }

    // lit from above; pressed turns the light over, disabled lies flat
    const bool sunk = state.enabled && state.pressed;
    const F32 lift = state.enabled ? 1.f : 0.25f;
    const LLColor4 light = blend(plate, LLColor4::white, 0.13f * lift);
    const F32 depth = pale && !state.solid ? 0.4f : 1.f;     // full shading muddies a pale plate
    const LLColor4 dark = blend(plate, LLColor4::black, 0.22f * lift * depth);
    const LLColor4 high = sunk ? dark : light;
    const LLColor4 low = sunk ? light : dark;
    edge.mV[3] = state.alpha;

    auto height = [&](F32 y) { return llclamp((y - rect.mBottom) / h, 0.f, 1.f); };
    auto shade = [&](F32 y)
    {
        LLColor4 c = lerp(low, high, height(y));
        c.mV[3] = state.alpha;
        return c;
    };
    // the bevel: a bright lip along the top and a shadowed one along the bottom
    auto lip = [&](F32 y)
    {
        const F32 up = sunk ? 1.f - height(y) : height(y);
        LLColor4 c = lerp(blend(shade(y), LLColor4::black, 0.25f * lift * depth), blend(shade(y), LLColor4::white, 0.28f * lift), up);
        c.mV[3] = state.alpha;
        return c;
    };

    F32 radius;
    switch (style)
    {
    case STYLE_KEY:  radius = llmin(6.f, h / 3.f); break;
    case STYLE_SOFT: radius = llmin(5.f, h / 3.f); break;
    default:
        if (state.compact) { radius = llmin(6.f, h / 3.f); break; }
        // only near square (icon) buttons keep soft corners; short words still get round ends
        radius = (w < h * 1.2f) ? h * 0.32f : h * 0.5f;
        radius = llmin(radius, 16.f, w * 0.5f);
        break;
    }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

    const Loop fringe = makeLoop(rect, style, radius, -0.35f, state.joinLeft, state.joinRight);
    const Loop outer = makeLoop(rect, style, radius, 0.3f, state.joinLeft, state.joinRight);
    const Loop inner = makeLoop(rect, style, radius, 1.2f, state.joinLeft, state.joinRight);
    const Loop body = makeLoop(rect, style, radius, 1.7f, state.joinLeft, state.joinRight);
    const Loop core = makeLoop(rect, style, radius, 3.2f, state.joinLeft, state.joinRight);
    LLColor4 clear = edge;
    clear.mV[3] = 0.f;
    auto edged = [&](F32) { return edge; };
    auto faded = [&](F32) { return clear; };
    ring(fringe, faded, outer, edged);
    ring(outer, edged, inner, edged);
    ring(inner, edged, body, lip);
    ring(body, lip, core, shade);
    fill(core, rect.mLeft + w * 0.5f, rect.mBottom + h * 0.5f, shade);

    // the short bar says "on" without relying on colour
    if (bar && w >= 24.f && h >= 16.f)
    {
        LLColor4 mark = state.enabled ? accent : LLColor4(0.42f, 0.45f, 0.53f, 1.f);
        mark.mV[3] = state.alpha;
        const F32 x0 = rect.mLeft + w * 0.34f, x1 = rect.mLeft + w * 0.66f;
        const F32 y0 = rect.mBottom + 2.f, y1 = rect.mBottom + 4.f;
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(mark.mV);
        gDX.vertex2f(x0, y0); gDX.vertex2f(x1, y0); gDX.vertex2f(x1, y1);
        gDX.vertex2f(x0, y0); gDX.vertex2f(x1, y1); gDX.vertex2f(x0, y1);
        gDX.end();
    }

    if (state.arrow != ARROW_NONE) { arrow(rect, state.arrow, state.enabled, state.alpha, state.solid && state.enabled); }
}

void kvbutton::tray(const LLRect& rect, S32 style, const LLColor4& top, const LLColor4& bottom,
                    const LLColor4& edge_top, const LLColor4& edge_bottom)
{
    const F32 w = (F32)rect.getWidth();
    const F32 h = (F32)rect.getHeight();
    if (w < 2.f || h < 2.f) { return; }

    const F32 across = llmin(w, h);
    const F32 radius = style == STYLE_KEY ? llmin(10.f, across / 3.f)
        : style == STYLE_SOFT ? llmin(8.f, across / 3.f)
        : llmin(across * 0.5f, 20.f);

    auto height = [&](F32 y) { return llclamp((y - rect.mBottom) / h, 0.f, 1.f); };
    auto body_shade = [&](F32 y) { return lerp(bottom, top, height(y)); };
    auto edge_shade = [&](F32 y) { return lerp(edge_bottom, edge_top, height(y)); };
    auto faded = [&](F32 y) { LLColor4 c = edge_shade(y); c.mV[3] = 0.f; return c; };

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    // [S24] a feather a full pixel wide each side of the thin edge: narrower ones step visibly round the ends
    const Loop fringe = makeLoop(rect, style, radius, -0.6f);
    const Loop outer = makeLoop(rect, style, radius, 0.4f);
    const Loop inner = makeLoop(rect, style, radius, 0.9f);
    const Loop body = makeLoop(rect, style, radius, 1.9f);
    ring(fringe, faded, outer, edge_shade);
    ring(outer, edge_shade, inner, edge_shade);
    ring(inner, edge_shade, body, body_shade);
    fill(body, rect.mLeft + w * 0.5f, rect.mBottom + h * 0.5f, body_shade);
}

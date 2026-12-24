/**
 * @file kvframe.cpp
 * @brief S24 drawn window frames: which look each window has, and drawing it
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

#include "kvframe.h"
#include "kvpalette.h"

#include "DXDraw2D.h"
#include "DXShaderProgram.h"
#include "DXFont.h"
#include "llcontrol.h"
#include "llfloater.h"
#include "llmath.h"
#include "llui.h"

// +--------------------------------------------------------------------------+
// | Legend                                                                   |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   designs    the named looks and their elements                          |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   choices    the stored choice of each window                            |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   drawing    elements to shader uniforms                                 |
// +--------------------------------------------------------------------------+

namespace
{
    kvframe::ColourFunc sColours = nullptr;
    kvframe::FlatFunc sFlat = nullptr;
    kvframe::MenuFunc sMenu = nullptr;
    kvframe::Context sContext;
    bool sBlurWanted = false;

    // +--------------------------------------------------------------------------+
    // | Designs                                                                  |
    // +--------------------------------------------------------------------------+

    // [S24] the elements of a named design
    LLSD preset(const std::string& design)
    {
        LLSD look;
        const bool cut = design == "cut";
        const bool slate = design == "glass";       // the shipped default
        look["corner"] = cut ? "chamfer" : "round";
        look["shadow"] = cut ? "hard" : "soft";
        look["outline"] = cut ? "accent" : "hair";
        look["focus"] = slate ? "none" : "outline";
        look["header"] = design == "frameless" ? "plain" : "bar";
        look["opacity"] = slate ? "glass" : "follow";
        look["title"] = design == "frameless" ? "none" : slate ? "separate" : "merged";
        look["blur"] = slate ? "on" : "off";
        return look;
    }

    LLSD stored()
    {
        return LLUI::getInstance()->mSettingGroups["config"]->getLLSD("KVWindowFrames");
    }

    void store(const LLSD& all)
    {
        LLUI::getInstance()->mSettingGroups["config"]->setLLSD("KVWindowFrames", all);
    }

    // [S24] the default is kept one setting to an element, so Preferences can bind to each
    const std::pair<const char*, const char*> kDefaults[] =
    {
        { "corner", "KVFrameCorner" }, { "shadow", "KVFrameShadow" }, { "outline", "KVFrameOutline" }, { "focus", "KVFrameFocus" },
        { "header", "KVFrameHeader" }, { "title", "KVFrameTitle" }, { "blur", "KVFrameBlur" }, { "opacity", "KVFrameOpacity" }
    };

    // [S24] the window's design, else the default's, with any single elements laid over it
    LLSD resolve(const std::string& window)
    {
        LLControlGroup* config = LLUI::getInstance()->mSettingGroups["config"];
        const LLSD own = stored()[window];
        const bool own_design = own.has("design");
        std::string design = own_design ? own["design"].asString() : config->getString("KVFrameDesign");
        if (design.empty()) { design = "glass"; }
        LLSD look = preset(design);
        if (!own_design)
        {
            for (const auto& element : kDefaults)
            {
                const std::string chosen = config->getString(element.second);
                if (chosen != "auto") { look[element.first] = chosen; }
            }
        }
        if (own.isMap())
        {
            for (LLSD::map_const_iterator it = own.beginMap(); it != own.endMap(); ++it) { look[it->first] = it->second; }
        }
        look["design"] = design;
        return look;
    }

    // [S24] tabs in a host are drawn by the host; every other window can take a frame
    bool framed(LLFloater* floater)
    {
        return !floater->getHost();
    }

    bool hasTitleBar(const LLFloater* floater)
    {
        return floater->getHeaderHeight() >= 18;
    }

    LLColor4 blend(const LLColor4& a, const LLColor4& b, F32 t, F32 alpha)
    {
        return LLColor4(lerp(a.mV[0], b.mV[0], t), lerp(a.mV[1], b.mV[1], t), lerp(a.mV[2], b.mV[2], t), alpha);
    }

    // [S24] the body of a frame: deeper than the ground on a dark theme, paler on a light one
    LLColor4 hollow(const LLColor4& base, F32 alpha)
    {
        return blend(base, kvpalette::light() ? LLColor4(1.f, 1.f, 1.f, 1.f) : LLColor4(0.f, 0.f, 0.f, 1.f), 0.35f, alpha);
    }

    struct Paint
    {
        LLColor4 top, middle, bottom;
        bool focused = false;
        F32 alpha = 1.f;         // for everything that is not the fill
        bool edges_only_inside = false;    // a ground laid inside the frame: no shadow or glow
    };

    // [S24] one quad over rect; the shader is told where the window lies from the quad's centre
    struct Window
    {
        const LLView* view = nullptr;
        S32 width = 0, height = 0, header = 0;
    };

    void paint(const LLSD& look, const Window& win, const LLRect& rect, F32 centre_x, F32 centre_y, const Paint& p)
    {
        const bool flat = sFlat && sFlat(win.view);
        const bool frost = !flat && look["blur"].asString() == "on";
        if (frost) { sBlurWanted = true; }
        const std::string corner = flat ? "square" : look["corner"].asString();
        const std::string shadow = flat || p.edges_only_inside ? "off" : look["shadow"].asString();
        const std::string outline = look["outline"].asString();
        const std::string focus = look["focus"].asString();

        LLColor4 accent(0.38f, 0.68f, 0.89f, 1.f), second = accent, base(0.016f, 0.027f, 0.047f, 1.f);
        if (sColours) { sColours(win.view, accent, second, base); }

        const bool lit = p.focused && (focus == "outline" || focus == "glow");
        LLColor4 edge(0.f, 0.f, 0.f, 0.f), edge2 = edge;
        if (outline == "hair") { edge = edge2 = kvpalette::veil(p.focused ? 0.17f : 0.11f); }
        else if (outline == "accent") { edge = edge2 = blend(accent, accent, 0.f, p.focused ? 0.6f : 0.25f); }
        else if (outline == "gradient") { edge = blend(accent, accent, 0.f, p.focused ? 1.f : 0.6f); edge2 = blend(second, second, 0.f, edge.mV[3]); }
        if (lit) { edge = edge2 = blend(accent, accent, 0.f, 1.f); }
        edge.mV[3] *= p.alpha;
        edge2.mV[3] *= p.alpha;

        const bool strong = p.focused && focus == "all";
        const F32 top_line = p.focused && (focus == "line" || focus == "all") ? 2.f : 0.f;
        const F32 glow = p.focused && focus == "glow" && !p.edges_only_inside && !flat ? 0.55f * p.alpha : 0.f;
        const bool bar = win.header >= 18 && look["header"].asString() == "bar" && look["title"].asString() != "none";
        F32 u = 0.f, v = 0.f;
        const bool blurred = frost && dx_bind_backdrop(u, v);

        dx_draw_shape_2d(gKVFrameProgram, rect, [&](F32 half_width, F32 half_height)
        {
            static LLStaticHashedString sBox("kvf_box");
            static LLStaticHashedString sPlace("kvf_place");
            static LLStaticHashedString sTop("kvf_top");
            static LLStaticHashedString sMiddle("kvf_middle");
            static LLStaticHashedString sBottom("kvf_bottom");
            static LLStaticHashedString sAccent("kvf_accent");
            static LLStaticHashedString sEdge("kvf_edge");
            static LLStaticHashedString sEdge2("kvf_edge2");
            static LLStaticHashedString sShadow("kvf_shadow");
            static LLStaticHashedString sMark("kvf_mark");
            static LLStaticHashedString sBlur("kvf_blur");

            const F32 scale = gDX.getUIScale().mV[VY];
            const F32 hw = win.width * gDX.getUIScale().mV[VX] * 0.5f;
            const F32 hh = win.height * scale * 0.5f;
            const F32 size = corner == "round" ? 8.f * scale : corner == "chamfer" ? 6.f * scale : 0.f;
            gKVFrameProgram.uniform4f(sBox, hw, hh, size, corner == "chamfer" ? 1.f : 0.f);
            gKVFrameProgram.uniform4f(sPlace, centre_x, centre_y, 0.f, 0.f);
            gKVFrameProgram.uniform4f(sTop, p.top.mV[0], p.top.mV[1], p.top.mV[2], p.top.mV[3]);
            gKVFrameProgram.uniform4f(sMiddle, p.middle.mV[0], p.middle.mV[1], p.middle.mV[2], p.middle.mV[3]);
            gKVFrameProgram.uniform4f(sBottom, p.bottom.mV[0], p.bottom.mV[1], p.bottom.mV[2], p.bottom.mV[3]);
            gKVFrameProgram.uniform4f(sAccent, accent.mV[0], accent.mV[1], accent.mV[2], glow);
            gKVFrameProgram.uniform4f(sEdge, edge.mV[0], edge.mV[1], edge.mV[2], edge.mV[3]);
            gKVFrameProgram.uniform4f(sEdge2, edge2.mV[0], edge2.mV[1], edge2.mV[2], edge2.mV[3]);
            // offset right and down, softness, strength
            if (shadow == "soft")
            {
                gKVFrameProgram.uniform4f(sShadow, 0.f, (strong ? 10.f : 6.f) * scale, (strong ? 18.f : 13.f) * scale, (strong ? 0.75f : 0.5f) * p.alpha);
            }
            else
            {
                gKVFrameProgram.uniform4f(sShadow, 5.f * scale, 5.f * scale, 0.5f, shadow == "hard" ? (p.focused ? 0.45f : 0.3f) * p.alpha : 0.f);
            }
            gKVFrameProgram.uniform4f(sMark, bar ? win.header * scale : 0.f, top_line * scale,
                                      (p.focused ? 0.35f : 0.15f) * p.alpha, 0.f);
            gKVFrameProgram.uniform4f(sBlur, u, v, blurred ? 1.f : 0.f, 0.f);
        });
    }
}

// +--------------------------------------------------------------------------+
// | Hooks                                                                    |
// +--------------------------------------------------------------------------+

// [S24]
void kvframe::setHooks(ColourFunc colours, FlatFunc flat, MenuFunc menu)
{
    sColours = colours;
    sFlat = flat;
    sMenu = menu;
}

// [S24]
bool kvframe::openMenu(LLFloater* floater, S32 x, S32 y)
{
    if (!sMenu || !framed(floater) || !hasTitleBar(floater) || (sFlat && sFlat(floater))) { return false; }
    sMenu(floater, x, y);
    return true;
}

// +--------------------------------------------------------------------------+
// | Choices                                                                  |
// +--------------------------------------------------------------------------+

// [S24] the outermost floater holding the view, so embedded and docked parts follow their window
std::string kvframe::windowKey(const LLView* view)
{
    const LLView* window = view;
    for (const LLView* parent = view; parent; parent = parent->getParent())
    {
        if (dynamic_cast<const LLFloater*>(parent)) { window = parent; }
    }
    return window->getName() == "panel_im" ? std::string("floater_im_box") : window->getName();
}

// [S24]
std::string kvframe::value(const std::string& window, const std::string& element)
{
    return resolve(window)[element].asString();
}

// [S24]
bool kvframe::hasOwnDesign(const std::string& window)
{
    return stored()[window].has("design");
}

// [S24] a design replaces the window's single choices; "default" drops them all
void kvframe::choose(const std::string& window, const std::string& element, const std::string& value)
{
    LLSD all = stored();
    if (element == "design")
    {
        all.erase(window);
        if (value != "default") { all[window]["design"] = value; }
    }
    else
    {
        all[window][element] = value;
    }
    store(all);
}

// [S24]
void kvframe::reset(const std::string& window)
{
    choose(window, "design", "default");
}

// [S24] this window's look becomes the default; other windows keep choices of their own
void kvframe::useForAll(const std::string& window)
{
    const LLSD look = resolve(window);
    LLControlGroup* config = LLUI::getInstance()->mSettingGroups["config"];
    config->setString("KVFrameDesign", look["design"].asString());
    for (const auto& element : kDefaults) { config->setString(element.second, look[element.first].asString()); }
    reset(window);
}

// +--------------------------------------------------------------------------+
// | Drawing                                                                  |
// +--------------------------------------------------------------------------+

// [S24]
kvframe::Context kvframe::current()
{
    return sContext;
}

// [S24]
void kvframe::restore(const Context& context)
{
    sContext = context;
}

// [S24]
bool kvframe::draw(LLFloater* floater, F32 transparency)
{
    if (!gKVFrameProgram.isComplete() || !framed(floater)) { return false; }
    const std::string window = windowKey(floater);
    const LLSD look = resolve(window);
    if (look["design"].asString() == "classic") { return false; }

    const bool focused = floater->isBackgroundOpaque();
    const std::string see = look["opacity"].asString();
    F32 opacity = transparency;
    if (see == "solid") { opacity = 1.f; }
    else if (see == "glass") { opacity = focused ? 0.85f : 0.65f; }
    else if (see == "clear") { opacity = focused ? 0.65f : 0.45f; }

    LLColor4 accent(0.38f, 0.68f, 0.89f, 1.f), second = accent, base(0.016f, 0.027f, 0.047f, 1.f);
    if (sColours) { sColours(floater, accent, second, base); }

    Paint p;
    const F32 a = opacity;
    p.top = blend(base, accent, 0.085f, a);
    p.middle = hollow(base, a);
    p.bottom = blend(base, second, 0.065f, a);
    p.focused = focused;

    // room round the window for the shadow and glow
    LLRect rect = floater->getLocalRect();
    rect.stretch(32);
    const Window win = { floater, floater->getRect().getWidth(), floater->getRect().getHeight(), floater->getHeaderHeight() };
    paint(look, win, rect, 0.f, 0.f, p);

    sContext.floater = floater;
    sContext.origin_x = gDX.getUITranslation().mV[VX];
    sContext.origin_y = gDX.getUITranslation().mV[VY];
    sContext.ground_scale = see == "follow" ? 1.f : opacity / llmax(transparency, 0.01f);
    sContext.merged = hasTitleBar(floater) && floater->getShowTitle() && look["title"].asString() == "merged" && !floater->getCurrentTitle().empty();
    return true;
}

// [S24]
bool kvframe::ground(const LLRect& rect, const LLColor4& top, const LLColor4& middle, const LLColor4& bottom)
{
    LLFloater* floater = sContext.floater;
    if (!floater) { return false; }

    Paint p;
    p.top = top;
    p.middle = middle;
    p.bottom = bottom;
    p.top.mV[3] *= sContext.ground_scale;
    p.middle.mV[3] *= sContext.ground_scale;
    p.bottom.mV[3] *= sContext.ground_scale;
    p.focused = floater->isBackgroundOpaque();
    p.edges_only_inside = true;

    // the rect's centre measured from the window's centre, in screen pixels
    const F32 x = gDX.getUITranslation().mV[VX] - sContext.origin_x + (rect.mLeft + rect.mRight - floater->getRect().getWidth()) * 0.5f;
    const F32 y = gDX.getUITranslation().mV[VY] - sContext.origin_y + (rect.mBottom + rect.mTop - floater->getRect().getHeight()) * 0.5f;
    const Window win = { floater, floater->getRect().getWidth(), floater->getRect().getHeight(), floater->getHeaderHeight() };
    paint(resolve(windowKey(floater)), win, rect, x * gDX.getUIScale().mV[VX], y * gDX.getUIScale().mV[VY], p);
    return true;
}

// [S24]
std::string kvframe::titleMode(LLFloater* floater)
{
    if (!gKVFrameProgram.isComplete() || !framed(floater) || !floater->isBackgroundVisible() || !hasTitleBar(floater))
    {
        return std::string();
    }
    const LLSD look = resolve(windowKey(floater));
    if (look["design"].asString() == "classic") { return std::string(); }
    const std::string mode = look["title"].asString();
    return mode == "merged" && !floater->getShowTitle() ? std::string("separate") : mode;
}

namespace
{
    // [S24] a smooth 1.5 px line through the points
    void stroke(const std::vector<LLVector2>& pts, const LLColor4& colour)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        gDX.begin(DXRender::TRIANGLE_STRIP);
        gDX.color4fv(colour.mV);
        for (size_t i = 0; i < pts.size(); ++i)
        {
            LLVector2 along = pts[i + 1 < pts.size() ? i + 1 : i] - pts[i == 0 ? 0 : i - 1];
            along.normVec();
            const F32 nx = -along.mV[1] * 0.75f, ny = along.mV[0] * 0.75f;
            gDX.vertex2f(pts[i].mV[0] + nx, pts[i].mV[1] + ny);
            gDX.vertex2f(pts[i].mV[0] - nx, pts[i].mV[1] - ny);
        }
        gDX.end();
    }

    // [S24] the resize grip: two lines that run with the corner, in the outline's colour, brighter under the pointer
    void grip(LLFloater* floater)
    {
        const LLSD look = resolve(kvframe::windowKey(floater));
        const std::string corner = sFlat && sFlat(floater) ? "square" : look["corner"].asString();
        const std::string outline = look["outline"].asString();

        LLColor4 accent(0.38f, 0.68f, 0.89f, 1.f), second = accent, base;
        if (sColours) { sColours(floater, accent, second, base); }

        const F32 w = (F32)floater->getRect().getWidth();
        S32 x = 0, y = 0;
        LLUI::getInstance()->getMousePositionLocal(floater, &x, &y);
        const bool over = x >= w - 14.f && x <= w && y >= 0 && y <= 14;

        LLColor4 colour = outline == "accent" ? accent : outline == "gradient" ? second : kvpalette::veil(1.f);
        colour.mV[3] = over ? 0.95f : floater->isBackgroundOpaque() ? 0.55f : 0.3f;

        for (S32 line = 0; line < 2; ++line)
        {
            std::vector<LLVector2> pts;
            if (corner == "round")
            {
                // quarter circles about one centre, inside the rounded corner
                const F32 centre = 11.f, radius = line == 0 ? 8.f : 4.f;
                for (S32 i = 0; i <= 10; ++i)
                {
                    const F32 a = -F_PI_BY_TWO * (1.f - (F32)i / 10.f);
                    pts.push_back(LLVector2(w - centre + cosf(a) * radius, centre + sinf(a) * radius));
                }
            }
            else if (corner == "chamfer")
            {
                // parallel to the cut
                const F32 reach = line == 0 ? 11.f : 15.f;
                pts.push_back(LLVector2(w - reach, 3.f));
                pts.push_back(LLVector2(w - 3.f, reach));
            }
            else
            {
                const F32 in = line == 0 ? 3.f : 6.f, arm = line == 0 ? 10.f : 5.f;
                pts.push_back(LLVector2(w - in - arm, in));
                pts.push_back(LLVector2(w - in, in));
                pts.push_back(LLVector2(w - in, in + arm));
            }
            stroke(pts, colour);
        }
    }
}

// [S24]
void kvframe::overlay(LLFloater* floater)
{
    const std::string mode = titleMode(floater);
    const S32 width = floater->getRect().getWidth();
    const S32 height = floater->getRect().getHeight();
    if (sContext.floater == floater && floater->isResizable() && !floater->isMinimized()) { grip(floater); }
    if (mode == "none")
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(width / 2 - 22, height - 5, width / 2 + 22, height - 8, kvpalette::veil(0.22f), true);
    }
    else if (mode == "merged")
    {
        LLColor4 accent(0.38f, 0.68f, 0.89f, 1.f), second = accent, base;
        if (sColours) { sColours(floater, accent, second, base); }
        if (!floater->isBackgroundOpaque()) { accent = kvpalette::tone(kvpalette::T_DIM); }
        LLWString title = utf8str_to_wstring(floater->getCurrentTitle());
        LLWStringUtil::toUpper(title);
        // room is left on the right for the title buttons
        DXFont::getFontSansSerifBold()->render(title, 0, 10.f, (F32)(height - floater->getHeaderHeight() / 2), accent,
            DXFont::LEFT, DXFont::VCENTER, DXFont::NORMAL, DXFont::NO_SHADOW, S32_MAX, llmax(0, width - 110), nullptr, true);
    }
}

// [S24]
bool kvframe::mergedTitle()
{
    return sContext.floater && sContext.merged;
}

// [S24]
bool kvframe::drawPanel(const LLRect& rect, F32 alpha)
{
    if (!gKVFrameProgram.isComplete()) { return false; }
    const LLSD look = resolve("*");
    if (look["design"].asString() == "classic") { return false; }

    LLColor4 accent(0.38f, 0.68f, 0.89f, 1.f), second = accent, base(0.016f, 0.027f, 0.047f, 1.f);
    if (sColours) { sColours(nullptr, accent, second, base); }

    Paint p;
    const F32 a = 0.92f * alpha;
    p.top = blend(base, accent, 0.085f, a);
    p.middle = hollow(base, a);
    p.bottom = blend(base, second, 0.065f, a);
    p.alpha = alpha;

    LLRect quad = rect;
    quad.stretch(32);
    const Window win = { nullptr, rect.getWidth(), rect.getHeight(), 0 };
    paint(look, win, quad, 0.f, 0.f, p);
    return true;
}

// [S24]
bool kvframe::takeBlurRequest()
{
    const bool wanted = sBlurWanted;
    sBlurWanted = false;
    return wanted;
}

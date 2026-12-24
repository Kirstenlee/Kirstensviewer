/**
 * @file kvradialmenu.cpp
 * @brief S24 radial menu: a context menu drawn as up to three rings of segments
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

#include "kvradialmenu.h"

#include "kvbuttonpaint.h"
#include "kvpalette.h"
#include "llcontrol.h"
#include "llmenugl.h"
#include "llstring.h"
#include "llui.h"
#include "dxfont.h"
#include "dxrender.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace
{
    // ring geometry, in UI units
    constexpr F32 kCore = 62.f;
    constexpr F32 kRing1In = 66.f, kRing1Out = 150.f;
    constexpr F32 kRing2In = 154.f, kRing2Out = 238.f;
    constexpr F32 kRing3In = 242.f, kRing3Row = 56.f, kRowGap = 4.f;
    constexpr F32 kGap = 3.f;               // daylight between segments
    constexpr S32 kRingRow = 20;            // most segments side by side before a second row
    constexpr F32 kSearchHalfW = 190.f, kSearchRow = 28.f;
    constexpr S32 kSearchMax = 8;

    S32 rowsFor(size_t count) { return llmax(1, ((S32)count + kRingRow - 1) / kRingRow); }

    std::set<std::string> sDanger = { "Delete", "Eject...", "abuse", "Report Abuse..." };
    std::set<std::string> sCaution = { "Return...", "Freeze...", "Pay...", "Pay", "Buy...", "Land Buy", "Land Buy Pass",
                                       "All Clothes", "Detach All", "Object Mute", "Avatar Mute", "Mute Particle", "Drop" };

    struct Look
    {
        LLColor4 fill, hover, edge, ink, hoverInk, core, coreEdge, muted;
    };

    LLColor4 mixed(const LLColor4& a, const LLColor4& b, F32 amount)
    {
        LLColor4 c = lerp(a, b, amount);
        c.mV[3] = 1.f;
        return c;
    }

    LLColor4 faded(LLColor4 c, F32 alpha)
    {
        c.mV[3] *= alpha;
        return c;
    }

    // [S24] Starship and Cyber carry their own dark grounds; only Glass follows a light theme
    bool paleLook(S32 style)
    {
        return kvpalette::light() && style != kvradial::STYLE_STARSHIP && style != kvradial::STYLE_CYBER;
    }

    // the colours of one segment; role_color has alpha 0 for an ordinary entry
    Look lookFor(S32 style, S32 ring, const LLColor4& role_color)
    {
        const bool toned = role_color.mV[3] > 0.f;
        const LLColor4 white(1.f, 1.f, 1.f, 1.f), black(0.f, 0.f, 0.f, 1.f);
        const bool pale = paleLook(style);
        Look look;
        if (style == kvradial::STYLE_STARSHIP)
        {
            static const LLColor4 bands[3] = { LLColor4(1.f, 0.61f, 0.2f, 1.f), LLColor4(0.79f, 0.63f, 1.f, 1.f), LLColor4(0.5f, 0.71f, 1.f, 1.f) };
            const LLColor4 band = toned ? role_color : bands[llclamp(ring, 0, 2)];
            look.fill = band;
            look.hover = mixed(band, white, 0.75f);
            look.edge = mixed(band, black, 0.35f);
            look.ink = look.hoverInk = LLColor4(0.04f, 0.02f, 0.01f, 1.f);
            look.core = black;
            look.coreEdge = bands[0];
        }
        else if (style == kvradial::STYLE_CYBER)
        {
            static const LLColor4 neon[3] = { LLColor4(0.f, 0.94f, 1.f, 1.f), LLColor4(1.f, 0.17f, 0.84f, 1.f), LLColor4(0.78f, 1.f, 0.1f, 1.f) };
            const LLColor4 band = toned ? role_color : neon[llclamp(ring, 0, 2)];
            const LLColor4 ground(0.047f, 0.028f, 0.094f, 1.f);
            look.fill = mixed(ground, band, 0.15f);
            look.hover = band;
            look.edge = band;
            look.ink = LLColor4(0.91f, 0.98f, 1.f, 1.f);
            look.hoverInk = LLColor4(0.02f, 0.02f, 0.05f, 1.f);
            look.core = ground;
            look.coreEdge = neon[0];
        }
        else
        {
            LLColor4 accent, ground;
            kvbutton::theme(accent, ground);
            const LLColor4 band = toned ? role_color : accent;
            const LLColor4 raise = pale ? kvpalette::tone(kvpalette::T_OVERLAY) : white;
            look.fill = mixed(mixed(ground, raise, 0.07f), band, toned ? 0.3f : 0.14f + 0.04f * ring);
            look.hover = mixed(ground, band, 0.78f);
            look.edge = mixed(look.fill, band, 0.55f);
            look.ink = pale ? kvpalette::tone(kvpalette::T_TEXT) : LLColor4(0.93f, 0.95f, 1.f, 1.f);
            look.hoverInk = pale ? kvpalette::tone(kvpalette::T_INK) : white;
            look.core = mixed(ground, raise, 0.05f);
            look.coreEdge = accent;
        }
        static LLCachedControl<F32> transparency(*LLUI::getInstance()->mSettingGroups["config"], "KVMenuTransparency", 0.10f);
        const F32 solid = 1.f - llclamp((F32)transparency, 0.f, 0.65f);
        look.fill.mV[3] = solid;
        look.hover.mV[3] = llmin(solid + 0.22f, 1.f);
        look.core.mV[3] = llmin(solid + 0.12f, 1.f);
        look.edge.mV[3] = style == kvradial::STYLE_GLASS ? 0.65f : 0.9f;
        look.muted = pale ? kvpalette::tone(kvpalette::T_MUTE) : LLColor4(0.6f, 0.63f, 0.7f, 1.f);
        return look;
    }

    void vertexAt(F32 cx, F32 cy, F32 r, F32 degrees)
    {
        const F32 a = degrees * DEG_TO_RAD;
        gDX.vertex2f(cx + r * sinf(a), cy + r * cosf(a));
    }

    // a band between two radii, faded from the inner colour to the outer; used for circles and arcs
    void band(F32 cx, F32 cy, F32 r0, F32 r1, F32 a0, F32 a1, const LLColor4& inner, const LLColor4& outer)
    {
        const S32 steps = llclamp((S32)((a1 - a0) / 3.f) + 1, 2, 128);
        gDX.begin(DXRender::TRIANGLES);
        for (S32 i = 0; i < steps; ++i)
        {
            const F32 t0 = lerp(a0, a1, (F32)i / steps), t1 = lerp(a0, a1, (F32)(i + 1) / steps);
            gDX.color4fv(inner.mV); vertexAt(cx, cy, r0, t0);
            gDX.color4fv(outer.mV); vertexAt(cx, cy, r1, t0);
            gDX.color4fv(outer.mV); vertexAt(cx, cy, r1, t1);
            gDX.color4fv(inner.mV); vertexAt(cx, cy, r0, t0);
            gDX.color4fv(outer.mV); vertexAt(cx, cy, r1, t1);
            gDX.color4fv(inner.mV); vertexAt(cx, cy, r0, t1);
        }
        gDX.end();
    }

    // the outline of a segment shrunk by inset on every side: the outer arc, then the inner arc back again.
    // The point count does not depend on the inset, so two outlines join up into a border.
    constexpr S32 kArcSteps = 24;
    struct Outline
    {
        F32 x[2 * (kArcSteps + 1)];
        F32 y[2 * (kArcSteps + 1)];

        Outline(F32 cx, F32 cy, F32 r0, F32 r1, F32 a0, F32 a1, F32 inset)
        {
            const F32 side = kGap * 0.5f + inset;
            const F32 radius[2] = { r1 - inset, r0 + inset };
            for (S32 arc = 0; arc < 2; ++arc)
            {
                const F32 e = side / llmax(radius[arc], 1.f) * RAD_TO_DEG;
                for (S32 i = 0; i <= kArcSteps; ++i)
                {
                    const F32 t = (F32)(arc == 0 ? i : kArcSteps - i) / kArcSteps;
                    const F32 a = lerp(a0 + e, a1 - e, t) * DEG_TO_RAD;
                    const S32 n = arc * (kArcSteps + 1) + i;
                    x[n] = cx + radius[arc] * sinf(a);
                    y[n] = cy + radius[arc] * cosf(a);
                }
            }
        }
    };

    void border(const Outline& outer, const LLColor4& outer_color, const Outline& inner, const LLColor4& inner_color)
    {
        constexpr S32 count = 2 * (kArcSteps + 1);
        gDX.begin(DXRender::TRIANGLES);
        for (S32 i = 0; i < count; ++i)
        {
            const S32 j = (i + 1) % count;
            gDX.color4fv(outer_color.mV); gDX.vertex2f(outer.x[i], outer.y[i]);
            gDX.color4fv(outer_color.mV); gDX.vertex2f(outer.x[j], outer.y[j]);
            gDX.color4fv(inner_color.mV); gDX.vertex2f(inner.x[j], inner.y[j]);
            gDX.color4fv(outer_color.mV); gDX.vertex2f(outer.x[i], outer.y[i]);
            gDX.color4fv(inner_color.mV); gDX.vertex2f(inner.x[j], inner.y[j]);
            gDX.color4fv(inner_color.mV); gDX.vertex2f(inner.x[i], inner.y[i]);
        }
        gDX.end();
    }

    // the inside of an outline: a strip between its two arcs, lighter towards the rim
    void body(const Outline& shape, const LLColor4& rim, const LLColor4& heart)
    {
        gDX.begin(DXRender::TRIANGLES);
        for (S32 i = 0; i < kArcSteps; ++i)
        {
            const S32 o0 = i, o1 = i + 1;
            const S32 in0 = 2 * kArcSteps + 1 - i, in1 = in0 - 1;
            gDX.color4fv(heart.mV); gDX.vertex2f(shape.x[in0], shape.y[in0]);
            gDX.color4fv(rim.mV); gDX.vertex2f(shape.x[o0], shape.y[o0]);
            gDX.color4fv(rim.mV); gDX.vertex2f(shape.x[o1], shape.y[o1]);
            gDX.color4fv(heart.mV); gDX.vertex2f(shape.x[in0], shape.y[in0]);
            gDX.color4fv(rim.mV); gDX.vertex2f(shape.x[o1], shape.y[o1]);
            gDX.color4fv(heart.mV); gDX.vertex2f(shape.x[in1], shape.y[in1]);
        }
        gDX.end();
    }
    void box(F32 left, F32 bottom, F32 right, F32 top, const LLColor4& color)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(color.mV);
        gDX.vertex2f(left, bottom); gDX.vertex2f(right, bottom); gDX.vertex2f(right, top);
        gDX.vertex2f(left, bottom); gDX.vertex2f(right, top); gDX.vertex2f(left, top);
        gDX.end();
    }

    // words wrapped to at most max_lines, centred on x,y
    void caption(const DXFont* font, const std::string& text, F32 x, F32 y, S32 width, S32 max_lines, const LLColor4& color)
    {
        std::vector<std::string> words, lines;
        LLStringUtil::getTokens(text, words, " ");
        for (const std::string& word : words)
        {
            if (!lines.empty() && font->getWidth(lines.back() + " " + word) <= width) { lines.back() += " " + word; }
            else if ((S32)lines.size() < max_lines) { lines.push_back(word); }
            else { lines.back() += " " + word; }
        }
        const F32 height = (F32)font->getLineHeight();
        F32 line_y = y + height * 0.5f * ((F32)lines.size() - 1.f);
        for (const std::string& line : lines)
        {
            font->renderUTF8(line, 0, x, line_y, color, DXFont::HCENTER, DXFont::VCENTER, DXFont::NORMAL,
                             DXFont::NO_SHADOW, S32_MAX, width, nullptr, true);
            line_y -= height;
        }
    }
}

namespace
{
    // words filled into lines no wider than width; a single long word keeps a line to itself
    std::vector<std::string> wrap(const DXFont* font, const std::vector<std::string>& words, F32 width)
    {
        std::vector<std::string> lines;
        for (const std::string& word : words)
        {
            if (!lines.empty() && font->getWidthF32(lines.back() + " " + word) <= width) { lines.back() += " " + word; }
            else { lines.push_back(word); }
        }
        return lines;
    }

    // whether a box centred in a segment lies wholly inside it
    bool boxInside(F32 r0, F32 r1, F32 a0, F32 a1, F32 width, F32 height)
    {
        const F32 mid_r = (r0 + r1) * 0.5f, mid_a = (a0 + a1) * 0.5f * DEG_TO_RAD;
        const F32 cx = mid_r * sinf(mid_a), cy = mid_r * cosf(mid_a);
        const F32 half = (a1 - a0) * 0.5f;
        for (S32 ix = -1; ix <= 1; ++ix)
        {
            for (S32 iy = -1; iy <= 1; ++iy)
            {
                const F32 x = cx + ix * width * 0.5f, y = cy + iy * height * 0.5f;
                const F32 r = sqrtf(x * x + y * y);
                if (r < r0 + 2.f || r > r1 - 2.f) { return false; }
                const F32 off = fmodf(atan2f(x, y) * RAD_TO_DEG - (a0 + a1) * 0.5f + 900.f, 360.f) - 180.f;
                if (fabsf(off) > half - (kGap * 0.5f + 2.f) / r * RAD_TO_DEG) { return false; }
            }
        }
        return true;
    }

    struct Fit
    {
        const DXFont* font = nullptr;
        std::vector<std::string> lines;
    };

    // the largest face and fewest lines that sit inside the segment; failing that, shortened lines
    Fit fitLabel(const std::string& text, F32 r0, F32 r1, F32 a0, F32 a1)
    {
        const DXFont* faces[3] = { DXFont::getFontSansSerifSmallBold(), DXFont::getFontSansSerifSmall(),
                                   DXFont::getFont(DXFontDescriptor("SansSerif", "LSmall", 0)) };
        std::vector<std::string> words;
        LLStringUtil::getTokens(text, words, " ");
        for (const DXFont* font : faces)
        {
            if (!font) { continue; }
            for (S32 max_lines = 1; max_lines <= 4; ++max_lines)
            {
                for (F32 width = 130.f; width >= 24.f; width -= 6.f)
                {
                    std::vector<std::string> lines = wrap(font, words, width);
                    if ((S32)lines.size() > max_lines) { break; }
                    F32 widest = 0.f;
                    for (const std::string& line : lines) { widest = llmax(widest, font->getWidthF32(line)); }
                    if (boxInside(r0, r1, a0, a1, widest, (F32)font->getLineHeight() * lines.size())) { return { font, lines }; }
                }
            }
        }

        // too long for this segment: two shortened lines, the middle of the ring shows it in full
        Fit fit;
        fit.font = faces[2] ? faces[2] : faces[1];
        const F32 line_height = (F32)fit.font->getLineHeight();
        F32 room = 100.f;
        while (room > 20.f && !boxInside(r0, r1, a0, a1, room, line_height * 2.f)) { room -= 4.f; }
        fit.lines = wrap(fit.font, words, room);
        if (fit.lines.size() > 2)
        {
            fit.lines.resize(2);
            fit.lines.back() += "..";
        }
        for (std::string& line : fit.lines)
        {
            if (fit.font->getWidthF32(line) <= room) { continue; }
            while (line.size() > 1 && fit.font->getWidthF32(line + "..") > room)
            {
                LLWString wide = utf8str_to_wstring(line);
                wide.pop_back();
                line = wstring_to_utf8str(wide);
            }
            line += "..";
        }
        return fit;
    }
}

S32 kvradial::style()
{
    static LLCachedControl<S32> setting(*LLUI::getInstance()->mSettingGroups["config"], "KVMenuStyle", STYLE_GLASS);
    return llclamp((S32)setting, (S32)STYLE_CLASSIC, (S32)STYLE_CYBER);
}

namespace
{
    // the entries of a menu as they stand now: hidden ones left out, state brought up to date
    template <typename Node>
    void readMenu(LLMenuGL* menu, std::vector<Node>& out)
    {
        const S32 count = (S32)menu->getItemCount();
        for (S32 i = 0; i < count; ++i)
        {
            LLMenuItemGL* item = menu->getItem(i);
            if (!item || dynamic_cast<LLMenuItemSeparatorGL*>(item) || dynamic_cast<LLMenuItemTearOffGL*>(item)) { continue; }
            item->buildDrawLabel();
            if (!item->getVisible()) { continue; }

            Node node;
            node.label = item->getLabel();
            LLStringUtil::trim(node.label);
            while (!node.label.empty() && (node.label.back() == '>' || node.label.back() == ' ')) { node.label.pop_back(); }
            node.name = item->getName();
            node.item = item->getHandle();

            LLMenuGL* branch = nullptr;
            if (LLContextMenuBranch* context = dynamic_cast<LLContextMenuBranch*>(item)) { branch = context->getBranch(); }
            else if (LLMenuItemBranchGL* sub = dynamic_cast<LLMenuItemBranchGL*>(item)) { branch = sub->getBranch(); }
            if (branch)
            {
                readMenu(branch, node.kids);
                for (const Node& kid : node.kids) { node.enabled = node.enabled || kid.enabled; }
            }
            else
            {
                node.enabled = item->getEnabled();
                node.checked = dynamic_cast<LLMenuItemCheckGL*>(item) && item->getValue().asBoolean();
            }
            out.push_back(std::move(node));
        }
    }

    // three rings only: a submenu inside a second-ring group moves up beside that group
    template <typename Node>
    void hoist(std::vector<Node>& ring2)
    {
        for (size_t i = 0; i < ring2.size(); ++i)
        {
            std::vector<Node> leaves, branches;
            for (Node& kid : ring2[i].kids)
            {
                (kid.kids.empty() ? leaves : branches).push_back(std::move(kid));
            }
            const bool had = !ring2[i].kids.empty();
            ring2[i].kids = std::move(leaves);
            const bool emptied = had && ring2[i].kids.empty() && !branches.empty();
            ring2.insert(ring2.begin() + i + 1, std::make_move_iterator(branches.begin()), std::make_move_iterator(branches.end()));
            if (emptied) { ring2.erase(ring2.begin() + i); --i; }
        }
    }
}

void KVRadialMenu::build(LLMenuGL* menu)
{
    std::vector<Node> items;
    readMenu(menu, items);

    std::vector<char> used(items.size(), 0);
    mSlots.clear();
    for (const kvradial::Slot& slot : mLayout.slots)
    {
        Node group;
        group.label = slot.label;
        std::vector<std::string> wanted;
        LLStringUtil::getTokens(std::string(slot.items), wanted, "|");
        for (std::string want : wanted)
        {
            const bool splice = !want.empty() && want[0] == '*';
            if (splice) { want.erase(0, 1); }
            for (size_t i = 0; i < items.size(); ++i)
            {
                if (used[i] || items[i].name != want) { continue; }
                used[i] = 1;
                if (splice) { for (const Node& kid : items[i].kids) { group.kids.push_back(kid); } }
                else { group.kids.push_back(items[i]); }
            }
        }
        mSlots.push_back(std::move(group));
    }
    // nothing the menu offers may be lost: the rest goes in the last place
    if (mSlots.empty()) { mSlots.emplace_back(); }
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (!used[i]) { mSlots.back().kids.push_back(items[i]); }
    }

    for (Node& slot : mSlots)
    {
        // a lone entry takes the place itself; a lone submenu opens straight onto its entries
        if (slot.kids.size() == 1)
        {
            Node only = std::move(slot.kids.front());
            if (only.kids.empty()) { slot = std::move(only); }
            else { if (slot.label.empty()) { slot.label = only.label; } slot.kids = std::move(only.kids); }
        }
        hoist(slot.kids);
        if (!slot.kids.empty())
        {
            slot.enabled = false;
            for (Node& kid : slot.kids)
            {
                kid.path = slot.label + " > " + kid.label;
                for (Node& leaf : kid.kids) { leaf.path = kid.path + " > " + leaf.label; }
                slot.enabled = slot.enabled || kid.enabled;
            }
        }
        if (slot.path.empty() || !slot.kids.empty()) { slot.path = slot.label; }
    }
}

bool KVRadialMenu::open(LLMenuGL* menu, S32 centre_x, S32 centre_y, const LLRect& bounds, LLRect& rect)
{
    build(menu);
    bool any = false;
    for (const Node& slot : mSlots) { any = any || slot.item.get() || !slot.kids.empty(); }
    if (!any) { return false; }

    // room for the widest the menu can get, so the centre never moves while it is open
    S32 rows2 = 1, rows3 = 0;
    for (const Node& slot : mSlots)
    {
        rows2 = llmax(rows2, rowsFor(slot.kids.size()));
        for (const Node& kid : slot.kids)
        {
            if (!kid.kids.empty()) { rows3 = llmax(rows3, rowsFor(kid.kids.size())); }
        }
    }
    mExtent = kRing2Out + (rows2 - 1) * (kRing2Out - kRing2In);
    if (rows3 > 0) { mExtent = llmax(mExtent, kRing3In + rows3 * (kRing3Row + kRowGap)); }
    mExtent = llmax(mExtent + 4.f, kSearchHalfW + 4.f);

    const S32 half = llceil(mExtent);
    S32 cx = centre_x, cy = centre_y;
    cx = bounds.getWidth() > 2 * half ? llclamp(cx, bounds.mLeft + half, bounds.mRight - half) : bounds.getCenterX();
    cy = bounds.getHeight() > 2 * half ? llclamp(cy, bounds.mBottom + half, bounds.mTop - half) : bounds.getCenterY();
    rect.set(cx - half, cy + half, cx + half, cy - half);
    mCentreX = mCentreY = (F32)half;

    mOpen1 = mOpen2 = -1;
    mHoverRing = 0;
    mHoverIndex = -1;
    mFoundHover = 0;
    mQuery.clear();
    mFits.clear();
    mAge.reset();
    mRefresh.reset();
    layoutSegments();
    return true;
}

void KVRadialMenu::layoutSegments()
{
    mSegs.clear();
    for (S32 i = 0; i < (S32)mSlots.size(); ++i)
    {
        const F32 a0 = i * 45.f - 22.5f;
        mSegs.push_back({ &mSlots[i], kRing1In, kRing1Out, a0, a0 + 45.f, 0, i });
    }
    if (mOpen1 < 0 || mOpen1 >= (S32)mSlots.size() || mSlots[mOpen1].kids.empty())
    {
        fitLabels();
        return;
    }

    // a fan of segments centred on the angle of its parent, in as many rows as it needs
    auto fan = [this](const std::vector<Node>& nodes, F32 mid, F32 widest, F32 sweep, F32 inner, F32 depth, S32 ring)
    {
        const S32 count = (S32)nodes.size();
        const S32 rows = rowsFor(count);
        const S32 per = (count + rows - 1) / rows;
        const F32 step = llmin(widest, sweep / per);
        for (S32 j = 0; j < count; ++j)
        {
            const S32 row = j / per;
            const S32 in_row = llmin(per, count - row * per);
            const F32 a0 = mid - in_row * step * 0.5f + (j - row * per) * step;
            const F32 r0 = inner + row * (depth + kRowGap);
            mSegs.push_back({ &nodes[j], r0, r0 + depth, a0, a0 + step, ring, j });
        }
        return step;
    };

    const std::vector<Node>& ring2 = mSlots[mOpen1].kids;
    const F32 mid1 = mOpen1 * 45.f;
    fan(ring2, mid1, 36.f, 320.f, kRing2In, kRing2Out - kRing2In, 1);
    if (mOpen2 < 0 || mOpen2 >= (S32)ring2.size() || ring2[mOpen2].kids.empty())
    {
        fitLabels();
        return;
    }

    F32 mid2 = mid1;
    for (const Seg& seg : mSegs)
    {
        if (seg.ring == 1 && seg.index == mOpen2) { mid2 = (seg.a0 + seg.a1) * 0.5f; }
    }
    const F32 base = llmax(kRing3In, kRing2Out + (rowsFor(ring2.size()) - 1) * (kRing2Out - kRing2In) + 6.f);
    fan(ring2[mOpen2].kids, mid2, 22.f, 340.f, base, kRing3Row, 2);
    fitLabels();
}

// labels are fitted once per layout, not once per frame
void KVRadialMenu::fitLabels()
{
    for (Seg& seg : mSegs)
    {
        const Node& node = *seg.node;
        std::string label = node.label.empty() ? "-" : node.label;
        if (node.checked) { label = "* " + label; }
        // the same words in the same place fit the same way: remembered while the menu is open
        const std::string key = label + llformat("|%.0f|%.0f|%.1f|%.1f", seg.r0, seg.r1, seg.a0, seg.a1);
        auto known = mFits.find(key);
        if (known == mFits.end())
        {
            Fit fit = fitLabel(label, seg.r0, seg.r1, seg.a0, seg.a1);
            known = mFits.emplace(key, std::make_pair(fit.font, std::move(fit.lines))).first;
        }
        seg.font = known->second.first;
        seg.lines = known->second.second;
        if (!node.kids.empty())
        {
            const std::string count = llformat("+%d", (S32)node.kids.size());
            const F32 height = (F32)seg.font->getLineHeight() * (seg.lines.size() + 1);
            F32 widest = 0.f;
            for (const std::string& line : seg.lines) { widest = llmax(widest, seg.font->getWidthF32(line)); }
            if (boxInside(seg.r0, seg.r1, seg.a0, seg.a1, widest, height)) { seg.lines.push_back(count); }
        }
    }
}

const KVRadialMenu::Seg* KVRadialMenu::segmentAt(S32 x, S32 y) const
{
    const F32 dx = x - mCentreX, dy = y - mCentreY;
    const F32 r = sqrtf(dx * dx + dy * dy);
    const F32 angle = atan2f(dx, dy) * RAD_TO_DEG;
    for (const Seg& seg : mSegs)
    {
        if (r < seg.r0 - 3.f || r > seg.r1 + 3.f) { continue; }
        const F32 from = fmodf(angle - seg.a0 + 720.f, 360.f);
        if (from <= seg.a1 - seg.a0) { return &seg; }
    }
    return nullptr;
}

void KVRadialMenu::matches(std::vector<const Node*>& found) const
{
    std::string query = mQuery;
    LLStringUtil::toLower(query);
    auto take = [&](const Node& node)
    {
        std::string text = node.path;
        LLStringUtil::toLower(text);
        if (node.kids.empty() && node.item.get() && (S32)found.size() < kSearchMax && text.find(query) != std::string::npos)
        {
            found.push_back(&node);
        }
    };
    for (const Node& slot : mSlots)
    {
        take(slot);
        for (const Node& kid : slot.kids)
        {
            take(kid);
            for (const Node& leaf : kid.kids) { take(leaf); }
        }
    }
}

S32 KVRadialMenu::foundAt(S32 x, S32 y) const
{
    if (mQuery.empty() || fabsf(x - mCentreX) > kSearchHalfW) { return -1; }
    const F32 below = mCentreY - kCore - 6.f - y;
    return below < 0.f ? -1 : (S32)(below / kSearchRow);
}

bool KVRadialMenu::contains(S32 x, S32 y) const
{
    const F32 dx = x - mCentreX, dy = y - mCentreY;
    if (dx * dx + dy * dy <= kRing1In * kRing1In) { return true; }
    if (!mQuery.empty())
    {
        const S32 row = foundAt(x, y);
        return row >= 0 && row < kSearchMax;
    }
    return segmentAt(x, y) != nullptr;
}

bool KVRadialMenu::hover(S32 x, S32 y)
{
    if (!mQuery.empty())
    {
        const S32 row = foundAt(x, y);
        if (row >= 0) { mFoundHover = row; }
        return contains(x, y);
    }
    const Seg* seg = segmentAt(x, y);
    mHoverRing = seg ? seg->ring : 0;
    mHoverIndex = seg ? seg->index : -1;
    if (!seg) { return contains(x, y); }

    // outer rings open as they are pointed at
    const S32 ring = seg->ring, index = seg->index;
    if (ring == 0 && mOpen1 != index)
    {
        mOpen1 = index;
        mOpen2 = -1;
        layoutSegments();
    }
    else if (ring == 1 && mOpen2 != index)
    {
        mOpen2 = index;
        layoutSegments();
    }
    return true;
}

void KVRadialMenu::activate(LLMenuGL* menu, const Node& node)
{
    LLMenuItemGL* item = static_cast<LLMenuItemGL*>(node.item.get());
    if (!item || !node.enabled) { return; }
    // close first, as picking from the drop-down does: the action may open something that takes focus
    menu->setVisible(false);
    item->onCommit();
}

bool KVRadialMenu::click(LLMenuGL* menu, S32 x, S32 y)
{
    if (!contains(x, y)) { return false; }
    if (!mQuery.empty())
    {
        std::vector<const Node*> found;
        matches(found);
        const S32 row = foundAt(x, y);
        if (row >= 0 && row < (S32)found.size())
        {
            const Node node = *found[row];
            activate(menu, node);
        }
        return true;
    }
    const Seg* seg = segmentAt(x, y);
    if (!seg)
    {
        menu->setVisible(false);    // the middle cancels
    }
    else if (seg->node->kids.empty())
    {
        const Node node = *seg->node;
        activate(menu, node);
    }
    else
    {
        hover(x, y);
    }
    return true;
}

bool KVRadialMenu::key(LLMenuGL* menu, KEY key, MASK mask)
{
    if (key == KEY_ESCAPE)
    {
        if (mQuery.empty()) { menu->setVisible(false); }
        else { mQuery.clear(); }
        return true;
    }
    if (mQuery.empty()) { return false; }
    std::vector<const Node*> found;
    matches(found);
    if (key == KEY_BACKSPACE)
    {
        LLWString text = utf8str_to_wstring(mQuery);
        text.pop_back();
        mQuery = wstring_to_utf8str(text);
        mFoundHover = 0;
    }
    else if (key == KEY_UP || key == KEY_DOWN)
    {
        mFoundHover = llclamp(mFoundHover + (key == KEY_DOWN ? 1 : -1), 0, llmax((S32)found.size() - 1, 0));
    }
    else if (key == KEY_RETURN && mFoundHover < (S32)found.size())
    {
        const Node node = *found[mFoundHover];
        activate(menu, node);
    }
    return true;
}

bool KVRadialMenu::character(llwchar c)
{
    if (c < 32 || c == 127 || mQuery.size() > 40 || (mQuery.empty() && c == ' ')) { return false; }
    mQuery += wstring_to_utf8str(LLWString(1, c));
    mFoundHover = 0;
    return true;
}

void KVRadialMenu::draw(LLMenuGL* menu)
{
    // the drop-down keeps its entries current as it draws; do the same, a few times a second
    if (mRefresh.getElapsedTimeF32() > 0.25f)
    {
        mRefresh.reset();
        build(menu);
        layoutSegments();
    }

    const S32 style = kvradial::style();
    const F32 age = llclamp(mAge.getElapsedTimeF32() / 0.16f, 0.f, 1.f);
    const F32 ease = 1.f - (1.f - age) * (1.f - age);
    const F32 scale = 0.82f + 0.18f * ease;
    const F32 spin = -7.f * (1.f - ease);
    const F32 cx = mCentreX, cy = mCentreY;
    const bool searching = !mQuery.empty();
    const F32 px = 1.f / llmax(LLUI::getScaleFactor().mV[VX], 0.5f);   // one screen pixel
    const F32 dim = searching ? 0.25f : 1.f;

    const DXFont* small_font = DXFont::getFontSansSerifSmall();
    const DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const bool pale = paleLook(style);
    const LLColor4 none(0.f, 0.f, 0.f, 0.f);
    const LLColor4 red = pale ? kvpalette::tone(kvpalette::T_BAD) : LLColor4(1.f, 0.36f, 0.43f, 1.f);
    const LLColor4 amber = pale ? kvpalette::tone(kvpalette::T_WARN) : LLColor4(1.f, 0.76f, 0.29f, 1.f);

    const Look base = lookFor(style, 0, none);

    // a slow broken orbit around the inner ring
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    const F32 turn = fmodf(mAge.getElapsedTimeF32() * 14.f, 360.f);
    for (S32 i = 0; i < 4; ++i)
    {
        const LLColor4 orbit = faded(base.coreEdge, 0.6f * age);
        band(cx, cy, kRing1Out * scale + 1.f, kRing1Out * scale + 2.f, turn + i * 90.f, turn + i * 90.f + 40.f, orbit, orbit);
    }

    for (const Seg& seg : mSegs)
    {
        const Node& node = *seg.node;
        const bool is_open = !node.kids.empty() && ((seg.ring == 0 && seg.index == mOpen1) || (seg.ring == 1 && seg.index == mOpen2));
        const bool hot = !searching && node.enabled && seg.ring == mHoverRing && seg.index == mHoverIndex;
        const LLColor4& role = sDanger.count(node.name) ? red : sCaution.count(node.name) ? amber : none;
        const Look look = lookFor(style, seg.ring, role);

        LLColor4 fill = hot || is_open ? look.hover : look.fill;
        LLColor4 edge = look.edge;
        LLColor4 ink = hot || is_open ? look.hoverInk : look.ink;
        if (hot || is_open) { edge.mV[3] = 1.f; }
        if (!node.enabled)
        {
            fill = pale ? LLColor4(0.86f, 0.87f, 0.89f, 1.f) : LLColor4(0.1f, 0.12f, 0.16f, 1.f);
            fill.mV[3] = look.fill.mV[3] * 0.7f;
            edge = LLColor4(0.45f, 0.49f, 0.58f, 0.35f);
            ink = look.muted;
        }
        const F32 alpha = age * dim;
        const F32 r0 = seg.r0 * scale, r1 = seg.r1 * scale;
        const F32 a0 = seg.a0 + spin, a1 = seg.a1 + spin;

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (style == kvradial::STYLE_CYBER && node.enabled)
        {
            const Outline glow(cx, cy, r0, r1, a0, a1, -4.f * px);
            const Outline rim(cx, cy, r0, r1, a0, a1, 0.f);
            border(glow, faded(edge, 0.f), rim, faded(edge, 0.35f * alpha));
        }
        // half a pixel of fade either side of a one pixel line smooths every edge, straight or curved
        const Outline fringe(cx, cy, r0, r1, a0, a1, -0.6f * px);
        const Outline line(cx, cy, r0, r1, a0, a1, 0.4f * px);
        const Outline inner(cx, cy, r0, r1, a0, a1, 1.1f * px);
        const Outline core(cx, cy, r0, r1, a0, a1, 2.0f * px);
        const LLColor4 line_color = faded(edge, alpha);
        const LLColor4 fill_color = faded(fill, alpha);
        LLColor4 lit = style == kvradial::STYLE_GLASS ? mixed(fill, LLColor4::white, 0.1f) : fill;
        lit.mV[3] = fill_color.mV[3];
        border(fringe, faded(edge, 0.f), line, line_color);
        border(line, line_color, inner, line_color);
        border(inner, line_color, core, fill_color);
        body(core, lit, fill_color);

        const F32 mid_r = (r0 + r1) * 0.5f;
        const F32 rad = ((seg.a0 + seg.a1) * 0.5f + spin) * DEG_TO_RAD;
        const F32 x = cx + mid_r * sinf(rad), y = cy + mid_r * cosf(rad);
        const F32 height = (F32)seg.font->getLineHeight();
        F32 line_y = y + height * 0.5f * ((F32)seg.lines.size() - 1.f);
        // light ink needs a shadow now that the world shows through
        const bool shadow = ink.mV[0] + ink.mV[1] + ink.mV[2] > 1.5f;
        for (const std::string& text : seg.lines)
        {
            seg.font->renderUTF8(text, 0, x, line_y, faded(ink, alpha), DXFont::HCENTER, DXFont::VCENTER, DXFont::NORMAL,
                                 shadow ? DXFont::DROP_SHADOW_SOFT : DXFont::NO_SHADOW);
            line_y -= height;
        }
    }
    // the middle names what was clicked
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    const F32 core_r = kCore * scale;
    const LLColor4 disc = faded(base.core, age), rim = faded(base.coreEdge, 0.9f * age);
    band(cx, cy, 0.f, core_r - 1.5f * px, 0.f, 360.f, disc, disc);
    band(cx, cy, core_r - 1.5f * px, core_r - 0.6f * px, 0.f, 360.f, disc, rim);
    band(cx, cy, core_r - 0.6f * px, core_r + 0.4f * px, 0.f, 360.f, rim, rim);
    band(cx, cy, core_r + 0.4f * px, core_r + 1.4f * px, 0.f, 360.f, rim, faded(rim, 0.f));
    // the middle names the target, or in full whatever is pointed at
    std::string title, sub;
    if (mLayout.title) { mLayout.title(title, sub); }
    for (const Seg& seg : mSegs)
    {
        if (seg.ring == mHoverRing && seg.index == mHoverIndex && !seg.node->label.empty())
        {
            title = seg.node->label;
            sub = !seg.node->enabled ? "not available" : seg.node->kids.empty() ? "" : llformat("%d inside", (S32)seg.node->kids.size());
        }
    }
    LLColor4 ink = pale ? kvpalette::tone(kvpalette::T_TEXT) : LLColor4(0.93f, 0.95f, 1.f, 1.f);
    ink.mV[3] = age;
    LLColor4 quiet = pale ? kvpalette::tone(kvpalette::T_DIM) : LLColor4(0.63f, 0.67f, 0.77f, 1.f);
    quiet.mV[3] = age;
    caption(bold, title, cx, cy + (sub.empty() ? 0.f : 8.f), (S32)(kCore * 1.7f), 3, ink);
    if (!sub.empty()) { caption(small_font, sub, cx, cy - 34.f, (S32)(kCore * 1.3f), 1, quiet); }

    if (searching)
    {
        std::vector<const Node*> found;
        matches(found);
        F32 top = cy - kCore - 6.f;
        box(cx - kSearchHalfW, cy + kCore + 8.f, cx + kSearchHalfW, cy + kCore + 36.f, base.core);
        caption(bold, "Find: " + mQuery, cx, cy + kCore + 22.f, (S32)(kSearchHalfW * 2.f) - 16, 1, ink);
        const S32 rows = llmax((S32)found.size(), 1);
        for (S32 i = 0; i < rows; ++i)
        {
            const bool hot = i == mFoundHover && !found.empty();
            const Look look = lookFor(style, 0, none);
            box(cx - kSearchHalfW, top - kSearchRow + 2.f, cx + kSearchHalfW, top, hot ? look.hover : look.fill);
            const std::string text = found.empty() ? std::string("Nothing matches") : found[i]->path;
            const LLColor4 color = !found.empty() && !found[i]->enabled ? look.muted : hot ? look.hoverInk : look.ink;
            caption(small_font, text, cx, top - kSearchRow * 0.5f + 1.f, (S32)(kSearchHalfW * 2.f) - 16, 1, color);
            top -= kSearchRow;
        }
    }
}

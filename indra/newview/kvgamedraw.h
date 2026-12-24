/**
 * @file kvgamedraw.h
 * @brief Shared drawing for the S24 mini games: the baize, the glowing readouts, the terminal line, cut-corner buttons and the cards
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

#pragma once

#include "kvuidraw.h"
#include "DXFont.h"
#include "llviewercontrol.h"
#include "lltimer.h"
#include "llui.h"
#include "DXUIImage.h"

#include <map>

// +--------------------------------------------------------------------------+
// | kvgame - the look the four mini games share: a baize that takes the DISP |
// | colour, readouts that glow, a terminal line, buttons with cut corners and |
// | cards drawn as vectors. Header-only, main thread only. Text is queued in  |
// | a kvui::TextList and flushed by the caller after the geometry.            |
// +--------------------------------------------------------------------------+
namespace kvgame
{
    using namespace kvui;

    static const kvtheme::Themed kInk(0.016f, 0.027f, 0.047f, 1.f);
    static const kvtheme::Themed kPanel(0.039f, 0.067f, 0.110f, 1.f);
    static const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    static const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    static const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    static const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    static const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    static const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    // the DISP colours: a is the accent every glow and edge uses
    inline void accents(const LLView* view, LLColor4& a, LLColor4& b)
    {
        themeColors(windowTheme(view), a, b);
    }

    inline std::string dispLabel(const LLView* view)
    {
        return std::string("DISP: ") + themeName(windowTheme(view));
    }

    inline void cycleTheme(const LLView* view)
    {
        nextWindowTheme(view);
    }

    // a flat triangle
    inline void tri(F32 x1, F32 y1, F32 x2, F32 y2, F32 x3, F32 y3, const LLColor4& c)
    {
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(c.mV);
        gDX.vertex2f(x1, y1);
        gDX.vertex2f(x2, y2);
        gDX.vertex2f(x3, y3);
        gDX.end();
    }

    // ---- the baize: the colour as felt, with a fine grid, scanlines and a lit rim ----
    inline void drawBaize(const LLRect& r, const LLColor4& accent)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillChamfer(r, 0, mix(kInk, accent, 0.20f), mix(kInk, accent, 0.06f));
        for (S32 y = r.mBottom + 2; y < r.mTop; y += 3)
        {
            dx_line_2d(r.mLeft, y, r.mRight, y, kvpalette::veil(0.025f));
        }
        const LLColor4 grid = withAlpha(accent, 0.07f);
        for (S32 x = r.mLeft + 24; x < r.mRight; x += 24) { dx_line_2d(x, r.mTop, x, r.mBottom, grid); }
        for (S32 y = r.mTop - 24; y > r.mBottom; y -= 24) { dx_line_2d(r.mLeft, y, r.mRight, y, grid); }
        dx_rect_2d(r, withAlpha(accent, 0.55f), false);
        dx_rect_2d(LLRect(r.mLeft + 1, r.mTop - 1, r.mRight - 1, r.mBottom + 1), LLColor4(0.f, 0.f, 0.f, 0.45f), false);
    }

    // the four corner brackets of a lit panel
    inline void drawBrackets(const LLRect& r, const LLColor4& accent)
    {
        const LLColor4 c = withAlpha(accent, 0.85f);
        const S32 n = 14;
        const S32 m = 4;
        for (S32 t = 0; t < 2; ++t)
        {
            dx_line_2d(r.mLeft + m, r.mTop - m - t, r.mLeft + m + n, r.mTop - m - t, c);
            dx_line_2d(r.mLeft + m + t, r.mTop - m, r.mLeft + m + t, r.mTop - m - n, c);
            dx_line_2d(r.mRight - m - n, r.mTop - m - t, r.mRight - m, r.mTop - m - t, c);
            dx_line_2d(r.mRight - m - t, r.mTop - m, r.mRight - m - t, r.mTop - m - n, c);
            dx_line_2d(r.mLeft + m, r.mBottom + m + t, r.mLeft + m + n, r.mBottom + m + t, c);
            dx_line_2d(r.mLeft + m + t, r.mBottom + m, r.mLeft + m + t, r.mBottom + m + n, c);
            dx_line_2d(r.mRight - m - n, r.mBottom + m + t, r.mRight - m, r.mBottom + m + t, c);
            dx_line_2d(r.mRight - m - t, r.mBottom + m, r.mRight - m - t, r.mBottom + m + n, c);
        }
    }

    // a number that glows: a small label over it
    inline void drawLed(TextList& text, const LLRect& r, const std::string& label, const std::string& value, const LLColor4& accent, bool warn = false)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillChamfer(r, 5, kvtheme::themed(LLColor4(0.008f, 0.024f, 0.043f, 1.f)), kvtheme::themed(LLColor4(0.012f, 0.031f, 0.051f, 1.f)));
        outlineChamfer(r, 5, withAlpha(warn ? kWarn : accent, 0.45f));
        DXFont* sm = DXFont::getFontSansSerifSmall();
        // the biggest font whose line fits under the label: a number too tall for its box ran over the label
        DXFont* const fonts[] = { DXFont::getFontSansSerifBig(), DXFont::getFontSansSerifMedium(), DXFont::getFontSansSerif(), sm };
        const S32 room = r.getHeight() - sm->getLineHeight() - 6;
        DXFont* big = sm;
        for (DXFont* f : fonts) { if (f->getLineHeight() <= room) { big = f; break; } }
        const LLColor4 col = warn ? kWarn : accent;
        addText(text, label, sm, r.mLeft + 9, r.mTop - 3, kMute);
        const S32 x = r.mLeft + 9;
        const S32 y = r.mBottom + 3;
        addText(text, value, big, x - 1, y, withAlpha(col, 0.25f), DXFont::LEFT, DXFont::BOTTOM);
        addText(text, value, big, x + 1, y, withAlpha(col, 0.25f), DXFont::LEFT, DXFont::BOTTOM);
        addText(text, value, big, x, y, col, DXFont::LEFT, DXFont::BOTTOM);
    }

    // a button with cut corners; the caller keeps the hit rectangle
    inline void drawCutButton(TextList& text, const LLRect& r, const std::string& label, const LLColor4& accent, bool enabled, bool hover, bool down)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        const F32 a = !enabled ? 0.05f : (down ? 0.60f : (hover ? 0.30f : 0.12f));
        if (!kvui::plate(r, accent, enabled, hover, down, false, false))
        {
            fillChamfer(r, 5, withAlpha(accent, a), withAlpha(accent, a * 0.6f));
            outlineChamfer(r, 5, withAlpha(accent, !enabled ? 0.2f : (hover || down ? 1.f : 0.55f)));
        }
        DXFont* sm = DXFont::getFontSansSerifSmall();
        addText(text, fitText(sm, label, r.getWidth() - 8), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, DXFont::HCENTER, DXFont::VCENTER);
    }

    // the terminal line: "> message" with a block cursor that blinks
    inline void drawTerminal(TextList& text, const LLRect& r, const std::string& message, const LLColor4& accent)
    {
        DXFont* mono = DXFont::getFontMonospace();
        const std::string line = fitText(mono, "> " + message, r.getWidth() - 14);
        const S32 y = (r.mTop + r.mBottom) / 2;
        addText(text, line, mono, r.mLeft + 2, y, withAlpha(accent, 0.25f), DXFont::LEFT, DXFont::VCENTER);
        addText(text, line, mono, r.mLeft + 3, y, accent, DXFont::LEFT, DXFont::VCENTER);
        if (std::fmod(LLTimer::getElapsedSeconds(), 1.0) < 0.5)
        {
            const S32 cx = r.mLeft + 6 + mono->getWidth(line);
            const S32 ch = mono->getLineHeight() - 4;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(cx, y + ch / 2, cx + 7, y - ch / 2), accent, true);
        }
    }

    // ---- suits: 0 spades, 1 hearts, 2 diamonds, 3 clubs; s is the half height ----
    inline void drawSuit(S32 suit, F32 cx, F32 cy, F32 s, const LLColor4& c)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        switch (suit)
        {
        case 1:    // heart
            fillCircle(cx - 0.50f * s, cy + 0.30f * s, 0.56f * s, c, 16);
            fillCircle(cx + 0.50f * s, cy + 0.30f * s, 0.56f * s, c, 16);
            tri(cx - 1.03f * s, cy + 0.12f * s, cx + 1.03f * s, cy + 0.12f * s, cx, cy - 1.0f * s, c);
            break;
        case 2:    // diamond
            tri(cx, cy + s, cx + 0.72f * s, cy, cx, cy - s, c);
            tri(cx, cy + s, cx - 0.72f * s, cy, cx, cy - s, c);
            break;
        case 3:    // club
            fillCircle(cx, cy + 0.50f * s, 0.46f * s, c, 16);
            fillCircle(cx - 0.56f * s, cy - 0.20f * s, 0.46f * s, c, 16);
            fillCircle(cx + 0.56f * s, cy - 0.20f * s, 0.46f * s, c, 16);
            tri(cx, cy + 0.2f * s, cx - 0.2f * s, cy - 0.2f * s, cx + 0.2f * s, cy - 0.2f * s, c);
            tri(cx - 0.32f * s, cy - 1.0f * s, cx + 0.32f * s, cy - 1.0f * s, cx, cy - 0.1f * s, c);
            break;
        default:   // spade
            fillCircle(cx - 0.50f * s, cy - 0.12f * s, 0.56f * s, c, 16);
            fillCircle(cx + 0.50f * s, cy - 0.12f * s, 0.56f * s, c, 16);
            tri(cx - 1.03f * s, cy - 0.02f * s, cx + 1.03f * s, cy - 0.02f * s, cx, cy + 1.0f * s, c);
            tri(cx - 0.32f * s, cy - 1.0f * s, cx + 0.32f * s, cy - 1.0f * s, cx, cy - 0.1f * s, c);
            break;
        }
    }

    inline bool suitIsRed(S32 suit) { return suit == 1 || suit == 2; }

    inline const char* rankText(S32 rank)
    {
        static const char* const kRanks[14] = { "?", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
        return kRanks[std::clamp(rank, 0, 13)];
    }

    // ---- the original card art (skin textures cards/AS.png ... Back.png, empty_slot.png), 60 x 88 ----
    inline DXUIImagePtr uiImage(const std::string& name)
    {
        static std::map<std::string, DXUIImagePtr> cache;
        auto it = cache.find(name);
        if (it != cache.end() && it->second.notNull()) { return it->second; }
        DXUIImagePtr img = LLUI::getUIImage(name);
        cache[name] = img;
        return img;
    }

    // rank 1 to 13, suit 0 spades, 1 hearts, 2 diamonds, 3 clubs
    inline std::string cardImageName(S32 rank, S32 suit)
    {
        static const char* const kSuitLetters[4] = { "S", "H", "D", "C" };
        return std::string("cards/") + rankText(rank) + kSuitLetters[std::clamp(suit, 0, 3)] + ".png";
    }

    inline void drawImageIn(const LLRect& r, const std::string& name)
    {
        DXUIImagePtr img = uiImage(name);
        if (img.notNull()) { img->draw(r.mLeft, r.mBottom, r.getWidth(), r.getHeight()); }
    }

    // a face-up card from the original art; a lit edge when it is hovered or selected
    inline void drawCardImage(const LLRect& r, S32 rank, S32 suit, bool selected, bool hover)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        drawImageIn(r, cardImageName(rank, suit));
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (selected) { dx_rect_2d(LLRect(r.mLeft - 1, r.mTop + 1, r.mRight + 1, r.mBottom - 1), kWarn, false); dx_rect_2d(r, withAlpha(kWarn, 0.6f), false); }
        else if (hover) { dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.8f), false); }
    }

    inline void drawCardBackImage(const LLRect& r)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        drawImageIn(r, "cards/Back.png");
    }

    inline void drawCardSlotImage(const LLRect& r, bool hover)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        drawImageIn(r, "cards/empty_slot.png");
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (hover) { dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.5f), false); }
    }

    // ---- vector cards (kept for any window that wants them): the face, the back and the empty slot ----
    inline void drawCardFace(TextList& text, const LLRect& r, S32 rank, S32 suit, const LLColor4& accent, bool selected, bool hover)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillChamfer(r, 7, kvtheme::themed(LLColor4(0.063f, 0.106f, 0.172f, 1.f)), kvtheme::themed(LLColor4(0.039f, 0.071f, 0.125f, 1.f)));
        outlineChamfer(r, 7, selected ? kWarn : (hover ? LLColor4(1.f, 1.f, 1.f, 0.95f) : withAlpha(accent, 0.75f)));
        if (selected) { outlineChamfer(LLRect(r.mLeft - 1, r.mTop + 1, r.mRight + 1, r.mBottom - 1), 8, withAlpha(kWarn, 0.5f)); }
        const LLColor4 ink = suitIsRed(suit) ? LLColor4(1.f, 0.48f, 0.57f, 1.f) : LLColor4(0.87f, 0.90f, 0.96f, 1.f);
        const F32 w = (F32)r.getWidth();
        DXFont* bold = DXFont::getFontSansSerifBold();
        addText(text, rankText(rank), bold, r.mLeft + 5, r.mTop - 4, ink);
        drawSuit(suit, (F32)r.mLeft + 11.f, (F32)r.mTop - 5.f - (F32)bold->getLineHeight() - 6.f, w * 0.095f, ink);
        drawSuit(suit, (F32)(r.mLeft + r.mRight) / 2.f, (F32)(r.mTop + r.mBottom) / 2.f - 4.f, w * 0.22f, ink);
        addText(text, rankText(rank), bold, r.mRight - 5, r.mBottom + 4, ink, DXFont::RIGHT, DXFont::BOTTOM);
    }

    inline void drawCardBack(const LLRect& r, const LLColor4& accent)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillChamfer(r, 7, mix(kvtheme::themed(LLColor4(0.055f, 0.098f, 0.168f, 1.f)), accent, 0.10f), kvtheme::themed(LLColor4(0.031f, 0.063f, 0.110f, 1.f)));
        outlineChamfer(r, 7, withAlpha(accent, 0.75f));
        const LLRect in(r.mLeft + 7, r.mTop - 7, r.mRight - 7, r.mBottom + 7);
        dx_rect_2d(in, withAlpha(accent, 0.55f), false);
        const LLColor4 g = withAlpha(accent, 0.22f);
        for (S32 i = 1; i < 4; ++i)
        {
            const S32 x = in.mLeft + in.getWidth() * i / 4;
            dx_line_2d(x, in.mTop, x, in.mBottom, g);
        }
        for (S32 i = 1; i < 6; ++i)
        {
            const S32 y = in.mBottom + in.getHeight() * i / 6;
            dx_line_2d(in.mLeft, y, in.mRight, y, g);
        }
        drawSuit(2, (F32)(r.mLeft + r.mRight) / 2.f, (F32)(r.mTop + r.mBottom) / 2.f, (F32)r.getWidth() * 0.16f, withAlpha(accent, 0.55f));
    }

    // an empty place for a card: a dashed outline, and a faint suit (0 to 3), a recycle ring (-2) or nothing (-1)
    inline void drawEmptySlot(const LLRect& r, const LLColor4& accent, S32 hint, bool hover)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillChamfer(r, 7, LLColor4(0.f, 0.f, 0.f, 0.18f), LLColor4(0.f, 0.f, 0.f, 0.18f));
        const LLColor4 c = withAlpha(accent, hover ? 0.95f : 0.45f);
        auto dashes = [&](S32 x0, S32 y0, S32 x1, S32 y1)
        {
            const S32 len = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
            const S32 dx = x1 == x0 ? 0 : (x1 > x0 ? 1 : -1);
            const S32 dy = y1 == y0 ? 0 : (y1 > y0 ? 1 : -1);
            for (S32 t = 0; t < len; t += 7)
            {
                const S32 e = std::min(t + 4, len);
                dx_line_2d(x0 + dx * t, y0 + dy * t, x0 + dx * e, y0 + dy * e, c);
            }
        };
        dashes(r.mLeft + 7, r.mTop, r.mRight, r.mTop);
        dashes(r.mRight, r.mTop, r.mRight, r.mBottom + 7);
        dashes(r.mRight - 7, r.mBottom, r.mLeft, r.mBottom);
        dashes(r.mLeft, r.mBottom, r.mLeft, r.mTop - 7);
        const F32 cx = (F32)(r.mLeft + r.mRight) / 2.f;
        const F32 cy = (F32)(r.mTop + r.mBottom) / 2.f;
        if (hint >= 0 && hint < 4) { drawSuit(hint, cx, cy, (F32)r.getWidth() * 0.2f, withAlpha(accent, 0.28f)); }
        else if (hint == -2)
        {
            std::vector<LLVector2> ring;
            for (S32 i = 0; i <= 30; ++i)
            {
                const F32 a = 6.2831853f * (F32)i / 30.f;
                ring.push_back(LLVector2(cx + std::cos(a) * 11.f, cy + std::sin(a) * 11.f));
            }
            ribbon(ring, 1.f, withAlpha(accent, 0.4f));
        }
    }
}

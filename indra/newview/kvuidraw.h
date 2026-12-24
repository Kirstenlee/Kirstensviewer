/**
 * @file kvuidraw.h
 * @brief Shared drawing helpers for the S24 custom-drawn floaters (media player and the newer KV windows)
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

#include "llviewercontrol.h"
#include "DXDraw2D.h"
#include "kvtheme.h"
#include "kvbuttonpaint.h"
#include "kvshape.h"
#include "kvframe.h"
#include "kvpalette.h"
#include "llfloater.h"
#include "DXFont.h"
#include "DXRender.h"
#include "lluicolortable.h"
#include "v2math.h"
#include "v4color.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// +--------------------------------------------------------------------------+
// | kvui - small drawing helpers: colours, fitted text, queued text, smooth   |
// | curves, cut-corner fills, circles. Header-only, main thread only.         |
// +--------------------------------------------------------------------------+
namespace kvui
{
    inline LLColor4 withAlpha(const LLColor4& c, F32 a) { return LLColor4(c.mV[0], c.mV[1], c.mV[2], a); }

    inline LLColor4 mix(const LLColor4& a, const LLColor4& b, F32 t)
    {
        return LLColor4(a.mV[0] + (b.mV[0] - a.mV[0]) * t, a.mV[1] + (b.mV[1] - a.mV[1]) * t,
            a.mV[2] + (b.mV[2] - a.mV[2]) * t, a.mV[3] + (b.mV[3] - a.mV[3]) * t);
    }

    // the text cut to fit max_w pixels, ending in ".." when it had to be shortened
    // text is UTF-8: it is only ever cut between characters, never inside one
    inline size_t utf8Next(const std::string& s, size_t at)
    {
        ++at;
        while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80) { ++at; }
        return std::min(at, s.size());
    }

    inline size_t utf8Last(const std::string& s)
    {
        size_t at = s.size();
        while (at > 0 && (static_cast<unsigned char>(s[--at]) & 0xC0) == 0x80) {}
        return at;
    }

    inline std::string fitText(const DXFont* font, const std::string& str, S32 max_w)
    {
        if (max_w <= 0) { return std::string(); }
        if (font->getWidth(str) <= max_w) { return str; }
        std::string t = str;
        while (!t.empty())
        {
            t.erase(utf8Last(t));
            if (!t.empty() && font->getWidth(t + "..") <= max_w) { return t + ".."; }
        }
        return std::string();
    }

    // Chinese and Japanese are written without spaces: a line may break between any two of their characters
    inline bool breaksAnywhere(const std::string& s, size_t at)
    {
        const unsigned char a = static_cast<unsigned char>(s[at]);
        if (a < 0xE0 || a >= 0xF0 || at + 2 >= s.size()) { return false; }
        const U32 cp = ((a & 0x0F) << 12) | ((static_cast<unsigned char>(s[at + 1]) & 0x3F) << 6) | (static_cast<unsigned char>(s[at + 2]) & 0x3F);
        return (cp >= 0x2E80 && cp < 0xA000) || (cp >= 0xF900 && cp < 0xFB00) || (cp >= 0xFF00 && cp < 0xFF61);
    }

    // closing marks stay with the character before them
    inline bool keepsToPrevious(const std::string& unit)
    {
        static const char* const kMarks[] = { "\xE3\x80\x81", "\xE3\x80\x82", "\xE3\x80\x8D", "\xE3\x80\x8F",
                                              "\xEF\xBC\x89", "\xEF\xBC\x8C", "\xEF\xBC\x8E", "\xEF\xBC\x9A", "\xEF\xBC\x9F", "\xEF\xBC\x81" };
        for (const char* m : kMarks) { if (unit == m) { return true; } }
        return false;
    }

    // words wrapped to a width; line breaks in the text are kept, over-long words are cut between characters
    inline std::vector<std::string> wrapUtf8(const DXFont* font, const std::string& text, S32 max_w)
    {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start < text.size())
        {
            size_t nl = text.find('\n', start);
            if (nl == std::string::npos) { nl = text.size(); }
            std::string line;
            bool spaced = false;
            for (size_t at = start; at < nl;)
            {
                if (text[at] == ' ') { spaced = true; ++at; continue; }
                size_t end = utf8Next(text, at);
                if (!breaksAnywhere(text, at))
                {
                    while (end < nl && text[end] != ' ' && !breaksAnywhere(text, end)) { end = utf8Next(text, end); }
                }
                std::string unit = text.substr(at, end - at);
                at = end;
                const std::string trial = line.empty() ? unit : line + (spaced ? " " : "") + unit;
                spaced = false;
                if (line.empty() || font->getWidth(trial) <= max_w || keepsToPrevious(unit)) { line = trial; }
                else { lines.push_back(line); line = unit; }
                while (max_w > 8 && font->getWidth(line) > max_w && utf8Next(line, 0) < line.size())
                {
                    size_t n = utf8Next(line, 0);
                    while (n < line.size() && font->getWidth(line.substr(0, utf8Next(line, n))) <= max_w) { n = utf8Next(line, n); }
                    if (n >= line.size()) { break; }
                    lines.push_back(line.substr(0, n));
                    line.erase(0, n);
                }
            }
            lines.push_back(line);
            start = nl + 1;
        }
        return lines;
    }

    // text is queued while the geometry is drawn and rendered afterwards, so it lands on top and the font texture is
    // bound once
    struct TextCmd
    {
        std::string text;
        DXFont* font;
        S32 x;
        S32 y;
        LLColor4 color;
        DXFont::HAlign halign;
        DXFont::VAlign valign;
    };
    typedef std::vector<TextCmd> TextList;

    // [S24] a window's own "S24 ..." line, left out when its title bar already says it
    inline std::string headTitle(const std::string& title)
    {
        return kvframe::mergedTitle() && title.compare(0, 4, "S24 ") == 0 ? std::string() : title;
    }

    inline void addText(TextList& list, const std::string& s, DXFont* font, S32 x, S32 y, const LLColor4& c,
        DXFont::HAlign h = DXFont::LEFT, DXFont::VAlign v = DXFont::TOP)
    {
        TextCmd t;
        t.text = s;
        t.font = font;
        t.x = x;
        t.y = y;
        t.color = c;
        t.halign = h;
        t.valign = v;
        list.push_back(std::move(t));
    }

    inline void flushText(TextList& list)
    {
        for (const TextCmd& t : list)
        {
            t.font->renderUTF8(t.text, 0, t.x, t.y, t.color, t.halign, t.valign);
        }
        list.clear();
    }

    // Catmull-Rom through the points, with `sub` steps between each pair
    inline void densify(const std::vector<LLVector2>& in, std::vector<LLVector2>& out, int sub)
    {
        out.clear();
        if (in.size() < 3) { out = in; return; }
        for (size_t i = 0; i + 1 < in.size(); ++i)
        {
            const LLVector2& p0 = in[i == 0 ? 0 : i - 1];
            const LLVector2& p1 = in[i];
            const LLVector2& p2 = in[i + 1];
            const LLVector2& p3 = in[i + 2 < in.size() ? i + 2 : i + 1];
            for (int k = 0; k < sub; ++k)
            {
                const F32 t = (F32)k / (F32)sub, t2 = t * t, t3 = t2 * t;
                out.push_back(LLVector2(
                    0.5f * ((2 * p1.mV[0]) + (-p0.mV[0] + p2.mV[0]) * t + (2 * p0.mV[0] - 5 * p1.mV[0] + 4 * p2.mV[0] - p3.mV[0]) * t2 + (-p0.mV[0] + 3 * p1.mV[0] - 3 * p2.mV[0] + p3.mV[0]) * t3),
                    0.5f * ((2 * p1.mV[1]) + (-p0.mV[1] + p2.mV[1]) * t + (2 * p0.mV[1] - 5 * p1.mV[1] + 4 * p2.mV[1] - p3.mV[1]) * t2 + (-p0.mV[1] + 3 * p1.mV[1] - 3 * p2.mV[1] + p3.mV[1]) * t3)));
            }
        }
        out.push_back(in.back());
    }

    // a ribbon of the given half width along the curve, as one triangle strip
    inline void ribbon(const std::vector<LLVector2>& p, F32 half, const LLColor4& c)
    {
        if (p.size() < 2) { return; }
        gDX.begin(DXRender::TRIANGLE_STRIP);
        gDX.color4fv(c.mV);
        for (size_t i = 0; i < p.size(); ++i)
        {
            const LLVector2& a = p[i == 0 ? 0 : i - 1];
            const LLVector2& b = p[i + 1 < p.size() ? i + 1 : i];
            F32 dx = b.mV[0] - a.mV[0], dy = b.mV[1] - a.mV[1];
            const F32 len = std::sqrt(dx * dx + dy * dy);
            if (len < 1e-4f) { dx = 1.f; dy = 0.f; } else { dx /= len; dy /= len; }
            const F32 nx = -dy * half, ny = dx * half;
            gDX.vertex2f(p[i].mV[0] + nx, p[i].mV[1] + ny);
            gDX.vertex2f(p[i].mV[0] - nx, p[i].mV[1] - ny);
        }
        gDX.end();
    }

    // an octagon with its corners cut by c pixels, as the key / button shape
    inline void chamferPoints(const LLRect& r, S32 c, F32 pts[8][2])
    {
        const F32 L = (F32)r.mLeft, R = (F32)r.mRight, T = (F32)r.mTop, B = (F32)r.mBottom, k = (F32)c;
        const F32 v[8][2] = { { L + k, T }, { R - k, T }, { R, T - k }, { R, B + k }, { R - k, B }, { L + k, B }, { L, B + k }, { L, T - k } };
        for (int i = 0; i < 8; ++i) { pts[i][0] = v[i][0]; pts[i][1] = v[i][1]; }
    }

    // filled with a vertical gradient from top to bottom
    inline void fillChamfer(const LLRect& r, S32 c, const LLColor4& top, const LLColor4& bottom)
    {
        F32 p[8][2];
        chamferPoints(r, c, p);
        const F32 T = (F32)r.mTop, B = (F32)r.mBottom;
        auto col = [&](F32 y) { return mix(top, bottom, std::clamp((T - y) / std::max(1.f, T - B), 0.f, 1.f)); };
        const LLColor4 mid = col((T + B) * 0.5f);
        gDX.begin(DXRender::TRIANGLES);
        for (int i = 0; i < 8; ++i)
        {
            const int j = (i + 1) % 8;
            gDX.color4fv(mid.mV);
            gDX.vertex2f(((F32)r.mLeft + (F32)r.mRight) * 0.5f, (T + B) * 0.5f);
            const LLColor4 a = col(p[i][1]);
            gDX.color4fv(a.mV);
            gDX.vertex2f(p[i][0], p[i][1]);
            const LLColor4 b = col(p[j][1]);
            gDX.color4fv(b.mV);
            gDX.vertex2f(p[j][0], p[j][1]);
        }
        gDX.end();
    }

    // a window's ground: tinted at the top and the bottom and darkest through the middle, so the eye is drawn into the list
    // an S24 window ground colour as it is drawn now: see-through by the floater's opacity (see LLFloater::setKVGlass), and the
    // floater is told its body is S24 glass
    inline LLColor4 glassFill(const LLColor4& c)
    {
        if (LLFloater::sDrawingFloater) { LLFloater::sDrawingFloater->setKVGlass(true); }
        return LLColor4(c.mV[0], c.mV[1], c.mV[2], c.mV[3] * LLFloater::sKVGlassAlpha);
    }

    inline void softBackdrop(const LLRect& r, const LLColor4& base_in, const LLColor4& accent, const LLColor4& accent2)
    {
        const LLColor4 base = glassFill(base_in);
        const F32 glass = base.mV[3];
        const LLColor4 top = withAlpha(mix(base, accent, 0.085f), glass);
        const LLColor4 bottom = withAlpha(mix(base, accent2, 0.065f), glass);
        // [S24] the middle is pushed away from the text: darker on a dark theme, paler on a light one
        const F32 away = kvpalette::light() ? 1.f : 0.f;
        const LLColor4 middle = withAlpha(mix(base, LLColor4(away, away, away, 1.f), 0.35f), glass);
        if (kvframe::ground(r, top, middle, bottom)) { return; }    // a drawn frame cuts it to its corners
        const F32 L = (F32)r.mLeft, R = (F32)r.mRight, T = (F32)r.mTop, B = (F32)r.mBottom;
        const F32 h = T - B;
        auto band = [&](F32 y0, F32 y1, const LLColor4& c0, const LLColor4& c1)
        {
            gDX.begin(DXRender::TRIANGLES);
            gDX.color4fv(c0.mV); gDX.vertex2f(L, y0);
            gDX.color4fv(c0.mV); gDX.vertex2f(R, y0);
            gDX.color4fv(c1.mV); gDX.vertex2f(R, y1);
            gDX.color4fv(c0.mV); gDX.vertex2f(L, y0);
            gDX.color4fv(c1.mV); gDX.vertex2f(R, y1);
            gDX.color4fv(c1.mV); gDX.vertex2f(L, y1);
            gDX.end();
        };
        band(B, B + h * 0.30f, bottom, middle);
        band(B + h * 0.30f, B + h * 0.70f, middle, middle);
        band(B + h * 0.70f, T, middle, top);
    }

    inline void outlineChamfer(const LLRect& r, S32 c, const LLColor4& color)
    {
        F32 p[8][2];
        chamferPoints(r, c, p);
        gDX.begin(DXRender::LINE_STRIP);
        gDX.color4fv(color.mV);
        for (int i = 0; i <= 8; ++i) { gDX.vertex2f(p[i % 8][0], p[i % 8][1]); }
        gDX.end();
    }

    // the plate of a window's own button, drawn by the shared button painter in its accent or tone. False under the
    // Classic style, where the window keeps the plate it always had.
    inline bool plate(const LLRect& r, const LLColor4& accent, bool enabled, bool hover, bool pressed, bool on,
                      bool primary = false, bool solid = false, F32 alpha = 1.f)
    {
        const S32 style = kvbutton::style();
        if (style == kvbutton::STYLE_CLASSIC) { return false; }
        kvbutton::State state;
        state.enabled = enabled;
        state.hover = hover && enabled;
        state.pressed = pressed;
        state.on = on;
        state.primary = primary;
        state.solid = solid;
        state.accent = accent;
        state.accent.mV[3] = 1.f;
        state.alpha = alpha;
        kvbutton::paint(r, style, state);
        return true;
    }

    // the DISP colour schemes of the KV windows: a pair of accent colours each. Auto follows the active skin's emphasis
    // colour, the others are fixed.
    constexpr S32 kThemeCount = 5;

    inline const char* themeName(S32 index)
    {
        static const char* const kNames[kThemeCount] = { "Auto", "Amber", "Green", "Magenta", "Mono" };
        return kNames[std::clamp(index, 0, kThemeCount - 1)];
    }

    // still: leave the theme's effects out (for anything that redoes work whenever its colour changes)
    inline void themeColors(S32 index, LLColor4& a, LLColor4& b, bool still = false)
    {
        switch (index)
        {
        case 1:  a = LLColor4(1.f, 0.706f, 0.329f, 1.f);  b = LLColor4(1.f, 0.478f, 0.722f, 1.f);  break;
        case 2:  a = LLColor4(0.31f, 0.89f, 0.64f, 1.f);  b = LLColor4(0.21f, 0.82f, 1.f, 1.f);     break;
        case 3:  a = LLColor4(1.f, 0.478f, 0.722f, 1.f);  b = LLColor4(0.643f, 0.576f, 1.f, 1.f);   break;
        case 4:  a = LLColor4(0.80f, 0.84f, 0.89f, 1.f);  b = LLColor4(0.47f, 0.52f, 0.60f, 1.f);   break;
        default:
        {
            // Auto: the S24 theme, or the skin's own accent while the theme is Match Skin
            if (kvtheme::accents(a, b, still)) { break; }
            a = LLUIColorTable::instance().getColor("EmphasisColor").get();
            a.mV[3] = 1.f;
            b = mix(a, LLColor4(0.643f, 0.576f, 1.f, 1.f), 0.55f);
            break;
        }
        }
    }

    // [S24] each window keeps its own DISP colourway in KVWindowThemes, keyed by the name of the
    // outermost floater holding the view, so embedded and docked parts follow their window. Chat
    // tabs keep the Conversations colourway when torn off. No entry means Auto.
    inline std::string themeWindow(const LLView* view) { return kvframe::windowKey(view); }

    inline S32 windowTheme(const LLView* view)
    {
        const LLSD chosen = gSavedSettings.getLLSD("KVWindowThemes");
        return std::clamp((S32)chosen[themeWindow(view)].asInteger(), 0, kThemeCount - 1);
    }

    inline void nextWindowTheme(const LLView* view)
    {
        LLSD chosen = gSavedSettings.getLLSD("KVWindowThemes");
        chosen[themeWindow(view)] = (windowTheme(view) + 1) % kThemeCount;
        gSavedSettings.setLLSD("KVWindowThemes", chosen);
    }

    // a filled disc, for slider knobs and curve points
    inline void fillCircle(F32 cx, F32 cy, F32 radius, const LLColor4& color, int segments = 14)
    {
        const int kSegments = segments;
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(color.mV);
        for (int i = 0; i < kSegments; ++i)
        {
            const F32 a0 = 6.2831853f * (F32)i / (F32)kSegments;
            const F32 a1 = 6.2831853f * (F32)(i + 1) / (F32)kSegments;
            gDX.vertex2f(cx, cy);
            gDX.vertex2f(cx + std::cos(a0) * radius, cy + std::sin(a0) * radius);
            gDX.vertex2f(cx + std::cos(a1) * radius, cy + std::sin(a1) * radius);
        }
        gDX.end();
    }

    // [S24] a small control in the window's own colours; flat rectangle if the shape shader is missing
    inline void drawPiece(const LLRect& r, kvshape::EPlate plate, const LLColor4& fill, const LLColor4& rim,
                          F32 alpha = 1.f, kvshape::EGlyph glyph = kvshape::GLYPH_NONE, const LLColor4& ink = LLColor4(0.f, 0.f, 0.f, 0.f))
    {
        kvshape::Shape shape;
        shape.plate = plate;
        shape.fill = fill;
        shape.rim = rim;
        shape.ink = ink;
        shape.glyph = glyph;
        shape.alpha = alpha;
        shape.always = true;
        if (!kvshape::draw(r, shape)) { dx_rect_2d(r, withAlpha(fill, fill.mV[3] * alpha), true); }
    }

    // an on/off switch whose right edge is at 'right' and whose middle is at 'midY'
    inline void drawSwitch(S32 right, S32 midY, bool on, const LLColor4& glass, const LLColor4& accent, bool enabled = true)
    {
        const LLColor4 white = kvpalette::veil(1.f);     // [S24] ink on a light theme
        const S32 L = right - 34;
        const LLColor4 track = enabled ? (on ? mix(glass, accent, 0.80f) : mix(glass, white, 0.17f))
                                       : (on ? mix(glass, accent, 0.32f) : mix(glass, white, 0.08f));
        const LLColor4 knob = !enabled ? LLColor4(0.55f, 0.6f, 0.68f, 1.f) : on ? white : LLColor4(0.80f, 0.85f, 0.92f, 1.f);
        drawPiece(LLRect(L - 1, midY + 9, right + 1, midY - 9), kvshape::PLATE_TRACK, track, mix(track, white, on ? 0.35f : 0.22f));
        const S32 kx = on ? right - 8 : L + 8;
        drawPiece(LLRect(kx - 6, midY + 6, kx + 6, midY - 6), kvshape::PLATE_KNOB, knob, LLColor4(0.f, 0.f, 0.f, enabled ? 0.35f : 0.2f));
    }

    // a slider's knob: round in a square rect, a pill in a wide one
    inline void sliderKnob(const LLRect& r, const LLColor4& accent, bool enabled = true, bool lit = false, F32 alpha = 1.f)
    {
        const LLColor4 face = !enabled ? LLColor4(0.55f, 0.6f, 0.68f, 1.f) : lit ? LLColor4(1.f, 1.f, 1.f, 1.f) : LLColor4(0.88f, 0.91f, 0.96f, 1.f);
        drawPiece(r, kvshape::PLATE_KNOB, face, withAlpha(accent, enabled ? 1.f : 0.45f), alpha);
    }

    inline void scrollThumb(const LLRect& r, const LLColor4& accent, bool hot)
    {
        drawPiece(r, kvshape::PLATE_THUMB, withAlpha(accent, hot ? 0.8f : 0.45f), LLColor4(0.f, 0.f, 0.f, 0.f));
    }

    // a check box; mixed shows a dash (the selection differs)
    inline void tickBox(const LLRect& r, bool on, bool mixed, bool enabled, const LLColor4& accent, const LLColor4& rim, const LLColor4& ink)
    {
        const bool filled = on && !mixed;
        const LLColor4 fill = filled ? withAlpha(accent, enabled ? 1.f : 0.35f) : LLColor4(0.f, 0.f, 0.f, 0.45f);
        drawPiece(r, kvshape::PLATE_BOX, fill, rim, 1.f, mixed ? kvshape::GLYPH_DASH : on ? kvshape::GLYPH_TICK : kvshape::GLYPH_NONE,
                  mixed ? (enabled ? accent : rim) : ink);
    }

    // ---- text with web addresses, shared by the windows that show descriptions ----
    // a piece of a line of text; a web address is a piece of its own
    struct LinkSeg
    {
        std::string text;
        S32 x = 0;
        S32 line = 0;
        std::string url;
    };

    struct LinkLayout
    {
        std::vector<LinkSeg> segs;
        S32 lines = 1;
    };

    inline bool looksLikeUrl(const std::string& w)
    {
        return w.compare(0, 7, "http://") == 0 || w.compare(0, 8, "https://") == 0 || w.compare(0, 4, "www.") == 0 || w.compare(0, 12, "secondlife:/") == 0;
    }

    inline std::string cleanUrl(std::string w)
    {
        while (!w.empty() && std::string(".,;:!?)]}'\"").find(w.back()) != std::string::npos) { w.pop_back(); }
        if (w.compare(0, 4, "www.") == 0) { w = "http://" + w; }
        return w;
    }

    // words wrap at the width, a word that is wider than a line is broken where it fits
    inline LinkLayout layoutLinked(DXFont* font, const std::string& text, S32 max_w)
    {
        LinkLayout out;
        const S32 space_w = font->getWidth(" ");
        S32 line = 0;
        size_t pos = 0;
        while (pos <= text.size())
        {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) { nl = text.size(); }
            const std::string para = text.substr(pos, nl - pos);
            S32 x = 0;
            size_t q = 0;
            while (q < para.size())
            {
                while (q < para.size() && (para[q] == ' ' || para[q] == '\t' || para[q] == '\r')) { ++q; }
                if (q >= para.size()) { break; }
                size_t e = q;
                while (e < para.size() && para[e] != ' ' && para[e] != '\t' && para[e] != '\r') { ++e; }
                std::string word = para.substr(q, e - q);
                q = e;
                const std::string url = looksLikeUrl(word) ? cleanUrl(word) : std::string();
                S32 ww = font->getWidth(word);
                if (x > 0 && x + space_w + ww > max_w) { ++line; x = 0; }
                else if (x > 0) { x += space_w; }
                while (max_w > 8 && ww > max_w && utf8Next(word, 0) < word.size())
                {
                    if (x > 0) { ++line; x = 0; }
                    size_t n = utf8Next(word, 0);
                    while (n < word.size() && font->getWidth(word.substr(0, utf8Next(word, n))) <= max_w) { n = utf8Next(word, n); }
                    LinkSeg sg; sg.text = word.substr(0, n); sg.x = 0; sg.line = line; sg.url = url;
                    out.segs.push_back(sg);
                    word = word.substr(n);
                    ww = font->getWidth(word);
                    ++line;
                }
                LinkSeg sg; sg.text = word; sg.x = x; sg.line = line; sg.url = url;
                out.segs.push_back(sg);
                x += ww;
            }
            ++line;
            pos = nl + 1;
        }
        out.lines = std::max(1, line);
        return out;
    }}

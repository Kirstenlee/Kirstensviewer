/**
 * @file llfloaterkvstats.cpp
 * @brief KV Statistics floater - dense live graphs of everything the client knows about itself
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
#include "kvpalette.h"
#include "kvuidraw.h"
#include "kvlang.h"

#include "llfloaterkvstats.h"

#include "DXDraw2D.h"
#include "kvstats.h"
#include "DXFont.h"
#include "lllocalcliprect.h"
#include "DXRender.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "lltimer.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | KVStatsView + LLFloaterKVStats                                           |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STYLE | VIEW | TOOLBAR AND HERO | SECTIONS AND TILES |     |
// |               GRAPH | INPUT | FLOATER                                    |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STYLE - colours, sizes, formatting                                       |
// +--------------------------------------------------------------------------+

namespace
{
    // dark glass with a cyan edge, after the Windows performance view: tiles with a fine grid, a bright live line, a
    // peak line, an average line and a marker on the right edge at the current level
    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kTileBg(0.035f, 0.047f, 0.066f, 1.f);
    const kvtheme::Themed kGraphBg(0.024f, 0.033f, 0.048f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kCrit = kvpalette::tone(kvpalette::T_BAD);
    const LLColor4 kHitch(1.f, 0.36f, 0.42f, 0.55f);

    // one accent per section, in KVStatSection order
    const LLColor4 kAccent[(int)KVStatSection::Count] =
    {
        LLColor4(0.21f, 0.82f, 1.00f, 1.f),   // Basic
        LLColor4(0.64f, 0.58f, 1.00f, 1.f),   // Render
        LLColor4(1.00f, 0.71f, 0.33f, 1.f),   // Texture
        LLColor4(0.31f, 0.89f, 0.64f, 1.f),   // Network
        LLColor4(1.00f, 0.48f, 0.72f, 1.f),   // Simulator
        LLColor4(0.36f, 0.64f, 1.00f, 1.f)    // Memory
    };
    const char* const kSectionName[(int)KVStatSection::Count] = { KVTR_NOOP("BASIC"), KVTR_NOOP("RENDER"), KVTR_NOOP("TEXTURE"), KVTR_NOOP("NETWORK"),
        KVTR_NOOP("SIMULATOR"), KVTR_NOOP("MEMORY") };
    const char* const kSectionNote[(int)KVStatSection::Count] = { KVTR_NOOP("frame and link"), KVTR_NOOP("scene load"), KVTR_NOOP("cache and queues"),
        KVTR_NOOP("traffic"), KVTR_NOOP("region health"), KVTR_NOOP("process and video") };

    constexpr S32 kPad = 8;
    constexpr S32 kGap = 6;
    constexpr S32 kMaxColumns = 4;

    // [S24] value text: whole numbers stay whole, large ones shorten
    std::string fmtValue(F32 v, int decimals)
    {
        char buf[40];
        const F32 a = std::fabs(v);
        if (a >= 1.0e6f) { snprintf(buf, sizeof(buf), "%.2fM", v / 1.0e6f); }
        else if (a >= 1.0e4f) { snprintf(buf, sizeof(buf), "%.1fk", v / 1.0e3f); }
        else { snprintf(buf, sizeof(buf), "%.*f", decimals, v); }
        return buf;
    }

    // [S24] 0 normal, 1 warn, 2 critical
    int severity(const KVStatSeries& s, F32 v)
    {
        if (!s.hasThresholds || !std::isfinite(v)) { return 0; }
        if (s.higherIsBetter) { return v < s.crit ? 2 : (v < s.warn ? 1 : 0); }
        return v > s.crit ? 2 : (v > s.warn ? 1 : 0);
    }

    const LLColor4& severityColor(int s) { return s == 2 ? kCrit : (s == 1 ? kWarn : kText); }

    LLColor4 withAlpha(const LLColor4& c, F32 a) { return LLColor4(c.mV[0], c.mV[1], c.mV[2], a); }

    // [S24] the text cut to fit max_w pixels, ending in ".." when it had to be shortened
    std::string fitText(const DXFont* font, const std::string& str, S32 max_w)
    {
        if (max_w <= 0) { return std::string(); }
        if (font->getWidth(str) <= max_w) { return str; }
        std::string t = str;
        while (t.size() > 1)
        {
            t.pop_back();
            if (font->getWidth(t + "..") <= max_w) { return t + ".."; }
        }
        return std::string();
    }
}

// +--------------------------------------------------------------------------+
// | VIEW - state and the frame's draw lists                                  |
// +--------------------------------------------------------------------------+

namespace
{
    enum HitKind { HIT_WINDOW, HIT_PAUSE, HIT_COMPACT, HIT_BLACKBOX, HIT_SECTION };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        S32 arg;
    };

    struct GraphRect
    {
        LLRect rect;
        U32 series;
    };

    // one stretch of text, collected while drawing geometry and rendered afterwards so the font texture is bound once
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

    // the numbers a tile shows for the window being displayed
    struct Window
    {
        U32 first = 0;
        U32 count = 0;
        F32 lo = 0.f;
        F32 hi = 0.f;
        F32 avg = 0.f;
        F32 last = 0.f;
        bool any = false;
    };
}

// every size the layout uses, derived from the fonts' real line heights so it follows the UI scale
struct Metrics
{
    S32 lh = 13;            // small font line
    S32 blh = 17;           // big (value) font line
    S32 toolbarH = 28;
    S32 sectionH = 26;
    S32 graphH = 39;        // graph height a tile is built around
    S32 tileH = 104;
    S32 tileHCompact = 25;
    S32 minTileW = 176;
};

class KVStatsView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVStatsView(const Params& p) : LLView(p) {}

private:
    void computeMetrics();
    S32 drawToolbar(S32 width, S32 height);
    S32 drawHero(S32 top, S32 width);
    S32 drawSection(KVStatSection section, S32 top, S32 width);
    void drawTile(U32 series, const LLRect& tile, const LLColor4& accent, bool compact);
    void drawGraph(U32 series, const LLRect& g, const Window& w, const LLColor4& accent, bool mini);
    void drawTooltip(S32 width);
    void flushTexts(std::vector<TextCmd>& list);
    void text(std::vector<TextCmd>& list, const std::string& s, DXFont* font, S32 x, S32 y, const LLColor4& c,
        DXFont::HAlign h = DXFont::LEFT, DXFont::VAlign v = DXFont::TOP);
    Window windowStats(U32 series) const;
    F32 windowValueAt(U32 series, F64 when) const;

    // scrolling content, then the sticky toolbar on top
    std::vector<TextCmd> mContentText;
    std::vector<TextCmd> mBarText;
    std::vector<Hit> mHits;
    std::vector<GraphRect> mGraphs;

    Metrics mM;
    S32 mScroll = 0;
    S32 mContentH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    bool mPaused = false;
    F64 mPausedAt = 0.0;
    F64 mNow = 0.0;
    S32 mWindowSec = 120;
    bool mCompact = false;
    U32 mClosedMask = 0;

    // hero numbers, refreshed every few frames
    S32 mHeroFrame = 0;
    F32 mP50 = 0.f;
    F32 mP95 = 0.f;
    F32 mP99 = 0.f;
};

static LLDefaultChildRegistry::Register<KVStatsView> r("kv_stats_view");

// [S24] appends a text draw for later; positions are in view coordinates
void KVStatsView::text(std::vector<TextCmd>& list, const std::string& s, DXFont* font, S32 x, S32 y, const LLColor4& c,
    DXFont::HAlign h, DXFont::VAlign v)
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

// [S24] draws the collected text in one go, with the font textures bound only now
void KVStatsView::flushTexts(std::vector<TextCmd>& list)
{
    for (const TextCmd& t : list)
    {
        t.font->renderUTF8(t.text, 0, t.x, t.y, t.color, t.halign, t.valign);
    }
    list.clear();
}

// [S24] minimum, maximum and average of a series over the displayed window, ignoring gaps
Window KVStatsView::windowStats(U32 series) const
{
    Window w;
    const U32 total = KVStats::sampleCount();
    const U32 want = (U32)(mWindowSec * KVStats::kHz);
    w.count = std::min(total, want);
    w.first = total - w.count;
    F64 sum = 0.0;
    U32 n = 0;
    w.lo = std::numeric_limits<F32>::max();
    w.hi = std::numeric_limits<F32>::lowest();
    for (U32 i = 0; i < w.count; ++i)
    {
        const F32 v = KVStats::value(series, w.first + i);
        if (!std::isfinite(v)) { continue; }
        w.lo = std::min(w.lo, v);
        w.hi = std::max(w.hi, v);
        sum += v;
        ++n;
    }
    w.any = n > 0;
    w.avg = n ? (F32)(sum / n) : 0.f;
    w.last = KVStats::latest(series);
    if (!w.any) { w.lo = w.hi = 0.f; }
    return w;
}

// [S24] a series' value at a moment inside the window, for the hover read-out
F32 KVStatsView::windowValueAt(U32 series, F64 when) const
{
    const U32 total = KVStats::sampleCount();
    if (total == 0) { return std::numeric_limits<F32>::quiet_NaN(); }
    const F64 t0 = KVStats::time(0);
    S32 idx = (S32)std::lround((when - t0) * KVStats::kHz);
    idx = std::clamp(idx, 0, (S32)total - 1);
    return KVStats::value(series, (U32)idx);
}

// [S24] one frame: sample, draw the scrolling content, then the sticky toolbar over it
void KVStatsView::draw()
{
    if (!KVStats::active())
    {
        KVStats::activate();
    }
    if (!mPaused)
    {
        KVStats::onFrame();
    }

    static LLCachedControl<S32> window_sec(gSavedSettings, "KVStatsWindowSec", 120);
    static LLCachedControl<bool> compact(gSavedSettings, "KVStatsCompact", false);
    static LLCachedControl<U32> closed_mask(gSavedSettings, "KVStatsClosedMask", 56U);
    mWindowSec = std::clamp((S32)window_sec, 10, 600);
    mCompact = compact;
    mClosedMask = closed_mask;

    computeMetrics();

    const LLRect rect = getLocalRect();
    const S32 width = rect.getWidth();
    const S32 height = rect.getHeight();
    mNow = mPaused ? mPausedAt : (F64)LLTimer::getElapsedSeconds();

    mHits.clear();
    mGraphs.clear();

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    // scrolling content below the toolbar
    S32 y = height - mM.toolbarH - kPad + mScroll;
    const S32 content_top = y;
    if (!mCompact)
    {
        y = drawHero(y, width);
    }
    for (int s = 0; s < (int)KVStatSection::Count; ++s)
    {
        y = drawSection((KVStatSection)s, y, width);
    }
    mContentH = content_top - y + kPad;
    const S32 view_h = height - mM.toolbarH;
    mScroll = std::clamp(mScroll, 0, std::max(0, mContentH - view_h));

    {
        // text of the content, clipped below the toolbar
        LLLocalClipRect content_clip(LLRect(0, height - mM.toolbarH, width, 0));
        flushTexts(mContentText);
    }

    drawToolbar(width, height);
    drawTooltip(width);
    flushTexts(mBarText);

    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | TOOLBAR AND HERO                                                         |
// +--------------------------------------------------------------------------+

// [S24] sizes from the fonts' own line heights
void KVStatsView::computeMetrics()
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* big = DXFont::getFontSansSerifBig();
    DXFont* bold = DXFont::getFontSansSerifBold();
    Metrics& m = mM;
    m.lh = std::max(sm->getLineHeight(), 10);
    m.blh = std::max(big->getLineHeight(), m.lh);
    m.toolbarH = std::max(28, bold->getLineHeight() + 14);
    m.sectionH = std::max(26, bold->getLineHeight() + 10);
    m.graphH = std::max(32, m.lh * 3);
    m.tileH = 5 + m.lh + 1 + m.blh + 4 + m.graphH + 3 + m.lh + 4;
    m.tileHCompact = m.lh + 12;
    m.minTileW = std::max(176, (S32)(176.f * (F32)m.lh / 13.f));
}

// [S24] the sticky top bar. The title and the buttons share one row; when the window is too narrow for all of them the
// least useful go first: the three window lengths become one button that cycles, then the title, then Compact/Blackbox.
S32 KVStatsView::drawToolbar(S32 width, S32 height)
{
    const S32 th = mM.toolbarH;
    const LLRect bar(0, height, width, height - th);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(bar, kvui::glassFill(kBar), true);
    dx_line_2d(0, height - th, width, height - th, withAlpha(kAccent[0], 0.35f));

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* title_font = DXFont::getFontSansSerifBold();
    const std::string title = kvui::headTitle("S24 " + kvtr("Statistics"));
    const S32 title_w = title_font->getWidth(title) + 2 * kPad;

    struct Btn { std::string label; HitKind kind; S32 arg; bool on; bool gap_before; };
    const bool bb_on = gSavedSettings.getBOOL("KVBlackboxEnabled");
    const Btn compact_b = { mCompact ? kvtr("Full") : kvtr("Compact"), HIT_COMPACT, 0, mCompact, false };
    const Btn pause_b = { mPaused ? kvtr("Resume") : kvtr("Pause"), HIT_PAUSE, 0, mPaused, false };
    const Btn bb_b = { "Blackbox", HIT_BLACKBOX, 0, bb_on, false };
    const Btn w600 = { "10m", HIT_WINDOW, 600, mWindowSec == 600, true };
    const Btn w120 = { "2m", HIT_WINDOW, 120, mWindowSec == 120, false };
    const Btn w30 = { "30s", HIT_WINDOW, 30, mWindowSec == 30, false };
    const Btn cycle = { mWindowSec >= 600 ? "10m" : (mWindowSec >= 120 ? "2m" : "30s"), HIT_WINDOW,
        mWindowSec >= 600 ? 30 : (mWindowSec >= 120 ? 600 : 120), true, true };

    // variants widest first, buttons listed from the right edge inwards
    struct Variant { std::vector<Btn> btns; bool title; };
    const std::vector<Variant> variants =
    {
        { { compact_b, pause_b, bb_b, w600, w120, w30 }, true },
        { { compact_b, pause_b, bb_b, cycle }, true },
        { { compact_b, pause_b, bb_b, cycle }, false },
        { { pause_b, bb_b, cycle }, false },
        { { pause_b, cycle }, false }
    };

    auto btn_w = [&](const Btn& b) { return sm->getWidth(b.label) + 14; };
    const Variant* chosen = &variants.back();
    for (const Variant& v : variants)
    {
        S32 need = kPad + (v.title ? title_w : 0);
        for (const Btn& b : v.btns) { need += btn_w(b) + 5 + (b.gap_before ? 6 : 0); }
        if (need <= width) { chosen = &v; break; }
    }

    if (chosen->title)
    {
        text(mBarText, title, title_font, kPad, height - th / 2, kText, DXFont::LEFT, DXFont::VCENTER);
    }

    S32 x = width - kPad;
    for (const Btn& b : chosen->btns)
    {
        if (b.gap_before) { x -= 6; }
        const S32 bw = btn_w(b);
        const LLRect r(x - bw, height - 5, x, height - th + 5);
        if (!kvui::plate(r, kAccent[0], true, false, false, b.on, false))
        {
            dx_rect_2d(r, b.on ? withAlpha(kAccent[0], 0.22f) : kvpalette::veil(0.05f), true);
            dx_rect_2d(r, b.on ? withAlpha(kAccent[0], 0.7f) : kvpalette::veil(0.14f), false);
        }
        text(mBarText, b.label, sm, r.mLeft + bw / 2, r.mBottom + r.getHeight() / 2, b.on ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
        Hit h;
        h.rect = r;
        h.kind = b.kind;
        h.arg = b.arg;
        mHits.push_back(h);
        x -= bw + 5;
    }
    return th;
}

// [S24] the headline block: live FPS with a status word on the left; on the right a segmented budget bar, frame-time
// percentiles and a strip of the worst frame in each of the last 120 samples. The right side drops out when the window
// is too narrow for it, and every line is cut to the room it has.
S32 KVStatsView::drawHero(S32 top, S32 width)
{
    const S32 fps_i = KVStats::indexOf("fps");
    const S32 frame_i = KVStats::indexOf("frame");
    const S32 worst_i = KVStats::indexOf("worst");

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* huge = DXFont::getFontSansSerifHuge();
    DXFont* sm_bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = mM.lh;

    const S32 box_w = width - 2 * kPad;
    const S32 status_w = std::max({ sm_bold->getWidth(kvtr("HITCHING")), sm_bold->getWidth(kvtr("ROUGH")), sm_bold->getWidth(kvtr("SMOOTH")) });
    const S32 left_w = std::max(huge->getWidth("888"), status_w) + 26;
    const S32 left_h = 8 + huge->getLineHeight() + 2 + lh + 6 + lh + 8;
    const S32 right_h = 8 + 9 + 5 + lh + 2 + lh + 8 + 12 + 3 + lh + 8;
    const bool show_right = box_w - left_w - 12 >= 120;
    const S32 hero_h = std::max(show_right ? right_h : 0, left_h);
    if (box_w < 90 || fps_i < 0) { return top - hero_h - kGap; }

    const LLRect box(kPad, top, width - kPad, top - hero_h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kvui::glassFill(kTileBg), true);
    dx_rect_2d(box, withAlpha(kAccent[0], 0.45f), false);

    const F32 fps = KVStats::latest((U32)fps_i);
    const int sev = severity(KVStats::series((U32)fps_i), fps);
    const LLColor4 status_color = sev == 2 ? kCrit : (sev == 1 ? kWarn : kGood);
    const std::string& status = sev == 2 ? kvtr("HITCHING") : (sev == 1 ? kvtr("ROUGH") : kvtr("SMOOTH"));

    S32 ly = box.mTop - 8;
    text(mContentText, std::isfinite(fps) ? fmtValue(fps, 0) : "--", huge, box.mLeft + 12, ly, kText);
    ly -= huge->getLineHeight() + 2;
    text(mContentText, "fps", sm, box.mLeft + 12, ly, kMute);
    ly -= lh + 6;
    text(mContentText, status, sm_bold, box.mLeft + 12, ly, status_color);

    if (!show_right) { return top - hero_h - kGap; }

    const S32 bar_l = box.mLeft + left_w;
    const S32 bar_r = box.mRight - 12;
    const S32 bar_w = bar_r - bar_l;
    S32 y = box.mTop - 8;

    // segmented budget bar: how much of a 60 fps frame the typical frame uses
    const F32 frame_ms = frame_i >= 0 ? KVStats::latest((U32)frame_i) : 0.f;
    const F32 used = std::clamp(std::isfinite(frame_ms) ? frame_ms / 16.67f : 0.f, 0.f, 1.5f);
    const S32 segs = std::clamp(bar_w / 12, 8, 28);
    const S32 seg_w = std::max(3, bar_w / segs);
    gDX.begin(DXRender::TRIANGLES);
    for (S32 i = 0; i < segs; ++i)
    {
        const F32 f = (F32)(i + 1) / (F32)segs * 1.5f;
        LLColor4 c = f < 1.0f ? kGood : (f < 1.2f ? kWarn : kCrit);
        c = withAlpha(c, f <= used ? 0.95f : 0.10f);
        const S32 x0 = bar_l + i * seg_w, x1 = x0 + seg_w - 2;
        gDX.color4fv(c.mV);
        gDX.vertex2i(x0, y); gDX.vertex2i(x1, y); gDX.vertex2i(x1, y - 9);
        gDX.vertex2i(x0, y); gDX.vertex2i(x1, y - 9); gDX.vertex2i(x0, y - 9);
    }
    gDX.end();
    y -= 9 + 5;

    text(mContentText, fitText(sm, std::isfinite(frame_ms) ? kvtrf("[TIME] ms of a 16.7 ms frame", { { "[TIME]", fmtValue(frame_ms, 1) } }) : kvtr("no frame data"), bar_w), sm, bar_l, y, kDim);
    y -= lh + 2;

    // percentiles, refreshed every few frames
    if (worst_i >= 0 && frame_i >= 0 && (mHeroFrame++ % 15) == 0)
    {
        const Window w = windowStats((U32)frame_i);
        std::vector<F32> mean_v, worst_v;
        mean_v.reserve(w.count);
        worst_v.reserve(w.count);
        for (U32 i = 0; i < w.count; ++i)
        {
            const F32 a = KVStats::value((U32)frame_i, w.first + i);
            const F32 b = KVStats::value((U32)worst_i, w.first + i);
            if (std::isfinite(a)) { mean_v.push_back(a); }
            if (std::isfinite(b)) { worst_v.push_back(b); }
        }
        std::sort(mean_v.begin(), mean_v.end());
        std::sort(worst_v.begin(), worst_v.end());
        auto pick = [](const std::vector<F32>& v, F32 p) { return v.empty() ? 0.f : v[std::min(v.size() - 1, (size_t)(v.size() * p))]; };
        mP50 = pick(mean_v, 0.5f);
        mP95 = pick(worst_v, 0.95f);
        mP99 = pick(worst_v, 0.99f);
    }
    const std::string typical = llformat("%.1f", mP50), high = llformat("%.1f", mP95), top_pct = llformat("%.1f", mP99);
    std::string pct_text = kvtrf("typical [TYPICAL] ms    worst p95 [HIGH]    worst p99 [TOP]", { { "[TYPICAL]", typical }, { "[HIGH]", high }, { "[TOP]", top_pct } });
    if (sm->getWidth(pct_text) > bar_w)
    {
        pct_text = fitText(sm, kvtrf("typ [TYPICAL]  p95 [HIGH]  p99 [TOP]", { { "[TYPICAL]", typical }, { "[HIGH]", high }, { "[TOP]", top_pct } }), bar_w);
    }
    text(mContentText, pct_text, sm, bar_l, y, kText);
    y -= lh + 8;

    // strip of the worst frame in each of the newest samples
    const S32 n = std::clamp(bar_w / 2, 20, 120);
    const S32 sw = std::max(2, bar_w / n);
    const S32 strip_h = 12;
    gDX.begin(DXRender::TRIANGLES);
    for (S32 i = 0; i < n; ++i)
    {
        const U32 total = KVStats::sampleCount();
        const S32 idx = (S32)total - n + i;
        const F32 v = (worst_i >= 0 && idx >= 0) ? KVStats::value((U32)worst_i, (U32)idx) : std::numeric_limits<F32>::quiet_NaN();
        LLColor4 c = kvpalette::veil(0.05f);
        if (std::isfinite(v)) { c = v < 22.f ? withAlpha(kAccent[0], 0.22f + std::min(1.f, v / 22.f) * 0.3f) : (v < 40.f ? withAlpha(kWarn, 0.8f) : withAlpha(kCrit, 0.9f)); }
        const S32 x0 = bar_l + i * sw, x1 = x0 + sw - 1;
        gDX.color4fv(c.mV);
        gDX.vertex2i(x0, y); gDX.vertex2i(x1, y); gDX.vertex2i(x1, y - strip_h);
        gDX.vertex2i(x0, y); gDX.vertex2i(x1, y - strip_h); gDX.vertex2i(x0, y - strip_h);
    }
    gDX.end();
    y -= strip_h + 3;

    const std::string cap = kvtrf("worst frame per sample, last [SECONDS] s", { { "[SECONDS]", llformat("%.0f", (F64)n / KVStats::kHz) } });
    text(mContentText, fitText(sm, cap, bar_w), sm, bar_l, y, kMute);
    return top - hero_h - kGap;
}

// +--------------------------------------------------------------------------+
// | SECTIONS AND TILES                                                       |
// +--------------------------------------------------------------------------+

// [S24] a section header, and its tiles in as many columns as fit; returns the top of whatever comes next
S32 KVStatsView::drawSection(KVStatSection section, S32 top, S32 width)
{
    const int si = (int)section;
    std::vector<U32> members;
    for (U32 i = 0; i < KVStats::seriesCount(); ++i)
    {
        if (KVStats::series(i).section == section) { members.push_back(i); }
    }
    if (members.empty()) { return top; }

    const LLColor4& acc = kAccent[si];
    const bool closed = (mClosedMask & (1u << si)) != 0;
    DXFont* bold = DXFont::getFontSansSerifBold();
    DXFont* sm = DXFont::getFontSansSerifSmall();

    // header: marker, name, a note, and when collapsed the first statistic's value; the chevron sits on the right
    const LLRect head(kPad, top, width - kPad, top - mM.sectionH);
    const S32 mid = head.mTop - mM.sectionH / 2;
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(head.mLeft + 2, mid + 4, head.mLeft + 10, mid - 4), acc, true);
    const S32 name_x = head.mLeft + 18;
    const std::string& name = kvtr(kSectionName[si]);
    const S32 name_w = bold->getWidth(name);
    text(mContentText, name, bold, name_x, mid, kText, DXFont::LEFT, DXFont::VCENTER);

    const S32 right_x = head.mRight - 20;
    S32 lead_w = 0;
    std::string lead;
    if (closed)
    {
        const U32 lead_i = members[0];
        const F32 v = KVStats::latest(lead_i);
        const KVStatSeries& ls = KVStats::series(lead_i);
        lead = ls.label + " " + (std::isfinite(v) ? fmtValue(v, ls.decimals) + " " + ls.unit : std::string("--"));
        lead = fitText(sm, lead, std::max(0, right_x - (name_x + name_w + 16)));
        lead_w = sm->getWidth(lead);
    }
    const S32 note_x = name_x + name_w + 12;
    const std::string& note = kvtr(kSectionNote[si]);
    const S32 note_w = sm->getWidth(note);
    if (note_x + note_w + 12 + lead_w <= right_x)
    {
        text(mContentText, note, sm, note_x, mid, kMute, DXFont::LEFT, DXFont::VCENTER);
    }
    if (!lead.empty())
    {
        text(mContentText, lead, sm, right_x, mid, kDim, DXFont::RIGHT, DXFont::VCENTER);
    }
    text(mContentText, closed ? "+" : "-", bold, head.mRight - 6, mid, kDim, DXFont::RIGHT, DXFont::VCENTER);
    Hit h;
    h.rect = head;
    h.kind = HIT_SECTION;
    h.arg = si;
    mHits.push_back(h);

    S32 y = top - mM.sectionH;
    if (closed) { return y - kGap; }

    const S32 avail = width - 2 * kPad;
    const bool compact = mCompact;
    const S32 min_w = compact ? std::max(260, mM.minTileW * 7 / 5) : mM.minTileW;
    const S32 cols = std::clamp((avail + kGap) / (min_w + kGap), 1, kMaxColumns);
    const S32 tw = (avail - kGap * (cols - 1)) / cols;
    const S32 th = compact ? mM.tileHCompact : mM.tileH;

    S32 col = 0;
    S32 row_top = y - kGap / 2;
    for (U32 idx : members)
    {
        const S32 x = kPad + col * (tw + kGap);
        drawTile(idx, LLRect(x, row_top, x + tw, row_top - th), acc, compact);
        if (++col >= cols)
        {
            col = 0;
            row_top -= th + kGap;
        }
    }
    if (col != 0) { row_top -= th + kGap; }
    return row_top - kGap;
}

// [S24] one statistic: label and source, the live value coloured by its thresholds, the graph, and min/avg/peak. Each
// piece is cut or dropped to fit the tile (source tag first, then the change-vs-average note, then min, then avg), so
// nothing runs over the border or into the graph; the graph takes whatever height is left between the rows.
void KVStatsView::drawTile(U32 series, const LLRect& tile, const LLColor4& accent, bool compact)
{
    // off screen: nothing to draw
    if (tile.mTop < 0 || tile.mBottom > getRect().getHeight()) { return; }

    const KVStatSeries& s = KVStats::series(series);
    const Window w = windowStats(series);
    const F32 v = w.last;
    const bool have = std::isfinite(v);
    const int sev = severity(s, v);

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(tile, kvui::glassFill(kTileBg), true);
    dx_rect_2d(tile, withAlpha(accent, 0.38f), false);

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* big = DXFont::getFontSansSerifBig();
    const S32 lh = mM.lh;
    const S32 blh = mM.blh;
    const S32 x0 = tile.mLeft + 6;
    const S32 x1 = tile.mRight - 6;
    const S32 inner = x1 - x0;

    if (compact)
    {
        const S32 mid = tile.mBottom + tile.getHeight() / 2;
        const S32 label_w = inner * 40 / 100;
        const S32 value_w = inner * 28 / 100;
        text(mContentText, fitText(sm, s.label, label_w - 6), sm, x0, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
        const std::string value = have ? fmtValue(v, s.decimals) + (s.unit.empty() ? "" : " " + s.unit) : std::string("--");
        text(mContentText, fitText(sm, value, value_w - 6), sm, x0 + label_w, mid, severityColor(sev), DXFont::LEFT, DXFont::VCENTER);
        const LLRect g(x0 + label_w + value_w, tile.mTop - 3, x1, tile.mBottom + 3);
        if (g.getWidth() >= 48)
        {
            drawGraph(series, g, w, accent, true);
        }
        return;
    }

    // label row: label on the left, where the number comes from on the right when both fit
    S32 y = tile.mTop - 5;
    const S32 src_w = s.source.empty() ? 0 : sm->getWidth(s.source);
    const bool show_src = src_w > 0 && sm->getWidth(s.label) + src_w + 10 <= inner;
    text(mContentText, fitText(sm, s.label, show_src ? inner - src_w - 10 : inner), sm, x0, y, kDim);
    if (show_src)
    {
        text(mContentText, s.source, sm, x1, y, kMute, DXFont::RIGHT);
    }
    y -= lh + 1;

    // value row: number, unit beside it on the same baseline, change against the average on the right if there is room
    const std::string num = have ? fmtValue(v, s.decimals) : std::string("--");
    text(mContentText, num, big, x0, y, severityColor(sev));
    const S32 num_w = big->getWidth(num);
    const S32 unit_y = y - (blh - lh);
    S32 used_w = num_w;
    if (!s.unit.empty())
    {
        const S32 unit_w = sm->getWidth(s.unit);
        if (num_w + 4 + unit_w <= inner)
        {
            text(mContentText, s.unit, sm, x0 + num_w + 4, unit_y, kMute);
            used_w = num_w + 4 + unit_w;
        }
    }
    if (have && w.any && std::fabs(w.avg) > 1e-6f)
    {
        const F32 pct = (v - w.avg) / std::fabs(w.avg) * 100.f;
        const std::string delta = kvtrf("[PERCENT] vs avg", { { "[PERCENT]", llformat("%s%.0f%%", pct >= 0.f ? "+" : "-", std::fabs(pct)) } });
        if (used_w + 10 + sm->getWidth(delta) <= inner)
        {
            text(mContentText, delta, sm, x1, unit_y, kMute, DXFont::RIGHT);
        }
    }

    // graph between the value row and the footer
    const LLRect g(x0, y - blh - 3, x1, tile.mBottom + 3 + lh + 3);
    drawGraph(series, g, w, accent, false);

    // footer: min, avg and peak; min and then avg are dropped when the tile is too narrow for all three
    if (w.any)
    {
        const std::string t_min = kvtrf("min [VALUE]", { { "[VALUE]", fmtValue(w.lo, s.decimals) } });
        const std::string t_avg = kvtrf("avg [VALUE]", { { "[VALUE]", fmtValue(w.avg, s.decimals) } });
        const std::string t_peak = kvtrf("peak [VALUE]", { { "[VALUE]", fmtValue(w.hi, s.decimals) } });
        const S32 wmin = sm->getWidth(t_min), wavg = sm->getWidth(t_avg), wpeak = sm->getWidth(t_peak);
        const S32 fy = tile.mBottom + 3 + lh;
        const bool all = wmin + 6 <= inner / 2 - wavg / 2 && inner / 2 + wavg / 2 + 6 <= inner - wpeak;
        const bool avg_peak = wavg + wpeak + 10 <= inner;
        if (all)
        {
            text(mContentText, t_min, sm, x0, fy, kMute);
            text(mContentText, t_avg, sm, x0 + inner / 2, fy, kDim, DXFont::HCENTER);
        }
        else if (avg_peak)
        {
            text(mContentText, t_avg, sm, x0, fy, kDim);
        }
        text(mContentText, fitText(sm, t_peak, inner), sm, x1, fy, withAlpha(accent, 0.95f), DXFont::RIGHT);
    }
}

// +--------------------------------------------------------------------------+
// | GRAPH - smooth curve, wash, grid, average, peak, marker                  |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] Catmull-Rom through the points, with `sub` steps between each pair
    void densify(const std::vector<LLVector2>& in, std::vector<LLVector2>& out, int sub)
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

    // [S24] a ribbon of the given half width along the curve, as one triangle strip
    void ribbon(const std::vector<LLVector2>& p, F32 half, const LLColor4& c)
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
}

// [S24] the graph for one series inside g. Samples are averaged into columns about 4 px wide, drawn as a spline with a
// soft halo, a wash beneath, a dashed average line, a peak line, a marker at the live level and the hitch ticks. The
// whole curve is placed by time against the continuous clock, so it scrolls smoothly between samples.
void KVStatsView::drawGraph(U32 series, const LLRect& g, const Window& w, const LLColor4& accent, bool mini)
{
    const KVStatSeries& s = KVStats::series(series);
    const S32 gw = g.getWidth();
    const S32 gh = g.getHeight();
    if (gw < 12 || gh < 6) { return; }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(g, kvui::glassFill(kGraphBg), true);

    // axis
    F32 lo = s.hasFixedRange ? s.fixedLo : 0.f;
    F32 hi = s.hasFixedRange ? s.fixedHi : std::max(w.hi * 1.18f, 0.001f);
    if (s.budget > 0.f) { hi = std::max(hi, s.budget * 1.04f); }
    if (hi - lo < 1e-6f) { hi = lo + 1.f; }
    const F32 pad = mini ? 2.f : 4.f;
    auto Y = [&](F32 v) { return (F32)g.mBottom + pad + (std::clamp(v, lo, hi) - lo) / (hi - lo) * (F32)(gh - 2 * pad); };

    const F64 window = (F64)mWindowSec;
    auto X = [&](F64 t) { return (F32)g.mRight - (F32)((mNow - t) / window) * (F32)gw; };

    // time-anchored grid (scrolls with the data) plus three level lines
    if (!mini)
    {
        gDX.begin(DXRender::LINES);
        gDX.color4fv(kvpalette::veil(0.045f).mV);
        const F64 step = window / 8.0;
        for (F64 t = std::floor((mNow - window) / step) * step; t <= mNow; t += step)
        {
            const F32 x = X(t);
            if (x < g.mLeft || x > g.mRight) { continue; }
            gDX.vertex2f(x, (F32)g.mBottom); gDX.vertex2f(x, (F32)g.mTop);
        }
        for (int i = 1; i < 4; ++i)
        {
            const F32 y = (F32)g.mBottom + gh * i / 4.f;
            gDX.vertex2f((F32)g.mLeft, y); gDX.vertex2f((F32)g.mRight, y);
        }
        gDX.end();
    }

    // hitch ticks
    if (!mini)
    {
        gDX.begin(DXRender::LINES);
        gDX.color4fv(kHitch.mV);
        for (const KVStats::Event& e : KVStats::hitches())
        {
            const F32 x = X(e.time);
            if (x < g.mLeft || x > g.mRight) { continue; }
            gDX.vertex2f(x, (F32)g.mBottom); gDX.vertex2f(x, (F32)g.mTop);
        }
        gDX.end();
    }

    if (!w.any || w.count < 3)
    {
        return;
    }

    // columns of about 4 px, each the average of the samples that fall in it
    static std::vector<LLVector2> pts, dense;
    pts.clear();
    const S32 columns = std::clamp(gw / 4, 6, (S32)w.count);
    for (S32 c = 0; c < columns; ++c)
    {
        const U32 a = w.first + (U32)((U64)c * w.count / columns);
        const U32 b = w.first + (U32)((U64)(c + 1) * w.count / columns);
        F64 sum = 0.0;
        U32 n = 0;
        for (U32 k = a; k < std::max(b, a + 1) && k < w.first + w.count; ++k)
        {
            const F32 v = KVStats::value(series, k);
            if (std::isfinite(v)) { sum += v; ++n; }
        }
        if (n == 0) { continue; }
        const F64 t = KVStats::time((a + std::min(std::max(b, a + 1), w.first + w.count) - 1) / 2);
        pts.push_back(LLVector2(std::max((F32)g.mLeft, X(t)), Y((F32)(sum / n))));
    }
    if (pts.size() < 3) { return; }
    densify(pts, dense, 2);

    // wash under the curve
    gDX.begin(DXRender::TRIANGLE_STRIP);
    for (const LLVector2& p : dense)
    {
        gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], mini ? 0.26f : 0.30f);
        gDX.vertex2f(p.mV[0], p.mV[1]);
        gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], 0.f);
        gDX.vertex2f(p.mV[0], (F32)g.mBottom);
    }
    gDX.end();

    // average (dashed) and peak lines, and the ceiling for memory graphs
    if (!mini)
    {
        gDX.begin(DXRender::LINES);
        const F32 ay = Y(w.avg);
        gDX.color4f(1.f, 1.f, 1.f, 0.30f);
        for (F32 x = (F32)g.mLeft; x < (F32)g.mRight - 4.f; x += 8.f)
        {
            gDX.vertex2f(x, ay); gDX.vertex2f(x + 4.f, ay);
        }
        const F32 py = Y(w.hi);
        gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], 0.40f);
        gDX.vertex2f((F32)g.mLeft, py); gDX.vertex2f((F32)g.mRight, py);
        if (s.budget > 0.f)
        {
            const F32 by = Y(s.budget);
            gDX.color4f(kWarn.mV[0], kWarn.mV[1], kWarn.mV[2], 0.55f);
            for (F32 x = (F32)g.mLeft; x < (F32)g.mRight - 3.f; x += 6.f)
            {
                gDX.vertex2f(x, by); gDX.vertex2f(x + 3.f, by);
            }
        }
        gDX.end();
    }

    // the curve: a soft halo then the bright core
    ribbon(dense, mini ? 1.8f : 2.6f, withAlpha(accent, 0.16f));
    ribbon(dense, mini ? 0.7f : 0.85f, accent);

    // marker on the right edge at the live level, like the performance view's pointer
    if (!mini)
    {
        const F32 y = Y(std::isfinite(w.last) ? w.last : w.avg);
        const F32 x = (F32)g.mRight;
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4f(1.f, 1.f, 1.f, 0.9f);
        gDX.vertex2f(x, y); gDX.vertex2f(x - 7.f, y + 4.f); gDX.vertex2f(x - 7.f, y - 4.f);
        gDX.end();
    }

    // linked crosshair: the same moment in every graph under the pointer's time
    if (mMouseInside && !mini)
    {
        for (const GraphRect& hr : mGraphs)
        {
            if (hr.rect.pointInRect(mMouseX, mMouseY))
            {
                const F64 frac = (F64)(mMouseX - hr.rect.mLeft) / (F64)std::max(1, hr.rect.getWidth());
                const F32 x = (F32)g.mLeft + (F32)(frac * gw);
                gDX.begin(DXRender::LINES);
                gDX.color4f(1.f, 1.f, 1.f, 0.55f);
                gDX.vertex2f(x, (F32)g.mBottom); gDX.vertex2f(x, (F32)g.mTop);
                gDX.end();
                break;
            }
        }
    }

    GraphRect gr;
    gr.rect = g;
    gr.series = series;
    mGraphs.push_back(gr);
}

// [S24] the value read-out next to the pointer while it is over a graph
void KVStatsView::drawTooltip(S32 width)
{
    if (!mMouseInside) { return; }
    for (const GraphRect& hr : mGraphs)
    {
        if (!hr.rect.pointInRect(mMouseX, mMouseY)) { continue; }
        const KVStatSeries& s = KVStats::series(hr.series);
        const F64 frac = (F64)(mMouseX - hr.rect.mLeft) / (F64)std::max(1, hr.rect.getWidth());
        const F64 when = mNow - (1.0 - frac) * (F64)mWindowSec;
        const F32 v = windowValueAt(hr.series, when);
        const F64 ago = mNow - when;
        const std::string age = ago < 0.5 ? kvtr("now") : kvtrf("[SECONDS] s ago", { { "[SECONDS]", std::to_string((int)std::lround(ago)) } });
        const std::string buf = llformat("%s %s   %s", std::isfinite(v) ? fmtValue(v, s.decimals).c_str() : "--", s.unit.c_str(), age.c_str());
        DXFont* f = DXFont::getFontSansSerifSmall();
        const S32 w = f->getWidth(buf) + 14;
        const S32 x = std::min(width - w - 4, mMouseX + 14);
        const S32 y = mMouseY + 22;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        const LLRect box(x, y + 16, x + w, y);
        dx_rect_2d(box, kvtheme::themed(LLColor4(0.01f, 0.015f, 0.025f, 0.94f)), true);
        dx_rect_2d(box, kvpalette::veil(0.22f), false);
        text(mBarText, buf, f, x + 7, y + 8, kText, DXFont::LEFT, DXFont::VCENTER);
        return;
    }
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// [S24] clicks on the toolbar buttons and section headers
bool KVStatsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        switch (h.kind)
        {
        case HIT_WINDOW:
            gSavedSettings.setS32("KVStatsWindowSec", h.arg);
            break;
        case HIT_PAUSE:
            mPaused = !mPaused;
            mPausedAt = LLTimer::getElapsedSeconds();
            break;
        case HIT_COMPACT:
            gSavedSettings.setBOOL("KVStatsCompact", !mCompact);
            break;
        case HIT_BLACKBOX:
            // the recorder behind the CPU and GPU time tiles; same setting as the KVblackbox floater's Record box
            gSavedSettings.setBOOL("KVBlackboxEnabled", !gSavedSettings.getBOOL("KVBlackboxEnabled"));
            break;
        case HIT_SECTION:
            gSavedSettings.setU32("KVStatsClosedMask", mClosedMask ^ (1u << h.arg));
            break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

// [S24] the pointer position drives the crosshair and the read-out
bool KVStatsView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    return true;
}

void KVStatsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// [S24] vertical scroll
bool KVStatsView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::max(0, mScroll + clicks * 48);
    return true;
}

// +--------------------------------------------------------------------------+
// | FLOATER                                                                  |
// +--------------------------------------------------------------------------+

// [S24]
LLFloaterKVStats::LLFloaterKVStats(const LLSD& key)
    : LLFloater(key)
{
}

// [S24] sampling starts with the floater and stops, and frees its history, when it closes
void LLFloaterKVStats::onOpen(const LLSD& key)
{
    KVStats::activate();
}

void LLFloaterKVStats::onClose(bool app_quitting)
{
    KVStats::deactivate();
}

/**
 * @file llfloaterkvramcachestats.cpp
 * @brief KVRAM Cache statistics display floater
 *
 * $LicenseInfo:firstyear=2024&license=viewerlgpl$
 * Kirstens S24 Viewer Source Code
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"
#include "kvlang.h"

#include "llfloaterkvramcachestats.h"

#include "DXRender2DUtils.h"
#include "kvramcache.h"
#include "kvuidraw.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "llrender.h"
#include "lltimer.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | RAM cache statistics                                                     |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     FLOATER | VIEW                                             |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | FLOATER                                                                  |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr S32 kLayoutWidth = 392;
    constexpr S32 kLayoutHeight = 410;
}

LLFloaterKVRAMCacheStats::LLFloaterKVRAMCacheStats(const LLSD& key)
    : LLFloater(key)
{
}

LLFloaterKVRAMCacheStats::~LLFloaterKVRAMCacheStats()
{
}

bool LLFloaterKVRAMCacheStats::postBuild()
{
    return LLFloater::postBuild();
}

void LLFloaterKVRAMCacheStats::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    // The old window was a fixed size and its saved rect still says so; once, open at the new default size.
    if (!gSavedSettings.getBOOL("KVRAMStatsLayoutV2"))
    {
        gSavedSettings.setBOOL("KVRAMStatsLayoutV2", true);
        const LLRect r = getRect();
        setShape(LLRect(r.mLeft, r.mTop, r.mLeft + kLayoutWidth, r.mTop - kLayoutHeight), true);
    }
}

void LLFloaterKVRAMCacheStats::resizeBy(S32 dh)
{
    const LLRect r = getRect();
    const S32 height = std::max(r.getHeight() + dh, 160);
    setShape(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - height), true);
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn window                                           |
// |                                                                          |
// | Same look as the other KV windows. A dial for the eviction pressure, two |
// | segmented meters for the RAM fill and the hit rate, four tiles, and a    |
// | two-minute trend of RAM, hit rate or inflow. Compact keeps the two       |
// | meters and three readouts; the window follows by exactly the height     |
// | that compact leaves out. The history is only sampled while the window    |
// | is drawn and starts again if it was hidden for a while.                  |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kGlass(0.043f, 0.071f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.58f, 0.64f, 0.72f, 1.f);
    const LLColor4 kMute(0.38f, 0.43f, 0.50f, 1.f);
    const LLColor4 kGood(0.31f, 0.89f, 0.64f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kCrit(1.f, 0.365f, 0.424f, 1.f);
    const LLColor4 kYellow(1.f, 0.784f, 0.341f, 1.f);

    constexpr S32 kPad = 10;
    constexpr S32 kGap = 8;
    constexpr S32 kHistory = 120;         // seconds kept for the trend
    constexpr F64 kHistoryGapReset = 3.0; // seconds of not being drawn after which the history starts again

    enum Series { SERIES_RAM, SERIES_HIT, SERIES_INFLOW, SERIES_COUNT };
    const char* const kSeriesNames[SERIES_COUNT] = { KVTR_NOOP("RAM"), KVTR_NOOP("Hits"), KVTR_NOOP("Inflow") };

    // everything the window shows, read from the cache a few times a second
    struct Snapshot
    {
        bool enabled = false;
        F32 ramFill = 0.f;          // 0 to 1, the cache's own RAM pressure
        U32 usedMB = 0;
        U32 budgetMB = 0;
        F32 pressure = 0.f;         // eviction pressure multiplier, 0 to 2
        F32 hitRate = 0.f;          // 0 to 1
        U64 hits = 0;
        U64 queries = 0;
        U32 entries = 0;
        F32 inflow = 0.f;           // MB/s
        U64 evicted = 0;
        U64 dropped = 0;
        U64 rejected = 0;
        U64 pendingWrites = 0;
        S32 scheme = 1;
        U32 deck = 0;
    };

    // how the compact switch changes the window, worked out from the fonts and the width so the window can follow it
    struct Layout
    {
        S32 meter_h = 0;
        S32 meters_h = 0;
        S32 vitals_h = 0;
        S32 mini_h = 0;
        S32 tiles_h = 0;
        S32 trend_h = 0;
        S32 foot_h = 0;
        S32 tile_cols = 4;
        S32 content_h = 0;
    };

    std::string fmtInt(U64 n)
    {
        std::string s = std::to_string(n);
        for (S32 i = (S32)s.size() - 3; i > 0; i -= 3) { s.insert((size_t)i, ","); }
        return s;
    }

    LLColor4 pressureColor(F32 p) { return p < 1.f ? kGood : (p < 1.5f ? kWarn : kCrit); }
    LLColor4 fillColor(F32 f, const LLColor4& low) { return f < 0.5f ? low : (f < 0.85f ? kWarn : kCrit); }
    LLColor4 hitColor(F32 f) { return f < 0.5f ? kCrit : (f < 0.75f ? kYellow : kGood); }

    enum HitKind { HIT_THEME, HIT_COMPACT, HIT_SERIES };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        S32 arg = 0;
    };
}

class KVRamStatsView : public LLView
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
    KVRamStatsView(const Params& p) : LLView(p) {}

private:
    void refresh();
    Layout computeLayout(S32 width, bool compact) const;
    S32 footLines(S32 inner) const;
    std::vector<std::string> footTags() const;
    S32 drawVitals(S32 y, S32 width, bool compact, const Layout& L);
    void drawDial(const LLRect& box);
    void drawMeter(const char* label, const std::string& value, const std::string& note, F32 fill, bool good_high, const LLRect& r, bool thresholds);
    S32 drawMini(S32 y, S32 width, const Layout& L);
    S32 drawTiles(S32 y, S32 width, const Layout& L);
    S32 drawTrend(S32 y, S32 width, const Layout& L);
    S32 drawFoot(S32 y, S32 width, const Layout& L);
    void drawChip(const LLRect& r, const std::string& label, bool on, bool hover);
    const Hit* hitAt(S32 x, S32 y) const;
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }

    std::vector<Hit> mHits;
    TextList mText;
    Snapshot mS;
    F64 mNextRefresh = 0.0;
    F64 mNextSample = 0.0;
    F64 mLastDraw = 0.0;
    std::vector<F32> mSeries[SERIES_COUNT];
    LLRect mGraph;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBigH = 17;
    S32 mToolbarH = 25;
    S32 mViewH = 0;
    S32 mScroll = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
};

static LLDefaultChildRegistry::Register<KVRamStatsView> r("kv_ram_stats_view");

const Hit* KVRamStatsView::hitAt(S32 x, S32 y) const
{
    if (y > mViewH - mToolbarH)
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if ((it->kind == HIT_THEME || it->kind == HIT_COMPACT) && it->rect.pointInRect(x, y)) { return &*it; }
        }
        return nullptr;
    }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y)) { return &*it; }
    }
    return nullptr;
}

void KVRamStatsView::drawChip(const LLRect& r, const std::string& label, bool on, bool hover)
{
    dx_rect_2d(r, on ? withAlpha(mA, 0.22f) : (hover ? LLColor4(1.f, 1.f, 1.f, 0.10f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(r, on ? withAlpha(mA, 0.7f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// [S24] reads the cache a few times a second and, once a second, adds a point to each trend
void KVRamStatsView::refresh()
{
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    if (now - mLastDraw > kHistoryGapReset)
    {
        for (std::vector<F32>& s : mSeries) { s.clear(); }
        mNextRefresh = 0.0;
        mNextSample = 0.0;
    }
    mLastDraw = now;

    static LLCachedControl<F32> interval(gSavedSettings, "KVRAMCacheStatsUpdateInterval", 1.f);
    if (now >= mNextRefresh)
    {
        mNextRefresh = now + std::clamp((F64)interval, 0.1, 2.0);
        Snapshot s;
        s.enabled = KVRAMCache::instanceExists() && gSavedSettings.getBOOL("KVRAMCacheEnabled");
        if (s.enabled)
        {
            KVRAMCache* cache = KVRAMCache::getInstance();
            const auto stats = cache->getStats();
            const auto ext = cache->getExtendedStats();
            s.ramFill = std::clamp(cache->getRAMPressure(), 0.f, 1.f);
            s.usedMB = (U32)(stats.ram_used_bytes / 1048576);
            s.budgetMB = gSavedSettings.getU32("KVRAMCacheRAMBudgetMB");
            s.pressure = std::clamp(cache->getEvictionPressureMultiplier(), 0.f, 2.f);
            s.hitRate = std::clamp(ext.ram_hit_rate, 0.f, 1.f);
            s.hits = ext.total_ram_hits;
            s.queries = ext.total_ram_hits + ext.total_ram_misses;
            s.entries = stats.ram_entry_count;
            s.inflow = cache->getInflowMBPerSec();
            s.evicted = stats.ram_evictions;
            s.dropped = ext.evictions_dropped_unwritten;
            s.rejected = ext.textures_rejected_incomplete + ext.textures_rejected_corrupt;
            s.pendingWrites = ext.disk_writes_buffered;
            s.scheme = cache->getEvictionScheme();
            s.deck = cache->getMinDeckSize();
        }
        mS = s;
    }

    if (mS.enabled && now >= mNextSample)
    {
        mNextSample = now + 1.0;
        const F32 values[SERIES_COUNT] = { mS.ramFill * 100.f, mS.hitRate * 100.f, mS.inflow };
        for (S32 i = 0; i < SERIES_COUNT; ++i)
        {
            mSeries[i].push_back(values[i]);
            if ((S32)mSeries[i].size() > kHistory) { mSeries[i].erase(mSeries[i].begin()); }
        }
    }
}

std::vector<std::string> KVRamStatsView::footTags() const
{
    std::vector<std::string> tags;
    tags.push_back(mS.scheme == 1 ? kvtr("controller") : kvtr("count slices"));
    tags.push_back(kvtrf("deck [COUNT]", { { "[COUNT]", llformat("%u", mS.deck) } }));
    if (mS.rejected > 0) { tags.push_back(kvtrf("rejected [COUNT] (incomplete / corrupt)", { { "[COUNT]", llformat("%llu", mS.rejected) } })); }
    tags.push_back(kvtrf("disk writes pending [COUNT]", { { "[COUNT]", llformat("%llu", mS.pendingWrites) } }));
    return tags;
}

// the tags flow onto as many lines as the width needs
S32 KVRamStatsView::footLines(S32 inner) const
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 lines = 1;
    S32 x = 0;
    for (const std::string& t : footTags())
    {
        const S32 w = sm->getWidth(t) + 16;
        if (x > 0 && x + w > inner) { ++lines; x = 0; }
        x += w + 6;
    }
    return lines;
}

// [S24] the heights of the blocks for either mode, from the fonts and the width. The drawing uses these, and so does
// the compact switch to know how much taller or shorter the window should become.
Layout KVRamStatsView::computeLayout(S32 width, bool compact) const
{
    Layout L;
    const S32 inner = width - 2 * kPad;
    L.meter_h = mBigH + 4 + 12;
    L.meters_h = 2 * L.meter_h + 11;
    L.vitals_h = compact ? 16 + L.meters_h : 20 + std::max(106, L.meters_h);
    L.mini_h = 6 + mLh + 2 + mBigH + 6;
    L.tile_cols = inner >= 330 ? 4 : 2;
    const S32 tile_h = 6 + mLh + 2 + mBigH + 6;
    const S32 rows = (4 + L.tile_cols - 1) / L.tile_cols;
    L.tiles_h = rows * tile_h + (rows - 1) * 6;
    L.trend_h = (mLh + 12) + std::max(74, mLh * 6);
    const S32 lines = footLines(inner);
    L.foot_h = lines * (mLh + 8) + (lines - 1) * 6;

    S32 h = kPad + L.vitals_h + kGap;
    if (compact)
    {
        h += L.mini_h + kGap;
    }
    else
    {
        h += L.tiles_h + kGap + L.trend_h + kGap + L.foot_h + kGap;
    }
    L.content_h = h + kPad;
    return L;
}

// +--------------------------------------------------------------------------+
// | DIAL, METERS                                                             |
// +--------------------------------------------------------------------------+

namespace
{
    // the dial sweeps 240 degrees over the top, from lower left to lower right
    F32 dialAngle(F32 f) { return (210.f - 240.f * f) * 0.0174532925f; }

    std::vector<LLVector2> dialArc(F32 cx, F32 cy, F32 radius, F32 f0, F32 f1)
    {
        std::vector<LLVector2> pts;
        const S32 steps = std::max(2, (S32)std::ceil((f1 - f0) * 80.f));
        for (S32 i = 0; i <= steps; ++i)
        {
            const F32 a = dialAngle(f0 + (f1 - f0) * (F32)i / (F32)steps);
            pts.push_back(LLVector2(cx + std::cos(a) * radius, cy + std::sin(a) * radius));
        }
        return pts;
    }
}

// [S24] the eviction pressure dial: 0 to 2x, green below 1x, amber to 1.5x, red above, with a needle and the value
void KVRamStatsView::drawDial(const LLRect& box)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const F32 cx = (F32)(box.mLeft + box.mRight) * 0.5f;
    const F32 cy = (F32)box.mBottom + 50.f;
    const F32 R = 46.f;
    const F32 f = std::clamp(mS.pressure / 2.f, 0.f, 1.f);
    const LLColor4 col = pressureColor(mS.pressure);

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    ribbon(dialArc(cx, cy, R, 0.f, 1.f), 4.5f, LLColor4(1.f, 1.f, 1.f, 0.08f));
    ribbon(dialArc(cx, cy, R, 0.f, 0.5f), 4.5f, withAlpha(kGood, 0.35f));
    ribbon(dialArc(cx, cy, R, 0.5f, 0.75f), 4.5f, withAlpha(kWarn, 0.35f));
    ribbon(dialArc(cx, cy, R, 0.75f, 1.f), 4.5f, withAlpha(kCrit, 0.35f));
    if (f > 0.f)
    {
        ribbon(dialArc(cx, cy, R, 0.f, f), 6.5f, withAlpha(col, 0.22f));
        ribbon(dialArc(cx, cy, R, 0.f, f), 4.5f, col);
    }

    // ticks at every quarter
    for (S32 k = 0; k <= 4; ++k)
    {
        const F32 a = dialAngle((F32)k / 4.f);
        dx_line_2d((S32)(cx + std::cos(a) * (R - 8.f)), (S32)(cy + std::sin(a) * (R - 8.f)),
            (S32)(cx + std::cos(a) * (R - 14.f)), (S32)(cy + std::sin(a) * (R - 14.f)), LLColor4(1.f, 1.f, 1.f, 0.35f));
    }

    // needle and hub
    const F32 na = dialAngle(f);
    std::vector<LLVector2> needle;
    needle.push_back(LLVector2(cx, cy));
    needle.push_back(LLVector2(cx + std::cos(na) * (R - 4.f), cy + std::sin(na) * (R - 4.f)));
    ribbon(needle, 1.3f, LLColor4(1.f, 1.f, 1.f, 1.f));
    fillCircle(cx, cy, 4.f, LLColor4(1.f, 1.f, 1.f, 1.f));

    // scale labels outside the arc
    const char* const labels[] = { "0", "1x", "2x" };
    for (S32 i = 0; i < 3; ++i)
    {
        const F32 a = dialAngle((F32)i / 2.f);
        addText(mText, labels[i], sm, (S32)(cx + std::cos(a) * (R + 10.f)), (S32)(cy + std::sin(a) * (R + 10.f)), kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    addText(mText, llformat("%.1fx", mS.pressure), big, (S32)cx, (S32)cy - 8, col, LLFontDX::HCENTER);
    addText(mText, kvtr("EVICTION PRESSURE"), sm, (S32)cx, box.mBottom + mLh + 2, kMute, LLFontDX::HCENTER);
}

// [S24] a label with its value, then a segmented bar. thresholds marks the 50% and 85% lines on the RAM meter.
void KVRamStatsView::drawMeter(const char* label, const std::string& value, const std::string& note, F32 fill, bool good_high, const LLRect& r, bool thresholds)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 w = r.getWidth();
    addText(mText, label, sm, r.mLeft, r.mTop - (mBigH - mLh), kDim);
    const S32 vx = r.mLeft + sm->getWidth(label) + 8;
    addText(mText, value, big, vx, r.mTop, kText);
    addText(mText, fitText(sm, note, r.mRight - (vx + big->getWidth(value) + 8)), sm, r.mRight, r.mTop - (mBigH - mLh), kMute, LLFontDX::RIGHT);

    const S32 segs = std::clamp(w / 11, 12, 32);
    const S32 seg_w = std::max(3, (w - (segs - 1) * 2) / segs);
    const S32 top = r.mTop - mBigH - 4;
    for (S32 i = 0; i < segs; ++i)
    {
        const F32 f = (F32)(i + 1) / (F32)segs;
        const bool on = f <= fill + 0.0001f;
        const LLColor4 c = good_high ? hitColor(f) : fillColor(f, mA);
        const S32 x0 = r.mLeft + i * (seg_w + 2);
        if (on) { dx_rect_2d(LLRect(x0 - 1, top + 1, x0 + seg_w + 1, top - 13), withAlpha(c, 0.18f), true); }
        dx_rect_2d(LLRect(x0, top, x0 + seg_w, top - 12), on ? c : LLColor4(1.f, 1.f, 1.f, 0.08f), true);
    }
    if (thresholds)
    {
        const S32 total = segs * (seg_w + 2) - 2;
        for (F32 t : { 0.5f, 0.85f })
        {
            const S32 tx = r.mLeft + (S32)(t * (F32)total);
            dx_rect_2d(LLRect(tx, top + 3, tx + 1, top - 15), LLColor4(1.f, 1.f, 1.f, 0.55f), true);
        }
    }
}

S32 KVRamStatsView::drawVitals(S32 y, S32 width, bool compact, const Layout& L)
{
    const LLRect box(kPad, y, width - kPad, y - L.vitals_h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kvui::glassFill(kGlass), true);
    dx_rect_2d(box, withAlpha(mA, 0.28f), false);

    S32 mx0 = box.mLeft + 12;
    const S32 mx1 = box.mRight - 12;
    S32 my = box.mTop - (compact ? 8 : 10 + std::max(0, (std::max(106, L.meters_h) - L.meters_h) / 2));
    if (!compact)
    {
        const LLRect dial(box.mLeft + 6, box.mTop - 10, box.mLeft + 6 + 128, box.mTop - 10 - 106);
        drawDial(dial);
        mx0 = dial.mRight + 8;
    }

    const std::string ram_value = llformat("%u MB", mS.usedMB);
    const std::string ram_note = llformat("/ %u MB   %d%%", mS.budgetMB, (S32)std::lround(mS.ramFill * 100.f));
    drawMeter(kvtr("RAM").c_str(), ram_value, ram_note, mS.ramFill, false, LLRect(mx0, my, mx1, my - L.meter_h), true);
    my -= L.meter_h + 11;
    const std::string hit_value = llformat("%.1f%%", mS.hitRate * 100.f);
    const std::string hit_note = fmtInt(mS.hits) + " / " + fmtInt(mS.queries);
    drawMeter(kvtr("Hit rate").c_str(), hit_value, hit_note, mS.hitRate, true, LLRect(mx0, my, mx1, my - L.meter_h), false);
    return y - L.vitals_h - kGap;
}

// +--------------------------------------------------------------------------+
// | MINI READOUTS, TILES, TREND, FOOT                                        |
// +--------------------------------------------------------------------------+

// compact mode: the pressure, the textures in RAM and the inflow, side by side
S32 KVRamStatsView::drawMini(S32 y, S32 width, const Layout& L)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 avail = width - 2 * kPad;
    const S32 w = (avail - 2 * kGap) / 3;
    const std::string labels[3] = { kvtr("PRESSURE"), kvtr("TEXTURES"), kvtr("INFLOW") };
    const std::string values[3] = { llformat("%.1fx", mS.pressure), fmtInt(mS.entries), llformat("%.1f MB/s", mS.inflow) };
    const LLColor4 colors[3] = { pressureColor(mS.pressure), kText, kText };
    for (S32 i = 0; i < 3; ++i)
    {
        const S32 x = kPad + i * (w + kGap);
        const LLRect box(x, y, x + w, y - L.mini_h);
        dx_rect_2d(box, kvui::glassFill(kGlass), true);
        dx_rect_2d(box, withAlpha(mA, 0.22f), false);
        addText(mText, fitText(sm, labels[i], w - 14), sm, x + 8, y - 6, kMute);
        addText(mText, fitText(big, values[i], w - 14), big, x + 8, y - 6 - mLh - 2, colors[i]);
    }
    return y - L.mini_h - kGap;
}

S32 KVRamStatsView::drawTiles(S32 y, S32 width, const Layout& L)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 avail = width - 2 * kPad;
    const S32 cols = L.tile_cols;
    const S32 tw = (avail - (cols - 1) * 6) / cols;
    const S32 th = 6 + mLh + 2 + mBigH + 6;
    const std::string labels[4] = { kvtr("TEXTURES"), kvtr("INFLOW"), kvtr("EVICTED"), kvtr("DROPPED") };
    const std::string values[4] = { fmtInt(mS.entries), llformat("%.1f MB/s", mS.inflow), fmtInt(mS.evicted), fmtInt(mS.dropped) };
    for (S32 i = 0; i < 4; ++i)
    {
        const S32 x = kPad + (i % cols) * (tw + 6);
        const S32 top = y - (i / cols) * (th + 6);
        const LLRect box(x, top, x + tw, top - th);
        const bool warn = i == 3 && mS.dropped > 0;
        dx_rect_2d(box, kvui::glassFill(kGlass), true);
        dx_rect_2d(box, warn ? withAlpha(kWarn, 0.55f) : withAlpha(mA, 0.22f), false);
        addText(mText, fitText(sm, labels[i], tw - 14), sm, x + 8, top - 6, kMute);
        addText(mText, fitText(big, values[i], tw - 14), big, x + 8, top - 6 - mLh - 2, warn ? kWarn : kText);
    }
    return y - L.tiles_h - kGap;
}

// [S24] the last two minutes of the chosen series as the same smooth curve the statistics window uses
S32 KVRamStatsView::drawTrend(S32 y, S32 width, const Layout& L)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    static LLCachedControl<S32> series_pref(gSavedSettings, "KVRAMStatsTrend", 0);
    const S32 sel = std::clamp((S32)series_pref, 0, (S32)SERIES_COUNT - 1);
    const S32 x0 = kPad;
    const S32 x1 = width - kPad;

    // the caption and the three series chips
    addText(mText, kvtr("LAST 2 MINUTES"), sm, x0, y - 3, kMute);
    S32 cx = x1;
    for (S32 i = SERIES_COUNT - 1; i >= 0; --i)
    {
        const std::string& name = kvtr(kSeriesNames[i]);
        const S32 w = sm->getWidth(name) + 18;
        const LLRect r(cx - w, y, cx, y - (mLh + 8));
        drawChip(r, name, i == sel, over(r));
        Hit hit;
        hit.rect = r;
        hit.kind = HIT_SERIES;
        hit.arg = i;
        mHits.push_back(hit);
        cx -= w + 5;
    }
    y -= mLh + 12;

    const S32 graph_h = L.trend_h - (mLh + 12);
    mGraph = LLRect(x0, y, x1, y - graph_h);
    const LLRect& g = mGraph;
    dx_rect_2d(g, kvui::glassFill(kGlass), true);
    dx_rect_2d(g, withAlpha(mA, 0.22f), false);

    const std::vector<F32>& data = mSeries[sel];
    const S32 n = (S32)data.size();
    if (n >= 3)
    {
        const F32 hi = sel == SERIES_INFLOW ? std::max(4.f, *std::max_element(data.begin(), data.end()) * 1.2f) : 100.f;
        const F32 pad = 8.f;
        const F32 step = (F32)g.getWidth() / (F32)kHistory;
        auto Y = [&](F32 v) { return (F32)g.mBottom + pad + std::clamp(v, 0.f, hi) / hi * (F32)(g.getHeight() - 2 * (S32)pad); };

        gDX.begin(LLRender::LINES);
        gDX.color4f(1.f, 1.f, 1.f, 0.06f);
        for (S32 i = 1; i < 4; ++i)
        {
            const F32 gy = (F32)g.mBottom + g.getHeight() * i / 4.f;
            gDX.vertex2f((F32)g.mLeft, gy); gDX.vertex2f((F32)g.mRight, gy);
        }
        gDX.end();

        std::vector<LLVector2> pts, dense;
        F64 sum = 0.0;
        F32 peak = 0.f;
        for (S32 i = 0; i < n; ++i)
        {
            pts.push_back(LLVector2((F32)g.mRight - (F32)(n - 1 - i) * step, Y(data[i])));
            sum += data[i];
            peak = std::max(peak, data[i]);
        }
        const F32 avg = (F32)(sum / n);
        densify(pts, dense, 2);

        gDX.begin(LLRender::TRIANGLE_STRIP);
        for (const LLVector2& p : dense)
        {
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.34f);
            gDX.vertex2f(p.mV[0], p.mV[1]);
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f);
            gDX.vertex2f(p.mV[0], (F32)g.mBottom);
        }
        gDX.end();

        gDX.begin(LLRender::LINES);
        gDX.color4f(1.f, 1.f, 1.f, 0.30f);
        for (F32 x = (F32)g.mLeft; x < (F32)g.mRight - 4.f; x += 8.f) { gDX.vertex2f(x, Y(avg)); gDX.vertex2f(x + 4.f, Y(avg)); }
        gDX.color4f(mA.mV[0], mA.mV[1], mA.mV[2], 0.40f);
        gDX.vertex2f((F32)g.mLeft, Y(peak)); gDX.vertex2f((F32)g.mRight, Y(peak));
        gDX.end();

        ribbon(dense, 2.8f, withAlpha(mB, 0.22f));
        ribbon(dense, 0.9f, mA);
        const LLVector2& e = pts.back();
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4f(1.f, 1.f, 1.f, 0.9f);
        gDX.vertex2f((F32)g.mRight, e.mV[1]); gDX.vertex2f((F32)g.mRight - 7.f, e.mV[1] + 4.f); gDX.vertex2f((F32)g.mRight - 7.f, e.mV[1] - 4.f);
        gDX.end();

        // the value at the pointer, with a hairline
        if (mMouseInside && g.pointInRect(mMouseX, mMouseY))
        {
            const S32 idx = std::clamp(n - 1 - (S32)std::lround(((F32)g.mRight - (F32)mMouseX) / step), 0, n - 1);
            dx_rect_2d(LLRect((S32)pts[idx].mV[0], g.mTop, (S32)pts[idx].mV[0] + 1, g.mBottom), LLColor4(1.f, 1.f, 1.f, 0.55f), true);
            const std::string tip = (sel == SERIES_INFLOW ? llformat("%.1f MB/s", data[idx]) : llformat("%.0f%%", data[idx])) + "   " + kvtrf("[SECONDS]s ago", { { "[SECONDS]", llformat("%d", n - 1 - idx) } });
            const S32 tw = sm->getWidth(tip) + 12;
            const S32 tx = std::clamp((S32)pts[idx].mV[0] - tw / 2, g.mLeft + 2, g.mRight - tw - 2);
            const LLRect tr(tx, g.mTop - 4, tx + tw, g.mTop - 4 - (mLh + 4));
            dx_rect_2d(tr, kvtheme::themed(LLColor4(0.02f, 0.035f, 0.06f, 0.95f)), true);
            dx_rect_2d(tr, LLColor4(1.f, 1.f, 1.f, 0.22f), false);
            addText(mText, tip, sm, (tr.mLeft + tr.mRight) / 2, (tr.mTop + tr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
    }
    else
    {
        addText(mText, kvtr("collecting"), sm, (g.mLeft + g.mRight) / 2, (g.mTop + g.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    return y - graph_h - kGap;
}

S32 KVRamStatsView::drawFoot(S32 y, S32 width, const Layout& L)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 inner = width - 2 * kPad;
    S32 x = kPad;
    S32 ty = y;
    for (const std::string& t : footTags())
    {
        const S32 w = sm->getWidth(t) + 16;
        if (x > kPad && x - kPad + w > inner) { x = kPad; ty -= mLh + 8 + 6; }
        const LLRect r(x, ty, x + w, ty - (mLh + 8));
        dx_rect_2d(r, withAlpha(mA, 0.06f), true);
        dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.12f), false);
        addText(mText, t, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        x += w + 6;
    }
    return y - L.foot_h - kGap;
}

// +--------------------------------------------------------------------------+
// | FRAME AND INPUT                                                          |
// +--------------------------------------------------------------------------+

void KVRamStatsView::draw()
{
    LLFloaterKVRAMCacheStats* floater = getParentByType<LLFloaterKVRAMCacheStats>();
    if (!floater)
    {
        LLView::draw();
        return;
    }

    static LLCachedControl<S32> theme_pref(gSavedSettings, "KVRAMStatsTheme", 0);
    static LLCachedControl<bool> compact_pref(gSavedSettings, "KVRAMStatsCompact", false);
    const bool compact = compact_pref;
    themeColors(std::clamp((S32)theme_pref, 0, kThemeCount - 1), mA, mB);
    refresh();

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBigH = LLFontDX::getFontSansSerifBig()->getLineHeight();
    mToolbarH = mLh + 12;

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mViewH = H;
    mHits.clear();
    mGraph = LLRect();

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    const Layout L = computeLayout(W, compact);
    S32 y = H - mToolbarH - kPad + mScroll;
    const S32 content_top = y;
    if (!mS.enabled)
    {
        const LLRect box(kPad, y, W - kPad, y - 70);
        dx_rect_2d(box, kvui::glassFill(kGlass), true);
        dx_rect_2d(box, withAlpha(mA, 0.28f), false);
        addText(mText, kvtr("The RAM cache is switched off"), LLFontDX::getFontSansSerifBig(), (box.mLeft + box.mRight) / 2, y - 22, kDim, LLFontDX::HCENTER);
        addText(mText, kvtrf("Turn it on with the [SETTING] setting", { { "[SETTING]", "KVRAMCacheEnabled" } }), sm, (box.mLeft + box.mRight) / 2, y - 22 - mBigH - 4, kMute, LLFontDX::HCENTER);
        y -= 70 + kGap;
    }
    else
    {
        y = drawVitals(y, W, compact, L);
        if (compact)
        {
            y = drawMini(y, W, L);
        }
        else
        {
            y = drawTiles(y, W, L);
            y = drawTrend(y, W, L);
            y = drawFoot(y, W, L);
        }
    }
    const S32 content_h = content_top - y + kPad;
    mScroll = std::clamp(mScroll, 0, std::max(0, content_h - (H - mToolbarH)));
    {
        LLLocalClipRect content_clip(LLRect(0, H - mToolbarH, W, 0));
        flushText(mText);
    }

    // toolbar on top
    {
        const LLRect bar(0, H, W, H - mToolbarH);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(bar, kvui::glassFill(kBar), true);
        dx_line_2d(0, H - mToolbarH, W, H - mToolbarH, withAlpha(mA, 0.35f));
        const std::string theme_label = std::string("DISP: ") + themeName(std::clamp((S32)theme_pref, 0, kThemeCount - 1));
        const std::string compact_label = kvtr("Compact");
        const S32 tw = sm->getWidth(theme_label) + 16;
        const S32 cw = sm->getWidth(compact_label) + 16;
        const std::string title = "S24 " + kvtr("RAM Cache Statistics");
        if (bold->getWidth(title) + 2 * kPad + tw + cw + 2 * kPad + 10 <= W)
        {
            addText(mText, title, bold, kPad, H - mToolbarH / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        }
        S32 x = W - kPad;
        auto button = [&](const std::string& label, S32 w, HitKind kind, bool on)
        {
            const LLRect r(x - w, H - 5, x, H - mToolbarH + 5);
            drawChip(r, label, on, over(r));
            Hit hit;
            hit.rect = r;
            hit.kind = kind;
            mHits.push_back(hit);
            x -= w + 5;
        };
        button(compact_label, cw, HIT_COMPACT, compact);
        button(theme_label, tw, HIT_THEME, false);
        flushText(mText);
    }

    LLView::draw();
}

bool KVRamStatsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLFloaterKVRAMCacheStats* floater = getParentByType<LLFloaterKVRAMCacheStats>();
    const Hit* h = hitAt(x, y);
    if (!floater || !h)
    {
        return LLView::handleMouseDown(x, y, mask);
    }
    switch (h->kind)
    {
    case HIT_THEME:
        gSavedSettings.setS32("KVRAMStatsTheme", (gSavedSettings.getS32("KVRAMStatsTheme") + 1) % kThemeCount);
        break;
    case HIT_COMPACT:
    {
        // compact leaves out the tiles, the trend and the tags and adds the three readouts: the window changes by the
        // difference between the two layouts at this width, so the remaining blocks keep their size
        const bool on = !gSavedSettings.getBOOL("KVRAMStatsCompact");
        const S32 W = getLocalRect().getWidth();
        const S32 full = computeLayout(W, false).content_h;
        const S32 compact = computeLayout(W, true).content_h;
        gSavedSettings.setBOOL("KVRAMStatsCompact", on);
        floater->resizeBy(on ? -(full - compact) : (full - compact));
        break;
    }
    case HIT_SERIES:
        gSavedSettings.setS32("KVRAMStatsTrend", h->arg);
        break;
    }
    return true;
}

bool KVRamStatsView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    return true;
}

void KVRamStatsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVRamStatsView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::max(0, mScroll + clicks * 48);
    return true;
}

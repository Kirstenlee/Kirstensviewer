/**
 * @file kvworldclock.cpp
 * @brief KV World Clock - standalone floater implementation.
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
#include "kvlang.h"

#include "kvworldclock.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "DXFont.h"
#include "lllocalcliprect.h"
#include "DXRender.h"
#include "lltimer.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | KV World Clock                                                           |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     FLOATER | VIEW                                             |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | FLOATER - zones and Windows time zone lookups                            |
// +--------------------------------------------------------------------------+

KVFloaterWorldClock::KVFloaterWorldClock(const LLSD& key)
    : LLFloater(key)
{
    buildZones();
    refresh(0);
}

KVFloaterWorldClock::~KVFloaterWorldClock()
{
}

bool KVFloaterWorldClock::postBuild()
{
    return LLFloater::postBuild();
}

void KVFloaterWorldClock::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    // The old clock was a fixed 694x362 window and its saved rect still says so; once, open at the new default size.
    if (!gSavedSettings.getBOOL("KVClockLayoutV2"))
    {
        gSavedSettings.setBOOL("KVClockLayoutV2", true);
        const LLRect r = getRect();
        setShape(LLRect(r.mLeft, r.mTop, r.mLeft + 700, r.mTop - 500), true);
    }

    // The first version of the new layout opened too short and cut off the last row of tiles; once, grow the window
    // to the height its contents need at its current width.
    if (!gSavedSettings.getBOOL("KVClockLayoutV3"))
    {
        gSavedSettings.setBOOL("KVClockLayoutV3", true);
        const LLRect r = getRect();
        const S32 need = idealHeight(r.getWidth(), gSavedSettings.getBOOL("KVClockCompact")) + 22;   // plus the floater's own title bar
        if (r.getHeight() < need)
        {
            setShape(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - need), true);
        }
    }
}

void KVFloaterWorldClock::buildZones()
{
    // label, Windows time zone registry key name, featured.
    // "SL Time" and "West Coast" intentionally share the same Pacific key - SL's grid time IS Pacific, shown as its
    // own gold-featured block so residents don't have to work that out for themselves.
    mZones.clear();
    mZones.push_back({ "UTC",          L"UTC",                            false });
    mZones.push_back({ KVTR_NOOP("SL Time"),      L"Pacific Standard Time",          true  });
    mZones.push_back({ KVTR_NOOP("West Coast"),   L"Pacific Standard Time",          false });
    mZones.push_back({ KVTR_NOOP("East Coast"),   L"Eastern Standard Time",          false });
    mZones.push_back({ KVTR_NOOP("London"),       L"GMT Standard Time",              false });
    mZones.push_back({ KVTR_NOOP("Paris"),        L"Romance Standard Time",          false });
    mZones.push_back({ KVTR_NOOP("Amsterdam"),    L"W. Europe Standard Time",        false });
    mZones.push_back({ KVTR_NOOP("Moscow"),       L"Russian Standard Time",          false });
    mZones.push_back({ KVTR_NOOP("Tokyo"),        L"Tokyo Standard Time",            false });
    mZones.push_back({ KVTR_NOOP("Beijing"),      L"China Standard Time",            false });
    mZones.push_back({ KVTR_NOOP("Sydney"),       L"AUS Eastern Standard Time",      false });
    mZones.push_back({ KVTR_NOOP("Sao Paulo"),    L"E. South America Standard Time", false });
    mTimes.assign(mZones.size(), ZoneTime());
}

namespace
{
    constexpr LONGLONG kTicksPerMinute = 600000000LL;   // FILETIME ticks are 100 ns

    ULONGLONG toTicks(const SYSTEMTIME& st)
    {
        FILETIME ft;
        SystemTimeToFileTime(&st, &ft);
        ULARGE_INTEGER u;
        u.LowPart = ft.dwLowDateTime;
        u.HighPart = ft.dwHighDateTime;
        return u.QuadPart;
    }

    SYSTEMTIME fromTicks(ULONGLONG ticks)
    {
        ULARGE_INTEGER u;
        u.QuadPart = ticks;
        FILETIME ft;
        ft.dwLowDateTime = u.LowPart;
        ft.dwHighDateTime = u.HighPart;
        SYSTEMTIME st;
        FileTimeToSystemTime(&ft, &st);
        return st;
    }
}

// [S24] the zone's local time via the Windows tz database, which handles daylight saving for that date
bool KVFloaterWorldClock::zoneTimeFor(const std::wstring& tzKeyName, S32 planMin, ZoneTime& out) const
{
    SYSTEMTIME utcNow;
    GetSystemTime(&utcNow);
    const ULONGLONG utc_ticks = toTicks(utcNow) + (LONGLONG)planMin * kTicksPerMinute;
    const SYSTEMTIME utc = fromTicks(utc_ticks);

    DYNAMIC_TIME_ZONE_INFORMATION dtzi;
    ZeroMemory(&dtzi, sizeof(dtzi));
    wcsncpy_s(dtzi.TimeZoneKeyName, tzKeyName.c_str(), _TRUNCATE);

    TIME_ZONE_INFORMATION tzi;
    if (!GetTimeZoneInformationForYear(utc.wYear, &dtzi, &tzi))
    {
        return false;
    }

    SYSTEMTIME local;
    if (!SystemTimeToTzSpecificLocalTime(&tzi, &utc, &local))
    {
        return false;
    }

    out.ok = true;
    out.year = local.wYear;
    out.month = local.wMonth;
    out.day = local.wDay;
    out.dow = local.wDayOfWeek;
    out.hour = local.wHour;
    out.minute = local.wMinute;
    out.second = local.wSecond;
    out.utcOffsetMin = (S32)(((LONGLONG)toTicks(local) - (LONGLONG)utc_ticks) / kTicksPerMinute);
    out.dst = out.utcOffsetMin != -(tzi.Bias + tzi.StandardBias);
    return true;
}

void KVFloaterWorldClock::refresh(S32 planMin)
{
    for (size_t i = 0; i < mZones.size(); ++i)
    {
        ZoneTime t;
        if (!zoneTimeFor(mZones[i].tzKeyName, planMin, t))
        {
            t = ZoneTime();
        }
        mTimes[i] = t;
    }

    // this computer's own time, from the same moment
    SYSTEMTIME utcNow;
    GetSystemTime(&utcNow);
    const SYSTEMTIME utc = fromTicks(toTicks(utcNow) + (LONGLONG)planMin * kTicksPerMinute);
    SYSTEMTIME local;
    ZoneTime pc;
    if (SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
    {
        pc.ok = true;
        pc.year = local.wYear;
        pc.month = local.wMonth;
        pc.day = local.wDay;
        pc.dow = local.wDayOfWeek;
        pc.hour = local.wHour;
        pc.minute = local.wMinute;
        pc.second = local.wSecond;
        pc.utcOffsetMin = (S32)(((LONGLONG)toTicks(local) - (LONGLONG)toTicks(utc)) / kTicksPerMinute);
    }
    mPcTime = pc;
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn clock grid, hero, 24-hour strips and planner     |
// |                                                                          |
// | Same look as the statistics floater and the calculator. SL Time is the   |
// | large block on top, every other zone a tile with its time, date, offset  |
// | from SL Time and a 24-hour day/night strip. Moving the pointer over any  |
// | strip is the meeting planner: that moment is shown in every zone at     |
// | once, and a click pins it.                                               |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kTileBg(0.035f, 0.047f, 0.066f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kAmber = kvpalette::tone(kvpalette::T_WARN);
    const kvtheme::Themed kNight(0.055f, 0.075f, 0.16f, 1.f);

    constexpr S32 kPad = 10;
    constexpr S32 kGap = 8;

    const char* const kDow[] = { KVTR_NOOP("Sun"), KVTR_NOOP("Mon"), KVTR_NOOP("Tue"), KVTR_NOOP("Wed"), KVTR_NOOP("Thu"), KVTR_NOOP("Fri"), KVTR_NOOP("Sat") };
    const char* const kMonth[] = { "", KVTR_NOOP("Jan"), KVTR_NOOP("Feb"), KVTR_NOOP("Mar"), KVTR_NOOP("Apr"), KVTR_NOOP("May"), KVTR_NOOP("Jun"),
        KVTR_NOOP("Jul"), KVTR_NOOP("Aug"), KVTR_NOOP("Sep"), KVTR_NOOP("Oct"), KVTR_NOOP("Nov"), KVTR_NOOP("Dec") };

    // 0 at night, 1 in full day, ramping over the two hours around sunrise (about 06:00) and sunset (about 18:00)
    F32 daylight(F32 hour)
    {
        const F32 h = std::fmod(std::fmod(hour, 24.f) + 24.f, 24.f);
        if (h < 5.f || h >= 19.f) { return 0.f; }
        if (h < 7.f) { return (h - 5.f) / 2.f; }
        if (h < 17.f) { return 1.f; }
        return (19.f - h) / 2.f;
    }

    // "+8 h", "-5 h", "+5:30 h", "same"
    std::string offsetText(S32 minutes)
    {
        if (minutes == 0) { return kvtr("same"); }
        const S32 a = std::abs(minutes);
        char buf[32];
        if (a % 60 == 0) { snprintf(buf, sizeof(buf), "%c%d h", minutes < 0 ? '-' : '+', a / 60); }
        else { snprintf(buf, sizeof(buf), "%c%d:%02d h", minutes < 0 ? '-' : '+', a / 60, a % 60); }
        return buf;
    }

    std::string planText(S32 minutes)
    {
        if (minutes == 0) { return kvtr("NOW"); }
        const S32 a = std::abs(minutes);
        char buf[32];
        if (a % 60 == 0) { snprintf(buf, sizeof(buf), "%c%d h", minutes < 0 ? '-' : '+', a / 60); }
        else if (a < 60) { snprintf(buf, sizeof(buf), "%c%d min", minutes < 0 ? '-' : '+', a); }
        else { snprintf(buf, sizeof(buf), "%c%d h %d min", minutes < 0 ? '-' : '+', a / 60, a % 60); }
        return kvtrf("PLAN [OFFSET]", { { "[OFFSET]", buf } });
    }

    std::string clockText(const KVFloaterWorldClock::ZoneTime& t, bool h24, bool seconds)
    {
        if (!t.ok) { return "--:--"; }
        char buf[32];
        if (h24)
        {
            if (seconds) { snprintf(buf, sizeof(buf), "%02d:%02d:%02d", t.hour, t.minute, t.second); }
            else { snprintf(buf, sizeof(buf), "%02d:%02d", t.hour, t.minute); }
        }
        else
        {
            const S32 h12 = t.hour % 12 == 0 ? 12 : t.hour % 12;
            const char* ap = t.hour < 12 ? "AM" : "PM";
            if (seconds) { snprintf(buf, sizeof(buf), "%d:%02d:%02d %s", h12, t.minute, t.second, ap); }
            else { snprintf(buf, sizeof(buf), "%d:%02d %s", h12, t.minute, ap); }
        }
        return buf;
    }

    std::string dateText(const KVFloaterWorldClock::ZoneTime& t)
    {
        if (!t.ok) { return kvtr("zone unavailable"); }
        return kvtrf("[WEEKDAY] [DAY] [MONTH]", { { "[WEEKDAY]", kvtr(kDow[t.dow % 7]) }, { "[DAY]", llformat("%d", t.day) },
            { "[MONTH]", kvtr(kMonth[std::clamp(t.month, 0, 12)]) } });
    }

    // the short zone name where there is a well-known one, else UTC+n
    std::string zoneAbbrev(const KVFloaterWorldClock::ClockZone& z, const KVFloaterWorldClock::ZoneTime& t)
    {
        if (!t.ok) { return ""; }
        if (z.tzKeyName == L"Pacific Standard Time") { return t.dst ? "PDT" : "PST"; }
        if (z.tzKeyName == L"Eastern Standard Time") { return t.dst ? "EDT" : "EST"; }
        if (z.tzKeyName == L"GMT Standard Time") { return t.dst ? "BST" : "GMT"; }
        if (z.tzKeyName == L"UTC") { return "UTC"; }
        const S32 a = std::abs(t.utcOffsetMin);
        char buf[32];
        if (a % 60 == 0) { snprintf(buf, sizeof(buf), "UTC%c%d", t.utcOffsetMin < 0 ? '-' : '+', a / 60); }
        else { snprintf(buf, sizeof(buf), "UTC%c%d:%02d", t.utcOffsetMin < 0 ? '-' : '+', a / 60, a % 60); }
        return buf;
    }

    enum HitKind { HIT_24H, HIT_SECONDS, HIT_COMPACT, HIT_THEME, HIT_NOW, HIT_STRIP };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        S32 zone = -1;
    };

    // the block heights and the tile grid at a width; the drawing and the window's ideal height both use them
    struct ClockMetrics
    {
        S32 featured = -1;
        std::vector<S32> shown;     // the zones drawn as tiles
        S32 hero_h = 0;
        S32 th = 0;
        S32 cols = 1;
        S32 rows = 0;
    };

    ClockMetrics clockMetrics(const KVFloaterWorldClock& clock, S32 W, bool compact)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        const S32 lh = std::max(sm->getLineHeight(), 10);
        const S32 huge_h = DXFont::getFontSansSerifHuge()->getLineHeight();
        ClockMetrics m;
        for (size_t i = 0; i < clock.zones().size(); ++i)
        {
            if (clock.zones()[i].featured) { m.featured = (S32)i; break; }
        }
        m.hero_h = (m.featured >= 0 && !compact) ? 9 + (lh + 3) + huge_h + 12 + 18 + 4 + lh + 12 : 0;

        // tiles for the rest, leaving out any zone that repeats the featured one
        for (size_t i = 0; i < clock.zones().size(); ++i)
        {
            if ((S32)i == m.featured && !compact) { continue; }
            if (!compact && m.featured >= 0 && clock.zones()[i].tzKeyName == clock.zones()[m.featured].tzKeyName) { continue; }
            m.shown.push_back((S32)i);
        }
        const S32 avail = W - 2 * kPad;
        const S32 min_w = compact ? 280 : std::max(150, 150 * lh / 13);
        m.cols = std::clamp((avail + kGap) / (min_w + kGap), 1, 4);
        m.th = compact ? lh + 14 : (6 + (lh + 2) + (huge_h + 2) + (lh + 5) + 12 + 8);
        m.rows = ((S32)m.shown.size() + m.cols - 1) / m.cols;
        return m;
    }
}

class KVClockView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;

protected:
    friend class LLUICtrlFactory;
    KVClockView(const Params& p) : LLView(p) {}

private:
    void drawStrip(const LLRect& r, const KVFloaterWorldClock::ZoneTime& t, const LLColor4& accent, bool scrubbing, S32 zone, TextList& text, bool labels);
    void drawHero(const KVFloaterWorldClock& clock, S32 zone, const LLRect& box, TextList& text);
    void drawTile(const KVFloaterWorldClock& clock, S32 zone, const LLRect& box, bool compact, TextList& text);

    std::vector<Hit> mHits;
    TextList mText;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    bool mPinned = false;
    S32 mPinnedMin = 0;
    S32 mPlanMin = 0;
    bool mHoverActive = false;
    S32 mHoverPlan = 0;
    S32 mToolbarH = 25;
    S32 mLastPlan = 1000000;
    S32 mLastSecond = -1;
    LLColor4 mA;
    bool mH24 = true;
    bool mSeconds = true;
    S32 mLh = 13;
    S32 mHugeH = 30;
    S32 mBigH = 17;
};

static LLDefaultChildRegistry::Register<KVClockView> r("kv_clock_view");

// [S24] a 24-hour strip for one zone: night to day as a smooth gradient, the 09:00-17:00 working hours underlined, a
// marker at the zone's current (or planned) time. Hovering it is the planner.
void KVClockView::drawStrip(const LLRect& r, const KVFloaterWorldClock::ZoneTime& t, const LLColor4& accent, bool scrubbing, S32 zone, TextList& text, bool labels)
{
    const S32 w = r.getWidth();
    const S32 h = r.getHeight();
    if (w < 24 || h < 4) { return; }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    const LLColor4 day = mix(accent, LLColor4(1.f, 1.f, 1.f, 1.f), 0.18f);
    gDX.begin(DXRender::TRIANGLE_STRIP);
    for (S32 i = 0; i <= 24; ++i)
    {
        const LLColor4 c = mix(kNight, withAlpha(day, 0.95f), daylight((F32)i));
        const F32 x = (F32)r.mLeft + (F32)w * (F32)i / 24.f;
        gDX.color4fv(c.mV);
        gDX.vertex2f(x, (F32)r.mTop);
        gDX.color4fv(c.mV);
        gDX.vertex2f(x, (F32)r.mBottom);
    }
    gDX.end();

    // working hours, a thin line under the strip
    {
        const F32 x0 = (F32)r.mLeft + (F32)w * 9.f / 24.f;
        const F32 x1 = (F32)r.mLeft + (F32)w * 17.f / 24.f;
        dx_rect_2d(LLRect((S32)x0, r.mBottom - 1, (S32)x1, r.mBottom - 3), withAlpha(kGood, 0.85f), true);
    }

    // hour ticks every six hours
    gDX.begin(DXRender::LINES);
    gDX.color4fv(kvpalette::veil(0.10f).mV);
    for (S32 i = 6; i < 24; i += 6)
    {
        const F32 x = (F32)r.mLeft + (F32)w * (F32)i / 24.f;
        gDX.vertex2f(x, (F32)r.mTop); gDX.vertex2f(x, (F32)r.mBottom);
    }
    gDX.end();

    if (labels)
    {
        DXFont* sm = DXFont::getFontSansSerifSmall();
        for (S32 i = 0; i <= 24; i += 6)
        {
            const S32 x = r.mLeft + w * i / 24;
            addText(text, i == 24 ? "24" : llformat("%02d", i), sm, x, r.mBottom - 5, kMute,
                i == 0 ? DXFont::LEFT : (i == 24 ? DXFont::RIGHT : DXFont::HCENTER));
        }
    }

    if (t.ok)
    {
        const F32 f = ((F32)t.hour + (F32)t.minute / 60.f + (F32)t.second / 3600.f) / 24.f;
        const F32 x = (F32)r.mLeft + (F32)w * f;
        const LLColor4 mc = scrubbing ? mA : kvpalette::veil(0.95f);
        gDX.begin(DXRender::LINES);
        gDX.color4fv(mc.mV);
        gDX.vertex2f(x, (F32)r.mTop + 1.f); gDX.vertex2f(x, (F32)r.mBottom - 1.f);
        gDX.end();
        gDX.begin(DXRender::TRIANGLES);
        gDX.color4fv(mc.mV);
        gDX.vertex2f(x, (F32)r.mTop - 1.f); gDX.vertex2f(x - 3.5f, (F32)r.mTop + 4.f); gDX.vertex2f(x + 3.5f, (F32)r.mTop + 4.f);
        gDX.end();
    }

    // the hit area is the strip plus a little above and below so it is easy to reach
    Hit hit;
    hit.rect = LLRect(r.mLeft, r.mTop + 4, r.mRight, r.mBottom - 4);
    hit.kind = HIT_STRIP;
    hit.zone = zone;
    mHits.push_back(hit);
}

// [S24] SL Time, large: label and zone name, the time in the biggest font, the date, this computer's time and how it
// compares, and a wide strip
void KVClockView::drawHero(const KVFloaterWorldClock& clock, S32 zone, const LLRect& box, TextList& text)
{
    const KVFloaterWorldClock::ClockZone& z = clock.zones()[zone];
    const KVFloaterWorldClock::ZoneTime& t = clock.zoneTime(zone);
    const KVFloaterWorldClock::ZoneTime& pc = clock.pcTime();
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* sm_bold = DXFont::getFontSansSerifSmallBold();
    DXFont* huge = DXFont::getFontSansSerifHuge();
    const S32 lh = mLh;

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kTileBg, true);
    dx_rect_2d(box, withAlpha(mA, 0.55f), false);

    const S32 x0 = box.mLeft + 12;
    const S32 x1 = box.mRight - 12;
    S32 y = box.mTop - 9;

    const bool scrubbing = mPlanMin != 0;
    const LLColor4 time_color = scrubbing ? mA : kText;

    const std::string& sl_time = kvtr("SL TIME");
    addText(text, sl_time, sm_bold, x0, y, mA);
    const std::string abbr = zoneAbbrev(z, t);
    addText(text, abbr, sm, x0 + sm_bold->getWidth(sl_time) + 10, y, kDim);
    y -= lh + 3;

    const std::string main = clockText(t, mH24, mSeconds);
    addText(text, main, huge, x0, y, time_color);

    // right-hand block: date, and this computer's time
    S32 ry = box.mTop - 9;
    const std::string date = dateText(t);
    addText(text, date, sm_bold, x1, ry, kText, DXFont::RIGHT);
    ry -= lh + 3;
    if (pc.ok && t.ok)
    {
        const S32 diff = pc.utcOffsetMin - t.utcOffsetMin;
        const std::string pcs = kvtrf("Your time [TIME]", { { "[TIME]", clockText(pc, mH24, false) } });
        const S32 avail = x1 - (x0 + huge->getWidth(main) + 16);
        addText(text, fitText(sm, pcs, avail), sm, x1, ry, kDim, DXFont::RIGHT);
        ry -= lh + 2;
        const std::string versus = diff == 0 ? kvtr("same from SL Time") : kvtrf("[OFFSET] from SL Time", { { "[OFFSET]", offsetText(diff) } });
        addText(text, fitText(sm, versus, avail), sm, x1, ry, kMute, DXFont::RIGHT);
    }

    const S32 strip_h = 18;
    const LLRect strip(x0, box.mBottom + 8 + lh + 4 + strip_h, x1, box.mBottom + 8 + lh + 4);
    drawStrip(strip, t, mA, scrubbing, zone, text, true);
}

// [S24] one zone as a tile, or as a single row in compact mode
void KVClockView::drawTile(const KVFloaterWorldClock& clock, S32 zone, const LLRect& box, bool compact, TextList& text)
{
    if (box.mTop < 0 || box.mBottom > getRect().getHeight()) { return; }

    const KVFloaterWorldClock::ClockZone& z = clock.zones()[zone];
    const KVFloaterWorldClock::ZoneTime& t = clock.zoneTime(zone);
    const KVFloaterWorldClock::ZoneTime& sl = clock.zoneTime(1);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* sm_bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = mLh;
    const S32 x0 = box.mLeft + 8;
    const S32 x1 = box.mRight - 8;
    const S32 inner = x1 - x0;
    const bool scrubbing = mPlanMin != 0;
    const bool is_day = t.ok && daylight((F32)t.hour + (F32)t.minute / 60.f) >= 0.5f;

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kTileBg, true);
    dx_rect_2d(box, withAlpha(mA, 0.38f), false);
    // a short bar of the accent colour at the left edge
    dx_rect_2d(LLRect(box.mLeft, box.mTop, box.mLeft + 3, box.mBottom), withAlpha(mA, 0.85f), true);

    const LLColor4 time_color = !t.ok ? kMute : (scrubbing ? mA : kText);
    const std::string off = (t.ok && sl.ok) ? offsetText(t.utcOffsetMin - sl.utcOffsetMin) : "";

    if (compact)
    {
        const S32 mid = (box.mTop + box.mBottom) / 2;
        const S32 label_w = inner * 30 / 100;
        const S32 time_w = inner * 26 / 100;
        addText(text, fitText(sm_bold, kvtr(z.label.c_str()), label_w - 6), sm_bold, x0 + 4, mid, mA, DXFont::LEFT, DXFont::VCENTER);
        addText(text, clockText(t, mH24, mSeconds), DXFont::getFontSansSerifBig(), x0 + label_w, mid, time_color, DXFont::LEFT, DXFont::VCENTER);
        addText(text, off, sm, x0 + label_w + time_w, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
        const LLRect strip(x0 + label_w + time_w + 56, mid + 4, x1, mid - 4);
        if (strip.getWidth() >= 60) { drawStrip(strip, t, mA, scrubbing, zone, text, false); }
        return;
    }

    // label, and the offset from SL Time
    S32 y = box.mTop - 6;
    const S32 off_w = sm->getWidth(off);
    const std::string& label = kvtr(z.label.c_str());
    const bool show_off = !off.empty() && sm_bold->getWidth(label) + off_w + 10 <= inner;
    addText(text, fitText(sm_bold, label, show_off ? inner - off_w - 10 : inner), sm_bold, x0 + 3, y, mA);
    if (show_off) { addText(text, off, sm, x1, y, kDim, DXFont::RIGHT); }
    y -= lh + 2;

    // the time: hours and minutes large, seconds small beside them when there is room
    DXFont* main_font = DXFont::getFontSansSerifHuge();
    const std::string hm = clockText(t, mH24, false);
    std::string secs;
    if (mSeconds && t.ok && mH24) { secs = llformat(":%02d", t.second); }
    if (main_font->getWidth(hm) + (secs.empty() ? 0 : sm->getWidth(secs) + 2) > inner)
    {
        main_font = DXFont::getFontSansSerifBig();
    }
    addText(text, hm, main_font, x0 + 3, y, time_color);
    if (!secs.empty() && main_font->getWidth(hm) + sm->getWidth(secs) + 6 <= inner)
    {
        addText(text, secs, sm, x0 + 3 + main_font->getWidth(hm) + 2, y - (main_font->getLineHeight() - lh), kDim);
    }
    y -= main_font->getLineHeight() + 2;

    // date on the left, day or night on the right
    const std::string& day_night = is_day ? kvtr("DAY") : kvtr("NIGHT");
    addText(text, fitText(sm, dateText(t), inner - std::max(56, sm_bold->getWidth(day_night) + 8)), sm, x0 + 3, y, kDim);
    if (t.ok)
    {
        addText(text, day_night, sm_bold, x1, y, is_day ? mA : kMute, DXFont::RIGHT);
    }
    y -= lh + 5;

    const LLRect strip(x0 + 3, y, x1, y - 12);
    drawStrip(strip, t, mA, scrubbing, zone, text, false);
}

// [S24] one frame: refresh the times when the second changes or the plan moves, then lay out and draw
void KVClockView::draw()
{
    KVFloaterWorldClock* clock = getParentByType<KVFloaterWorldClock>();
    if (!clock || clock->zones().empty())
    {
        LLView::draw();
        return;
    }

    static LLCachedControl<bool> pref_24h(gSavedSettings, "KVClock24h", true);
    static LLCachedControl<bool> pref_seconds(gSavedSettings, "KVClockSeconds", true);
    static LLCachedControl<bool> pref_compact(gSavedSettings, "KVClockCompact", false);
    mH24 = pref_24h;
    mSeconds = pref_seconds;
    const bool compact = pref_compact;
    const S32 theme_ix = kvui::windowTheme(this);
    LLColor4 theme_b;
    themeColors(theme_ix, mA, theme_b);

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBigH = DXFont::getFontSansSerifBig()->getLineHeight();
    mHugeH = DXFont::getFontSansSerifHuge()->getLineHeight();

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();

    // the planner: the moment under the pointer while it is over a strip, otherwise the pinned one, otherwise now
    mHits.clear();
    mToolbarH = mLh + 12;
    const S32 plan = mHoverActive ? mHoverPlan : (mPinned ? mPinnedMin : 0);
    const S32 second = (S32)((F64)LLTimer::getElapsedSeconds());
    mPlanMin = plan;
    if (plan != mLastPlan || second != mLastSecond)
    {
        clock->refresh(plan);
        mLastPlan = plan;
        mLastSecond = second;
    }

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    const S32 toolbar_h = mToolbarH;

    // ---- content, scrolling under the toolbar
    S32 y = H - toolbar_h - kPad + mScroll;
    const S32 content_top = y;

    const ClockMetrics M = clockMetrics(*clock, W, compact);
    if (M.hero_h > 0)
    {
        drawHero(*clock, M.featured, LLRect(kPad, y, W - kPad, y - M.hero_h), mText);
        y -= M.hero_h + kGap;
    }

    const S32 avail = W - 2 * kPad;
    const S32 tw = (avail - kGap * (M.cols - 1)) / M.cols;
    S32 col = 0;
    S32 row_top = y;
    for (S32 zone : M.shown)
    {
        const S32 x = kPad + col * (tw + kGap);
        drawTile(*clock, zone, LLRect(x, row_top, x + tw, row_top - M.th), compact, mText);
        if (++col >= M.cols) { col = 0; row_top -= M.th + kGap; }
    }
    if (col != 0) { row_top -= M.th + kGap; }
    y = row_top;

    const S32 content_h = content_top - y + kPad;
    const S32 view_h = H - toolbar_h;
    mScrollMax = std::max(0, content_h - view_h);
    mScroll = std::clamp(mScroll, 0, mScrollMax);

    {
        LLLocalClipRect content_clip(LLRect(0, H - toolbar_h, W, 0));
        flushText(mText);
    }

    // ---- toolbar on top
    {
        const LLRect bar(0, H, W, H - toolbar_h);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(bar, kBar, true);
        dx_line_2d(0, H - toolbar_h, W, H - toolbar_h, withAlpha(mA, 0.35f));

        struct Btn { std::string label; HitKind kind; bool on; };
        std::vector<Btn> btns;
        btns.push_back({ kvtr("Compact"), HIT_COMPACT, compact });
        btns.push_back({ std::string("DISP: ") + themeName(theme_ix), HIT_THEME, false });
        btns.push_back({ kvtr("Sec"), HIT_SECONDS, mSeconds });
        btns.push_back({ mH24 ? "24h" : "12h", HIT_24H, true });
        const std::string plan_label = mPlanMin != 0 ? planText(mPlanMin) : std::string();
        if (mPinned) { btns.push_back({ kvtr("Now"), HIT_NOW, false }); }

        const std::string title = kvui::headTitle("S24 " + kvtr("World Clock"));
        const S32 title_w = bold->getWidth(title) + 2 * kPad;
        auto btn_w = [&](const Btn& b) { return sm->getWidth(b.label) + 14 + 5; };
        S32 need = kPad;
        for (const Btn& b : btns) { need += btn_w(b); }
        const bool show_title = need + title_w <= W;
        if (show_title) { addText(mText, title, bold, kPad, H - toolbar_h / 2, kText, DXFont::LEFT, DXFont::VCENTER); }

        S32 x = W - kPad;
        for (const Btn& b : btns)
        {
            const S32 bw = btn_w(b) - 5;
            const LLRect r(x - bw, H - 5, x, H - toolbar_h + 5);
            if (!kvui::plate(r, mA, true, false, false, b.on, false))
            {
                dx_rect_2d(r, b.on ? withAlpha(mA, 0.22f) : kvpalette::veil(0.05f), true);
                dx_rect_2d(r, b.on ? withAlpha(mA, 0.7f) : kvpalette::veil(0.14f), false);
            }
            addText(mText, b.label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, b.on ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
            Hit h;
            h.rect = r;
            h.kind = b.kind;
            mHits.push_back(h);
            x -= bw + 5;
        }
        if (!plan_label.empty())
        {
            const S32 pw = sm->getWidth(plan_label) + 16;
            const LLRect r(x - pw, H - 5, x, H - toolbar_h + 5);
            if (!kvui::plate(r, kAmber, true, false, false, false, true))
            {
                dx_rect_2d(r, withAlpha(kAmber, 0.16f), true);
                dx_rect_2d(r, withAlpha(kAmber, 0.7f), false);
            }
            addText(mText, plan_label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, kAmber, DXFont::HCENTER, DXFont::VCENTER);
        }
        flushText(mText);
    }

    LLView::draw();
}

// [S24] over a strip, the planner follows the pointer: the pointer's position along the strip is that zone's local time
bool KVClockView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    mHoverActive = false;

    KVFloaterWorldClock* clock = getParentByType<KVFloaterWorldClock>();
    if (!clock || y > getLocalRect().getHeight() - mToolbarH) { return true; }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->kind != HIT_STRIP || !it->rect.pointInRect(x, y)) { continue; }
        const KVFloaterWorldClock::ZoneTime& t = clock->zoneTime((size_t)it->zone);
        if (!t.ok) { break; }
        const F32 f = std::clamp((F32)(x - it->rect.mLeft) / (F32)std::max(1, it->rect.getWidth()), 0.f, 1.f);
        const S32 target = (S32)std::lround(f * 1440.f);
        // this zone's time of day right now, with any plan taken back out
        const S32 lm = t.hour * 60 + t.minute;
        const S32 now_tod = (((lm - mPlanMin) % 1440) + 1440) % 1440;
        mHoverPlan = (S32)std::lround((F32)(target - now_tod) / 5.f) * 5;
        mHoverActive = true;
        break;
    }
    return true;
}

void KVClockView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    mHoverActive = false;
    LLView::onMouseLeave(x, y, mask);
}

// [S24] a click on a strip pins the moment under the pointer; the buttons are the rest
bool KVClockView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        if (it->kind == HIT_STRIP && y > getLocalRect().getHeight() - mToolbarH) { continue; }
        switch (it->kind)
        {
        case HIT_24H:
            gSavedSettings.setBOOL("KVClock24h", !mH24);
            break;
        case HIT_SECONDS:
            gSavedSettings.setBOOL("KVClockSeconds", !mSeconds);
            break;
        case HIT_COMPACT:
        {
            // the window follows the switch by the difference between the two layouts at this width
            const bool on = !gSavedSettings.getBOOL("KVClockCompact");
            gSavedSettings.setBOOL("KVClockCompact", on);
            if (KVFloaterWorldClock* clock = getParentByType<KVFloaterWorldClock>())
            {
                const S32 width = getLocalRect().getWidth();
                const S32 delta = clock->idealHeight(width, false) - clock->idealHeight(width, true);
                clock->resizeBy(on ? -delta : delta);
            }
            break;
        }
        case HIT_THEME:
            kvui::nextWindowTheme(this);
            break;
        case HIT_NOW:
            mPinned = false;
            mPinnedMin = 0;
            break;
        case HIT_STRIP:
            if (mHoverActive)
            {
                mPinned = true;
                mPinnedMin = mHoverPlan;
            }
            break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVClockView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::clamp(mScroll + clicks * 48, 0, mScrollMax);
    return true;
}

// [S24] the height the window needs at this width to show the whole layout: the toolbar, the top margin, the SL Time block,
// every row of tiles and the bottom margin
S32 KVFloaterWorldClock::idealHeight(S32 width, bool compact) const
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 toolbar_h = std::max(sm->getLineHeight(), 10) + 12;
    const ClockMetrics m = clockMetrics(*this, width, compact);
    return toolbar_h + kPad + (m.hero_h > 0 ? m.hero_h + kGap : 0) + m.rows * (m.th + kGap) + kPad;
}

void KVFloaterWorldClock::resizeBy(S32 dh)
{
    const LLRect r = getRect();
    const S32 height = std::max(r.getHeight() + dh, 160);
    setShape(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - height), true);
}

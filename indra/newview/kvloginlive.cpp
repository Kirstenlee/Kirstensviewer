/**
 * @file kvloginlive.cpp
 * @brief Live information on the login screen: grid figures, grid status, Second Life time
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

#include "kvloginlive.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvpalette.h"
#include "kvuidraw.h"
#include "llapp.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "llfloatergridstatus.h"
#include "llfloaterreg.h"
#include "DXFont.h"
#include "llformat.h"
#include "llresmgr.h"
#include "llstartup.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <vector>

// +--------------------------------------------------------------------------+
// | KVLoginLive - grid figures, grid status and Second Life time at login    |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | FEED | CLOCK | LIFETIME | LAYOUT | DRAW            |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

namespace
{
    const char* const FEED_URL = "https://api.secondlife.com/datafeeds/homepage.txt";
    constexpr F64 REFRESH_SECONDS = 180.0;  // the feed's own pace; nothing is asked for more often
    constexpr F64 STALE_SECONDS = 600.0;    // figures that could not be renewed for this long are no longer shown
    constexpr size_t MAX_REPLY = 8192;      // the feed is a few hundred bytes; anything larger is not it
    constexpr size_t MAX_WORDS = 160;       // bytes of a line of the status site's text that are kept

    // the figures; 0 is "not known". Plain numbers, written by the fetch on the main thread.
    S32 sInworld = 0;
    S32 sSignups = 0;
    F64 sRate = 0.0;
    F64 sFeedGot = 0.0;             // LLTimer::getElapsedSeconds() when the figures were last read; 0 never
    F64 sFeedAsked = -1.0e9;        // when the feed was last asked for
    F64 sStatusAsked = -1.0e9;      // when the grid status was last asked for
    U32 sFeedRevision = 0;
    bool sFetching = false;         // a feed request is under way

    S32 sClock = -1;                // minute of the Second Life day, plus 1440 in daylight time; -1 not known
    F64 sClockAt = -1.0e9;          // when sClock was last worked out

    S32 sGridLevel = 0;             // what the chosen grid allows: see KVLoginLive::level()
    bool sAttached = false;         // the login panel exists
}

// +--------------------------------------------------------------------------+
// | FEED - Linden Lab's public figures, a few lines of plain text            |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] the value of a key: "key value" on one line, or the key on one line and its value on the next
    std::string feedValue(const std::vector<std::string>& lines, const char* key)
    {
        const size_t len = strlen(key);
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const std::string& line = lines[i];
            if (line == key)
            {
                return i + 1 < lines.size() ? lines[i + 1] : std::string();
            }
            if (line.size() > len && line.compare(0, len, key) == 0
                && (line[len] == ' ' || line[len] == '\t' || line[len] == ':' || line[len] == '='))
            {
                std::string value = line.substr(len + 1);
                LLStringUtil::trim(value);
                return value;
            }
        }
        return std::string();
    }

    // digits only, and few enough of them to be a count
    bool wholeNumber(const std::string& s, S64& out)
    {
        if (s.empty() || s.size() > 10) { return false; }
        S64 v = 0;
        for (char c : s)
        {
            if (c < '0' || c > '9') { return false; }
            v = v * 10 + (c - '0');
        }
        out = v;
        return true;
    }

    // digits with at most one point, read without the C locale
    bool decimalNumber(const std::string& s, F64& out)
    {
        if (s.empty() || s.size() > 12) { return false; }
        F64 v = 0.0;
        F64 scale = 1.0;
        bool point = false;
        S32 digits = 0;
        for (char c : s)
        {
            if (c == '.' && !point) { point = true; continue; }
            if (c < '0' || c > '9') { return false; }
            ++digits;
            if (point) { scale /= 10.0; v += (c - '0') * scale; }
            else { v = v * 10.0 + (c - '0'); }
        }
        if (!digits) { return false; }
        out = v;
        return true;
    }

    // [S24] one request with the viewer's ordinary certificate handling and no retry of its own: the next one is
    // REFRESH_SECONDS away whatever happens. It touches nothing but the statics above.
    void fetchFeedCoro()
    {
        struct Done { ~Done() { sFetching = false; } } done;

        LLCore::HttpRequest::policy_t policy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
        LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t adapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("KVLoginLive", policy);
        LLCore::HttpRequest::ptr_t request = std::make_shared<LLCore::HttpRequest>();
        LLCore::HttpOptions::ptr_t options = std::make_shared<LLCore::HttpOptions>();
        LLCore::HttpHeaders::ptr_t headers = std::make_shared<LLCore::HttpHeaders>();
        options->setFollowRedirects(true);
        options->setRetries(0);
        options->setTimeout(20);

        const LLSD result = adapter->getRawAndSuspend(request, FEED_URL, options, headers);
        if (LLApp::isExiting())
        {
            return;
        }
        const LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
        if (!status)
        {
            return;
        }
        const LLSD::Binary& raw = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_RAW].asBinary();
        if (raw.empty() || raw.size() > MAX_REPLY)
        {
            return;
        }

        std::vector<std::string> lines;
        std::string line;
        for (size_t i = 0; i <= raw.size() && lines.size() < 64; ++i)
        {
            const char c = i < raw.size() ? (char)raw[i] : '\n';
            if (c != '\n')
            {
                line += c;
                continue;
            }
            LLStringUtil::trim(line);
            if (!line.empty()) { lines.push_back(line); }
            line.clear();
        }

        // a figure that is missing, not a number or out of all proportion is left unknown
        S64 inworld = 0;
        S64 signups = 0;
        F64 rate = 0.0;
        if (!wholeNumber(feedValue(lines, "inworld"), inworld) || inworld > 10000000) { inworld = 0; }
        if (!wholeNumber(feedValue(lines, "signups"), signups) || signups > 2000000000) { signups = 0; }
        if (!decimalNumber(feedValue(lines, "exchange_rate"), rate) || rate < 1.0 || rate > 100000.0) { rate = 0.0; }
        if (inworld <= 0 && signups <= 0 && rate <= 0.0)
        {
            // not the feed (an error page, a sign-in page of the network): what was known stays until it is stale
            return;
        }
        sInworld = (S32)inworld;
        sSignups = (S32)signups;
        sRate = rate;
        const F64 now = LLTimer::getElapsedSeconds();
        sFeedGot = now;
        ++sFeedRevision;
    }
}

// +--------------------------------------------------------------------------+
// | CLOCK - Second Life time from this computer's clock                      |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] Pacific time from the Windows time zone data, which knows the daylight saving dates; the viewer's own
    // "slt" formatting only learns of daylight time from the login reply. Once a second at most.
    void refreshClock(F64 now)
    {
        if (now - sClockAt < 1.0)
        {
            return;
        }
        sClockAt = now;
        sClock = -1;

        SYSTEMTIME utc;
        GetSystemTime(&utc);
        DYNAMIC_TIME_ZONE_INFORMATION zone;
        ZeroMemory(&zone, sizeof(zone));
        wcsncpy_s(zone.TimeZoneKeyName, L"Pacific Standard Time", _TRUNCATE);
        TIME_ZONE_INFORMATION info;
        SYSTEMTIME local;
        FILETIME utc_ft;
        FILETIME local_ft;
        if (!GetTimeZoneInformationForYear(utc.wYear, &zone, &info)
            || !SystemTimeToTzSpecificLocalTime(&info, &utc, &local)
            || !SystemTimeToFileTime(&utc, &utc_ft)
            || !SystemTimeToFileTime(&local, &local_ft))
        {
            return;
        }
        const LONGLONG utc_ticks = ((LONGLONG)utc_ft.dwHighDateTime << 32) | utc_ft.dwLowDateTime;
        const LONGLONG local_ticks = ((LONGLONG)local_ft.dwHighDateTime << 32) | local_ft.dwLowDateTime;
        const S32 offset_min = (S32)((local_ticks - utc_ticks) / 600000000LL);
        const bool daylight = offset_min != -(S32)(info.Bias + info.StandardBias);
        sClock = (S32)local.wHour * 60 + (S32)local.wMinute + (daylight ? 1440 : 0);
    }

    // as the status bar writes it: "13:54 PST", or "1:54 PM PST" with the 12-hour clock
    std::string clockText(S32 clock, bool h24)
    {
        const char* zone = clock >= 1440 ? "PDT" : "PST";
        const S32 hour = (clock % 1440) / 60;
        const S32 minute = clock % 60;
        if (h24)
        {
            return llformat("%02d:%02d %s", hour, minute, zone);
        }
        return llformat("%d:%02d %s %s", hour % 12 == 0 ? 12 : hour % 12, minute, hour < 12 ? "AM" : "PM", zone);
    }
}

// +--------------------------------------------------------------------------+
// | LIFETIME                                                                 |
// +--------------------------------------------------------------------------+

namespace
{
    void dropLayout();
}

// [S24] the login panel was created
void KVLoginLive::attach()
{
    sAttached = true;
    dropLayout();
}

// [S24] the login panel was destroyed: nothing more is asked for; a request under way finishes into the statics
void KVLoginLive::detach()
{
    sAttached = false;
    dropLayout();
}

// [S24] the grid chosen on the login panel
void KVLoginLive::setGrid(const std::string& grid)
{
    sGridLevel = grid == MAINGRID ? 2 : (grid == BETAGRID ? 1 : 0);
}

// [S24] what may be shown now
S32 KVLoginLive::level()
{
    static LLCachedControl<bool> enabled(gSavedSettings, "LoginLiveInfo", true);
    return enabled ? sGridLevel : 0;
}

// [S24] the clock, and a fetch when one is due. Only the main grid is asked about, only while the login screen is
// waiting for the user, and never more often than REFRESH_SECONDS: a panel made again within that time uses what
// is already known.
void KVLoginLive::update()
{
    if (!sAttached)
    {
        return;
    }
    const S32 lvl = level();
    if (lvl <= 0)
    {
        return;
    }
    const F64 now = LLTimer::getElapsedSeconds();
    refreshClock(now);

    if (lvl < 2 || LLStartUp::getStartupState() > STATE_LOGIN_WAIT || LLApp::isExiting())
    {
        return;
    }
    if (!sFetching && now - sFeedAsked >= REFRESH_SECONDS)
    {
        sFeedAsked = now;
        sFetching = true;
        LLCoros::instance().launch("KVLoginLive::fetchFeedCoro", &fetchFeedCoro);
    }
    // the Grid Status window's own fetch, at its own pace or slower
    static LLCachedControl<F32> status_delay(gSavedSettings, "GridStatusUpdateDelay", 60.f);
    if (now - sStatusAsked >= llmax(REFRESH_SECONDS, (F64)(F32)status_delay))
    {
        sStatusAsked = now;
        LLFloaterGridStatus::refresh();
    }
}

// +--------------------------------------------------------------------------+
// | LAYOUT - words and places, worked out when something changed, not per    |
// | frame                                                                    |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kGlass(0.043f, 0.071f, 0.110f, 1.f);     // the sign-in card's glass
    constexpr F32 kGlassAlpha = 0.70f;
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4 kEdge(0.59f, 0.71f, 0.90f, 1.f);
    const LLColor4& kOk = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);
    // [S24] a pale blue reads on a dark card only
    LLColor4 infoColor() { return kvpalette::light() ? LLColor4(0.f, 0.30f, 0.64f, 1.f) : LLColor4(0.416f, 0.659f, 1.f, 1.f); }

    constexpr S32 kPad = 18;            // inside the strip, left and right
    constexpr S32 kCellGap = 30;        // between two figures
    constexpr S32 kStatusMin = 170;     // the grid status is not squeezed below this
    constexpr S32 kDot = 14;            // the status dot and the space after it

    enum { C_INWORLD, C_RATE, C_SIGNUPS, C_STATUS, C_CLOCK, C_COUNT };

    struct Cell
    {
        std::string label;
        std::string value;
        S32 width = 0;
        S32 x = 0;
        bool shown = false;
    };

    struct NoticeRow
    {
        std::string date;
        std::string title;
        std::string state;
        LLColor4 color;
    };

    struct Layout
    {
        // what it was made for
        bool valid = false;
        LLRect strip;
        LLRect notices;
        S32 rows = 0;
        S32 level = 0;
        S32 clock = -1;
        U32 feed = 0;
        U32 status = 0;
        bool fresh = false;
        bool h24 = false;

        Cell cells[C_COUNT];
        bool any = false;               // the strip has something to show
        LLColor4 statusColor;
        LLRect statusHit;
        std::string noticesTitle;
        std::vector<NoticeRow> list;
        S32 dateWidth = 0;
    };
    Layout sLayout;

    void dropLayout()
    {
        sLayout.valid = false;
        sLayout.any = false;
        sLayout.list.clear();
    }

    // the status site's words made safe to draw on one line
    std::string oneLine(std::string s)
    {
        if (s.size() > MAX_WORDS)
        {
            s.erase(MAX_WORDS);
            s.erase(utf8Last(s));
        }
        for (char& c : s)
        {
            if ((unsigned char)c < 0x20) { c = ' '; }
        }
        LLStringUtil::trim(s);
        return s;
    }

    std::string integerText(S32 value)
    {
        std::string out;
        LLResMgr::getInstance()->getIntegerString(out, value);
        return out;
    }

    // two decimals, with the locale's separators
    std::string rateText(F64 rate)
    {
        const S32 hundredths = ll_round((F32)(rate * 100.0));
        return integerText(hundredths / 100) + llformat_to_utf8("%c%02d", LLResMgr::getInstance()->getDecimalPoint(), hundredths % 100);
    }

    LLColor4 stepColor(const std::string& state)
    {
        if (state == "Completed" || state == "Resolved") { return kOk; }
        if (state == "Scheduled") { return kDim; }
        if (state == "Investigating" || state == "Identified") { return kWarn; }
        return infoColor();
    }

    // [S24] chooses what the strip shows and where, and the rows of the notices panel
    void buildLayout(const LLRect& strip, const LLRect& notices, S32 rows, S32 lvl, bool fresh, bool h24)
    {
        Layout& l = sLayout;
        const KVGridStatusData& data = LLFloaterGridStatus::data();
        l.valid = true;
        l.strip = strip;
        l.notices = notices;
        l.rows = rows;
        l.level = lvl;
        l.clock = sClock;
        l.feed = sFeedRevision;
        l.status = data.revision;
        l.fresh = fresh;
        l.h24 = h24;
        l.any = false;
        l.list.clear();
        l.statusHit = LLRect();
        for (Cell& c : l.cells) { c = Cell(); }

        DXFont* sm = DXFont::getFontSansSerifSmall();
        DXFont* med = DXFont::getFontSansSerifMedium();
        DXFont* big = DXFont::getFontSansSerifBig();
        const bool full = lvl >= 2;
        // the latest answer only: a failed one shows nothing
        const bool status_ok = full && data.haveSummary && !data.summaryFailed;
        const bool notices_ok = full && data.haveNotices && !data.noticesFailed && !data.notices.empty();

        auto set = [&](S32 index, const std::string& label, const std::string& value, DXFont* font)
        {
            Cell& c = l.cells[index];
            c.label = label;
            c.value = value;
            c.width = llmax(sm->getWidth(label) + (index == C_STATUS ? kDot : 0), font->getWidth(value));
            c.shown = true;
        };
        if (full && fresh)
        {
            if (sInworld > 0) { set(C_INWORLD, kvtr("RESIDENTS IN WORLD"), integerText(sInworld), big); }
            if (sRate > 0.0) { set(C_RATE, kvtr("L$ PER US$"), rateText(sRate), big); }
            if (sSignups > 0) { set(C_SIGNUPS, kvtr("SIGN-UPS"), integerText(sSignups), big); }
        }
        if (sClock >= 0) { set(C_CLOCK, kvtr("SL TIME"), clockText(sClock, h24), big); }
        if (status_ok)
        {
            std::string words = oneLine(data.description);
            // without the notices panel the newest notice follows the verdict
            if (rows <= 0 && notices_ok && !data.notices.front().title.empty())
            {
                const KVGridStatusData::Notice& n = data.notices.front();
                words += (words.empty() ? "" : " - ") + oneLine(n.title) + (n.date.empty() ? "" : ", " + oneLine(n.date));
            }
            if (!words.empty())
            {
                set(C_STATUS, kvtr("GRID STATUS"), words, med);
                l.statusColor = data.indicator == "none" ? kOk : (data.indicator == "maintenance" ? infoColor() : (data.indicator == "minor" ? kWarn : kBad));
            }
        }

        // what does not fit goes, the least telling first; the status takes whatever width is left
        const S32 avail = strip.getWidth() - 2 * kPad;
        auto needed = [&]()
        {
            S32 total = 0;
            S32 count = 0;
            for (S32 i = 0; i < C_COUNT; ++i)
            {
                const Cell& c = l.cells[i];
                if (!c.shown) { continue; }
                total += i == C_STATUS ? llmin(c.width, kStatusMin) : c.width;
                ++count;
            }
            return total + (count > 1 ? (count - 1) * kCellGap : 0);
        };
        static const S32 kDropOrder[C_COUNT] = { C_SIGNUPS, C_RATE, C_CLOCK, C_STATUS, C_INWORLD };
        for (S32 i = 0; i < C_COUNT && needed() > avail; ++i)
        {
            l.cells[kDropOrder[i]].shown = false;
        }

        S32 x = strip.mLeft + kPad;
        S32 right = strip.mRight - kPad;
        static const S32 kLeftCells[3] = { C_INWORLD, C_RATE, C_SIGNUPS };
        for (S32 i : kLeftCells)
        {
            Cell& c = l.cells[i];
            if (!c.shown) { continue; }
            c.x = x;
            x += c.width + kCellGap;
            l.any = true;
        }
        if (l.cells[C_CLOCK].shown)
        {
            // at the right end; at the left when it is all there is
            Cell& c = l.cells[C_CLOCK];
            if (l.any || l.cells[C_STATUS].shown)
            {
                c.x = right - c.width;
                right = c.x - kCellGap;
            }
            else
            {
                c.x = x;
            }
            l.any = true;
        }
        if (l.cells[C_STATUS].shown)
        {
            Cell& c = l.cells[C_STATUS];
            c.x = x;
            c.width = llmin(c.width, right - x);
            c.value = fitText(med, c.value, c.width);
            l.statusHit = LLRect(x - kPad / 2, strip.mTop - 1, x + c.width + kPad / 2, strip.mBottom + 1);
            l.any = true;
        }

        // the notices panel: what is planned or open first, then the history, newest first
        if (rows > 0 && notices.getWidth() > 0 && full)
        {
            auto add = [&](const std::string& date, const std::string& title, const std::string& state, const LLColor4& color)
            {
                if ((S32)l.list.size() >= rows || title.empty()) { return; }
                for (const NoticeRow& have : l.list)
                {
                    if (have.title == title) { return; }
                }
                NoticeRow row;
                row.date = date;
                row.title = title;
                row.state = state;
                row.color = color;
                l.list.push_back(row);
            };
            if (status_ok)
            {
                for (const KVGridStatusData::Event& e : data.events)
                {
                    std::string state = oneLine(e.state);
                    LLStringUtil::replaceChar(state, '_', ' ');
                    if (!state.empty() && state[0] >= 'a' && state[0] <= 'z') { state[0] = (char)(state[0] - 'a' + 'A'); }
                    add(oneLine(e.when), oneLine(e.name), state, infoColor());
                }
            }
            if (notices_ok)
            {
                for (const KVGridStatusData::Notice& n : data.notices)
                {
                    const std::string state = n.steps.empty() ? std::string() : oneLine(n.steps.front().state);
                    add(oneLine(n.date), oneLine(n.title), state, stepColor(state));
                }
            }
            S32 date_w = 0;
            S32 state_w = 0;
            for (const NoticeRow& row : l.list)
            {
                date_w = llmax(date_w, sm->getWidth(row.date));
                state_w = llmax(state_w, sm->getWidth(row.state));
            }
            l.dateWidth = date_w;
            const S32 title_w = notices.getWidth() - 2 * kPad - date_w - 14 - state_w - 14;
            for (NoticeRow& row : l.list)
            {
                row.title = fitText(med, row.title, title_w);
            }
            if (!l.list.empty()) { l.noticesTitle = kvtr("RECENT NOTICES"); }
        }
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

// [S24] the strip and the notices panel, from the layout; nothing at all when there is nothing to show
void KVLoginLive::draw(const LLRect& strip, const LLRect& notices, S32 notice_rows, S32 mouse_x, S32 mouse_y)
{
    const S32 lvl = level();
    if (!sAttached || lvl <= 0 || strip.getWidth() <= 0 || strip.getHeight() <= 0)
    {
        if (sLayout.valid) { dropLayout(); }
        return;
    }

    static LLCachedControl<bool> h24(gSavedSettings, "Use24HourClock", true);
    const F64 now = LLTimer::getElapsedSeconds();
    const bool fresh = sFeedGot > 0.0 && now - sFeedGot < STALE_SECONDS;
    Layout& l = sLayout;
    if (!l.valid || l.strip != strip || l.notices != notices || l.rows != notice_rows || l.level != lvl || l.clock != sClock
        || l.feed != sFeedRevision || l.status != LLFloaterGridStatus::data().revision || l.fresh != fresh || l.h24 != (bool)h24)
    {
        buildLayout(strip, notices, notice_rows, lvl, fresh, h24);
    }
    if (!l.any && l.list.empty())
    {
        return;
    }

    LLColor4 a;
    LLColor4 b;
    themeColors(0, a, b, true);
    const LLColor4 glass = withAlpha(kGlass.get(), kGlassAlpha);
    const LLColor4 edge = withAlpha(kEdge, 0.22f);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* med = DXFont::getFontSansSerifMedium();
    DXFont* big = DXFont::getFontSansSerifBig();
    const S32 lh = llmax(sm->getLineHeight(), 10);

    if (l.any)
    {
        const S32 label_y = strip.mTop - 10;
        const S32 value_y = label_y - lh - 3 - big->getLineHeight() / 2;
        const Cell& status = l.cells[C_STATUS];

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(strip, glass, true);
        if (status.shown && l.statusHit.pointInRect(mouse_x, mouse_y))
        {
            dx_rect_2d(l.statusHit, withAlpha(a, 0.14f), true);
        }
        dx_rect_2d(strip, edge, false);
        if (status.shown)
        {
            fillCircle((F32)status.x + 4.f, (F32)label_y - (F32)lh * 0.5f, 3.5f, l.statusColor);
        }

        for (S32 i = 0; i < C_COUNT; ++i)
        {
            const Cell& c = l.cells[i];
            if (!c.shown) { continue; }
            const bool is_status = i == C_STATUS;
            sm->renderUTF8(c.label, 0, c.x + (is_status ? kDot : 0), label_y, kDim, DXFont::LEFT, DXFont::TOP);
            (is_status ? med : big)->renderUTF8(c.value, 0, c.x, value_y, kText, DXFont::LEFT, DXFont::VCENTER);
        }
    }

    if (!l.list.empty() && notice_rows > 0)
    {
        const LLRect& n = notices;
        const S32 head_h = lh + 14;
        const S32 row_h = (n.getHeight() - head_h - 6) / notice_rows;
        const bool hover = n.pointInRect(mouse_x, mouse_y);

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(n, glass, true);
        dx_line_2d(n.mLeft, n.mTop - head_h, n.mRight, n.mTop - head_h, edge);
        dx_rect_2d(n, hover ? withAlpha(a, 0.60f) : edge, false);
        fillCircle((F32)n.mLeft + 16.f, (F32)n.mTop - (F32)head_h * 0.5f, 3.f, a);

        sm->renderUTF8(l.noticesTitle, 0, n.mLeft + 26, n.mTop - head_h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
        S32 y = n.mTop - head_h - 3;
        for (const NoticeRow& row : l.list)
        {
            const S32 mid = y - row_h / 2;
            sm->renderUTF8(row.date, 0, n.mLeft + kPad, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
            med->renderUTF8(row.title, 0, n.mLeft + kPad + l.dateWidth + 14, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            sm->renderUTF8(row.state, 0, n.mRight - kPad, mid, row.color, DXFont::RIGHT, DXFont::VCENTER);
            y -= row_h;
        }
    }
}

// [S24] the grid status and the notices open the Grid Status window
bool KVLoginLive::handleClick(S32 x, S32 y)
{
    const Layout& l = sLayout;
    if (!sAttached || !l.valid)
    {
        return false;
    }
    const bool on_status = l.cells[C_STATUS].shown && l.statusHit.pointInRect(x, y);
    const bool on_notices = !l.list.empty() && l.notices.pointInRect(x, y);
    if (!on_status && !on_notices)
    {
        return false;
    }
    LLFloaterReg::showInstance("grid_status");
    return true;
}

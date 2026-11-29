/**
 * @file kvworldclock.h
 * @brief KV World Clock - standalone floater showing a grid of digital
 * clocks for SL Time plus a curated set of real-world cities, fired from
 * the S24 console ("worldclock" / "clock" / "time"). Every tile is built
 * entirely at runtime (same approach as KV Minesweeper's cell grid) since
 * the tile count/layout is just data (see buildZones()), not XUI. Local
 * time + DST per city comes from the Windows time zone database via
 * GetTimeZoneInformationForYear()/SystemTimeToTzSpecificLocalTime() - no
 * bundled tz data, always matches whatever the OS has.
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

#ifndef LL_KVWORLDCLOCK_H
#define LL_KVWORLDCLOCK_H

#include "llfloater.h"
#include "v4color.h"
#include <vector>
#include <string>

// +--------------------------------------------------------------------------+
// | KVFloaterWorldClock - SL Time and a set of real-world zones               |
// |                                                                          |
// | The floater owns the zone list and asks Windows for each zone's time     |
// | (daylight saving included); the look, the meeting planner and the input   |
// | are in the custom-drawn view in kvworldclock.cpp.                        |
// +--------------------------------------------------------------------------+
class KVFloaterWorldClock : public LLFloater
{
public:
    KVFloaterWorldClock(const LLSD& key);
    ~KVFloaterWorldClock();

    bool postBuild() override;
    void onOpen(const LLSD& key) override;

    struct ClockZone
    {
        std::string label;      // city/region shown on the tile
        std::wstring tzKeyName; // Windows registry time zone key, e.g. L"Tokyo Standard Time"
        bool featured = false;  // SL Time: shown large at the top
    };

    // [S24] one zone's time at a moment
    struct ZoneTime
    {
        bool ok = false;        // false when this OS does not know the zone: show "--:--"
        S32 year = 0, month = 0, day = 0, dow = 0, hour = 0, minute = 0, second = 0;
        S32 utcOffsetMin = 0;   // local minus UTC, daylight saving included
        bool dst = false;       // daylight saving in effect
    };

    const std::vector<ClockZone>& zones() const { return mZones; }
    const ZoneTime& zoneTime(size_t index) const { return mTimes[index]; }
    const ZoneTime& pcTime() const { return mPcTime; }

    // the window height that shows every block at this width in the full or the compact layout, so the window can
    // open without cutting any off and follow the compact switch
    S32 idealHeight(S32 width, bool compact) const;

    // grows or shrinks the window downward by dh pixels, its top edge staying put
    void resizeBy(S32 dh);

    // [S24] recomputes every zone's time for "now" plus planMin minutes (the meeting planner shifts all of them
    // together). Cheap enough to call once a second and whenever the plan changes.
    void refresh(S32 planMin);

private:
    void buildZones();
    bool zoneTimeFor(const std::wstring& tzKeyName, S32 planMin, ZoneTime& out) const;

    std::vector<ClockZone> mZones;
    std::vector<ZoneTime> mTimes;
    ZoneTime mPcTime;
};

#endif // LL_KVWORLDCLOCK_H

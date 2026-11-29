/**
 * @file llfloatergridstatus.h
 * @brief Grid status floater - uses an embedded web browser to show Grid status info
 *
 * $LicenseInfo:firstyear=2009&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2017, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#ifndef LL_LLFLOATERGRIDSTATUS_H
#define LL_LLFLOATERGRIDSTATUS_H

#include "llfloater.h"
#include "llframetimer.h"

#include <map>
#include <string>
#include <vector>

// [S24] what the status site said, kept for the window (kvgridstatus.cpp) to draw; filled on the main thread
struct KVGridStatusData
{
    struct Step { std::string when; std::string state; std::string text; };
    struct Notice { std::string title; std::string date; std::vector<Step> steps; };
    struct Service { std::string name; std::string state; };
    struct Group { std::string name; std::vector<Service> services; };
    struct Event { std::string name; std::string state; std::string when; std::string text; };

    std::string indicator;          // none, minor, major, critical, maintenance
    std::string description;
    std::string updated;            // the status page's own time, Second Life time
    std::vector<Group> groups;
    std::vector<Event> events;      // open incidents and planned maintenance
    std::vector<Notice> notices;    // the history feed, newest first
    bool haveSummary = false;
    bool haveNotices = false;
    bool summaryFailed = false;
    bool noticesFailed = false;
    U32 revision = 0;
};

// [S24] The Grid Status window: no web page, the status site's own data drawn by KVGridStatusView.
// The toolbar button still flashes when a notice is new or has changed.
class LLFloaterGridStatus : public LLFloater
{
public:
    LLFloaterGridStatus(const LLSD& key);

    void onOpen(const LLSD& key) override;
    void draw() override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;

    // the toolbar flash check, every GridStatusUpdateDelay seconds
    static bool checkGridStatusRSS();
    static void startGridStatusTimer();
    // fetch the services and the notices now
    static void refresh();
    static const KVGridStatusData& data() { return sData; }

private:
    static void getGridStatusRSSCoro();
    static void getSummaryCoro();

    static KVGridStatusData sData;
    static std::map<std::string, std::string> sItemsMap;
    static bool sIsFirstUpdate;

    LLFrameTimer mRefreshTimer;
};

#endif  // LL_LLFLOATERGRIDSTATUS_H

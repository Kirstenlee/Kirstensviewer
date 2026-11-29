/**
 * @file llfloatergridstatus.cpp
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

#include "llviewerprecompiledheaders.h"

#include "llfloatergridstatus.h"

#include "llcallbacklist.h"
#include "llcorehttputil.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llhttpconstants.h"
#include "lltoolbarview.h"
#include "llviewercontrol.h"
#include "llxmltree.h"

KVGridStatusData LLFloaterGridStatus::sData;
std::map<std::string, std::string> LLFloaterGridStatus::sItemsMap;
bool LLFloaterGridStatus::sIsFirstUpdate = true;

namespace
{
    const char* const SUMMARY_URL = "https://status.secondlifegrid.net/api/v2/summary.json";

    // [S24] the viewer's ordinary certificate handling: a failed check shows nothing, never an unchecked answer
    LLSD fetch(const std::string& url, bool raw, bool& ok)
    {
        LLCore::HttpRequest::policy_t policy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
        LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t adapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("KVGridStatus", policy);
        LLCore::HttpRequest::ptr_t request = std::make_shared<LLCore::HttpRequest>();
        LLCore::HttpOptions::ptr_t options = std::make_shared<LLCore::HttpOptions>();
        LLCore::HttpHeaders::ptr_t headers = std::make_shared<LLCore::HttpHeaders>();
        options->setFollowRedirects(true);
        const LLSD result = raw ? adapter->getRawAndSuspend(request, url, options, headers)
                                : adapter->getJsonAndSuspend(request, url, options, headers);
        ok = (bool)LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS]);
        return result;
    }

    // "2026-11-25T13:54:15.920-08:00" shown as the site wrote it, which is Second Life time
    std::string stamp(const std::string& iso)
    {
        static const char* const kMonth[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
        if (iso.size() < 16) { return iso; }
        const S32 month = atoi(iso.substr(5, 2).c_str());
        const S32 day = atoi(iso.substr(8, 2).c_str());
        if (month < 1 || month > 12) { return iso; }
        return llformat("%d %s ", day, kMonth[month - 1]) + iso.substr(11, 5) + " SLT";
    }

    // the feed's little pieces of HTML as plain words
    std::string plain(const std::string& html)
    {
        std::string out;
        bool tag = false;
        for (char c : html)
        {
            if (c == '<') { tag = true; }
            else if (c == '>') { tag = false; }
            else if (!tag) { out += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c; }
        }
        static const char* const kEntities[][2] = { { "&nbsp;", " " }, { "&quot;", "\"" }, { "&#39;", "'" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&amp;", "&" } };
        for (const auto& e : kEntities) { LLStringUtil::replaceString(out, e[0], e[1]); }
        LLStringUtil::trim(out);
        return out;
    }

    std::string between(const std::string& s, const std::string& open, const std::string& close, size_t& from)
    {
        const size_t a = s.find(open, from);
        if (a == std::string::npos) { return std::string(); }
        const size_t b = s.find(close, a + open.size());
        if (b == std::string::npos) { return std::string(); }
        from = b + close.size();
        return s.substr(a + open.size(), b - a - open.size());
    }

    // one notice's content: a paragraph per step, "<small>time</small><br><strong>State</strong> - words"
    std::vector<KVGridStatusData::Step> steps(const std::string& content)
    {
        std::vector<KVGridStatusData::Step> out;
        size_t at = 0;
        while (out.size() < 20)
        {
            const std::string para = between(content, "<p>", "</p>", at);
            if (para.empty()) { break; }
            size_t in = 0;
            KVGridStatusData::Step step;
            step.when = plain(between(para, "<small>", "</small>", in));
            LLStringUtil::replaceString(step.when, " PST", " SLT");
            LLStringUtil::replaceString(step.when, " PDT", " SLT");
            step.state = plain(between(para, "<strong>", "</strong>", in));
            std::string words = plain(para.substr(in));
            if (words.size() > 2 && words.compare(0, 2, "- ") == 0) { words = words.substr(2); }
            step.text = words;
            if (!step.state.empty()) { out.push_back(step); }
        }
        return out;
    }
}

LLFloaterGridStatus::LLFloaterGridStatus(const LLSD& key)
    : LLFloater(key)
{
}

void LLFloaterGridStatus::onOpen(const LLSD& key)
{
    mRefreshTimer.reset();
    refresh();
}

void LLFloaterGridStatus::draw()
{
    // an open window keeps itself current
    const F32 delay = llmax(30.f, gSavedSettings.getF32("GridStatusUpdateDelay"));
    if (mRefreshTimer.getElapsedTimeF32() > delay)
    {
        mRefreshTimer.reset();
        refresh();
    }
    LLFloater::draw();
}

bool LLFloaterGridStatus::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    LLFloater::handleScrollWheel(x, y, clicks);
    return true;
}

// static
void LLFloaterGridStatus::refresh()
{
    LLCoros::instance().launch("LLFloaterGridStatus::getSummaryCoro", &LLFloaterGridStatus::getSummaryCoro);
    LLCoros::instance().launch("LLFloaterGridStatus::getGridStatusRSSCoro", &LLFloaterGridStatus::getGridStatusRSSCoro);
}

// static
void LLFloaterGridStatus::startGridStatusTimer()
{
    checkGridStatusRSS();
    doPeriodically(boost::bind(&LLFloaterGridStatus::checkGridStatusRSS), gSavedSettings.getF32("GridStatusUpdateDelay"));
}

// static
bool LLFloaterGridStatus::checkGridStatusRSS()
{
    if (gToolBarView->hasCommand(LLCommandId("gridstatus")))
    {
        LLCoros::instance().launch("LLFloaterGridStatus::getGridStatusRSSCoro", &LLFloaterGridStatus::getGridStatusRSSCoro);
    }
    return false;
}

// static
void LLFloaterGridStatus::getSummaryCoro()
{
    bool ok = false;
    const LLSD result = fetch(SUMMARY_URL, false, ok);
    if (!ok || !result.has("components"))
    {
        sData.summaryFailed = true;
        ++sData.revision;
        return;
    }
    sData.summaryFailed = false;
    sData.haveSummary = true;
    sData.indicator = result["status"]["indicator"].asString();
    sData.description = result["status"]["description"].asString();
    sData.updated = stamp(result["page"]["updated_at"].asString());

    // components that are groups first, then each service into its group
    const LLSD& components = result["components"];
    std::vector<KVGridStatusData::Group> groups;
    std::map<std::string, size_t> index;
    for (LLSD::array_const_iterator it = components.beginArray(); it != components.endArray(); ++it)
    {
        if (!(*it)["group"].asBoolean()) { continue; }
        index[(*it)["id"].asString()] = groups.size();
        KVGridStatusData::Group g;
        g.name = (*it)["name"].asString();
        groups.push_back(g);
    }
    KVGridStatusData::Group other;
    other.name = "Other services";
    for (LLSD::array_const_iterator it = components.beginArray(); it != components.endArray(); ++it)
    {
        if ((*it)["group"].asBoolean()) { continue; }
        KVGridStatusData::Service service;
        service.name = (*it)["name"].asString();
        service.state = (*it)["status"].asString();
        auto found = index.find((*it)["group_id"].asString());
        if (found != index.end()) { groups[found->second].services.push_back(service); }
        else { other.services.push_back(service); }
    }
    if (!other.services.empty()) { groups.push_back(other); }
    sData.groups = groups;

    sData.events.clear();
    for (const char* kind : { "incidents", "scheduled_maintenances" })
    {
        const LLSD& list = result[kind];
        for (LLSD::array_const_iterator it = list.beginArray(); it != list.endArray(); ++it)
        {
            KVGridStatusData::Event e;
            e.name = (*it)["name"].asString();
            e.state = (*it)["status"].asString();
            const std::string when = (*it).has("scheduled_for") ? (*it)["scheduled_for"].asString() : (*it)["created_at"].asString();
            e.when = stamp(when);
            e.text = plain((*it)["incident_updates"][0]["body"].asString());
            sData.events.push_back(e);
        }
    }
    ++sData.revision;
}

// static
void LLFloaterGridStatus::getGridStatusRSSCoro()
{
    bool ok = false;
    const LLSD result = fetch(gSavedSettings.getString("GridStatusRSS"), true, ok);

    const std::string fullpath = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "grid_status_rss.xml");
    if (ok && !gSavedSettings.getBOOL("TestGridStatusRSSFromFile"))
    {
        const LLSD::Binary& raw = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS_RAW].asBinary();
        llofstream out(fullpath.c_str(), std::ios::trunc);
        if (out.is_open())
        {
            out << std::string(raw.begin(), raw.end());
            out.close();
        }
    }

    LLXmlTree tree;
    if ((!ok && !gSavedSettings.getBOOL("TestGridStatusRSSFromFile")) || !tree.parseFile(fullpath) || !tree.getRoot())
    {
        sData.noticesFailed = true;
        ++sData.revision;
        return;
    }

    bool new_entries = false;
    std::vector<KVGridStatusData::Notice> notices;
    LLXmlTreeNode* root = tree.getRoot();
    for (LLXmlTreeNode* item = root->getChildByName("entry"); item; item = root->getNextNamedChild())
    {
        LLXmlTreeNode* id_node = item->getChildByName("id");
        LLXmlTreeNode* updated_node = item->getChildByName("updated");
        if (!id_node || !updated_node)
        {
            continue;
        }
        const std::string guid = id_node->getContents();
        const std::string date = updated_node->getContents();
        auto known = sItemsMap.find(guid);
        if (known == sItemsMap.end() || known->second != date) { new_entries = true; }
        sItemsMap[guid] = date;

        if (notices.size() < 15)
        {
            KVGridStatusData::Notice notice;
            LLXmlTreeNode* title = item->getChildByName("title");
            LLXmlTreeNode* content = item->getChildByName("content");
            notice.title = title ? plain(title->getContents()) : std::string();
            notice.date = stamp(date);
            if (content) { notice.steps = steps(content->getContents()); }
            notices.push_back(notice);
        }
    }
    sData.notices = notices;
    sData.haveNotices = true;
    sData.noticesFailed = false;
    ++sData.revision;

    if (new_entries && !sIsFirstUpdate)
    {
        gToolBarView->flashCommand(LLCommandId("gridstatus"), true);
    }
    sIsFirstUpdate = false;
}

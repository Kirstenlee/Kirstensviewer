/**
 * @file kvlandtabs.cpp
 * @brief S24 About Land: a tab for each of several parcels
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

#include "kvlandtabs.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "krlvhandler.h"        // KRLV_TOUCHPOINT: @showloc, see krlv/README.md
#include "llagent.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llnotifications.h"
#include "llparcel.h"
#include "llselectmgr.h"
#include "lltooltip.h"
#include "llviewercontrol.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llworld.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 About Land: parcel tabs                                              |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVLandTabs> r("kv_land_tabs");

namespace
{
    using namespace kvui;

    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kGo(0.24f, 0.86f, 0.59f, 1.f);

    const S32 MAX_PLOTS = 8;
    const S32 STRIP_H = 22;
    const F32 NO_REPLY_SECONDS = 10.f;
    const char* const SETTING = "KVLandTabs";

    // confirmations that act on whatever parcel is selected when they are answered: none may outlive its parcel
    const char* const kConfirmations[] = {
        "ReleaseLandWarning", "ReclaimLandWarning", "ConfirmLandBuy", "DeedLandToGroup", "DeedLandToGroupWithContribution", "LandBuyPass", "JoinLandWarning",
        "LandDivideWarning", "ReturnObjectsDeededToGroup", "ReturnObjectsOwnedByUser", "ReturnObjectsOwnedBySelf",
        "ReturnObjectsNotOwnedByGroup", "ReturnObjectsNotOwnedBySelf", "ReturnObjectsNotOwnedByUser" };

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }
    bool locationHidden() { return gKRlv.isRestricted("showloc"); }
    bool reachable(U64 handle) { return LLWorld::getInstance()->getRegionFromHandle(handle) != nullptr; }

    // "Teleport There": the window shuts on any teleport, so it is opened again on arrival
    boost::signals2::connection sArrival;
}

KVLandTabs::KVLandTabs(const Params& p)
    : LLView(p)
{
    load();
}

void KVLandTabs::load()
{
    mPlots.clear();
    const LLSD stored = gSavedPerAccountSettings.getLLSD(SETTING);
    for (LLSD::array_const_iterator it = stored.beginArray(); it != stored.endArray() && (S32)mPlots.size() < MAX_PLOTS; ++it)
    {
        Plot plot;
        plot.handle = std::strtoull((*it)["handle"].asString().c_str(), nullptr, 10);
        plot.region = (*it)["region"].asString();
        plot.name = (*it)["name"].asString();
        plot.point.set((*it)["x"].asReal(), (*it)["y"].asReal(), (*it)["z"].asReal());
        plot.local_id = (*it)["local"].asInteger();
        plot.area = (*it)["area"].asInteger();
        if (plot.handle) { mPlots.push_back(plot); }
    }
}

void KVLandTabs::save() const
{
    LLSD stored = LLSD::emptyArray();
    for (const Plot& plot : mPlots)
    {
        LLSD entry;
        entry["handle"] = llformat("%llu", (unsigned long long)plot.handle);
        entry["region"] = plot.region;
        entry["name"] = plot.name;
        entry["x"] = plot.point.mdV[VX];
        entry["y"] = plot.point.mdV[VY];
        entry["z"] = plot.point.mdV[VZ];
        entry["local"] = plot.local_id;
        entry["area"] = plot.area;
        stored.append(entry);
    }
    gSavedPerAccountSettings.setLLSD(SETTING, stored);
}

S32 KVLandTabs::findPlot(U64 handle, S32 local_id) const
{
    for (S32 i = 0; i < (S32)mPlots.size(); ++i)
    {
        if (mPlots[i].handle == handle && mPlots[i].local_id == local_id) { return i; }
    }
    return -1;
}

void KVLandTabs::opened()
{
    mWaiting = false;
    mFar = -1;
    mAdd = true;
    showPages(true);
}

// [S24] the pages go entirely: nothing on them can be pressed, and nothing stale can be read
void KVLandTabs::showPages(bool show)
{
    if (mPages.isDead())
    {
        LLFloater* floater = getParentByType<LLFloater>();
        LLView* found = floater ? floater->findChild<LLView>("landtab") : nullptr;
        if (found) { mPages = found->getHandle(); }
    }
    LLView* pages = mPages.get();
    if (pages && pages->getVisible() != show) { pages->setVisible(show); }
}

bool KVLandTabs::settled(Plot& plot) const
{
    LLViewerParcelMgr* mgr = LLViewerParcelMgr::getInstance();
    if (mgr->selectionEmpty() || !mgr->selectionDataArrived()) { return false; }
    LLParcelSelectionHandle selection = mgr->getFloatingParcelSelection();
    const LLParcel* parcel = selection.notNull() ? selection->getParcel() : nullptr;
    LLViewerRegion* region = mgr->getSelectionRegion();
    if (!parcel || !region || parcel->getLocalID() <= 0) { return false; }
    // the answer must cover the place asked about: a late answer to an earlier request does not
    const LLVector3d asked = mgr->getRequestPoint();
    LLVector3d low, high;
    mgr->getSelection(low, high);
    if (asked.mdV[VX] < low.mdV[VX] - 4.0 || asked.mdV[VX] > high.mdV[VX] + 4.0
        || asked.mdV[VY] < low.mdV[VY] - 4.0 || asked.mdV[VY] > high.mdV[VY] + 4.0)
    {
        return false;
    }
    if (LLWorld::getInstance()->getRegionFromPosGlobal(asked) != region) { return false; }
    plot.handle = region->getHandle();
    plot.region = region->getName();
    plot.name = parcel->getName();
    plot.point = asked;
    plot.point.mdV[VZ] = gAgent.getPositionGlobal().mdV[VZ];
    plot.local_id = parcel->getLocalID();
    plot.area = parcel->getArea();
    return true;
}

void KVLandTabs::remember(const Plot& plot, bool add)
{
    const S32 known = findPlot(plot.handle, plot.local_id);
    if (known >= 0)
    {
        if (mPlots[known].name != plot.name || mPlots[known].area != plot.area)
        {
            mPlots[known].name = plot.name;
            mPlots[known].area = plot.area;
            save();
        }
    }
    else if (add && (S32)mPlots.size() < MAX_PLOTS)
    {
        mPlots.push_back(plot);
        save();
    }
}

void KVLandTabs::request(const LLVector3d& point, U64 handle, S32 index)
{
    LLFloater* floater = getParentByType<LLFloater>();
    if (!floater) { return; }

    // 1. a field being typed in saves itself to the parcel still selected
    if (gFocusMgr.childHasKeyboardFocus(floater)) { gFocusMgr.setKeyboardFocus(nullptr); }
    // 2. nothing opened for that parcel may stay open
    for (const char* name : kConfirmations) { LLNotifications::instance().cancelByName(name); }
    floater->closeDependentFloaters();
    for (const char* name : { "buy_land", "sell_land", "group_picker", "avatar_picker", "ban_duration", "experience_search" })
    {
        LLFloaterReg::hideInstance(name);
    }
    LLSelectMgr::getInstance()->unhighlightAll();
    // 3. clear first: a plain re-selection would keep the old parcel's details while pointing at the new region
    showPages(false);
    LLViewerParcelMgr* mgr = LLViewerParcelMgr::getInstance();
    mgr->deselectLand();
    mgr->selectParcelAt(point);

    mPoint = mgr->getRequestPoint();
    mHandle = handle;
    mPending = index;
    mWaiting = true;
    mFar = -1;
    mAsked.reset();
}

void KVLandTabs::choose(S32 index)
{
    if (index < 0 || index >= (S32)mPlots.size()) { return; }
    const Plot plot = mPlots[index];
    mAdd = false;
    if (!reachable(plot.handle))
    {
        mFar = index;
        mWaiting = false;
        showPages(false);
        return;
    }
    request(plot.point, plot.handle, index);
}

void KVLandTabs::update()
{
    if (mFar >= (S32)mPlots.size()) { mFar = -1; }
    // someone else chose land meanwhile (a click in the world): follow it
    const bool elsewhere = mWaiting && (LLViewerParcelMgr::getInstance()->getRequestPoint() - mPoint).magVecSquared() > 1.0;
    if (elsewhere) { mWaiting = false; }

    Plot now;
    const bool have = settled(now);
    if (mWaiting)
    {
        const bool right = have && now.handle == mHandle
            && (mPending < 0 || mPending >= (S32)mPlots.size() || mPlots[mPending].local_id == now.local_id);
        if (right)
        {
            mWaiting = false;
            if (mPending >= 0 && mPending < (S32)mPlots.size()) { now.point = mPlots[mPending].point; }
            remember(now, mAdd);
            mAdd = false;
        }
    }
    else if (have && mFar < 0)
    {
        remember(now, mAdd);
        mAdd = false;
    }
    showPages(!mWaiting && mFar < 0);
}

void KVLandTabs::draw()
{
    update();

    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const S32 W = getRect().getWidth(), H = getRect().getHeight();
    TextList text;
    mHits.clear();

    auto plain = [&]() { gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE); };
    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action action, S32 index, const std::string& tip) { mHits.push_back({ rc, action, index, tip }); };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, Action action, S32 index, const std::string& tip)
    {
        const bool hov = over(rc);
        plain();
        dx_rect_2d(rc, on ? withAlpha(accent, 0.26f) : (hov ? withAlpha(accent, 0.16f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
        dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
                on || hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        hit(rc, action, index, tip);
    };

    // which tab is in use: always read from the parcel really selected, never from what was clicked
    Plot now;
    const S32 active = mFar >= 0 ? mFar : (mWaiting ? mPending : (settled(now) ? findPlot(now.handle, now.local_id) : -1));

    const bool hidden = locationHidden();
    const S32 add_w = 64;
    const S32 room = W - 8 - add_w - 8;
    const S32 count = (S32)mPlots.size();
    const S32 width = count ? std::min(150, (room - (count - 1) * 3) / count) : 0;
    S32 x = 4;
    for (S32 i = 0; i < count; ++i)
    {
        const Plot& plot = mPlots[i];
        const LLRect rc(x, H, x + width, H - STRIP_H);
        const bool lit = i == active, near_enough = reachable(plot.handle);
        const bool hov = over(rc);
        plain();
        dx_rect_2d(rc, lit ? withAlpha(accent, 0.26f) : (hov ? withAlpha(accent, 0.14f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
        dx_rect_2d(rc, lit || hov ? withAlpha(accent, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
        // a filled dot: in reach; a ring: too far to read or change
        fillCircle((F32)rc.mLeft + 8.f, (F32)(rc.mTop + rc.mBottom) / 2.f, 3.5f, near_enough ? kGo : withAlpha(kDim, 0.35f));
        const std::string label = hidden ? kvtr("(hidden)") : (plot.name.empty() ? plot.region : plot.name);
        addText(text, fitText(sm, label, width - 32), sm, rc.mLeft + 15, (rc.mTop + rc.mBottom) / 2, lit ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        const LLRect close(rc.mRight - 15, rc.mTop - 3, rc.mRight - 2, rc.mBottom + 3);
        addText(text, "x", sm, (close.mLeft + close.mRight) / 2, (close.mTop + close.mBottom) / 2, over(close) ? kText : withAlpha(kDim, 0.6f),
                LLFontDX::HCENTER, LLFontDX::VCENTER);
        hit(close, A_CLOSE, i, kvtr("Close this tab"));
        hit(rc, A_PLOT, i, hidden ? std::string() : plot.name + ", " + plot.region + llformat("  %d m\xC2\xB2", plot.area));
        x += width + 3;
    }
    if (count < MAX_PLOTS)
    {
        chip(LLRect(x + 2, H, x + 2 + add_w, H - STRIP_H), kvtr("+ ADD"), false, A_ADD, 0, kvtr("Add the parcel you are standing on"));
    }

    // in place of the pages: a distant parcel, or one being fetched
    if (mFar >= 0 || mWaiting)
    {
        const LLRect card(40, H - STRIP_H - 40, W - 40, H - STRIP_H - 220);
        plain();
        dx_rect_2d(card, LLColor4(1.f, 1.f, 1.f, 0.03f), true);
        dx_rect_2d(card, withAlpha(accent, 0.4f), false);
        const S32 left = card.mLeft + 18, inner = card.getWidth() - 36;
        S32 y = card.mTop - 24;
        auto line = [&](const std::string& s, LLFontDX* font, const LLColor4& color)
        {
            addText(text, fitText(font, s, inner), font, left, y, color, LLFontDX::LEFT, LLFontDX::VCENTER);
            y -= 22;
        };
        if (mFar >= 0)
        {
            const Plot& plot = mPlots[mFar];
            line(hidden ? kvtr("(location hidden)") : plot.name, bold, kText);
            line(hidden ? std::string() : plot.region + llformat("   %d m\xC2\xB2", plot.area), sm, kText);
            const LinkLayout why = layoutLinked(sm, kvtr("You are not in or next to this region, so this parcel cannot be read or changed from here. These are the details from your last visit."), inner);
            for (const LinkSeg& seg : why.segs) { addText(text, seg.text, sm, left + seg.x, y - seg.line * 22, kDim, LLFontDX::LEFT, LLFontDX::VCENTER); }
            y -= why.lines * 22;
            if (!hidden)
            {
                chip(LLRect(left, card.mBottom + 40, left + 110, card.mBottom + 16), kvtr("TELEPORT THERE"), false, A_TELEPORT, mFar, kvtr("Teleport to this parcel"));
                chip(LLRect(left + 116, card.mBottom + 40, left + 226, card.mBottom + 16), kvtr("SHOW ON MAP"), false, A_MAP, mFar, kvtr("Show on the World Map"));
            }
        }
        else
        {
            const bool slow = mAsked.getElapsedTimeF32() > NO_REPLY_SECONDS;
            Plot found;
            const bool changed = slow && settled(found) && found.handle == mHandle;
            line(changed ? kvtr("This land has changed since your last visit.") : (slow ? kvtr("No answer from the region yet.") : kvtr("Fetching this parcel...")), bold, kText);
            line(changed ? kvtr("It may have been split, joined or replaced.") : kvtr("Nothing can be changed until it arrives."), sm, kDim);
            if (changed)
            {
                chip(LLRect(left, card.mBottom + 40, left + 150, card.mBottom + 16), kvtr("SHOW WHAT IS THERE"), false, A_ACCEPT, mPending,
                     kvtr("Show the parcel now at this place and point the tab at it"));
            }
            else if (slow)
            {
                chip(LLRect(left, card.mBottom + 40, left + 90, card.mBottom + 16), kvtr("ASK AGAIN"), false, A_RETRY, mPending, kvtr("Ask the region again"));
            }
        }
    }

    flushText(text);
    LLView::draw();
}

void KVLandTabs::press(const Hit& h)
{
    const bool valid = h.index >= 0 && h.index < (S32)mPlots.size();
    switch (h.action)
    {
    case A_PLOT:
        choose(h.index);
        break;
    case A_CLOSE:
        if (valid)
        {
            mPlots.erase(mPlots.begin() + h.index);
            save();
            // the numbering has changed: nothing waited for may be matched against another tab
            mPending = -1;
            mFar = -1;
            mAdd = false;
        }
        break;
    case A_ADD:
    {
        const LLVector3d here = gAgent.getPositionGlobal();
        if (LLViewerRegion* region = gAgent.getRegion())
        {
            request(here, region->getHandle(), -1);
            mAdd = true;
        }
        break;
    }
    case A_TELEPORT:
        if (valid && !locationHidden())
        {
            const Plot plot = mPlots[h.index];
            sArrival.disconnect();
            sArrival = LLViewerParcelMgr::getInstance()->setTeleportFinishedCallback([plot](const LLVector3d&, const bool&)
            {
                sArrival.disconnect();
                LLFloater* floater = LLFloaterReg::showInstance("about_land");
                KVLandTabs* view = floater ? floater->findChild<KVLandTabs>("land_tabs") : nullptr;
                if (!view) { return; }
                const S32 index = view->findPlot(plot.handle, plot.local_id);
                if (index >= 0) { view->choose(index); }
            });
            gAgent.teleportViaLocation(plot.point);
        }
        break;
    case A_MAP:
        if (valid && !locationHidden())
        {
            if (LLFloaterWorldMap* map = LLFloaterWorldMap::getInstance())
            {
                map->trackLocation(mPlots[h.index].point);
                LLFloaterReg::showInstance("world_map", "center");
            }
        }
        break;
    case A_ACCEPT:
    {
        Plot found;
        if (settled(found))
        {
            if (valid) { mPlots[h.index] = found; save(); }
            mWaiting = false;
        }
        break;
    }
    case A_RETRY:
        request(mPoint, mHandle, h.index);
        break;
    }
}

bool KVLandTabs::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (h.rect.pointInRect(x, y))
        {
            const Hit chosen = h;
            press(chosen);
            return true;
        }
    }
    return false;
}

bool KVLandTabs::handleHover(S32 x, S32 y, MASK mask)
{
    mInside = true;
    mMouseX = x;
    mMouseY = y;
    return LLView::handleHover(x, y, mask);
}

void KVLandTabs::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVLandTabs::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (h.rect.pointInRect(x, y) && !h.tip.empty())
        {
            LLRect screen;
            localRectToScreen(h.rect, &screen);
            LLToolTip::Params params;
            params.message = h.tip;
            params.sticky_rect = screen;
            LLToolTipMgr::instance().show(params);
            return true;
        }
    }
    return LLView::handleToolTip(x, y, mask);
}

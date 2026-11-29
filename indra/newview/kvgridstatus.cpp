/**
 * @file kvgridstatus.cpp
 * @brief S24 Grid Status: the status data drawn natively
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

#include "kvgridstatus.h"
#include "kvlang.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llfloatergridstatus.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "llviewercontrol.h"
#include "llweb.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVGridStatusView> r("kv_gridstatus_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kOk(0.24f, 0.86f, 0.59f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);
    const LLColor4 kInfo(0.416f, 0.659f, 1.f, 1.f);

    const char* const STATUS_PAGE = "https://status.secondlifegrid.net/";

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }

    struct Kind { const char* word; LLColor4 color; S32 rank; };
    Kind kindOf(const std::string& state)
    {
        if (state == "operational") { return { KVTR_NOOP("Working"), kOk, 0 }; }
        if (state == "under_maintenance") { return { KVTR_NOOP("Maintenance"), kInfo, 1 }; }
        if (state == "degraded_performance") { return { KVTR_NOOP("Slow"), kWarn, 2 }; }
        if (state == "partial_outage") { return { KVTR_NOOP("Partly down"), kWarn, 3 }; }
        if (state == "major_outage") { return { KVTR_NOOP("Down"), kBad, 4 }; }
        return { KVTR_NOOP("Unknown"), kMute, 2 };
    }

    LLColor4 stepColor(const std::string& state)
    {
        if (state == "Completed" || state == "Resolved") { return kOk; }
        if (state == "Scheduled") { return kDim; }
        if (state == "Investigating" || state == "Identified") { return kWarn; }
        return kInfo;
    }

    std::vector<std::string> wrap(const LLFontDX* font, const std::string& text, S32 width)
    {
        return kvui::wrapUtf8(font, text, width);
    }
}

void KVGridStatusView::draw()
{
    const KVGridStatusData& data = LLFloaterGridStatus::data();
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    TextList text;
    mHits.clear();

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action a, S32 index, const std::string& key)
    {
        Hit h;
        h.rect = rc;
        h.action = a;
        h.index = index;
        h.key = key;
        mHits.push_back(h);
    };
    auto box = [&](const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, Action a, S32 index)
    {
        const bool hov = over(rc);
        box(rc, on ? withAlpha(accent, 0.24f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)),
            on || hov ? withAlpha(accent, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f));
        addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, on || hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        hit(rc, a, index, std::string());
    };

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    S32 y = H - pad;
    {
        const S32 h = lh + 12;
        addText(text, "S24 " + kvtr("GRID STATUS"), bold, pad, y - h / 2, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(themeIndex());
        const S32 w = sm->getWidth(disp) + 18;
        chip(LLRect(W - pad - w, y, W - pad, y - h), disp, false, A_DISP, 0);
        y -= h + 8;
    }

    // the verdict, in the site's own words
    {
        LLColor4 c = kMute;
        std::string head = kvtr("Checking the grid..."), sub = kvtr("Asking status.secondlifegrid.net"), mark = "?";
        if (data.haveSummary)
        {
            head = data.description;
            mark = data.indicator == "none" ? "OK" : "!";
            c = data.indicator == "none" ? kOk : (data.indicator == "maintenance" ? kInfo : (data.indicator == "minor" ? kWarn : kBad));
            std::string affected;
            S32 total = 0, bad = 0;
            for (const auto& g : data.groups)
            {
                for (const auto& s : g.services)
                {
                    ++total;
                    if (s.state != "operational") { ++bad; affected += (affected.empty() ? "" : ", ") + s.name; }
                }
            }
            sub = bad ? affected : (total == 1 ? kvtr("1 service checked") : kvtrf("[COUNT] services checked", { { "[COUNT]", llformat("%d", total) } }));
        }
        else if (data.summaryFailed) { head = kvtr("The status could not be read"); sub = kvtr("Use the button below for the full page."); c = kWarn; mark = "!"; }
        const S32 big_h = std::max(big->getLineHeight(), lh);
        const S32 h = big_h + lh + 20;
        const LLRect rc(pad, y, W - pad, y - h);
        box(rc, mix(kGlass, c, 0.14f), c);
        const F32 cx = (F32)rc.mLeft + 26.f, cy = (F32)(rc.mTop + rc.mBottom) / 2.f;
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        fillCircle(cx, cy, 15.f, c, 24);
        fillCircle(cx, cy, 13.f, mix(kGlass, c, 0.14f), 24);
        addText(text, mark, bold, (S32)cx, (S32)cy, c, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(text, fitText(big, head, rc.getWidth() - 62), big, rc.mLeft + 52, rc.mTop - 8, kText, LLFontDX::LEFT, LLFontDX::TOP);
        addText(text, fitText(sm, sub, rc.getWidth() - 62), sm, rc.mLeft + 52, rc.mTop - 10 - big_h, kDim, LLFontDX::LEFT, LLFontDX::TOP);
        y -= h + 8;
    }
    // tabs and refresh
    {
        const S32 h = lh + 12;
        S32 x = pad;
        const char* const names[2] = { KVTR_NOOP("SERVICES"), KVTR_NOOP("RECENT NOTICES") };
        for (S32 i = 0; i < 2; ++i)
        {
            const std::string& name = kvtr(names[i]);
            const S32 w = sm->getWidth(name) + 22;
            chip(LLRect(x, y, x + w, y - h), name, mTab == i, A_TAB, i);
            x += w + 4;
        }
        const S32 w = sm->getWidth(kvtr("REFRESH")) + 18;
        chip(LLRect(W - pad - w, y, W - pad, y - h), kvtr("REFRESH"), false, A_REFRESH, 0);
        y -= h + 8;
    }

    const S32 foot = lh + 22;
    const LLRect area(pad, y, W - pad, foot + 6);
    flushText(text);

    // the list, scrolled and clipped
    {
        LLLocalClipRect clip(area);
        mPage = area.getHeight();
        mScroll = llclamp(mScroll, 0, std::max(0, mContent - mPage));
        S32 cy = area.mTop + mScroll;
        const S32 start = cy;
        const S32 left = area.mLeft, right = area.mRight;
        const S32 row = lh + 14;

        auto onScreen = [&](S32 top, S32 height) { return top - height < area.mTop && top > area.mBottom; };
        auto clickable = [&](const LLRect& rc, const std::string& key)
        {
            LLRect shown = rc;
            shown.intersectWith(area);
            if (shown.getHeight() > 2) { hit(shown, A_OPEN, 0, key); }
        };
        auto arrow = [&](F32 x, F32 mid, bool open)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            gDX.begin(LLRender::TRIANGLES);
            gDX.color4fv(kDim.mV);
            if (open) { gDX.vertex2f(x - 4.f, mid + 2.f); gDX.vertex2f(x + 4.f, mid + 2.f); gDX.vertex2f(x, mid - 3.f); }
            else { gDX.vertex2f(x - 2.f, mid + 4.f); gDX.vertex2f(x + 3.f, mid); gDX.vertex2f(x - 2.f, mid - 4.f); }
            gDX.end();
        };
        // a step of a timeline, or the words of an event, with a coloured rule beside it
        auto block = [&](const std::string& title, const std::string& when, const std::string& words, const LLColor4& c)
        {
            const std::vector<std::string> lines = wrap(sm, words, right - left - 34);
            const S32 h = lh + 4 + (S32)lines.size() * (lh + 2) + 8;
            if (onScreen(cy, h))
            {
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(LLRect(left + 14, cy, left + 16, cy - h + 6), c, true);
                addText(text, title, bold, left + 24, cy, c, LLFontDX::LEFT, LLFontDX::TOP);
                addText(text, when, sm, left + 32 + bold->getWidth(title), cy, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                S32 ly = cy - lh - 4;
                for (const std::string& l : lines) { addText(text, l, sm, left + 24, ly, kDim, LLFontDX::LEFT, LLFontDX::TOP); ly -= lh + 2; }
            }
            cy -= h;
        };

        if (mTab == 0)
        {
            for (const auto& e : data.events)
            {
                std::string state = e.state;
                LLStringUtil::replaceChar(state, '_', ' ');
                const std::vector<std::string> title = wrap(bold, e.name, right - left - 20);
                const S32 th = (S32)title.size() * (lh + 2) + 12;
                if (onScreen(cy, th))
                {
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    dx_rect_2d(LLRect(left, cy, right, cy - th + 4), withAlpha(kInfo, 0.12f), true);
                    S32 ly = cy - 4;
                    for (const std::string& l : title) { addText(text, l, bold, left + 10, ly, kText, LLFontDX::LEFT, LLFontDX::TOP); ly -= lh + 2; }
                }
                cy -= th;
                block(state, e.when, e.text, kInfo);
                cy -= 4;
            }
            // groups, the troubled ones first
            std::vector<std::pair<S32, size_t>> order;
            for (size_t i = 0; i < data.groups.size(); ++i)
            {
                S32 worst = 0;
                for (const auto& s : data.groups[i].services) { worst = std::max(worst, kindOf(s.state).rank); }
                order.push_back({ -worst, i });
            }
            std::stable_sort(order.begin(), order.end(), [](const std::pair<S32, size_t>& a, const std::pair<S32, size_t>& b) { return a.first < b.first; });
            for (const auto& o : order)
            {
                const auto& g = data.groups[o.second];
                S32 bad = 0, worst = 0;
                LLColor4 c = kOk;
                for (const auto& s : g.services)
                {
                    const Kind k = kindOf(s.state);
                    if (k.rank > 0) { ++bad; }
                    if (k.rank > worst) { worst = k.rank; c = k.color; }
                }
                const std::string key = "g:" + g.name;
                const bool open = (mToggled.count(key) > 0) != (worst > 0);
                const LLRect head(left, cy, right, cy - row);
                if (onScreen(cy, row))
                {
                    const S32 mid = (head.mTop + head.mBottom) / 2;
                    box(head, LLColor4(1.f, 1.f, 1.f, over(head) ? 0.06f : 0.03f), LLColor4(1.f, 1.f, 1.f, 0.12f));
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    fillCircle(left + 12.f, (F32)mid, 4.f, c, 12);
                    addText(text, g.name, bold, left + 24, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                    const std::string total = llformat("%d", (S32)g.services.size());
                    const std::string count = bad ? kvtrf("[BAD] of [COUNT] affected", { { "[BAD]", llformat("%d", bad) }, { "[COUNT]", total } })
                        : (g.services.size() == 1 ? kvtr("1 working") : kvtrf("[COUNT] working", { { "[COUNT]", total } }));
                    addText(text, count, sm, right - 24, mid, bad ? c : kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
                    arrow(right - 12.f, (F32)mid, open);
                    clickable(head, key);
                }
                cy -= row;
                if (open)
                {
                    std::vector<std::pair<S32, size_t>> within;
                    for (size_t i = 0; i < g.services.size(); ++i) { within.push_back({ -kindOf(g.services[i].state).rank, i }); }
                    std::stable_sort(within.begin(), within.end(), [](const std::pair<S32, size_t>& a, const std::pair<S32, size_t>& b) { return a.first < b.first; });
                    for (const auto& w : within)
                    {
                        const auto& s = g.services[w.second];
                        const Kind k = kindOf(s.state);
                        const S32 h = lh + 8;
                        if (onScreen(cy, h))
                        {
                            const S32 mid = cy - h / 2;
                            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                            fillCircle(left + 28.f, (F32)mid, 3.f, k.color, 10);
                            addText(text, fitText(sm, s.name, right - left - 140), sm, left + 40, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                            addText(text, kvtr(k.word), sm, right - 10, mid, k.color, LLFontDX::RIGHT, LLFontDX::VCENTER);
                        }
                        cy -= h;
                    }
                }
                cy -= 6;
            }
            if (data.groups.empty()) { addText(text, data.summaryFailed ? kvtr("No service list.") : kvtr("Loading..."), sm, left + 10, cy - 10, kMute, LLFontDX::LEFT, LLFontDX::TOP); }
        }
        else
        {
            for (size_t i = 0; i < data.notices.size(); ++i)
            {
                const auto& n = data.notices[i];
                const std::string state = n.steps.empty() ? std::string() : n.steps.front().state;
                const LLColor4 c = stepColor(state);
                const std::string key = "n:" + n.title + n.date;
                const bool open = mToggled.count(key) > 0;
                std::string tag = state;
                LLStringUtil::toUpper(tag);
                const S32 tag_w = sm->getWidth(tag) + 12;
                const std::vector<std::string> title = wrap(bold, n.title, right - left - 60 - tag_w);
                const S32 h = (S32)title.size() * (lh + 2) + lh + 12;
                const LLRect head(left, cy, right, cy - h);
                if (onScreen(cy, h))
                {
                    box(head, LLColor4(1.f, 1.f, 1.f, over(head) ? 0.06f : 0.03f), LLColor4(1.f, 1.f, 1.f, 0.12f));
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    fillCircle(left + 12.f, (F32)(cy - 6 - lh / 2), 4.f, c, 12);
                    S32 ly = cy - 6;
                    for (const std::string& l : title) { addText(text, l, bold, left + 24, ly, kText, LLFontDX::LEFT, LLFontDX::TOP); ly -= lh + 2; }
                    addText(text, n.date, sm, left + 24, ly, kDim, LLFontDX::LEFT, LLFontDX::TOP);
                    const LLRect tr(right - 26 - tag_w, cy - 6, right - 26, cy - 8 - lh);
                    box(tr, withAlpha(c, 0.10f), c);
                    addText(text, tag, sm, (tr.mLeft + tr.mRight) / 2, (tr.mTop + tr.mBottom) / 2, c, LLFontDX::HCENTER, LLFontDX::VCENTER);
                    arrow(right - 12.f, (F32)(cy - h / 2), open);
                    clickable(head, key);
                }
                cy -= h;
                if (open)
                {
                    cy -= 6;
                    for (const auto& s : n.steps) { block(s.state, s.when, s.text, stepColor(s.state)); }
                }
                cy -= 6;
            }
            if (data.notices.empty()) { addText(text, data.noticesFailed ? kvtr("The notices could not be read.") : (data.haveNotices ? kvtr("No notices.") : kvtr("Loading...")), sm, left + 10, cy - 10, kMute, LLFontDX::LEFT, LLFontDX::TOP); }
        }
        mContent = start - cy;
        flushText(text);
    }
    // a thin bar when there is more than fits
    if (mContent > mPage && mPage > 0)
    {
        const S32 h = std::max(20, area.getHeight() * mPage / mContent);
        const S32 top = area.mTop - (area.getHeight() - h) * mScroll / std::max(1, mContent - mPage);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(area.mRight + 3, top, area.mRight + 6, top - h), withAlpha(accent, 0.6f), true);
    }

    // the footer
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, LLColor4(1.f, 1.f, 1.f, 0.10f));
        const S32 w = sm->getWidth(kvtr("OPEN STATUS PAGE")) + 18;
        chip(LLRect(W - pad - w, foot - 4, W - pad, 4), kvtr("OPEN STATUS PAGE"), false, A_PAGE, 0);
        std::string line = data.updated.empty() ? std::string("status.secondlifegrid.net") : kvtrf("Status page updated [WHEN]", { { "[WHEN]", data.updated } });
        addText(text, fitText(sm, line, W - pad * 3 - w), sm, pad, foot / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        flushText(text);
    }
}

bool KVGridStatusView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        switch (h.action)
        {
        case A_DISP: gSavedSettings.setS32("KVPrefsTheme", (themeIndex() + 1) % kThemeCount); break;
        case A_TAB: mTab = h.index; mScroll = 0; break;
        case A_REFRESH: LLFloaterGridStatus::refresh(); break;
        case A_PAGE: LLWeb::loadURLExternal(STATUS_PAGE); break;
        case A_OPEN:
            if (mToggled.count(h.key)) { mToggled.erase(h.key); }
            else { mToggled.insert(h.key); }
            break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVGridStatusView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

bool KVGridStatusView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = llclamp(mScroll + clicks * 40, 0, std::max(0, mContent - mPage));
    return true;
}

void KVGridStatusView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

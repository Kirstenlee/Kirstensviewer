/**
 * @file kvprefspopups.cpp
 * @brief The Pop-up Messages page of S24 Preferences: one switch for each message the viewer can stop asking about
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
#include "kvlang.h"

#include "DXDraw2D.h"
#include "kvprefspage.h"
#include "kvuidraw.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "lllocalcliprect.h"
#include "llnotifications.h"
#include "llnotificationtemplate.h"
#include "llui.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <map>

// +--------------------------------------------------------------------------+
// | The Pop-up Messages page                                                 |
// |                                                                          |
// | The notifications the viewer can stop asking about, each with a switch:  |
// | on, the viewer asks; off, it stays quiet and uses the answer it          |
// | remembered. Changes apply at once; the page keeps a copy of how every    |
// | message stood on opening, for Revert.                                    |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.024f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.071f, 0.125f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);

    constexpr S32 kPad = 14;
    const U32 kPageColor = 0x4FE3A4;

    LLColor4 fromRgb(U32 rgb)
    {
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    enum Filter { F_ALL = 0, F_SHOWN, F_HIDDEN };
    enum HitKind { H_FILTER, H_SHOWALL, H_HIDEALL, H_ROW, H_SCROLL };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
    };

    struct Entry
    {
        std::string name;
        std::string message;
        std::string answer;     // the answer it uses while it is off, when it remembers one
        bool shown = true;
    };
}

class KVPopupsView : public KVPrefsPage
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    void onVisibilityChange(bool new_visibility) override;

    void setQuery(const std::string& query) override;
    S32 changeCount() const override;
    void applyChanges() override;
    void cancelChanges() override;
    void snapshot() override;

protected:
    friend class LLUICtrlFactory;
    KVPopupsView(const Params& p) : KVPrefsPage(p) {}

private:
    void rebuild();
    void setShown(const std::string& name, bool shown);
    std::vector<S32> visible() const;
    S32 rowHeight(const Entry& e) const { return (!e.shown && !e.answer.empty()) ? 2 * mLh + 12 : mLh + 14; }
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    void chip(const LLRect& r, const std::string& label, bool on, bool hover);
    void addHit(const LLRect& r, S32 kind, S32 a = 0) { Hit h; h.rect = r; h.kind = kind; h.a = a; mHits.push_back(h); }
    void dragTo(S32 y);

    std::vector<Entry> mEntries;
    std::map<std::string, bool> mOpen;
    bool mHaveOpen = false;
    bool mDirty = true;
    std::string mQuery;
    S32 mFilter = F_ALL;

    std::vector<Hit> mHits;
    TextList mText;
    LLColor4 mA, mB;
    S32 mLh = 12;
    S32 mBh = 14;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    S32 mContentH = 0;
    S32 mListH = 0;
    LLRect mTrack;
    bool mDragging = false;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
};

static LLDefaultChildRegistry::Register<KVPopupsView> r("kv_popups_view");

// +--------------------------------------------------------------------------+
// | THE MESSAGES                                                             |
// +--------------------------------------------------------------------------+

// reads every notification that can be switched off, as the classic window listed them
void KVPopupsView::rebuild()
{
    mEntries.clear();
    for (LLNotifications::TemplateMap::const_iterator it = LLNotifications::instance().templatesBegin();
         it != LLNotifications::instance().templatesEnd();
         ++it)
    {
        const LLNotificationTemplatePtr templatep = it->second;
        const LLNotificationFormPtr formp = templatep->mForm;
        const LLNotificationForm::EIgnoreType ignore = formp->getIgnoreType();
        if (ignore <= LLNotificationForm::IGNORE_NO) { continue; }

        Entry e;
        e.name = templatep->mName;
        e.message = formp->getIgnoreMessage();
        if (e.message.empty()) { continue; }
        e.shown = !formp->getIgnored();
        if (!e.shown && ignore == LLNotificationForm::IGNORE_WITH_LAST_RESPONSE)
        {
            const LLSD last = LLUI::getInstance()->mSettingGroups["config"]->getLLSD("Default" + templatep->mName);
            if (!last.isUndefined())
            {
                for (LLSD::map_const_iterator r = last.beginMap(); r != last.endMap(); ++r)
                {
                    if (r->second.asBoolean())
                    {
                        e.answer = formp->getElement(r->first)["ignore"].asString();
                        break;
                    }
                }
            }
        }
        mEntries.push_back(std::move(e));
    }
    auto lower = [](std::string s) { LLStringUtil::toLower(s); return s; };
    std::sort(mEntries.begin(), mEntries.end(), [&](const Entry& a, const Entry& b) { return lower(a.message) < lower(b.message); });
    mDirty = false;
}

void KVPopupsView::setShown(const std::string& name, bool shown)
{
    if (const LLNotificationTemplatePtr templatep = LLNotifications::instance().getTemplate(name)) { templatep->mForm->setIgnored(!shown); }
}

void KVPopupsView::setQuery(const std::string& query)
{
    std::string q = query;
    LLStringUtil::toLower(q);
    LLStringUtil::trim(q);
    if (q != mQuery)
    {
        mQuery = q;
        mScroll = 0;
    }
}

// the messages the filter and the search let through
std::vector<S32> KVPopupsView::visible() const
{
    std::vector<S32> out;
    for (S32 i = 0; i < (S32)mEntries.size(); ++i)
    {
        const Entry& e = mEntries[i];
        if (mFilter == F_SHOWN && !e.shown) { continue; }
        if (mFilter == F_HIDDEN && e.shown) { continue; }
        if (!mQuery.empty())
        {
            std::string m = e.message;
            LLStringUtil::toLower(m);
            if (m.find(mQuery) == std::string::npos) { continue; }
        }
        out.push_back(i);
    }
    return out;
}

// a copy of how every message stands now, for Revert and for counting what changed
void KVPopupsView::snapshot()
{
    rebuild();
    mOpen.clear();
    for (const Entry& e : mEntries) { mOpen[e.name] = e.shown; }
    mHaveOpen = true;
}

S32 KVPopupsView::changeCount() const
{
    if (!mHaveOpen) { return 0; }
    S32 n = 0;
    for (const auto& kv : mOpen)
    {
        const LLNotificationTemplatePtr templatep = LLNotifications::instance().getTemplate(kv.first);
        if (templatep && (!templatep->mForm->getIgnored()) != kv.second) { ++n; }
    }
    return n;
}

// Done: what is set now becomes the copy to go back to
void KVPopupsView::applyChanges()
{
    snapshot();
}

// Revert: every message goes back to how it stood on opening
void KVPopupsView::cancelChanges()
{
    if (!mHaveOpen) { return; }
    for (const auto& kv : mOpen) { setShown(kv.first, kv.second); }
    mDirty = true;
}

void KVPopupsView::onVisibilityChange(bool new_visibility)
{
    if (new_visibility) { mDirty = true; }
    LLView::onVisibilityChange(new_visibility);
}

// +--------------------------------------------------------------------------+
// | DRAWING                                                                  |
// +--------------------------------------------------------------------------+

void KVPopupsView::chip(const LLRect& r, const std::string& label, bool on, bool hover)
{
    if (!kvui::plate(r, mA, true, hover, false, on, false))
    {
        dx_rect_2d(r, on ? withAlpha(mA, 0.34f) : (hover ? withAlpha(mA, 0.22f) : kvpalette::veil(0.05f)), true);
        dx_rect_2d(r, on || hover ? withAlpha(mA, 0.9f) : kvpalette::veil(0.16f), false);
    }
    addText(mText, label, DXFont::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
}

void KVPopupsView::draw()
{
    themeColors(kvui::windowTheme(this), mA, mB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = bold->getLineHeight();
    if (!mHaveOpen) { snapshot(); }
    if (mDirty) { rebuild(); }

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mHits.clear();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    // the toolbar: the title and count, then the filters and the two bulk buttons
    const S32 chip_h = mLh + 10;
    const S32 bar_h = 10 + mBh + 8 + chip_h + 10;
    const LLRect list_rect(0, H - bar_h, W, 0);
    const std::vector<S32> vis = visible();
    S32 shown_total = 0;
    for (const Entry& e : mEntries) { if (e.shown) { ++shown_total; } }

    // the list: scrolled under the toolbar, clipped to its own area
    {
        LLLocalClipRect clip(list_rect);
        const S32 x0 = kPad;
        const S32 x1 = W - kPad - 10;
        S32 total = 8;
        for (S32 i : vis) { total += rowHeight(mEntries[i]); }
        mContentH = total + 8;
        mListH = list_rect.getHeight();
        mScrollMax = std::max(0, mContentH - mListH);
        mScroll = std::clamp(mScroll, 0, mScrollMax);
        S32 y = list_rect.mTop + mScroll - 8;
        if (vis.empty())
        {
            addText(mText, mEntries.empty() ? kvtr("No pop-up messages can be switched off.") : kvtr("Nothing matches."), sm, W / 2, list_rect.mTop - 30, kMute, DXFont::HCENTER);
        }
        for (S32 i : vis)
        {
            const Entry& e = mEntries[i];
            const S32 h = rowHeight(e);
            const LLRect r(x0, y, x1, y - h);
            y -= h;
            if (r.mBottom > list_rect.mTop || r.mTop < list_rect.mBottom) { continue; }
            LLRect hr = r;
            hr.mTop = std::min(hr.mTop, list_rect.mTop);
            hr.mBottom = std::max(hr.mBottom, list_rect.mBottom);
            if (over(hr)) { dx_rect_2d(r, kvpalette::veil(0.04f), true); }
            dx_line_2d(r.mLeft, r.mBottom, r.mRight, r.mBottom, kvpalette::veil(0.045f));
            const bool two = !e.shown && !e.answer.empty();
            const S32 mid = (r.mTop + r.mBottom) / 2;
            const S32 text_y = two ? r.mTop - 7 - mLh / 2 : mid;
            addText(mText, fitText(sm, e.message, r.getWidth() - 70), sm, r.mLeft + 8, text_y, e.shown ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
            if (two) { addText(mText, fitText(sm, e.answer, r.getWidth() - 70), sm, r.mLeft + 8, text_y - mLh - 2, kWarn, DXFont::LEFT, DXFont::VCENTER); }
            drawSwitch(r.mRight - 8, mid, e.shown, kGlass, mA);
            addHit(hr, H_ROW, i);
        }
        flushText(mText);
    }

    // the toolbar over the top of it
    {
        const LLRect bar(0, H, W, H - bar_h);
        dx_rect_2d(bar, kBar, true);
        dx_line_2d(0, H - bar_h, W, H - bar_h, withAlpha(fromRgb(kPageColor), 0.35f));
        addText(mText, kvtr("Pop-up messages"), bold, kPad, H - 10, mix(kText, fromRgb(kPageColor), 0.45f));
        addText(mText, llformat("%d of %d shown", shown_total, (S32)mEntries.size()), sm, W - kPad, H - 10, kMute, DXFont::RIGHT);
        const S32 cy = H - 10 - mBh - 8;
        S32 x = kPad;
        static const char* const kFilterNames[3] = { KVTR_NOOP("All"), KVTR_NOOP("Shown"), KVTR_NOOP("Hidden") };
        for (S32 f = 0; f < 3; ++f)
        {
            const S32 w = sm->getWidth(kvtr(kFilterNames[f])) + 22;
            const LLRect r(x, cy, x + w, cy - chip_h);
            chip(r, kvtr(kFilterNames[f]), mFilter == f, over(r));
            addHit(r, H_FILTER, f);
            x += w + 5;
        }
        S32 right = W - kPad;
        static const struct { const char* label; S32 kind; } kBulk[2] = { { KVTR_NOOP("Hide all"), H_HIDEALL }, { KVTR_NOOP("Show all"), H_SHOWALL } };
        for (const auto& b : kBulk)
        {
            const S32 w = sm->getWidth(b.label) + 22;
            const LLRect r(right - w, cy, right, cy - chip_h);
            chip(r, b.label, false, over(r));
            addHit(r, b.kind);
            right -= w + 5;
        }
        flushText(mText);
    }

    // the scrollbar
    if (mContentH > mListH)
    {
        const S32 track_h = list_rect.getHeight() - 8;
        const S32 thumb_h = std::max(24, track_h * mListH / mContentH);
        const S32 max_scroll = std::max(1, mContentH - mListH);
        const S32 thumb_top = list_rect.mTop - 4 - (track_h - thumb_h) * mScroll / max_scroll;
        mTrack = LLRect(W - 9, list_rect.mTop - 4, W - 1, 4);
        kvui::scrollThumb(LLRect(W - 6, thumb_top, W - 3, thumb_top - thumb_h), mA, over(mTrack) || mDragging);
        addHit(mTrack, H_SCROLL);
    }
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVPopupsView::dragTo(S32 y)
{
    const S32 span = std::max(1, mTrack.getHeight());
    const F64 f = std::clamp((F64)(mTrack.mTop - y) / (F64)span, 0.0, 1.0);
    mScroll = (S32)(f * (F64)std::max(0, mContentH - mListH));
}

bool KVPopupsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    const Hit* found = nullptr;
    for (auto it = mHits.rbegin(); it != mHits.rend() && !found; ++it)
    {
        if (it->rect.pointInRect(x, y)) { found = &*it; }
    }
    if (!found) { return LLView::handleMouseDown(x, y, mask); }
    const Hit hit = *found;
    switch (hit.kind)
    {
    case H_FILTER:
        mFilter = hit.a;
        mScroll = 0;
        break;
    case H_SHOWALL:
    case H_HIDEALL:
    {
        const bool show = hit.kind == H_SHOWALL;
        for (S32 i : visible()) { setShown(mEntries[i].name, show); }
        mDirty = true;
        break;
    }
    case H_ROW:
        if (hit.a >= 0 && hit.a < (S32)mEntries.size())
        {
            setShown(mEntries[hit.a].name, !mEntries[hit.a].shown);
            mDirty = true;
        }
        break;
    case H_SCROLL:
        mDragging = true;
        gFocusMgr.setMouseCapture(this);
        dragTo(y);
        break;
    default:
        break;
    }
    return true;
}

bool KVPopupsView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragging)
    {
        mDragging = false;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVPopupsView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    if (mDragging) { dragTo(y); }
    return true;
}

void KVPopupsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVPopupsView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::clamp(mScroll + clicks * 54, 0, mScrollMax);
    return true;
}

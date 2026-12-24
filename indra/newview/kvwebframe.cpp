/**
 * @file kvwebframe.cpp
 * @brief S24 frame for the Search and Marketplace windows: toolbar, shortcuts and footer drawn around their web page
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

#include "kvwebframe.h"
#include "kvlang.h"
#include "kvuidraw.h"

#include "DXDraw2D.h"
#include "llagent.h"
#include "llbuycurrencyhtml.h"
#include "llclipboard.h"
#include "llfloaterkvprefs.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llfloatersearch.h"
#include "llfloatersidepanelcontainer.h"
#include "lllineeditor.h"
#include "llmediactrl.h"
#include "llpluginclassmedia.h"
#include "llresmgr.h"
#include "llsidepanelinventory.h"
#include "llstatusbar.h"
#include "lltooltip.h"
#include "llviewercontrol.h"
#include "llweb.h"

static LLDefaultChildRegistry::Register<KVWebFrameView> r_web_frame("kv_web_frame");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kOk = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    // the order of the chips is LLFloaterSearch's
    const char* const kChips[] = { KVTR_NOOP("Everything"), KVTR_NOOP("People"), KVTR_NOOP("Places"), KVTR_NOOP("Groups"),
                                   KVTR_NOOP("Events"), KVTR_NOOP("Destinations"), KVTR_NOOP("Land"), KVTR_NOOP("Classifieds") };


    std::string upper(const std::string& s)
    {
        LLWString out = utf8str_to_wstring(s);
        LLWStringUtil::toUpper(out);
        return wstring_to_utf8str(out);
    }
}

// +--------------------------------------------------------------------------+
// | THE PAGE                                                                 |
// +--------------------------------------------------------------------------+

LLMediaCtrl* KVWebFrameView::web() const
{
    return static_cast<LLMediaCtrl*>(mWeb.get());
}

LLLineEditor* KVWebFrameView::searchBox() const
{
    return static_cast<LLLineEditor*>(mSearch.get());
}

void KVWebFrameView::watch(LLMediaCtrl* page, LLLineEditor* search)
{
    if (!page) { return; }
    mWeb = page->getHandle();
    page->addObserver(this);
    if (search)
    {
        mSearch = search->getHandle();
        search->setCommitCallback([this](LLUICtrl*, const LLSD&) { runSearch(); });
    }
}

void KVWebFrameView::handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event)
{
    if (event == MEDIA_EVENT_NAVIGATE_BEGIN)
    {
        mLoading = true;
        mFailed = false;
        mHover.clear();
        mLoadTimer.reset();
    }
    else if (event == MEDIA_EVENT_NAVIGATE_COMPLETE)
    {
        mLoading = false;
    }
    else if (event == MEDIA_EVENT_NAVIGATE_ERROR_PAGE || event == MEDIA_EVENT_PLUGIN_FAILED || event == MEDIA_EVENT_PLUGIN_FAILED_LAUNCH)
    {
        mLoading = false;
        mFailed = true;
    }
    else if (event == MEDIA_EVENT_NAME_CHANGED)
    {
        mTitle = self->getMediaName();
    }
    else if (event == MEDIA_EVENT_LINK_HOVERED)
    {
        mHover = self->getHoverLink();
    }
}

// +--------------------------------------------------------------------------+
// | WHAT THE BUTTONS DO                                                      |
// +--------------------------------------------------------------------------+

void KVWebFrameView::runSearch()
{
    LLFloaterSearch* search = getParentByType<LLFloaterSearch>();
    LLLineEditor* box = searchBox();
    if (search && box) { search->runSearch(mChip, box->getText()); }
}

void KVWebFrameView::goHome()
{
    if (getParentByType<LLFloaterSearch>())
    {
        mChip = 0;
        if (LLLineEditor* box = searchBox()) { box->setText(LLStringUtil::null); }
        runSearch();
    }
    else if (LLMediaCtrl* page = web())
    {
        page->navigateTo(gSavedSettings.getString("MarketplaceURL"), std::string{HTTP_CONTENT_TEXT_HTML});
    }
}

void KVWebFrameView::act(Action action, S32 index)
{
    LLMediaCtrl* page = web();
    if (!page) { return; }
    switch (action)
    {
    case A_DISP:
        kvui::nextWindowTheme(this);
        break;
    case A_BACK:    page->navigateBack(); break;
    case A_FORWARD: page->navigateForward(); break;
    case A_HOME:    goHome(); break;
    case A_RELOAD:
        if (LLPluginClassMedia* plugin = page->getMediaPlugin())
        {
            if (mLoading) { plugin->browse_stop(); mLoading = false; }
            else { plugin->browse_reload(true); }
        }
        else
        {
            page->navigateTo(page->getCurrentNavUrl());
        }
        break;
    case A_SEARCH:  runSearch(); break;
    case A_CHIP:
        mChip = index;
        runSearch();
        break;
    case A_COPY:
    {
        const LLWString wide = utf8str_to_wstring(page->getCurrentNavUrl());
        LLClipboard::instance().copyToClipboard(wide, 0, static_cast<S32>(wide.size()));
        break;
    }
    case A_BROWSER: LLWeb::loadURLExternal(page->getCurrentNavUrl()); break;
    case A_LISTINGS: LLFloaterReg::showInstance("marketplace_listings"); break;
    case A_RECEIVED:
        // the inventory window refuses to show while a restriction hides it, and then nothing more happens
        LLFloaterReg::showInstanceOrBringToFront("inventory");
        if (LLFloater* inventory = LLFloaterReg::findInstance("inventory"))
        {
            if (inventory->isInVisibleChain())
            {
                if (LLSidepanelInventory* side = LLFloaterSidePanelContainer::getPanel<LLSidepanelInventory>("inventory")) { side->openInbox(); }
            }
        }
        break;
    case A_BUY:     LLBuyCurrencyHTML::openCurrencyFloater(); break;
    case A_RATINGS: LLFloaterKVPrefs::openGroup("general"); break;
    }
}

// +--------------------------------------------------------------------------+
// | DRAWING                                                                  |
// +--------------------------------------------------------------------------+

void KVWebFrameView::draw()
{
    LLFloater* floater = getParentByType<LLFloater>();
    LLMediaCtrl* page = web();
    if (!floater || !page) { return; }
    LLFloaterSearch* search = dynamic_cast<LLFloaterSearch*>(floater);
    const bool market = !search;

    // popping out hides the window here, which tells the web page it is not seen: tell it that it still is
    const bool popped = LLFloaterPopoutManager::isPoppedOut(market ? "marketplace" : "search");
    if (popped != mWasPopped)
    {
        mWasPopped = popped;
        if (popped) { page->onVisibilityChange(true); }
    }
    // a page that gives no word of finishing is not left "loading"
    if (mLoading && mLoadTimer.getElapsedTimeF32() > 30.f) { mLoading = false; }

    // a search asked for from elsewhere shows in the box and on its chip
    if (search && search->searchSerial() != mSearchSerial)
    {
        mSearchSerial = search->searchSerial();
        mChip = search->shownChip();
        if (LLLineEditor* box = searchBox()) { box->setText(search->shownQuery()); }
    }

    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    const S32 row = lh + 12;
    TextList text;
    mHits.clear();

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, bool enabled, Action a, S32 index, const std::string& tip)
    {
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, accent, enabled, hov, false, on, false))
        {
            dx_rect_2d(rc, on ? withAlpha(accent, 0.24f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
            dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.85f) : kvpalette::veil(enabled ? 0.16f : 0.08f), false);
        }
        if (!label.empty()) { addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? (on || hov ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER); }
        if (enabled) { mHits.push_back({ rc, a, index, tip }); }
    };
    auto widthOf = [&](const std::string& label) { return sm->getWidth(label) + 18; };
    // moves a control of the floater to a place given in this view
    auto place = [&](LLView* control, const LLRect& at)
    {
        if (!control) { return; }
        LLRect r;
        localRectToOtherView(at, &r, control->getParent());
        if (!(control->getRect() == r)) { control->setShape(r); }
    };

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    // ---- the header
    S32 y = H - pad;
    {
        addText(text, kvui::headTitle("S24 " + upper(market ? kvtr("Marketplace") : kvtr("Search"))), bold, pad, y - row / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        S32 right = W - pad;
        const std::string disp = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        chip(LLRect(right - widthOf(disp), y, right, y - row), disp, false, true, A_DISP, 0, std::string());
        right -= widthOf(disp) + 10;
        if (market && gStatusBar)
        {
            const std::string& buy = upper(kvtr("Buy L$"));
            chip(LLRect(right - widthOf(buy), y, right, y - row), buy, false, true, A_BUY, 0, std::string());
            right -= widthOf(buy) + 8;
            std::string amount;
            LLResMgr::getInstance()->getIntegerString(amount, gStatusBar->getBalance());
            addText(text, "L$ " + amount, bold, right, y - row / 2, kOk, DXFont::RIGHT, DXFont::VCENTER);
        }
        y -= row + 8;
    }

    // ---- back, forward, home, reload, then the search box or the address line
    {
        const S32 sq = row + 4;
        S32 x = pad;
        auto arrow = [&](const LLRect& rc, bool left, bool enabled)
        {
            const F32 cx = (F32)(rc.mLeft + rc.mRight) / 2.f, cy = (F32)(rc.mTop + rc.mBottom) / 2.f;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            gDX.begin(DXRender::TRIANGLES);
            gDX.color4fv(enabled ? kText.mV : kMute.mV);
            gDX.vertex2f(cx + (left ? -5.f : 5.f), cy);
            gDX.vertex2f(cx + (left ? 4.f : -4.f), cy + 6.f);
            gDX.vertex2f(cx + (left ? 4.f : -4.f), cy - 6.f);
            gDX.end();
        };
        const bool can_back = page->canNavigateBack(), can_forward = page->canNavigateForward();
        LLRect rc(x, y, x + sq, y - row);
        chip(rc, std::string(), false, can_back, A_BACK, 0, kvtr("Back to the previous page"));
        arrow(rc, true, can_back);
        x += sq + 4;
        rc = LLRect(x, y, x + sq, y - row);
        chip(rc, std::string(), false, can_forward, A_FORWARD, 0, kvtr("Forward"));
        arrow(rc, false, can_forward);
        x += sq + 4;
        const std::string& home = kvtr("HOME");
        chip(LLRect(x, y, x + widthOf(home), y - row), home, false, true, A_HOME, 0, kvtr("Back to your start page"));
        x += widthOf(home) + 4;
        const std::string reload = mLoading ? upper(kvtr("Stop")) : kvtr("RELOAD");
        chip(LLRect(x, y, x + widthOf(reload), y - row), reload, false, true, A_RELOAD, 0, std::string());
        x += widthOf(reload) + 6;

        S32 right = W - pad;
        if (market)
        {
            const std::string& open_label = W >= 760 ? kvtr("OPEN IN BROWSER") : kvtr("BROWSER");
            chip(LLRect(right - widthOf(open_label), y, right, y - row), open_label, false, true, A_BROWSER, 0, kvtr("Open this page in your web browser"));
            right -= widthOf(open_label) + 4;
            const std::string& copy = kvtr("COPY LINK");
            chip(LLRect(right - widthOf(copy), y, right, y - row), copy, false, true, A_COPY, 0, kvtr("Copy this page's address"));
            right -= widthOf(copy) + 6;
            const LLRect where(x, y, right, y - row);
            if (where.getWidth() > 60)
            {
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(where, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 1.f)), true);
                dx_rect_2d(where, kvpalette::veil(0.14f), false);
                const std::string said = mTitle.empty() ? page->getCurrentNavUrl() : mTitle;
                addText(text, fitText(sm, said, where.getWidth() - 20), sm, where.mLeft + 10, (where.mTop + where.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER);
            }
        }
        else
        {
            const std::string label = upper(kvtr("Search"));
            chip(LLRect(right - widthOf(label), y, right, y - row), label, false, true, A_SEARCH, 0, std::string());
            right -= widthOf(label) + 4;
            const LLRect box(x, y + 1, std::max(x + 40, right), y - row - 1);
            place(searchBox(), box);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(box.mLeft - 1, box.mTop + 1, box.mRight + 1, box.mBottom - 1), withAlpha(accent, 0.6f), false);
        }
        y -= row + 8;
    }

    // ---- shortcuts, wrapped on to a further line where the window is narrow
    {
        S32 x = pad;
        auto next = [&](const std::string& label, bool on, Action a, S32 index)
        {
            const S32 w = widthOf(label);
            if (x > pad && x + w > W - pad) { x = pad; y -= row + 4; }
            chip(LLRect(x, y, x + w, y - row), label, on, true, a, index, std::string());
            x += w + 4;
        };
        if (market)
        {
            next(upper(kvtr("My listings")), false, A_LISTINGS, 0);
            next(upper(kvtr("Received items")), false, A_RECEIVED, 0);
        }
        else
        {
            for (S32 i = 0; i < (S32)LL_ARRAY_SIZE(kChips); ++i) { next(upper(kvtr(kChips[i])), i == mChip, A_CHIP, i); }
        }
        y -= row + 8;
    }

    // ---- the page takes what is left above the footer
    const S32 foot = lh + 22;
    const LLRect frame(pad, y, W - pad, foot + 8);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(frame, withAlpha(accent, 0.45f), false);
    if (mLoading)
    {
        const F32 t = (F32)fmod(LLTimer::getElapsedSeconds().value() / 1.1, 1.0);
        const S32 w = frame.getWidth() - 2, seg = w * 2 / 5;
        const S32 x = frame.mLeft + 1 - seg + (S32)(t * (F32)(w + seg));
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(std::max(frame.mLeft + 1, x), frame.mTop - 1, std::min(frame.mRight - 1, x + seg), frame.mTop - 4), accent, true);
    }
    place(page, LLRect(frame.mLeft + 1, frame.mTop - 4, frame.mRight - 1, frame.mBottom + 1));

    // ---- the footer: the link under the pointer, or the state of the page
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, kvpalette::veil(0.10f));
        fillCircle(pad + 4.f, (F32)(foot / 2), 3.5f, mFailed ? kBad : (mLoading ? kWarn : kOk));
        S32 right = W - pad;
        if (!market)
        {
            const std::string label = upper(kvtr("Change ratings"));
            chip(LLRect(right - widthOf(label), foot - 4, right, 4), label, false, true, A_RATINGS, 0, std::string());
            right -= widthOf(label) + 10;
        }
        std::string line = mHover;
        if (line.empty())
        {
            if (mLoading) { line = kvtr("Loading..."); }
            else if (mFailed) { line = kvtr("No answer from the page."); }
            else if (!market)
            {
                std::string ratings = kvtr("General");
                if (gAgent.prefersMature() || gAgent.prefersAdult()) { ratings += ", " + kvtr("Moderate"); }
                if (gAgent.prefersAdult()) { ratings += ", " + kvtr("Adult"); }
                line = kvtrf("Content ratings shown: [LIST]", { { "[LIST]", ratings } });
            }
        }
        addText(text, fitText(sm, line, right - pad - 14), sm, pad + 14, foot / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | THE POINTER                                                              |
// +--------------------------------------------------------------------------+

bool KVWebFrameView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& hit : mHits)
    {
        if (hit.rect.pointInRect(x, y))
        {
            act(hit.action, hit.index);
            return true;
        }
    }
    return false;   // the rest of the window drags it
}

bool KVWebFrameView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return false;
}

bool KVWebFrameView::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (const Hit& hit : mHits)
    {
        if (!hit.tip.empty() && hit.rect.pointInRect(x, y))
        {
            LLToolTipMgr::instance().show(hit.tip);
            return true;
        }
    }
    return false;
}

void KVWebFrameView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
}

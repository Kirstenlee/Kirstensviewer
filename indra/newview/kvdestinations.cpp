/**
 * @file kvdestinations.cpp
 * @brief S24 Destinations: the frame round the Destination Guide web page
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

#include "kvdestinations.h"
#include "kvlang.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llfloaterdestinations.h"
#include "llfontdx.h"
#include "llmediactrl.h"
#include "lltimer.h"
#include "lltooltip.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

static LLDefaultChildRegistry::Register<KVDestinationsView> r("kv_destinations_view");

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

    struct Place { const char* name; const char* path; };
    const S32 kShortCount = 6;
    const Place kPlaces[] = {
        // the shortcuts of the row
        { KVTR_NOOP("What's Hot"), "whats-hot-now" }, { KVTR_NOOP("New"), "new" }, { KVTR_NOOP("Popular"), "popular" }, { KVTR_NOOP("Editor's Picks"), "editor" }, { KVTR_NOOP("Events"), "events" }, { KVTR_NOOP("Newcomers"), "howto/newbie" },
        // the list of more categories
        { KVTR_NOOP("Adventure & Fantasy"), "adventure" }, { KVTR_NOOP("Anime"), "anime" }, { KVTR_NOOP("Anthro / Furry"), "furry" }, { KVTR_NOOP("Art"), "art" }, { KVTR_NOOP("Bars & Restaurants"), "bars" },
        { KVTR_NOOP("Beaches"), "beaches" }, { KVTR_NOOP("Cafes & Hangouts"), "cafes" }, { KVTR_NOOP("Castles & Ruins"), "castles" }, { KVTR_NOOP("Combat"), "combat" }, { KVTR_NOOP("Discussions"), "discussions" },
        { KVTR_NOOP("Education"), "learning" }, { KVTR_NOOP("Fashion & Style"), "fashion" }, { KVTR_NOOP("Shopping Events"), "shopping-events" }, { KVTR_NOOP("All Destinations"), "" } };
    const S32 kPlaceCount = (S32)(sizeof(kPlaces) / sizeof(kPlaces[0]));

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }

    std::string upper(const std::string& s)
    {
        LLWString out = utf8str_to_wstring(s);
        LLWStringUtil::toUpper(out);
        return wstring_to_utf8str(out);
    }

    std::string nameOf(const std::string& path)
    {
        for (const Place& p : kPlaces) { if (path == p.path) { return kvtr(p.name); } }
        return path.empty() ? kvtr("All Destinations") : path;
    }
}

void KVDestinationsView::draw()
{
    LLFloaterDestinations* fl = getParentByType<LLFloaterDestinations>();
    if (!fl) { return; }
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    TextList text;
    mHits.clear();

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action a, S32 index, const std::string& tip)
    {
        Hit h;
        h.rect = rc;
        h.action = a;
        h.index = index;
        h.tip = tip;
        mHits.push_back(h);
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, bool enabled, Action a, S32 index, const std::string& tip)
    {
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, on ? withAlpha(accent, 0.24f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
        dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.85f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.16f : 0.08f), false);
        if (!label.empty()) { addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? (on || hov ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER); }
        if (enabled) { hit(rc, a, index, tip); }
    };

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    S32 y = H - pad;
    const S32 row = lh + 12;
    {
        addText(text, "S24 " + kvtr("DESTINATIONS"), bold, pad, y - row / 2, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(themeIndex());
        const S32 w = sm->getWidth(disp) + 18;
        chip(LLRect(W - pad - w, y, W - pad, y - row), disp, false, true, A_DISP, 0, std::string());
        y -= row + 8;
    }

    // navigation: back, forward, home, reload, where you are, copy and open outside
    {
        const S32 sq = row + 4;
        S32 x = pad;
        auto arrow = [&](const LLRect& rc, bool left, bool enabled)
        {
            const F32 cx = (F32)(rc.mLeft + rc.mRight) / 2.f, cy = (F32)(rc.mTop + rc.mBottom) / 2.f;
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            gDX.begin(LLRender::TRIANGLES);
            gDX.color4fv(enabled ? kText.mV : kMute.mV);
            gDX.vertex2f(cx + (left ? -5.f : 5.f), cy);
            gDX.vertex2f(cx + (left ? 4.f : -4.f), cy + 6.f);
            gDX.vertex2f(cx + (left ? 4.f : -4.f), cy - 6.f);
            gDX.end();
        };
        const bool can_back = fl->canBack(), can_fwd = fl->canForward();
        LLRect rc(x, y, x + sq, y - row);
        chip(rc, std::string(), false, can_back, A_BACK, 0, kvtr("Back to the previous page"));
        arrow(rc, true, can_back);
        x += sq + 4;
        rc = LLRect(x, y, x + sq, y - row);
        chip(rc, std::string(), false, can_fwd, A_FORWARD, 0, kvtr("Forward"));
        arrow(rc, false, can_fwd);
        x += sq + 4;
        const S32 hw = sm->getWidth(kvtr("HOME")) + 18;
        chip(LLRect(x, y, x + hw, y - row), kvtr("HOME"), false, true, A_HOME, 0, kvtr("Back to your start page"));
        x += hw + 4;
        const S32 rw = sm->getWidth(kvtr("RELOAD")) + 18;
        chip(LLRect(x, y, x + rw, y - row), kvtr("RELOAD"), false, true, A_RELOAD, 0, kvtr("Fetch this page again"));
        x += rw + 6;

        S32 right = W - pad;
        const std::string& open_label = W >= 760 ? kvtr("OPEN IN BROWSER") : kvtr("BROWSER");
        const S32 bw = sm->getWidth(open_label) + 18;
        chip(LLRect(right - bw, y, right, y - row), open_label, false, true, A_BROWSER, 0, kvtr("Open this page in your web browser"));
        right -= bw + 4;
        const S32 cw = sm->getWidth(kvtr("COPY LINK")) + 18;
        chip(LLRect(right - cw, y, right, y - row), kvtr("COPY LINK"), false, true, A_COPY, 0, kvtr("Copy this page's address"));
        right -= cw + 6;

        const LLRect where(x, y, right, y - row);
        if (where.getWidth() > 60)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(where, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 1.f)), true);
            dx_rect_2d(where, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
            std::string path;
            const bool guide = fl->guidePath(path);
            const std::string said = guide ? kvtrf("Destinations  >  [NAME]", { { "[NAME]", nameOf(path) } }) : fl->currentUrl();
            addText(text, fitText(sm, said, where.getWidth() - 20), sm, where.mLeft + 10, (where.mTop + where.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        }
        y -= row + 8;
    }

    // the shortcuts, only for a guide laid out as Second Life's is
    mMoreButton = LLRect();
    if (fl->hasShortcuts())
    {
        std::string path;
        const bool guide = fl->guidePath(path);
        const S32 mw = sm->getWidth(kvtr("MORE CATEGORIES")) + 18;
        S32 x = pad;
        for (S32 i = 0; i < kShortCount; ++i)
        {
            const std::string label = upper(kvtr(kPlaces[i].name));
            const S32 w = sm->getWidth(label) + 18;
            if (x + w > W - pad - mw - 4) { break; }
            chip(LLRect(x, y, x + w, y - row), label, guide && path == kPlaces[i].path, true, A_GO, i, std::string());
            x += w + 4;
        }
        mMoreButton = LLRect(W - pad - mw, y, W - pad, y - row);
        chip(mMoreButton, kvtr("MORE CATEGORIES"), mListOpen, true, A_MORE, 0, std::string());
        y -= row + 8;
    }

    // the page takes what is left above the footer
    const S32 foot = lh + 22;
    const LLRect frame(pad, y, W - pad, foot + 8);
    const KVDestinationsState state = fl->pageState();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(frame, kGlass, true);
    dx_rect_2d(frame, withAlpha(accent, 0.45f), false);
    // a strip above the page that runs while it loads
    if (state == KVD_LOADING)
    {
        const F32 t = (F32)fmod(LLTimer::getElapsedSeconds().value() / 1.1, 1.0);
        const S32 w = frame.getWidth() - 2, seg = w * 2 / 5;
        const S32 x = frame.mLeft + 1 - seg + (S32)(t * (F32)(w + seg));
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(std::max(frame.mLeft + 1, x), frame.mTop - 1, std::min(frame.mRight - 1, x + seg), frame.mTop - 4), accent, true);
    }
    // [S24] searched for by name until found, then reached by handle
    if (!mWebCtrl.get())
    {
        if (LLMediaCtrl* found = fl->findChild<LLMediaCtrl>("destination_guide_contents")) { mWebCtrl = static_cast<LLView*>(found)->getHandle(); }
    }
    if (LLMediaCtrl* web = static_cast<LLMediaCtrl*>(mWebCtrl.get()))
    {
        web->setVisible(state != KVD_FAILED);
        LLRect r_web;
        localRectToOtherView(LLRect(frame.mLeft + 1, frame.mTop - 4, frame.mRight - 1, frame.mBottom + 1), &r_web, web->getParent());
        if (!(web->getRect() == r_web)) { web->setShape(r_web); }
    }
    if (state == KVD_FAILED)
    {
        const S32 cx = (frame.mLeft + frame.mRight) / 2, cy = (frame.mTop + frame.mBottom) / 2;
        addText(text, kvtr("The guide did not load"), bold, cx, cy + lh + 14, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(text, fitText(sm, kvtr("Check your connection, then reload, or open it in your browser."), frame.getWidth() - 20), sm, cx, cy + 6, kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        const S32 w = sm->getWidth(kvtr("RELOAD")) + 36;
        chip(LLRect(cx - w / 2, cy - 12, cx + w / 2, cy - 12 - row), kvtr("RELOAD"), false, true, A_RELOAD, 0, std::string());
    }

    // the footer
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, LLColor4(1.f, 1.f, 1.f, 0.10f));
        fillCircle(pad + 4.f, (F32)(foot / 2), 3.5f, state == KVD_READY ? kOk : (state == KVD_LOADING ? kWarn : kBad));
        const bool is_start = fl->isStartPage();
        const std::string& pin = is_start ? kvtr("THIS IS YOUR START PAGE") : kvtr("MAKE THIS MY START PAGE");
        const S32 w = sm->getWidth(pin) + 18;
        chip(LLRect(W - pad - w, foot - 4, W - pad, 4), pin, false, !is_start && fl->canPin(), A_PIN, 0, kvtr("Home will come here"));
        const std::string& line = state == KVD_READY ? kvtr("Click a destination, then Teleport on its page.") : (state == KVD_LOADING ? kvtr("Loading...") : kvtr("No answer from the guide."));
        addText(text, fitText(sm, line, W - pad * 3 - w - 14), sm, pad + 14, foot / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(text);
    LLView::draw();
}

void KVDestinationsView::drawOverlay()
{
    mListHits.clear();
    LLFloater* fl = getParentByType<LLFloater>();
    if (!mListOpen || !fl || fl->isMinimized() || mMoreButton.isEmpty()) { return; }
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    LLRect button;
    localRectToOtherView(mMoreButton, &button, fl);
    const S32 count = kPlaceCount - kShortCount;
    const S32 rows = (count + 1) / 2;
    const S32 row = lh + 8, col = 170;
    const LLRect list(button.mRight - col * 2 - 8, button.mBottom - 2, button.mRight, button.mBottom - 2 - rows * row - 8);
    TextList text;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(list, kvtheme::themed(LLColor4(0.05f, 0.08f, 0.125f, 0.98f)), true);
    dx_rect_2d(list, withAlpha(accent, 0.55f), false);
    for (S32 i = 0; i < count; ++i)
    {
        const S32 c = i / rows, n = i % rows;
        const LLRect rc(list.mLeft + 4 + c * col, list.mTop - 4 - n * row, list.mLeft + 4 + (c + 1) * col, list.mTop - 4 - (n + 1) * row);
        if (rc.pointInRect(mOverX, mOverY))
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, withAlpha(accent, 0.22f), true);
        }
        addText(text, fitText(sm, kvtr(kPlaces[kShortCount + i].name), col - 14), sm, rc.mLeft + 10, (rc.mTop + rc.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        Hit h;
        h.rect = rc;
        h.action = A_GO;
        h.index = kShortCount + i;
        mListHits.push_back(h);
    }
    // the list itself swallows clicks between its entries
    Hit bg;
    bg.rect = list;
    mListHits.push_back(bg);
    flushText(text);
}

bool KVDestinationsView::overlayMouseDown(S32 x, S32 y)
{
    if (!mListOpen) { return false; }
    for (const Hit& h : mListHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        if (h.action == A_GO)
        {
            mListOpen = false;
            if (LLFloaterDestinations* fl = getParentByType<LLFloaterDestinations>()) { fl->goPath(kPlaces[h.index].path); }
        }
        return true;
    }
    // a click elsewhere closes the list; the More button is left to toggle it itself
    LLRect button;
    if (LLFloater* fl = getParentByType<LLFloater>()) { localRectToOtherView(mMoreButton, &button, fl); }
    if (!button.pointInRect(x, y)) { mListOpen = false; }
    return false;
}

void KVDestinationsView::overlayHover(S32 x, S32 y)
{
    mOverX = x;
    mOverY = y;
}

bool KVDestinationsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLFloaterDestinations* fl = getParentByType<LLFloaterDestinations>();
    for (const Hit& h : mHits)
    {
        if (!fl || !h.rect.pointInRect(x, y)) { continue; }
        switch (h.action)
        {
        case A_DISP: gSavedSettings.setS32("KVPrefsTheme", (themeIndex() + 1) % kThemeCount); break;
        case A_BACK: fl->back(); break;
        case A_FORWARD: fl->forward(); break;
        case A_HOME: fl->goHome(); break;
        case A_RELOAD: fl->reload(); break;
        case A_COPY: fl->copyLink(); break;
        case A_BROWSER: fl->openOutside(); break;
        case A_GO: fl->goPath(kPlaces[h.index].path); break;
        case A_MORE: mListOpen = !mListOpen; break;
        case A_PIN: fl->pinStartPage(); break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVDestinationsView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVDestinationsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVDestinationsView::handleToolTip(S32 x, S32 y, MASK mask)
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

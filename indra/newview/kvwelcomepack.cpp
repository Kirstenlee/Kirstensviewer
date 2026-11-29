/**
 * @file kvwelcomepack.cpp
 * @brief S24 Welcome Pack: the frame round the avatar picker page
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

#include "kvwelcomepack.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llfloateravatarwelcomepack.h"
#include "llfloatersidepanelcontainer.h"
#include "llfontdx.h"
#include "llmediactrl.h"
#include "lltimer.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Welcome Pack                                                         |
// |                                                                          |
// | The page of avatars is a web page and cannot be restyled from here. This |
// | view draws what surrounds it, and covers it while it is on its way.      |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVWelcomeView> r("kv_welcome_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);
    const LLColor4 kGood(0.24f, 0.86f, 0.59f, 1.f);

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }
}

KVWelcomeView::KVWelcomeView(const Params& p)
    : LLView(p)
{
}

void KVWelcomeView::draw()
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    const S32 theme = themeIndex();
    LLColor4 accent, accent2;
    themeColors(theme, accent, accent2);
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
    auto add = [&](const LLRect& rc, Action a) { Hit h; h.rect = rc; h.action = a; mHits.push_back(h); };
    auto box = [&](const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    };

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    const LLColor4 state_col = mState == READY ? kGood : (mState == LOADING ? kWarn : kBad);

    // header: the S24 mark, the state, DISP
    S32 y = H - pad;
    {
        const S32 h = 28;
        addText(text, "S24 " + kvtr("WELCOME PACK"), bold, pad, y - h / 2, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 18;
        const LLRect dr(W - pad - dw, y - 3, W - pad, y - h + 3);
        box(dr, over(dr) ? withAlpha(accent, 0.20f) : LLColor4(0.f, 0.f, 0.f, 0.35f), over(dr) ? withAlpha(accent, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f));
        addText(text, disp, sm, (dr.mLeft + dr.mRight) / 2, (dr.mTop + dr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        add(dr, A_DISP);
        const std::string badge = mState == READY ? kvtr("READY") : (mState == LOADING ? kvtr("LOADING") : kvtr("OFFLINE"));
        const S32 bw = sm->getWidth(badge) + 18;
        const LLRect br(dr.mLeft - 8 - bw, dr.mTop, dr.mLeft - 8, dr.mBottom);
        box(br, withAlpha(state_col, 0.12f), withAlpha(state_col, 0.55f));
        addText(text, badge, sm, (br.mLeft + br.mRight) / 2, (br.mTop + br.mBottom) / 2, state_col, LLFontDX::HCENTER, LLFontDX::VCENTER);
        y -= h + 6;
    }

    // what to do here
    {
        const std::string lead = kvtr("Pick a starting avatar");
        const std::string more = kvtr("Click one below to wear it. You can change it again at any time.");
        const S32 big_h = std::max(big->getLineHeight(), lh);
        addText(text, fitText(big, lead, W - pad * 2), big, pad, y, kText, LLFontDX::LEFT, LLFontDX::TOP);
        y -= big_h + 3;
        addText(text, fitText(sm, more, W - pad * 2), sm, pad, y, kDim, LLFontDX::LEFT, LLFontDX::TOP);
        y -= lh + 8;
    }

    // the footer line and the buttons above it; the page takes what is left
    const S32 foot = lh + 14;
    const S32 bh = 46;
    const S32 actions_top = foot + 8 + bh;
    const LLRect frame(pad, y, W - pad, actions_top + 8);
    box(frame, kGlass, withAlpha(accent, 0.45f));

    LLMediaCtrl* web = fl->findChild<LLMediaCtrl>("avatar_picker_contents");
    if (web && web->getParent())
    {
        // the page is hidden only when it has failed: a hidden web control may not load
        web->setVisible(mState != FAILED);
        LLRect r;
        localRectToOtherView(LLRect(frame.mLeft + 1, frame.mTop - 1, frame.mRight - 1, frame.mBottom + 1), &r, web->getParent());
        if (!(web->getRect() == r)) { web->setShape(r); }
    }
    if (mState == FAILED)
    {
        const S32 cx = (frame.mLeft + frame.mRight) / 2, cy = (frame.mTop + frame.mBottom) / 2;
        addText(text, kvtr("The welcome pack did not load"), bold, cx, cy + lh + 14, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(text, fitText(sm, kvtr("Check your connection, then reload. Your own outfits are still in Inventory."), frame.getWidth() - 20), sm, cx, cy + 6, kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        const S32 w = sm->getWidth(kvtr("RELOAD")) + 36;
        const LLRect rr(cx - w / 2, cy - 12, cx + w / 2, cy - 12 - (lh + 14));
        box(rr, withAlpha(accent, over(rr) ? 0.30f : 0.14f), withAlpha(accent, 0.7f));
        addText(text, kvtr("RELOAD"), sm, cx, (rr.mTop + rr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        add(rr, A_RELOAD);
    }

    // the buttons
    {
        struct Def { const char* title; const char* sub; Action action; };
        static const Def kButtons[3] = {
            { KVTR_NOOP("MY OUTFITS"), KVTR_NOOP("what you already own"), A_OUTFITS },
            { KVTR_NOOP("EDIT APPEARANCE"), KVTR_NOOP("shape, skin and clothes"), A_APPEARANCE },
            { KVTR_NOOP("RELOAD"), KVTR_NOOP("fetch the page again"), A_RELOAD } };
        const S32 gap = 6;
        const S32 w = (W - pad * 2 - gap * 2) / 3;
        for (S32 i = 0; i < 3; ++i)
        {
            const LLRect rc(pad + i * (w + gap), actions_top, pad + i * (w + gap) + w, actions_top - bh);
            const bool hov = over(rc);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(rc, 8, mix(kGlass, accent, hov ? 0.30f : 0.16f), mix(kGlass, accent, hov ? 0.20f : 0.08f));
            outlineChamfer(rc, 8, withAlpha(accent, hov ? 1.f : 0.55f));
            addText(text, fitText(bold, kvtr(kButtons[i].title), w - 20), bold, rc.mLeft + 10, rc.mTop - 7, kText, LLFontDX::LEFT, LLFontDX::TOP);
            addText(text, fitText(sm, kvtr(kButtons[i].sub), w - 20), sm, rc.mLeft + 10, rc.mBottom + 6, kDim, LLFontDX::LEFT, LLFontDX::BOTTOM);
            add(rc, kButtons[i].action);
        }
    }

    // the state line
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, LLColor4(1.f, 1.f, 1.f, 0.10f));
        fillCircle(pad + 4.f, (F32)(foot / 2), 3.5f, state_col);
        const std::string& line = mState == READY ? kvtr("Choosing an avatar changes what you are wearing. Nothing is removed from Inventory.")
                                : (mState == LOADING ? kvtr("Connecting to the avatar picker...") : kvtr("No answer from the avatar picker."));
        addText(text, fitText(sm, line, W - pad * 2 - 20), sm, pad + 14, foot / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(text);
    LLView::draw();
}

void KVWelcomeView::drawOverlay()
{
    if (mState != LOADING) { return; }
    LLFloater* fl = getParentByType<LLFloater>();
    LLView* web = fl ? fl->findChild<LLView>("avatar_picker_contents") : nullptr;
    if (!web || fl->isMinimized()) { return; }
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const LLRect rc = web->getRect();
    const S32 cx = (rc.mLeft + rc.mRight) / 2, cy = (rc.mTop + rc.mBottom) / 2;
    TextList text;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, kGlass, true);
    addText(text, kvtr("Fetching the avatars"), bold, cx, cy + 14, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
    // a bar that runs while we wait
    const S32 w = std::min(220, rc.getWidth() - 40);
    const S32 left = cx - w / 2;
    const F32 t = (F32)fmod(LLTimer::getElapsedSeconds().value() / 1.2, 1.0);
    const S32 seg = w * 2 / 5;
    const S32 x = left - seg + (S32)(t * (F32)(w + seg));
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(left, cy - 4, left + w, cy - 7), LLColor4(1.f, 1.f, 1.f, 0.12f), true);
    dx_rect_2d(LLRect(std::max(left, x), cy - 4, std::min(left + w, x + seg), cy - 7), accent, true);
    flushText(text);
}

bool KVWelcomeView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        switch (h.action)
        {
        case A_DISP: gSavedSettings.setS32("KVPrefsTheme", (themeIndex() + 1) % kThemeCount); break;
        case A_OUTFITS: LLFloaterSidePanelContainer::showPanel("appearance", LLSD().with("type", "my_outfits")); break;
        case A_APPEARANCE: LLFloaterSidePanelContainer::showPanel("appearance", LLSD().with("type", "edit_outfit")); break;
        case A_RELOAD:
            if (LLFloaterAvatarWelcomePack* fl = getParentByType<LLFloaterAvatarWelcomePack>()) { fl->loadPage(); }
            break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVWelcomeView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVWelcomeView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

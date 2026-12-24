/**
 * @file kvpickers.cpp
 * @brief S24 colour and texture pickers: the ground drawn behind their controls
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

#include "kvpickers.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "DXFont.h"
#include "lltooltip.h"
#include "llviewercontrol.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVPickView> r("kv_pick_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kInk = kvpalette::tone(kvpalette::T_INK);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);

}

KVPickView::KVPickView(const Params& p)
    : LLView(p)
{
}

void KVPickView::addChip(const std::string& label, S32 x, S32 from_top, S32 w, S32 h, std::function<void()> press,
                         const std::string& tip, state_t state)
{
    mChips.push_back({ label, tip, x, from_top, w, h, press, state });
}

void KVPickView::addFace(LLButton* button, EFace style)
{
    if (!button) { return; }
    button->setImageColor(LLColor4::transparent);
    button->setDisabledImageColor(LLColor4::transparent);
    button->setHoverGlowStrength(0.f);
    button->setDrawFocusBorder(false);
    mFaces.push_back({ button->getHandle(), style });
}

void KVPickView::addCheck(LLCheckBoxCtrl* check)
{
    if (!check) { return; }
    for (LLView* child : *check->getChildList())
    {
        if (LLButton* button = dynamic_cast<LLButton*>(child))
        {
            button->setImageColor(LLColor4::transparent);
            button->setDisabledImageColor(LLColor4::transparent);
            button->setHoverGlowStrength(0.f);
            button->setDrawFocusBorder(false);
            mChecks.push_back(check->getHandle());
        }
    }
}

LLRect KVPickView::chipRect(const Chip& chip) const
{
    const S32 top = getRect().getHeight() - chip.from_top;
    const S32 x = chip.x < 0 ? getRect().getWidth() + chip.x : chip.x;
    return LLRect(x, top, x + chip.w, top - chip.h);
}

LLRect KVPickView::dispRect() const
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 w = sm->getWidth(std::string("DISP: ") + themeName(kvui::windowTheme(this))) + 16;
    const S32 top = getRect().getHeight() - 4;
    return LLRect(getRect().getWidth() - 8 - w, top, getRect().getWidth() - 8, top - 20);
}

void KVPickView::draw()
{
    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const LLRect rect = getLocalRect();
    TextList text;
    auto plain = [&]() { gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE); };
    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto chip = [&](const LLRect& rc, const std::string& label, S32 state)
    {
        const bool enabled = state != 2;
        const bool on = state == 1;
        const bool hov = enabled && over(rc);
        plain();
        if (!kvui::plate(rc, accent, state != 2, hov, false, on, false))
        {
            dx_rect_2d(rc, on ? withAlpha(accent, 0.28f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
            dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.9f) : kvpalette::veil(0.16f), false);
        }
        addText(text, fitText(sm, label, rc.getWidth() - 4), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
                enabled ? (on || hov ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
    };

    plain();
    if (!mPlain)
    {
        softBackdrop(rect, kBg, accent, accent2);
        addText(text, headTitle(mTitle), bold, 8, rect.mTop - 14, accent, DXFont::LEFT, DXFont::VCENTER);
    }
    if (mUnderlay) { mUnderlay(accent); }
    if (!mPlain) { chip(dispRect(), std::string("DISP: ") + themeName(kvui::windowTheme(this)), 0); }
    for (const Chip& c : mChips)
    {
        const S32 state = c.state ? c.state() : 0;
        if (state != 3) { chip(chipRect(c), c.label, state); }
    }

    for (const Face& face : mFaces)
    {
        LLButton* button = static_cast<LLButton*>(face.button.get());
        if (!button || !button->isInVisibleChain()) { continue; }
        LLRect rc;
        button->localRectToOtherView(button->getLocalRect(), &rc, this);
        const bool enabled = button->getEnabled();
        S32 mx = 0, my = 0;
        LLUI::getInstance()->getMousePositionLocal(button, &mx, &my);
        const bool hov = enabled && button->getLocalRect().pointInRect(mx, my);
        plain();
        if (face.style == FACE_DANGER)
        {
            // giving land up is the one thing that must never look like its neighbours, whatever the window colours
            const LLColor4 yellow(1.f, 0.824f, 0.122f, 1.f);
            if (!kvui::plate(rc, yellow, enabled, hov, false, false, true))
            {
                dx_rect_2d(rc, withAlpha(yellow, enabled ? (hov ? 0.68f : 0.5f) : 0.18f), true);
                dx_rect_2d(rc, withAlpha(yellow, enabled ? 0.9f : 0.35f), false);
            }
            const F32 x = (F32)rc.mLeft + 12.f, y = (F32)(rc.mTop + rc.mBottom) / 2.f;
            // fixed: the mark sits on yellow in every theme
            const LLColor4 mark(0.016f, 0.027f, 0.047f, 1.f);
            plain();
            gDX.begin(DXRender::TRIANGLES);
            gDX.color4fv(withAlpha(yellow, enabled ? 1.f : 0.4f).mV);
            gDX.vertex2f(x, y + 6.f);
            gDX.vertex2f(x - 7.f, y - 6.f);
            gDX.vertex2f(x + 7.f, y - 6.f);
            gDX.end();
            dx_rect_2d(LLRect((S32)x - 1, (S32)y + 2, (S32)x + 1, (S32)y - 2), mark, true);
            dx_rect_2d(LLRect((S32)x - 1, (S32)y - 3, (S32)x + 1, (S32)y - 5), mark, true);
        }
        else if (face.style == FACE_GO || face.style == FACE_STOP)
        {
            const LLColor4 colour = face.style == FACE_GO ? kvpalette::tone(kvpalette::T_GOOD) : LLColor4(1.f, 0.42f, 0.42f, 1.f);
            if (!kvui::plate(rc, colour, enabled, hov, false, false, true))
            {
                dx_rect_2d(rc, withAlpha(colour, enabled ? (hov ? 0.55f : 0.32f) : 0.1f), true);
                dx_rect_2d(rc, withAlpha(colour, enabled ? 1.f : 0.3f), false);
            }
        }
        else if (face.style == FACE_TAB)
        {
            const bool lit = button->getToggleState();
            if (!kvui::plate(rc, accent, true, hov, false, lit))
            {
                dx_rect_2d(rc, lit ? withAlpha(accent, 0.26f) : (hov ? withAlpha(accent, 0.14f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
                dx_rect_2d(rc, lit || hov ? withAlpha(accent, 0.9f) : kvpalette::veil(0.13f), false);
            }
        }
        else if (face.style == FACE_MONEY)
        {
            if (!kvui::plate(rc, accent, enabled, hov, false, false, true))
            {
                dx_rect_2d(rc, withAlpha(accent, enabled ? (hov ? 0.6f : 0.42f) : 0.12f), true);
                dx_rect_2d(rc, withAlpha(accent, enabled ? 1.f : 0.3f), false);
            }
        }
        else
        {
            if (!kvui::plate(rc, accent, enabled, hov, false, false))
            {
                dx_rect_2d(rc, hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f), true);
                dx_rect_2d(rc, hov ? withAlpha(accent, 0.9f) : kvpalette::veil(enabled ? 0.18f : 0.08f), false);
            }
        }
    }

    for (const LLHandle<LLView>& handle : mChecks)
    {
        LLCheckBoxCtrl* check = static_cast<LLCheckBoxCtrl*>(handle.get());
        if (!check || !check->isInVisibleChain()) { continue; }
        for (LLView* child : *check->getChildList())
        {
            LLButton* button = dynamic_cast<LLButton*>(child);
            if (!button) { continue; }
            LLRect rc;
            button->localRectToOtherView(button->getLocalRect(), &rc, this);
            const LLRect tick(rc.mLeft, rc.mTop - 1, rc.mLeft + 12, rc.mTop - 13);
            const bool enabled = check->getEnabled();
            const bool on = button->getToggleState();
            plain();
            if (mSwitches)
            {
                const S32 mid = (tick.mTop + tick.mBottom) / 2;
                drawSwitch(rc.mLeft + 34, mid, on, kBg, accent);
                if (!enabled)
                {
                    plain();
                    dx_rect_2d(LLRect(rc.mLeft - 2, mid + 10, rc.mLeft + 36, mid - 10), withAlpha(kBg, 0.6f), true);
                }
                continue;
            }
            kvui::tickBox(tick, on, false, enabled, accent, enabled ? (on ? accent : kDim) : kMute, kInk);
        }
    }

    flushText(text);
    LLView::draw();
}

bool KVPickView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (!mPlain && dispRect().pointInRect(x, y))
    {
        kvui::nextWindowTheme(this);
        return true;
    }
    for (const Chip& c : mChips)
    {
        const S32 state = c.state ? c.state() : 0;
        if (state < 2 && chipRect(c).pointInRect(x, y))
        {
            const std::function<void()> press = c.press;
            if (press) { press(); }
            return true;
        }
    }
    return false;
}

bool KVPickView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    return handleMouseDown(x, y, mask);
}

bool KVPickView::handleHover(S32 x, S32 y, MASK mask)
{
    mInside = true;
    mMouseX = x;
    mMouseY = y;
    return LLView::handleHover(x, y, mask);
}

void KVPickView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVPickView::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (const Chip& c : mChips)
    {
        const LLRect rc = chipRect(c);
        if (!c.tip.empty() && rc.pointInRect(x, y) && (!c.state || c.state() != 3))
        {
            LLRect screen;
            localRectToScreen(rc, &screen);
            LLToolTip::Params params;
            params.message = c.tip;
            params.sticky_rect = screen;
            LLToolTipMgr::instance().show(params);
            return true;
        }
    }
    return LLView::handleToolTip(x, y, mask);
}

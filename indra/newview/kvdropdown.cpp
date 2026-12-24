/**
 * @file kvdropdown.cpp
 * @brief S24 top bar drop-downs: the drawn glass panel the four small pull-downs are built on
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

#include "kvdropdown.h"
#include "kvbuttonpaint.h"
#include "kvpalette.h"

#include "llfocusmgr.h"
#include "lltooltip.h"
#include "llui.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"
#include "llwindow.h"

using namespace kvui;

namespace
{
    constexpr S32 NOTCH = 8;        // the pointer at the icon, above the glass
    constexpr S32 PAD = 14;
    constexpr S32 ROW = 28;
    constexpr S32 PILL = 26;
    constexpr F32 KNOB = 6.f;

    void rounded(const LLRect& r, const LLColor4& color)
    {
        const LLColor4 clear(color.mV[0], color.mV[1], color.mV[2], 0.f);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        kvbutton::tray(r, kvbutton::STYLE_SOFT, color, color, clear, clear);
    }
}

LLColor4 kvDrawGlass(const LLRect& r, F32 alpha)
{
    LLColor4 top = kvtheme::themed(LLColor4(0.045f, 0.065f, 0.115f, 0.95f));
    LLColor4 bottom = kvtheme::themed(LLColor4(0.03f, 0.045f, 0.085f, 0.96f));
    top.mV[3] *= alpha;
    bottom.mV[3] *= alpha;
    const LLColor4 edge(1.f, 1.f, 1.f, 0.12f * alpha);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (kvbutton::style() != kvbutton::STYLE_CLASSIC)
    {
        kvbutton::tray(r, kvbutton::style(), top, bottom, edge, edge);
    }
    else
    {
        fillChamfer(r, 6, top, bottom);
        outlineChamfer(r, 6, edge);
    }
    return top;
}

// +--------------------------------------------------------------------------+
// | Placing and drawing the panel                                            |
// +--------------------------------------------------------------------------+

S32 KVDropPanel::measure()
{
    mMeasuring = true;
    mTop = 0;
    run();
    mMeasuring = false;
    return NOTCH + mY;
}

void KVDropPanel::run()
{
    mHits.clear();
    mScrollMax = 0;
    mY = PAD - 2;
    layout();
    mY += PAD - 2;
}

void KVDropPanel::openUnder(LLView* anchor)
{
    mScroll = 0;
    const S32 height = measure();
    const LLRect icon = anchor->calcScreenRect();
    const S32 screen_width = gViewerWindow->getWindowWidthScaled();
    const S32 centre = icon.getCenterX();
    const S32 left = llclamp(centre - mWidth / 2, 4, llmax(4, screen_width - mWidth - 4));
    mNotchX = llclamp(centre - left, 18, mWidth - 18);

    LLRect screen;
    screen.setLeftTopAndSize(left, icon.mBottom, mWidth, height);
    LLRect local;
    getParent()->screenRectToLocal(screen, &local);
    setShape(local);
}

void KVDropPanel::drawContent()
{
    if (hasMouseCapture()) { mHoverTimer.stop(); }  // a drag that strays outside must not close the panel

    // the contents change while open: keep the top where it is and grow downwards
    const S32 height = measure();
    if (height != getRect().getHeight())
    {
        LLRect r = getRect();
        r.mBottom = r.mTop - height;
        setShape(r);
    }

    LLUI::getInstance()->getMousePositionLocal(this, &mMouseX, &mMouseY);
    mAlpha = getDrawContext().mAlpha;
    LLColor4 second;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), mAccent, second);

    const LLRect glass(0, getRect().getHeight() - NOTCH, mWidth, 0);
    const LLColor4 top = kvDrawGlass(glass, mAlpha);

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    gDX.begin(DXRender::TRIANGLES);
    gDX.color4fv(top.mV);
    gDX.vertex2f((F32)(mNotchX - NOTCH), (F32)glass.mTop - 1.f);
    gDX.vertex2f((F32)(mNotchX + NOTCH), (F32)glass.mTop - 1.f);
    gDX.vertex2f((F32)mNotchX, (F32)(glass.mTop + NOTCH - 1));
    gDX.end();

    mTop = glass.mTop;
    run();
    flushText(mText);
}

// +--------------------------------------------------------------------------+
// | Building blocks                                                          |
// +--------------------------------------------------------------------------+

LLRect KVDropPanel::take(S32 height, S32 gap)
{
    mY += gap;
    const LLRect r(PAD, mTop - mY, mWidth - PAD, mTop - mY - height);
    mY += height;
    return r;
}

void KVDropPanel::fill(const LLRect& r, const LLColor4& color)
{
    if (!mMeasuring) { rounded(r, faded(color)); }
}

void KVDropPanel::circle(F32 x, F32 y, F32 radius, const LLColor4& color)
{
    if (mMeasuring) { return; }
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    fillCircle(x, y, radius, faded(color), 24);
}

void KVDropPanel::text(const std::string& s, const DXFont* font, S32 x, S32 mid_y, const LLColor4& color,
                       S32 max_width, DXFont::HAlign align)
{
    if (mMeasuring) { return; }
    addText(mText, fitText(font, s, max_width), const_cast<DXFont*>(font), x, mid_y, faded(color), align,
            DXFont::VCENTER);
}

void KVDropPanel::hit(const LLRect& r, click_t click, const std::string& tip, drag_t drag)
{
    if (!mMeasuring) { mHits.push_back({ r, std::move(click), std::move(drag), tip }); }
}

void KVDropPanel::header(const std::string& title)
{
    const LLRect r = take(18);
    text(title, DXFont::getFontSansSerifBold(), r.mLeft, r.getCenterY(), accent(), r.getWidth());
    mY += 6;
}

void KVDropPanel::separator()
{
    const LLRect r = take(9);
    if (!mMeasuring)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(r.mLeft, r.getCenterY() + 1, r.mRight, r.getCenterY()),
                   faded(kvpalette::veil(0.12f)), true);
    }
}

void KVDropPanel::note(const std::string& s)
{
    const LLRect r = take(16, 4);
    text(s, DXFont::getFontSansSerifSmall(), r.getCenterX(), r.getCenterY(), ink(0.45f), r.getWidth(),
         DXFont::HCENTER);
}

// a row of pill buttons sharing the width
void KVDropPanel::pills(const std::vector<Pill>& row)
{
    if (row.empty()) { return; }
    const LLRect band = take(PILL, 6);
    const S32 gap = 6;
    const S32 count = (S32)row.size();
    const S32 width = (band.getWidth() - gap * (count - 1)) / count;
    for (S32 i = 0; i < count; ++i)
    {
        const Pill& pill = row[i];
        LLRect r;
        r.setLeftTopAndSize(band.mLeft + i * (width + gap), band.mTop, width, PILL);
        if (i == count - 1) { r.mRight = band.mRight; }
        const bool over = hovering(r) && pill.enabled;
        if (!mMeasuring)
        {
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            if (!plate(r, accent(), pill.enabled, over, over && mDown, pill.on, false, false, mAlpha))
            {
                LLColor4 base = pill.on ? withAlpha(accent(), 0.30f) : kvpalette::veil(over ? 0.16f : 0.08f);
                fillChamfer(r, 5, faded(base), faded(base));
            }
        }
        text(pill.label, DXFont::getFontSansSerifSmall(), r.getCenterX(), r.getCenterY(),
             ink(pill.enabled ? 1.f : 0.35f), r.getWidth() - 8, DXFont::HCENTER);
        if (pill.enabled) { hit(r, pill.click); }
    }
}

// a pickable row with a dot that lights for the one in force
void KVDropPanel::listRow(const std::string& name, bool active, click_t click)
{
    const LLRect r = take(ROW, 2);
    if (active) { fill(r, withAlpha(accent(), hovering(r) ? 0.26f : 0.17f)); }
    else if (hovering(r)) { fill(r, kvpalette::veil(0.08f)); }
    circle((F32)r.mLeft + 13.f, (F32)r.getCenterY(), 4.f, active ? accent() : kvpalette::veil(0.22f));
    text(name, DXFont::getFontSansSerif(), r.mLeft + 26, r.getCenterY(), ink(), r.getWidth() - 32);
    hit(r, std::move(click), name);
}

void KVDropPanel::slider(const LLRect& r, F32 value, bool enabled, drag_t drag)
{
    const F32 t = llclamp(value, 0.f, 1.f);
    const S32 mid = r.getCenterY();
    const F32 x = (F32)r.mLeft + KNOB + t * ((F32)r.getWidth() - 2.f * KNOB);
    if (!mMeasuring)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(r.mLeft, mid + 2, r.mRight, mid - 2), faded(kvpalette::veil(0.14f)), true);
        dx_rect_2d(LLRect(r.mLeft, mid + 2, (S32)x, mid - 2), faded(withAlpha(accent(), enabled ? 0.95f : 0.30f)), true);
    }
    if (!mMeasuring)
    {
        const S32 kx = ll_round(x), kr = (S32)KNOB;
        kvui::sliderKnob(LLRect(kx - kr, mid + kr, kx + kr, mid - kr), accent(), enabled, false, faded(LLColor4::white).mV[3]);
    }
    if (enabled) { hit(r, nullptr, std::string(), std::move(drag)); }
}

S32 KVDropPanel::scrollFirst(S32 count, S32 max_rows)
{
    mScrollMax = llmax(0, count - max_rows);
    mScroll = llclamp(mScroll, 0, mScrollMax);
    return mScroll;
}

// +--------------------------------------------------------------------------+
// | Mouse                                                                    |
// +--------------------------------------------------------------------------+

const KVDropPanel::Hit* KVDropPanel::hitAt(S32 x, S32 y) const
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y)) { return &*it; }
    }
    return nullptr;
}

void KVDropPanel::dragTo(S32 x)
{
    const F32 span = (F32)mPressed.rect.getWidth() - 2.f * KNOB;
    if (mPressed.drag && span > 0.f)
    {
        mPressed.drag(llclamp(((F32)(x - mPressed.rect.mLeft) - KNOB) / span, 0.f, 1.f));
    }
}

bool KVDropPanel::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (const Hit* found = hitAt(x, y))
    {
        mPressed = *found;      // the list is rebuilt every frame
        mDown = true;
        gFocusMgr.setMouseCapture(this);
        dragTo(x);
    }
    return true;
}

bool KVDropPanel::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (hasMouseCapture())
    {
        const Hit pressed = mPressed;
        gFocusMgr.setMouseCapture(nullptr);
        if (!getLocalRect().pointInRect(x, y)) { mHoverTimer.start(); }
        // last: the action may close the panel or change what is in it
        if (pressed.click && pressed.rect.pointInRect(x, y)) { pressed.click(); }
    }
    return true;
}

void KVDropPanel::onMouseCaptureLost()
{
    mDown = false;
    mPressed = Hit();
}

// a second quick click is a click
bool KVDropPanel::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    return handleMouseDown(x, y, mask);
}

bool KVDropPanel::handleHover(S32 x, S32 y, MASK mask)
{
    if (hasMouseCapture()) { dragTo(x); }
    getWindow()->setCursor(hitAt(x, y) || hasMouseCapture() ? UI_CURSOR_HAND : UI_CURSOR_ARROW);
    return true;
}

bool KVDropPanel::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = llclamp(mScroll + clicks, 0, mScrollMax);
    return true;
}

bool KVDropPanel::handleToolTip(S32 x, S32 y, MASK mask)
{
    const Hit* found = hitAt(x, y);
    if (found && !found->tip.empty()) { LLToolTipMgr::instance().show(found->tip); }
    return true;
}

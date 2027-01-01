/**
 * @file kvfloatergreenscreen.cpp
 * @brief The green screen window, drawn by code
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
#include "lllocalcliprect.h"
#include "kvuidraw.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

// +-------------------------------------------------------------------------+
// | KVGreenScreenView - a switch, the backdrop, and the mix for a colour of |
// | your own. The window itself is a plain floater described in XUI.        |
// +-------------------------------------------------------------------------+
namespace
{
    constexpr S32 PAD = 14;
    constexpr S32 BACKDROPS = 7;
    constexpr S32 TOP_ROW = 3;          // flat colours above, scenes below
    constexpr S32 CUSTOM = 2;
    constexpr S32 SCENE = 3;            // this and everything after it is a scene
    constexpr S32 LABEL_W = 70;
    constexpr S32 VALUE_W = 40;
    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
}

class KVGreenScreenView : public LLView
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
    void onMouseCaptureLost() override { mDragging = -1; }

protected:
    friend class LLUICtrlFactory;
    KVGreenScreenView(const Params& p) : LLView(p) {}

private:
    void dragTo(S32 x);

    LLRect mSwitch;
    LLRect mBackdrops[BACKDROPS];
    LLRect mMix[3];             // red, green and blue; empty unless the colour is your own
    S32 mDragging = -1;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    kvui::TextList mText;
};

static LLDefaultChildRegistry::Register<KVGreenScreenView> r("kv_green_screen_view");

void KVGreenScreenView::draw()
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);

    const LLRect rect = getLocalRect();
    const S32 L = PAD;
    const S32 R = rect.getWidth() - PAD;

    LLColor4 accent, second;
    kvui::themeColors(kvui::windowTheme(this), accent, second);
    const LLColor4 ink = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4 faint = kvui::withAlpha(ink, 0.55f);

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    kvui::softBackdrop(rect, kBg, accent, second);

    S32 y = rect.mTop - PAD;

    // on or off
    const bool on = gSavedSettings.getBOOL("KVGreenScreen");
    mSwitch = LLRect(L, y, R, y - 24);
    kvui::addText(mText, kvtr("Green screen"), bold, L, y - 12, ink, DXFont::LEFT, DXFont::VCENTER);
    kvui::drawSwitch(R, y - 12, on, kBg, accent);
    y -= 36;

    // what stands behind
    const S32 backdrop = gSavedSettings.getS32("KVGreenScreenBackdrop");
    const std::string names[BACKDROPS] = { kvtr("Green"), kvtr("Blue"), kvtr("Custom"), "S24 Logo", kvtr("Station"), kvtr("Computer"), kvtr("Code fall") };
    for (S32 i = 0; i < BACKDROPS; ++i)
    {
        const bool top = i < TOP_ROW;
        const S32 columns = top ? TOP_ROW : BACKDROPS - TOP_ROW;
        const S32 column = top ? i : i - TOP_ROW;
        const S32 width = (R - L - 6 * (columns - 1)) / columns;
        const S32 left = L + column * (width + 6);
        const S32 row = top ? y : y - 30;
        mBackdrops[i] = LLRect(left, row, column == columns - 1 ? R : left + width, row - 24);
        const bool over = mBackdrops[i].pointInRect(mMouseX, mMouseY);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(mBackdrops[i], accent, true, over, false, backdrop == i))
        {
            const LLColor4 base = backdrop == i ? kvui::withAlpha(accent, 0.30f) : kvpalette::veil(over ? 0.16f : 0.08f);
            kvui::fillChamfer(mBackdrops[i], 5, base, base);
        }
        kvui::addText(mText, kvui::fitText(sm, names[i], mBackdrops[i].getWidth() - 8), sm,
                      mBackdrops[i].getCenterX(), mBackdrops[i].getCenterY(), ink, DXFont::HCENTER, DXFont::VCENTER);
    }
    y -= 64;

    // a sample of the colour, and the mix when it is your own
    for (LLRect& mix : mMix) { mix = LLRect(); }
    if (backdrop < SCENE)
    {
        const LLColor3 own = gSavedSettings.getColor3("KVGreenScreenColor");
        const LLColor4 shown = backdrop == 0 ? LLColor4(0.f, 1.f, 0.f, 1.f)
            : backdrop == 1 ? LLColor4(0.f, 0.f, 1.f, 1.f) : LLColor4(own.mV[0], own.mV[1], own.mV[2], 1.f);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(L, y, R, y - 18), shown, true);
        y -= 26;
    }
    if (backdrop == CUSTOM)
    {
        const LLColor3 own = gSavedSettings.getColor3("KVGreenScreenColor");
        const std::string channels[3] = { kvtr("Red"), kvtr("Green"), kvtr("Blue") };
        for (S32 i = 0; i < 3; ++i)
        {
            const S32 mid = y - 9;
            kvui::addText(mText, kvui::fitText(sm, channels[i], LABEL_W - 6), sm, L, mid, ink, DXFont::LEFT, DXFont::VCENTER);
            kvui::addText(mText, llformat("%d", ll_round(own.mV[i] * 255.f)), sm, R, mid, faint, DXFont::RIGHT, DXFont::VCENTER);

            const S32 left = L + LABEL_W;
            const S32 right = R - VALUE_W;
            mMix[i] = LLRect(left, mid + 9, right, mid - 9);
            const S32 x = left + 7 + ll_round(llclamp(own.mV[i], 0.f, 1.f) * (F32)(right - left - 14));
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(left, mid + 2, right, mid - 2), kvpalette::veil(0.14f), true);
            dx_rect_2d(LLRect(left, mid + 2, x, mid - 2), kvui::withAlpha(accent, 0.95f), true);
            kvui::sliderKnob(LLRect(x - 7, mid + 7, x + 7, mid - 7), accent);
            y -= 24;
        }
        y -= 4;
    }

    const std::string about = backdrop == SCENE ? kvtr("The moving scene from the login screen. For presentations, not for keying.")
        : backdrop > SCENE ? kvtr("An animated scene that turns with your camera. For presentations, not for keying.")
        : kvtr("One flat colour, for keying in video software.");
    for (const std::string& line : kvui::wrapUtf8(sm, about, R - L))
    {
        kvui::addText(mText, line, sm, L, y, faint);
        y -= lh + 2;
    }
    y -= 6;
    for (const std::string& line : kvui::wrapUtf8(sm, kvtr("Ctrl+Alt+F1 hides the interface, including this window."), R - L))
    {
        kvui::addText(mText, line, sm, L, y, faint);
        y -= lh + 2;
    }

    kvui::flushText(mText);
}

void KVGreenScreenView::dragTo(S32 x)
{
    const LLRect& r = mMix[mDragging];
    LLColor3 own = gSavedSettings.getColor3("KVGreenScreenColor");
    own.mV[mDragging] = llclamp((F32)(x - r.mLeft - 7) / (F32)llmax(r.getWidth() - 14, 1), 0.f, 1.f);
    gSavedSettings.getControl("KVGreenScreenColor")->setValue(own.getValue());
}

bool KVGreenScreenView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mSwitch.pointInRect(x, y))
    {
        gSavedSettings.setBOOL("KVGreenScreen", !gSavedSettings.getBOOL("KVGreenScreen"));
        return true;
    }
    for (S32 i = 0; i < BACKDROPS; ++i)
    {
        if (mBackdrops[i].pointInRect(x, y))
        {
            gSavedSettings.setS32("KVGreenScreenBackdrop", i);
            return true;
        }
    }
    for (S32 i = 0; i < 3; ++i)
    {
        if (mMix[i].notEmpty() && mMix[i].pointInRect(x, y))
        {
            mDragging = i;
            gFocusMgr.setMouseCapture(this);
            dragTo(x);
            return true;
        }
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVGreenScreenView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragging >= 0)
    {
        mDragging = -1;
        gFocusMgr.setMouseCapture(nullptr);
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVGreenScreenView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    if (mDragging >= 0) { dragTo(x); }
    return true;
}

/**
 * @file kvfloaterlipsync.cpp
 * @brief The lip sync settings window, drawn by code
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
#include "kvlipsync.h"
#include "lllocalcliprect.h"
#include "kvuidraw.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

// +-------------------------------------------------------------------------+
// | KVLipSyncView - a switch, the source, a level bar and the tuning        |
// | sliders. The window itself is a plain floater described in XUI.         |
// +-------------------------------------------------------------------------+
namespace
{
    struct Tuning
    {
        const char* label;
        const char* setting;
        F32 low;
        F32 high;
        const char* format;     // of the value shown beside the label
        F32 shown;              // the value is multiplied by this for display
    };

    const Tuning kTuning[] = {
        { KVTR_NOOP("Sensitivity"),        "LipSyncGain",       0.25f, 3.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Noise gate"),         "LipSyncGate",       0.f,   0.6f, "%.0f%%",   100.f },
        { KVTR_NOOP("Vocal isolation"),    "LipSyncIsolation",  0.f,   1.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Jaw opening"),        "LipSyncJawDegrees", 0.f,   30.f, "%.0f\xC2\xB0", 1.f },
        { KVTR_NOOP("Open vowels (ah)"),   "LipSyncAh",         0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Wide vowels (ee)"),   "LipSyncEe",         0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Round vowels (oo)"),  "LipSyncOo",         0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Lips forward (oo)"),  "LipSyncPucker",    0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Hissed sounds (s)"),  "LipSyncHiss",       0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Closed lips (m b p)"), "LipSyncMbp",      0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Teeth on lip (f v)"), "LipSyncFv",        0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Lip detail"),         "LipSyncLipDetail",  0.f,   2.f,  "%.0f%%",   100.f },
        { KVTR_NOOP("Opening time"),       "LipSyncAttack",     0.f,   0.2f, "%.0f ms",  1000.f },
        { KVTR_NOOP("Closing time"),       "LipSyncRelease",    0.f,   0.5f, "%.0f ms",  1000.f },
    };
    constexpr S32 TUNINGS = 14;
    constexpr S32 LABEL_W = 140;
    constexpr S32 VALUE_W = 48;
    constexpr S32 PAD = 14;
    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
}

class KVLipSyncView : public LLView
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
    KVLipSyncView(const Params& p) : LLView(p) {}

private:
    void dragTo(S32 x);

    LLRect mSwitch;
    LLRect mSources[3];
    LLRect mSliders[TUNINGS];
    LLRect mDefaults;
    S32 mDragging = -1;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    kvui::TextList mText;
};

static LLDefaultChildRegistry::Register<KVLipSyncView> r("kv_lip_sync_view");

void KVLipSyncView::draw()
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
    const bool on = gSavedSettings.getBOOL("LipSyncPriority");
    mSwitch = LLRect(L, y, R, y - 24);
    kvui::addText(mText, kvtr("Lip sync over animations"), bold, L, y - 12, ink, DXFont::LEFT, DXFont::VCENTER);
    kvui::drawSwitch(R, y - 12, on, kBg, accent);
    y -= 34;

    // what drives it
    const S32 source = gSavedSettings.getS32("LipSyncSource");
    const std::string names[3] = { kvtr("Voice chat"), kvtr("Microphone"), kvtr("Computer sound") };
    const S32 width = (R - L - 12) / 3;
    for (S32 i = 0; i < 3; ++i)
    {
        mSources[i] = LLRect(L + i * (width + 6), y, i == 2 ? R : L + i * (width + 6) + width, y - 24);
        const bool over = mSources[i].pointInRect(mMouseX, mMouseY);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(mSources[i], accent, true, over, false, source == i))
        {
            const LLColor4 base = source == i ? kvui::withAlpha(accent, 0.30f) : kvpalette::veil(over ? 0.16f : 0.08f);
            kvui::fillChamfer(mSources[i], 5, base, base);
        }
        kvui::addText(mText, kvui::fitText(sm, names[i], mSources[i].getWidth() - 8), sm,
                      mSources[i].getCenterX(), mSources[i].getCenterY(), ink, DXFont::HCENTER, DXFont::VCENTER);
    }
    y -= 30;

    const std::string about = source == KVLipSync::SOURCE_VOICE ? kvtr("Everyone speaking in voice. Lipsync Animation must be on.")
        : source == KVLipSync::SOURCE_MICROPHONE ? kvtr("Your avatar only, from the default microphone.")
        : kvtr("Your avatar only, from whatever the default output is playing.");
    for (const std::string& line : kvui::wrapUtf8(sm, about, R - L))
    {
        kvui::addText(mText, line, sm, L, y, faint);
        y -= lh + 2;
    }
    y -= 6;

    // how far your own mouth is open, with the device's failure in its place
    const LLRect meter(L, y, R, y - 8);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(meter, kvpalette::veil(0.14f), true);
    const S32 fill = ll_round(llclamp(KVLipSync::selfOpen(), 0.f, 1.f) * (F32)meter.getWidth());
    if (fill > 0) { dx_rect_2d(LLRect(meter.mLeft, meter.mTop, meter.mLeft + fill, meter.mBottom), accent, true); }
    y -= 14;
    if (KVLipSync::captureFailed())
    {
        kvui::addText(mText, kvtr("That audio device could not be opened."), sm, L, y, LLColor4(1.f, 0.55f, 0.4f, 1.f));
    }
    y -= lh + 6;

    // tuning, one line each
    for (S32 i = 0; i < TUNINGS; ++i)
    {
        const Tuning& t = kTuning[i];
        const F32 value = gSavedSettings.getF32(t.setting);
        const S32 mid = y - 9;
        kvui::addText(mText, kvui::fitText(sm, kvtr(t.label), LABEL_W - 6), sm, L, mid, ink, DXFont::LEFT, DXFont::VCENTER);
        kvui::addText(mText, llformat(t.format, value * t.shown), sm, R, mid, faint, DXFont::RIGHT, DXFont::VCENTER);

        const S32 left = L + LABEL_W;
        const S32 right = R - VALUE_W;
        mSliders[i] = LLRect(left, mid + 9, right, mid - 9);
        const F32 at = llclamp((value - t.low) / (t.high - t.low), 0.f, 1.f);
        const S32 x = left + 7 + ll_round(at * (F32)(right - left - 14));
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(left, mid + 2, right, mid - 2), kvpalette::veil(0.14f), true);
        dx_rect_2d(LLRect(left, mid + 2, x, mid - 2), kvui::withAlpha(accent, 0.95f), true);
        kvui::sliderKnob(LLRect(x - 7, mid + 7, x + 7, mid - 7), accent);
        y -= 24;
    }
    y -= 4;

    mDefaults = LLRect(R - 110, y, R, y - 24);
    const bool over = mDefaults.pointInRect(mMouseX, mMouseY);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(mDefaults, accent, true, over, false, false))
    {
        const LLColor4 base = kvpalette::veil(over ? 0.16f : 0.08f);
        kvui::fillChamfer(mDefaults, 5, base, base);
    }
    kvui::addText(mText, kvtr("Defaults"), sm, mDefaults.getCenterX(), mDefaults.getCenterY(), ink, DXFont::HCENTER, DXFont::VCENTER);
    y -= 32;

    for (const std::string& line : kvui::wrapUtf8(sm, kvtr("Only you see it. Audio is measured, never recorded or sent."), R - L))
    {
        kvui::addText(mText, line, sm, L, y, faint);
        y -= lh + 2;
    }

    kvui::flushText(mText);
}

void KVLipSyncView::dragTo(S32 x)
{
    const Tuning& t = kTuning[mDragging];
    const LLRect& r = mSliders[mDragging];
    const F32 at = llclamp((F32)(x - r.mLeft - 7) / (F32)llmax(r.getWidth() - 14, 1), 0.f, 1.f);
    gSavedSettings.setF32(t.setting, t.low + at * (t.high - t.low));
}

bool KVLipSyncView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mSwitch.pointInRect(x, y))
    {
        gSavedSettings.setBOOL("LipSyncPriority", !gSavedSettings.getBOOL("LipSyncPriority"));
        return true;
    }
    for (S32 i = 0; i < 3; ++i)
    {
        if (mSources[i].pointInRect(x, y))
        {
            gSavedSettings.setS32("LipSyncSource", i);
            return true;
        }
    }
    for (S32 i = 0; i < TUNINGS; ++i)
    {
        if (mSliders[i].pointInRect(x, y))
        {
            mDragging = i;
            gFocusMgr.setMouseCapture(this);
            dragTo(x);
            return true;
        }
    }
    if (mDefaults.pointInRect(x, y))
    {
        for (const Tuning& t : kTuning)
        {
            gSavedSettings.getControl(t.setting)->resetToDefault(true);
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVLipSyncView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragging >= 0)
    {
        mDragging = -1;
        gFocusMgr.setMouseCapture(nullptr);
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVLipSyncView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    if (mDragging >= 0) { dragTo(x); }
    return true;
}

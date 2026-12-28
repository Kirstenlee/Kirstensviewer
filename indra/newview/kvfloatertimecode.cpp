/**
 * @file kvfloatertimecode.cpp
 * @brief The timecode window, drawn by code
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
#include "kvtimecode.h"
#include "lllocalcliprect.h"
#include "kvuidraw.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

// +-------------------------------------------------------------------------+
// | KVTimecodeView - switches, rows of choices and the start and reset      |
// | buttons. The scene name's text box is declared over it in XUI.          |
// +-------------------------------------------------------------------------+
namespace
{
    constexpr S32 PAD = 14;
    constexpr S32 LABEL_W = 84;
    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
}

class KVTimecodeView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVTimecodeView(const Params& p) : LLView(p) {}

private:
    struct Hit
    {
        LLRect rect;
        const char* setting;    // a number to set, a switch to turn over when value is -1, or nullptr for an action
        S32 value;
    };

    void button(const LLRect& rect, const std::string& label, bool lit, const LLColor4& accent);

    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    kvui::TextList mText;
};

static LLDefaultChildRegistry::Register<KVTimecodeView> r("kv_timecode_view");

void KVTimecodeView::button(const LLRect& rect, const std::string& label, bool lit, const LLColor4& accent)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool over = rect.pointInRect(mMouseX, mMouseY);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rect, accent, true, over, false, lit))
    {
        const LLColor4 base = lit ? kvui::withAlpha(accent, 0.30f) : kvpalette::veil(over ? 0.16f : 0.08f);
        kvui::fillChamfer(rect, 5, base, base);
    }
    kvui::addText(mText, kvui::fitText(sm, label, rect.getWidth() - 8), sm, rect.getCenterX(), rect.getCenterY(),
                  kvpalette::tone(kvpalette::T_TEXT), DXFont::HCENTER, DXFont::VCENTER);
}

void KVTimecodeView::draw()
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
    mHits.clear();

    S32 y = rect.mTop - PAD;

    auto toggle = [&](const std::string& label, const char* setting, DXFont* font)
    {
        mHits.push_back({ LLRect(L, y, R, y - 24), setting, -1 });
        kvui::addText(mText, label, font, L, y - 12, ink, DXFont::LEFT, DXFont::VCENTER);
        kvui::drawSwitch(R, y - 12, gSavedSettings.getBOOL(setting), kBg, accent);
        y -= 30;
    };
    auto choices = [&](const std::string& label, const char* setting, const std::vector<std::pair<std::string, S32>>& list, S32 per_row)
    {
        const S32 current = gSavedSettings.getS32(setting);
        kvui::addText(mText, kvui::fitText(sm, label, LABEL_W - 6), sm, L, y - 11, ink, DXFont::LEFT, DXFont::VCENTER);
        const S32 left = L + LABEL_W;
        const S32 width = (R - left - (per_row - 1) * 4) / per_row;
        for (S32 i = 0; i < (S32)list.size(); ++i)
        {
            const S32 x = left + (i % per_row) * (width + 4);
            const LLRect r(x, y - (i / per_row) * 26, x + width, y - (i / per_row) * 26 - 22);
            button(r, list[i].first, current == list[i].second, accent);
            mHits.push_back({ r, setting, list[i].second });
        }
        y -= 26 * (((S32)list.size() + per_row - 1) / per_row) + 4;
    };

    toggle(kvtr("Timecode"), "KVTimecodeShow", bold);
    choices(kvtr("Counts"), "KVTimecodeSource", { { kvtr("From start"), 0 }, { kvtr("Time of day"), 1 } }, 2);
    choices(kvtr("Frame rate"), "KVTimecodeFps", { { "24", 24 }, { "25", 25 }, { "30", 30 }, { "60", 60 } }, 4);
    choices(kvtr("Position"), "KVTimecodePosition",
            { { kvtr("Top left"), 0 }, { kvtr("Top right"), 1 }, { kvtr("Bottom left"), 2 }, { kvtr("Bottom right"), 3 }, { kvtr("Bottom centre"), 4 } }, 2);
    choices(kvtr("Size"), "KVTimecodeSize", { { kvtr("Small"), 0 }, { kvtr("Medium"), 1 }, { kvtr("Large"), 2 } }, 3);
    toggle(kvtr("Flash and beep on start"), "KVTimecodeClapper", sm);
    toggle(kvtr("Show slate"), "KVTimecodeSlate", sm);

    // the take so far
    kvui::addText(mText, kvtr("Take") + llformat(" %d", gSavedSettings.getS32("KVTimecodeTake")), sm, L, y - 11, ink, DXFont::LEFT, DXFont::VCENTER);
    const LLRect takes(R - 120, y, R, y - 22);
    button(takes, kvtr("Reset takes"), false, accent);
    mHits.push_back({ takes, nullptr, 2 });
    y -= 32;

    const S32 half = (R - L - 8) / 2;
    const LLRect start(L, y, L + half, y - 26);
    const LLRect zero(R - half, y, R, y - 26);
    button(start, KVTimecode::running() ? kvtr("Stop") : kvtr("Start"), KVTimecode::running(), accent);
    button(zero, kvtr("Reset"), false, accent);
    mHits.push_back({ start, nullptr, 0 });
    mHits.push_back({ zero, nullptr, 1 });
    y -= 34;

    for (const std::string& line : kvui::wrapUtf8(sm, kvtr("Ctrl+Alt+F8 starts and stops, Ctrl+Alt+F10 resets, even with the interface hidden."), R - L))
    {
        kvui::addText(mText, line, sm, L, y, faint);
        y -= lh + 2;
    }

    // the text box sits on the bottom row
    kvui::addText(mText, kvtr("Scene"), sm, L, 18, ink, DXFont::LEFT, DXFont::VCENTER);

    kvui::flushText(mText);
}

bool KVTimecodeView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& hit : mHits)
    {
        if (!hit.rect.pointInRect(x, y)) { continue; }
        if (!hit.setting)
        {
            if (hit.value == 0) { KVTimecode::startStop(); }
            else if (hit.value == 1) { KVTimecode::reset(); }
            else { gSavedSettings.setS32("KVTimecodeTake", 0); }
        }
        else if (hit.value < 0) { gSavedSettings.setBOOL(hit.setting, !gSavedSettings.getBOOL(hit.setting)); }
        else { gSavedSettings.setS32(hit.setting, hit.value); }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVTimecodeView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    return true;
}

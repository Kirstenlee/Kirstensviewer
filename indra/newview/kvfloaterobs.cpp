/**
 * @file kvfloaterobs.cpp
 * @brief The OBS window, drawn by code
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
#include "kvobs.h"
#include "lllocalcliprect.h"
#include "kvuidraw.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

// +-------------------------------------------------------------------------+
// | KVOBSView - the connection, how it stands, two switches and the record  |
// | button. The port and password boxes are declared over it in XUI.        |
// +-------------------------------------------------------------------------+
namespace
{
    constexpr S32 PAD = 14;
    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
}

class KVOBSView : public LLView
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
    KVOBSView(const Params& p) : LLView(p) {}

private:
    static constexpr S32 SWITCHES = 3;
    LLRect mSwitches[SWITCHES];
    LLRect mRecord;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    kvui::TextList mText;
};

static LLDefaultChildRegistry::Register<KVOBSView> r("kv_obs_view");

static const char* const kObsSwitches[] = { "KVOBSEnabled", "KVOBSTimecode", "KVOBSNameTakes" };

void KVOBSView::draw()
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
    const std::string labels[SWITCHES] = { kvtr("Connect to OBS"), kvtr("Timecode follows recording"), kvtr("Name files by scene and take") };
    auto toggle = [&](S32 i, DXFont* font)
    {
        mSwitches[i] = LLRect(L, y, R, y - 24);
        kvui::addText(mText, labels[i], font, L, y - 12, ink, DXFont::LEFT, DXFont::VCENTER);
        kvui::drawSwitch(R, y - 12, gSavedSettings.getBOOL(kObsSwitches[i]), kBg, accent);
        y -= 30;
    };
    toggle(0, bold);

    // how the connection stands
    const KVObsLink::EState state = KVOBS::state();
    const bool recording = KVOBS::recording();
    const std::string status = recording ? kvtr("Recording")
        : state == KVObsLink::CONNECTED ? kvtr("Connected to OBS.")
        : state == KVObsLink::REFUSED ? kvtr("OBS refused the password.")
        : state == KVObsLink::OFF ? (KVOBS::installed() ? kvtr("Not connected.") : kvtr("OBS does not appear to be installed."))
        : kvtr("Looking for OBS. It must be running, with its WebSocket server on.");
    const LLColor4 tone = recording ? LLColor4(1.f, 0.3f, 0.25f, 1.f) : state == KVObsLink::REFUSED ? LLColor4(1.f, 0.55f, 0.4f, 1.f) : faint;
    for (const std::string& line : kvui::wrapUtf8(sm, status, R - L))
    {
        kvui::addText(mText, line, sm, L, y, tone);
        y -= lh + 2;
    }
    y -= 10;

    toggle(1, sm);
    toggle(2, sm);
    y -= 4;

    mRecord = LLRect(L, y, R, y - 28);
    const bool ready = state == KVObsLink::CONNECTED;
    const bool over = ready && mRecord.pointInRect(mMouseX, mMouseY);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!ready || !kvui::plate(mRecord, accent, true, over, false, recording))
    {
        const LLColor4 base = recording ? kvui::withAlpha(accent, 0.30f) : kvpalette::veil(!ready ? 0.04f : over ? 0.16f : 0.08f);
        kvui::fillChamfer(mRecord, 5, base, base);
    }
    kvui::addText(mText, recording ? kvtr("Stop recording") : kvtr("Start recording"), bold, mRecord.getCenterX(), mRecord.getCenterY(),
                  ready ? ink : kvui::withAlpha(ink, 0.3f), DXFont::HCENTER, DXFont::VCENTER);
    y -= 38;

    for (const std::string& line : kvui::wrapUtf8(sm, kvtr("In OBS: Tools, WebSocket Server Settings. See the S24 guide, OBS Recording."), R - L))
    {
        kvui::addText(mText, line, sm, L, y, faint);
        y -= lh + 2;
    }

    // the text boxes sit on the bottom rows
    kvui::addText(mText, kvtr("Port"), sm, L, 44, ink, DXFont::LEFT, DXFont::VCENTER);
    kvui::addText(mText, kvtr("Password"), sm, L, 18, ink, DXFont::LEFT, DXFont::VCENTER);

    kvui::flushText(mText);
}

bool KVOBSView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (S32 i = 0; i < SWITCHES; ++i)
    {
        if (mSwitches[i].pointInRect(x, y))
        {
            gSavedSettings.setBOOL(kObsSwitches[i], !gSavedSettings.getBOOL(kObsSwitches[i]));
            return true;
        }
    }
    if (mRecord.pointInRect(x, y))
    {
        KVOBS::toggleRecord();
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVOBSView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    return true;
}

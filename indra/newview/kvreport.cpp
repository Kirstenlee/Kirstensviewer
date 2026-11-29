/**
 * @file kvreport.cpp
 * @brief S24 restyle grounds for Report Abuse and Choose Resident, drawn behind the classic controls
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

#include "kvreport.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcombobox.h"
#include "llscrolllistctrl.h"
#include "lltabcontainer.h"
#include "llviewercontrol.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVReportGround> r("kv_report_ground");
static LLDefaultChildRegistry::Register<KVPickerGround> r_picker("kv_picker_ground");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);

    // the real button keeps its label, icon and clicks; its skin picture is cleared and the shape is drawn behind it
    void buttonShape(LLView& ground, LLButton* b, const LLRect& rc, const LLColor4& accent)
    {
        b->setImageColor(LLColor4::transparent);
        b->setDisabledImageColor(LLColor4::transparent);
        b->setHoverGlowStrength(0.f);
        b->setFlashColor(LLColor4::transparent);
        S32 mx = 0, my = 0;
        LLUI::getInstance()->getMousePositionLocal(&ground, &mx, &my);
        const bool enabled = b->getEnabled();
        const bool lit = enabled && (rc.pointInRect(mx, my) || b->getToggleState());
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        fillChamfer(rc, 5, mix(kGlass, accent, lit ? 0.34f : (enabled ? 0.16f : 0.05f)), mix(kGlass, accent, lit ? 0.22f : (enabled ? 0.08f : 0.02f)));
        outlineChamfer(rc, 5, withAlpha(accent, enabled ? (lit ? 1.f : 0.55f) : 0.2f));
    }
}

KVReportGround::KVReportGround(const Params& p)
    : LLView(p)
{
}

void KVReportGround::draw()
{
    LLView* floater = getParent();
    if (!floater) { return; }
    LLColor4 accent, accent2;
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), accent, accent2);

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(getLocalRect(), kBg, accent, accent2);

    auto place = [&](const LLView* v)
    {
        LLRect rc;
        floater->localRectToOtherView(v->getRect(), &rc, this);
        return rc;
    };

    // outlines one pixel outside the editors, which fill their own insides
    for (const char* name : { "abuser_name_edit", "abuse_location_edit", "summary_edit", "details_edit" })
    {
        if (const LLView* v = floater->findChild<LLView>(name, false))
        {
            LLRect rc = place(v);
            rc.stretch(1);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.18f), false);
        }
    }

    for (const char* name : { "pick_btn", "select_abuser", "send_btn", "cancel_btn" })
    {
        if (LLButton* b = floater->findChild<LLButton>(name, false)) { buttonShape(*this, b, place(b), accent); }
    }

    // the category box: its face is the button inside the combo
    if (LLComboBox* combo = floater->findChild<LLComboBox>("category_combo", false))
    {
        for (LLView* child : *combo->getChildList())
        {
            if (LLButton* b = dynamic_cast<LLButton*>(child))
            {
                const LLRect rc = place(combo);
                buttonShape(*this, b, rc, accent);
                // the arrow was part of the skin picture
                const S32 x = rc.mRight - 12, y = (rc.mTop + rc.mBottom) / 2;
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_line_2d(x - 4, y + 2, x, y - 2, LLColor4(0.91f, 0.93f, 0.97f, 1.f));
                dx_line_2d(x, y - 2, x + 4, y + 2, LLColor4(0.91f, 0.93f, 0.97f, 1.f));
                break;
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | CHOOSE RESIDENT                                                          |
// +--------------------------------------------------------------------------+

KVPickerGround::KVPickerGround(const Params& p)
    : LLView(p)
{
}

void KVPickerGround::draw()
{
    LLView* floater = getParent();
    if (!floater) { return; }
    LLColor4 accent, accent2;
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), accent, accent2);

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(getLocalRect(), kBg, accent, accent2);

    auto place = [&](const LLView* v)
    {
        LLRect rc;
        v->localRectToOtherView(v->getLocalRect(), &rc, this);
        return rc;
    };
    auto outline = [&](const LLView* v)
    {
        LLRect rc = place(v);
        rc.stretch(1);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.18f), false);
    };

    // the tabs: their buttons are children of the tab container, the chosen one is toggled on
    if (LLTabContainer* tabs = floater->findChild<LLTabContainer>("ResidentChooserTabs", false))
    {
        S32 line = 0;
        for (LLView* child : *tabs->getChildList())
        {
            LLButton* b = dynamic_cast<LLButton*>(child);
            if (!b || !b->getVisible()) { continue; }
            const LLRect rc = place(b);
            buttonShape(*this, b, rc, accent);
            line = rc.mBottom;
        }
        if (line > 0)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_line_2d(1, line - 1, getRect().getWidth() - 1, line - 1, withAlpha(accent, 0.45f));
        }
    }

    for (const char* name : { "ok_btn", "cancel_btn", "Find", "RefreshFriends", "Refresh" })
    {
        LLButton* b = floater->findChild<LLButton>(name);
        if (b && b->isInVisibleChain()) { buttonShape(*this, b, place(b), accent); }
    }
    if (const LLView* edit = floater->findChild<LLView>("Edit"))
    {
        if (edit->isInVisibleChain()) { outline(edit); }
    }
    for (const char* name : { "SearchResults", "Friends", "NearMe" })
    {
        LLScrollListCtrl* list = floater->findChild<LLScrollListCtrl>(name);
        if (list && list->isInVisibleChain()) { outline(list); }
    }
}

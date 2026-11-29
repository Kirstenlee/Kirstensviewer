/**
 * @file kvappearance.cpp
 * @brief S24 Appearance: the look of the outfits, outfit editor and wearable editor window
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

#include "kvappearance.h"

#include "DXRender2DUtils.h"
#include "kvpickers.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llaccordionctrltab.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llfloater.h"
#include "llfontdx.h"
#include "lllayoutstack.h"
#include "llradiogroup.h"
#include "lltabcontainer.h"
#include "llviewercontrol.h"

#include <algorithm>

namespace
{
    using namespace kvui;

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }

    // The buttons are drawn by the ground, behind everything: a page that paints its own background would hide them
    void clearBackground(LLView* view)
    {
        if (LLPanel* panel = dynamic_cast<LLPanel*>(view)) { panel->setBackgroundVisible(false); }
    }

    // buttons with words on them are drawn flat; picture buttons keep their art, or they would vanish
    void adopt(KVPickView* ground, LLView* view)
    {
        clearBackground(view);
        const bool tabs = dynamic_cast<LLTabContainer*>(view) != nullptr;
        for (LLView* child : *view->getChildList())
        {
            if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(child)) { ground->addCheck(check); }
            else if (LLButton* button = dynamic_cast<LLButton*>(child))
            {
                if (button->getLabelUnselected().empty()) { continue; }
                const std::string& name = button->getName();
                ground->addFace(button, (tabs || name == "pictures_btn" || name == "compact_btn") ? KVPickView::FACE_TAB
                                : (name == "wear_btn" || name == "save_btn") ? KVPickView::FACE_MONEY : KVPickView::FACE_PLAIN);
            }
            else if (dynamic_cast<LLRadioGroup*>(child)) { continue; }
            else if (dynamic_cast<LLPanel*>(child) || dynamic_cast<LLLayoutStack*>(child)) { adopt(ground, child); }
        }
    }

    // the section headers are drawn by the skin, and made as the lists fill: this stands in for the skin in this window
    bool drawSectionHeader(LLView* header, bool selected, bool hovered)
    {
        const LLFloater* floater = header->getParentByType<LLFloater>();
        if (!floater || floater->getName() != "floater_my_appearance") { return false; }
        LLColor4 accent, accent2;
        themeColors(themeIndex(), accent, accent2);
        const LLRect rc = header->getLocalRect();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, withAlpha(accent, selected ? 0.24f : (hovered ? 0.16f : 0.08f)), true);
        dx_rect_2d(LLRect(rc.mLeft, rc.mBottom + 1, rc.mRight, rc.mBottom), withAlpha(accent, 0.4f), true);
        return true;
    }
}

void kvappearance::dress(LLFloater* floater)
{
    KVPickView* ground = floater->findChild<KVPickView>("appearance_view");
    LLView* main = floater->findChild<LLView>("main_panel");
    if (!ground || !main) { return; }

    floater->setTitle("S24 " + kvtr("Appearance"));
    // under the header line, down to the bottom; the panels inside follow
    main->setShape(LLRect(0, ground->getRect().mTop - 28, ground->getRect().getWidth(), 0));
    LLAccordionCtrlTab::sHeaderPainter = drawSectionHeader;
    adopt(ground, main);

    // the line says which of the three screens is up; looked up once
    LLView* outfit = main->findChild<LLView>("panel_outfit_edit");
    LLView* wearable = main->findChild<LLView>("panel_edit_wearable");
    const LLHandle<LLView> outfit_handle = outfit ? outfit->getHandle() : LLHandle<LLView>();
    const LLHandle<LLView> wearable_handle = wearable ? wearable->getHandle() : LLHandle<LLView>();
    ground->setUnderlay([ground, outfit_handle, wearable_handle](const LLColor4& accent)
    {
        const LLView* editor = wearable_handle.get();
        const LLView* parts = outfit_handle.get();
        const std::string title = (editor && editor->getVisible()) ? kvtr("EDIT WEARABLE") : ((parts && parts->getVisible()) ? kvtr("EDIT OUTFIT") : "S24 " + kvtr("APPEARANCE"));
        TextList text;
        addText(text, title, LLFontDX::getFontSansSerifSmallBold(), 8, ground->getLocalRect().mTop - 14, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
        flushText(text);
    });
}

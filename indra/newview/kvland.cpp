/**
 * @file kvland.cpp
 * @brief S24 About Land: header line, group frames and tidy controls behind the classic window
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

#include "kvland.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvpickers.h"
#include "kvuidraw.h"
#include "krlvhandler.h"        // KRLV_TOUCHPOINT: @showloc, see krlv/README.md
#include "llagent.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llclipboard.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llfontdx.h"
#include "lllayoutstack.h"
#include "llparcel.h"
#include "llradiogroup.h"
#include "llslurl.h"
#include "lltabcontainer.h"
#include "llviewercontrol.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include <algorithm>
#include <memory>

// +--------------------------------------------------------------------------+
// | S24 About Land                                                           |
// |                                                                          |
// | A restyle only: this window buys, sells, deeds and abandons land, so     |
// | every control keeps its place, name, confirmation and code path.         |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    // a frame round the controls from the highest to the lowest of these, on one page
    struct Group { const char* panel; std::vector<const char*> names; };
    const std::vector<Group>& groups()
    {
        static const std::vector<Group> list = {
            { "land_general_panel", { "Name:", "Description" } },
            { "land_general_panel", { "LandType", "check contrib" } },
            { "land_general_panel", { "For Sale:", "Claimed:", "Traffic:", "Scripts...", "Buy Pass...", "Buy For Group..." } },
            { "land_covenant_panel", { "estate_section_lbl", "covenant_timestamp_text" } },
            { "land_covenant_panel", { "region_section_lbl", "changeable_clause" } },
            { "land_objects_panel", { "Simulator primitive usage:", "clean other time" } },
            { "land_objects_panel", { "Object Owners:", "owner list" } },
            { "land_options_panel", { "allow_label", "check safe" } },
            { "land_options_panel", { "ShowDirectoryCheck", "snapshot_ctrl", "landing type" } },
            { "land_media_panel", { "with media:", "media_loop" } },
            { "land_audio_panel", { "MusicURL:", "obscure_moap" } },
            { "land_access_panel", { "public_access", "OwnerLimited" } },
            { "land_access_panel", { "access_stack" } },
        };
        return list;
    }

    struct Frame { LLHandle<LLView> page; std::vector<LLHandle<LLView>> members; };

    KVPickView::EFace faceFor(const std::string& name)
    {
        if (name == "Abandon Land..." || name == "Reclaim Land...") { return KVPickView::FACE_DANGER; }
        for (const char* money : { "Buy Land...", "Sell Land...", "Buy For Group...", "Buy Pass...", "Cancel Land Sale", "Linden Sale...", "Deed..." })
        {
            if (name == money) { return KVPickView::FACE_MONEY; }
        }
        return KVPickView::FACE_PLAIN;
    }

    // buttons and check boxes of the pages, not those inside other controls (lists, pickers, spinners)
    void adopt(KVPickView* ground, LLView* view)
    {
        for (LLView* child : *view->getChildList())
        {
            if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(child)) { ground->addCheck(check); }
            else if (LLButton* button = dynamic_cast<LLButton*>(child)) { ground->addFace(button, faceFor(button->getName())); }
            else if (dynamic_cast<LLRadioGroup*>(child)) { continue; }
            else if (dynamic_cast<LLPanel*>(child) || dynamic_cast<LLLayoutStack*>(child)) { adopt(ground, child); }
        }
    }

    LLParcel* shownParcel()
    {
        LLParcelSelectionHandle selection = LLViewerParcelMgr::getInstance()->getFloatingParcelSelection();
        LLParcel* parcel = selection.notNull() ? selection->getParcel() : nullptr;
        return parcel && !LLViewerParcelMgr::getInstance()->selectionEmpty() ? parcel : nullptr;
    }

    bool locationHidden() { return gKRlv.isRestricted("showloc"); }

    // the middle of the selected parcel, at the agent's height
    bool parcelPosition(LLVector3d& position, LLViewerRegion*& region)
    {
        LLVector3d low, high;
        region = LLViewerParcelMgr::getInstance()->getSelectionRegion();
        if (!region || !LLViewerParcelMgr::getInstance()->getSelection(low, high)) { return false; }
        position = (low + high) * 0.5;
        position.mdV[VZ] = gAgent.getPositionGlobal().mdV[VZ];
        return true;
    }

    // false while another parcel is being fetched, or a distant one is shown
    bool pagesShown(const LLHandle<LLView>& pages_handle)
    {
        const LLView* pages = pages_handle.get();
        return pages && pages->getVisible();
    }

    S32 chipState(const LLHandle<LLView>& pages)
    {
        return shownParcel() && !locationHidden() && pagesShown(pages) ? 0 : 2;
    }
}

void kvland::dress(LLFloater* floater, LLTabContainer* tabs)
{
    KVPickView* ground = floater->findChild<KVPickView>("land_view");
    if (!ground || !tabs) { return; }
    floater->setTitle("S24 " + kvtr("About Land"));
    ground->setTitleText("S24 " + kvtr("ABOUT LAND"));

    // looked up once: the frames are drawn every frame
    auto frames = std::make_shared<std::vector<Frame>>();
    for (const Group& group : groups())
    {
        LLView* page = tabs->findChild<LLView>(group.panel);
        if (!page) { continue; }
        Frame frame;
        frame.page = page->getHandle();
        for (const char* name : group.names)
        {
            if (LLView* member = page->findChild<LLView>(name)) { frame.members.push_back(member->getHandle()); }
        }
        if (!frame.members.empty()) { frames->push_back(frame); }
    }

    for (S32 i = 0; i < tabs->getTabCount(); ++i) { adopt(ground, tabs->getPanelByIndex(i)); }
    // the tab strip itself: its buttons are the container's own children
    for (LLView* child : *tabs->getChildList())
    {
        if (LLButton* button = dynamic_cast<LLButton*>(child)) { ground->addFace(button, KVPickView::FACE_TAB); }
    }

    const LLHandle<LLView> pages = tabs->getHandle();
    ground->addChip(kvtr("COPY SLURL"), -270, 4, 90, 20, []()
    {
        LLVector3d position;
        LLViewerRegion* region = nullptr;
        if (locationHidden() || !parcelPosition(position, region)) { return; }
        const std::string url = LLSLURL(region->getName(), region->getPosRegionFromGlobal(position)).getSLURLString();
        const LLWString wide = utf8str_to_wstring(url);
        gViewerWindow->getWindow()->copyTextToClipboard(wide);
    }, kvtr("Copy this parcel's SLurl"), [pages]() { return chipState(pages); });
    ground->addChip(kvtr("MAP"), -174, 4, 44, 20, []()
    {
        LLVector3d position;
        LLViewerRegion* region = nullptr;
        if (locationHidden() || !parcelPosition(position, region)) { return; }
        if (LLFloaterWorldMap* map = LLFloaterWorldMap::getInstance())
        {
            map->trackLocation(position);
            LLFloaterReg::showInstance("world_map", "center");
        }
    }, kvtr("Show this parcel on the World Map"), [pages]() { return chipState(pages); });

    ground->setUnderlay([ground, frames, pages](const LLColor4& accent)
    {
        LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
        LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
        const LLRect rect = ground->getLocalRect();
        TextList text;

        // the header line: which parcel, how big, and whether it is for sale
        if (const LLParcel* parcel = pagesShown(pages) ? shownParcel() : nullptr)
        {
            const S32 left = 8 + bold->getWidth("S24 " + kvtr("ABOUT LAND")) + 10;
            const S32 right = rect.getWidth() - 276;
            const std::string sale = parcel->getForSale() ? kvtrf("FOR SALE L$[PRICE]", { { "[PRICE]", llformat("%d", parcel->getSalePrice()) } })
                : kvtr("NOT FOR SALE");
            const S32 badge = sm->getWidth(sale) + 14;
            const std::string name = locationHidden() ? kvtr("(location hidden)") : parcel->getName();
            const std::string line = fitText(sm, name + llformat("  %d m\xC2\xB2", parcel->getArea()), std::max(0, right - left - badge - 8));
            const S32 mid = rect.mTop - 14;
            addText(text, line, sm, left, mid, LLColor4(0.91f, 0.93f, 0.97f, 1.f), LLFontDX::LEFT, LLFontDX::VCENTER);
            const LLRect rc(right - badge, mid + 9, right, mid - 9);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, accent, false);
            addText(text, sale, sm, (rc.mLeft + rc.mRight) / 2, mid, LLColor4(0.91f, 0.93f, 0.97f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        }

        for (const Frame& frame : *frames)
        {
            LLView* page = frame.page.get();
            if (!page || !page->isInVisibleChain()) { continue; }
            LLRect area;
            page->localRectToOtherView(page->getLocalRect(), &area, ground);
            S32 top = S32_MIN, bottom = S32_MAX;
            for (const LLHandle<LLView>& handle : frame.members)
            {
                if (LLView* member = handle.get())
                {
                    LLRect rc;
                    member->localRectToOtherView(member->getLocalRect(), &rc, ground);
                    top = std::max(top, rc.mTop);
                    bottom = std::min(bottom, rc.mBottom);
                }
            }
            if (top <= bottom) { continue; }
            const LLRect box(area.mLeft + 3, std::min(top + 2, area.mTop), area.mRight - 3, std::max(bottom - 1, area.mBottom));
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
            dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.13f), false);
        }
        flushText(text);
    });
}

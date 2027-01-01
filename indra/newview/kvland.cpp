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

#include "DXDraw2D.h"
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
#include "DXFont.h"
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

    // a frame round the controls from the highest to the lowest of these, on one page.
    // SIDE_PAIR pages have two columns; SIDE_OWN hugs its one member.
    enum ESide { SIDE_FULL, SIDE_LEFT, SIDE_RIGHT, SIDE_OWN };
    constexpr S32 RIGHT_COLUMN = 264;   // from the page's right edge: matches floater_about_land.xml
    constexpr S32 TITLE_ROW = 18;
    constexpr S32 PAD = 4;              // frame edge to the controls inside it

    struct Group { const char* panel; std::vector<const char*> names; const char* title; ESide side; };
    const std::vector<Group>& groups()
    {
        static const std::vector<Group> list = {
            { "land_general_panel", { "Name", "Description" }, nullptr, SIDE_FULL },
            { "land_general_panel", { "LandType", "check contrib" }, KVTR_NOOP("Ownership"), SIDE_FULL },
            { "land_general_panel", { "Claimed:", "For Sale:", "Sell Land...", "For sale to", "Sell with landowners objects in parcel.",
                                      "Selling with no objects in parcel." }, KVTR_NOOP("Sale"), SIDE_FULL },
            { "land_covenant_panel", { "estate_section_lbl", "estate_owner_text" }, nullptr, SIDE_FULL },
            { "land_covenant_panel", { "covenant_editor", "covenant_timestamp_text" }, KVTR_NOOP("Covenant"), SIDE_FULL },
            { "land_covenant_panel", { "region_section_lbl", "changeable_clause" }, nullptr, SIDE_FULL },
            { "land_objects_panel", { "Simulator primitive usage:", "total_objects_text" }, KVTR_NOOP("Capacity"), SIDE_FULL },
            { "land_objects_panel", { "ShowOwner", "clean other time" }, KVTR_NOOP("On this parcel"), SIDE_FULL },
            { "land_objects_panel", { "Refresh List", "owner list" }, nullptr, SIDE_FULL },
            { "land_options_panel", { "allow_label", "check safe" }, nullptr, SIDE_LEFT },
            { "land_options_panel", { "ShowDirectoryCheck", "allow_see_label" }, KVTR_NOOP("Listing and privacy"), SIDE_LEFT },
            { "land_options_panel", { "Snapshot:", "snapshot_ctrl" }, nullptr, SIDE_RIGHT },
            { "land_options_panel", { "landing_point", "landing type" }, KVTR_NOOP("Arrival"), SIDE_RIGHT },
            { "land_media_panel", { "media type", "url_description" }, KVTR_NOOP("Parcel media"), SIDE_FULL },
            { "land_media_panel", { "media texture", "media_loop" }, KVTR_NOOP("Display"), SIDE_FULL },
            { "land_audio_panel", { "music_url", "group av sound check" }, KVTR_NOOP("Music and sounds"), SIDE_FULL },
            { "land_audio_panel", { "Voice settings:", "obscure_moap" }, KVTR_NOOP("Voice and media"), SIDE_FULL },
            { "land_access_panel", { "public_access", "OwnerLimited" }, KVTR_NOOP("Who can visit"), SIDE_FULL },
            { "land_access_panel", { "Allowed_layout_panel" }, nullptr, SIDE_OWN },
            { "land_access_panel", { "Banned_layout_panel" }, nullptr, SIDE_OWN },
        };
        return list;
    }

    struct Frame { LLHandle<LLView> page; std::vector<LLHandle<LLView>> members; const char* title; ESide side; };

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
        frame.title = group.title;
        frame.side = group.side;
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
        DXFont* sm = DXFont::getFontSansSerifSmall();
        DXFont* bold = DXFont::getFontSansSerifSmallBold();
        const LLRect rect = ground->getLocalRect();
        TextList text;

        // the header line: which parcel, how big, and whether it is for sale
        if (const LLParcel* parcel = pagesShown(pages) ? shownParcel() : nullptr)
        {
            const S32 left = 8 + bold->getWidth(kvui::headTitle("S24 " + kvtr("ABOUT LAND"))) + 10;
            const S32 right = rect.getWidth() - 276;
            const std::string sale = parcel->getForSale() ? kvtrf("FOR SALE L$[PRICE]", { { "[PRICE]", llformat("%d", parcel->getSalePrice()) } })
                : kvtr("NOT FOR SALE");
            const S32 badge = sm->getWidth(sale) + 14;
            const std::string name = locationHidden() ? kvtr("(location hidden)") : parcel->getName();
            const std::string line = fitText(sm, name + llformat("  %d m\xC2\xB2", parcel->getArea()), std::max(0, right - left - badge - 8));
            const S32 mid = rect.mTop - 14;
            addText(text, line, sm, left, mid, kvpalette::tone(kvpalette::T_TEXT), DXFont::LEFT, DXFont::VCENTER);
            const LLRect rc(right - badge, mid + 9, right, mid - 9);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, accent, false);
            addText(text, sale, sm, (rc.mLeft + rc.mRight) / 2, mid, kvpalette::tone(kvpalette::T_TEXT), DXFont::HCENTER, DXFont::VCENTER);
        }

        for (const Frame& frame : *frames)
        {
            LLView* page = frame.page.get();
            if (!page || !page->isInVisibleChain()) { continue; }
            LLRect area;
            page->localRectToOtherView(page->getLocalRect(), &area, ground);
            S32 top = S32_MIN, bottom = S32_MAX, left = S32_MAX, right = S32_MIN;
            for (const LLHandle<LLView>& handle : frame.members)
            {
                if (LLView* member = handle.get(); member && member->getVisible())   // a box fits what is showing
                {
                    LLRect rc;
                    member->localRectToOtherView(member->getLocalRect(), &rc, ground);
                    top = std::max(top, rc.mTop);
                    bottom = std::min(bottom, rc.mBottom);
                    left = std::min(left, rc.mLeft);
                    right = std::max(right, rc.mRight);
                }
            }
            if (top <= bottom) { continue; }
            LLRect box(area.mLeft + 3, std::min(top + PAD + (frame.title ? TITLE_ROW : 0), area.mTop), area.mRight - 3, std::max(bottom - PAD, area.mBottom));
            if (frame.side == SIDE_LEFT) { box.mRight = area.mRight - RIGHT_COLUMN - 4; }
            else if (frame.side == SIDE_RIGHT) { box.mLeft = area.mRight - RIGHT_COLUMN; }
            else if (frame.side == SIDE_OWN) { box.mLeft = left - 4; box.mRight = right + 4; }
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(box, kvpalette::veil(0.025f), true);
            dx_rect_2d(box, kvpalette::veil(0.13f), false);
            if (frame.title) { addText(text, kvtr(frame.title), bold, box.mLeft + 9, box.mTop - 11, accent, DXFont::LEFT, DXFont::VCENTER); }
        }
        flushText(text);
    });
}

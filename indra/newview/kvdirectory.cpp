/**
 * @file kvdirectory.cpp
 * @brief S24 Search: the drawn layout of the classic search window, and its group and advert card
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

#include "kvdirectory.h"

#include "DXDraw2D.h"
#include "DXFont.h"
#include "kvclassified.h"
#include "kvlang.h"
#include "kvpickers.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llfloater.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llgroupactions.h"
#include "lltabcontainer.h"
#include "lltextbox.h"
#include "lltexteditor.h"

// +--------------------------------------------------------------------------+
// | S24 Search                                                               |
// |                                                                          |
// | The classic search keeps its panels, messages and result handling. This  |
// | file draws the look behind it and adds the card for groups and adverts,  |
// | which used to open a window each.                                        |
// +--------------------------------------------------------------------------+

static LLPanelInjector<KVSearchCard> t_panel_dir_card("panel_dir_card");

KVSearchCard::~KVSearchCard()
{
    if (mWatchingGroup) { LLGroupMgr::getInstance()->removeObserver(this); }
    if (LLAvatarPropertiesProcessor::instanceExists())
    {
        LLAvatarPropertiesProcessor::getInstance()->removeObserver(LLUUID::null, this);
    }
}

bool KVSearchCard::postBuild()
{
    const char* names[] = { "primary", "second", "third" };
    for (S32 i = 0; i < 3; ++i)
    {
        mButtons[i] = getChild<LLButton>(names[i]);
        mButtons[i]->setCommitCallback([this, i](LLUICtrl*, const LLSD&) { press(i); });
    }
    LLAvatarPropertiesProcessor::getInstance()->addObserver(LLUUID::null, this);
    return true;
}

void KVSearchCard::clear(EKind kind, const LLUUID& id)
{
    // the group observer is filed under the id it was added with
    if (mWatchingGroup)
    {
        LLGroupMgr::getInstance()->removeObserver(this);
        mWatchingGroup = false;
    }
    mKind = kind;
    mID = id;
    mPosition.clearVec();

    getChild<LLUICtrl>("picture")->setValue(LLUUID::null);
    getChild<LLTextBox>("title")->setText(kvtr("Loading..."));
    getChild<LLTextBox>("facts")->setText(LLStringUtil::null);
    getChild<LLTextEditor>("body")->setText(LLStringUtil::null);

    const bool group = kind == GROUP;
    mButtons[0]->setLabel(kvtr(group ? "Join group" : "Teleport"));
    mButtons[1]->setLabel(kvtr(group ? "Group profile" : "Show on map"));
    mButtons[2]->setLabel(kvtr("Full advert"));
    mButtons[0]->setEnabled(false);
    mButtons[1]->setEnabled(group);
    mButtons[2]->setVisible(!group);
}

void KVSearchCard::showGroup(const LLUUID& group_id)
{
    clear(GROUP, group_id);
    LLGroupMgr::getInstance()->addObserver(this);
    mWatchingGroup = true;
    fillGroup();    // what is already known
    LLGroupMgr::getInstance()->sendGroupPropertiesRequest(group_id);
}

void KVSearchCard::showClassified(const LLUUID& classified_id)
{
    clear(CLASSIFIED, classified_id);
    LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(classified_id);
}

void KVSearchCard::changed(LLGroupChange gc)
{
    if (mKind == GROUP && gc == GC_PROPERTIES) { fillGroup(); }
}

void KVSearchCard::fillGroup()
{
    const LLGroupMgrGroupData* data = LLGroupMgr::getInstance()->getGroupData(mID);
    if (!data || data->mName.empty()) { return; }

    getChild<LLUICtrl>("picture")->setValue(data->mInsigniaID);
    getChild<LLTextBox>("title")->setText(data->mName);
    getChild<LLTextBox>("facts")->setText(
        kvtrf("Members: [N]", { { "[N]", llformat("%d", data->mMemberCount) } }) + "\n"
        + kvtr(data->mOpenEnrollment ? "Open to anyone" : "By invitation") + "\n"
        + kvtrf("Join fee: L$[N]", { { "[N]", llformat("%d", data->mMembershipFee) } }));
    getChild<LLTextEditor>("body")->setText(data->mCharter);
    mButtons[0]->setEnabled(data->mOpenEnrollment && !gAgent.isInGroup(mID));
}

void KVSearchCard::processProperties(void* data, EAvatarProcessorType type)
{
    if (mKind != CLASSIFIED || type != APT_CLASSIFIED_INFO) { return; }
    const LLAvatarClassifiedInfo* info = static_cast<LLAvatarClassifiedInfo*>(data);
    if (!info || info->classified_id != mID) { return; }

    mPosition = info->pos_global;
    getChild<LLUICtrl>("picture")->setValue(info->snapshot_id);
    getChild<LLTextBox>("title")->setText(info->name);
    const std::string place = info->parcel_name.empty() ? info->sim_name : info->parcel_name + ", " + info->sim_name;
    getChild<LLTextBox>("facts")->setText(
        kvtrf("Listing price: L$[N]", { { "[N]", llformat("%d", info->price_for_listing) } }) + "\n"
        + kvtrf("Location: [PLACE]", { { "[PLACE]", place } }));
    getChild<LLTextEditor>("body")->setText(info->description);
    mButtons[0]->setEnabled(!mPosition.isExactlyZero());
    mButtons[1]->setEnabled(!mPosition.isExactlyZero());
}

void KVSearchCard::press(S32 button)
{
    if (mKind == GROUP)
    {
        if (button == 0) { LLGroupActions::join(mID); }
        else { LLGroupActions::show(mID); }
        return;
    }
    if (button == 2)
    {
        LLFloaterKVClassified::showAd(LLUUID::null, mID, true, false);
        return;
    }
    if (mPosition.isExactlyZero()) { return; }
    if (button == 0) { gAgent.teleportViaLocation(mPosition); }
    if (LLFloaterWorldMap* map = LLFloaterWorldMap::getInstance())
    {
        map->trackLocation(mPosition);
        if (button == 1) { LLFloaterReg::showInstance("world_map", "center"); }
    }
}

namespace
{
    using namespace kvui;

    // the buttons and tick boxes of a page, not those inside lists, combos or the web view
    void adopt(KVPickView* ground, LLView* view)
    {
        for (LLView* child : *view->getChildList())
        {
            if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(child)) { ground->addCheck(check); }
            else if (LLButton* button = dynamic_cast<LLButton*>(child)) { ground->addFace(button); }
        }
    }
}

void kvdirectory::dress(LLFloater* floater, LLTabContainer* tabs)
{
    KVPickView* ground = floater->findChild<KVPickView>("search_view");
    if (!ground || !tabs) { return; }
    floater->setTitle("S24 " + floater->getTitle());
    ground->setTitleText("S24 " + kvtr("SEARCH"));

    for (S32 i = 0; i < tabs->getTabCount(); ++i) { adopt(ground, tabs->getPanelByIndex(i)); }
    // the tab rail's own buttons
    for (LLView* child : *tabs->getChildList())
    {
        if (LLButton* button = dynamic_cast<LLButton*>(child)) { ground->addFace(button, KVPickView::FACE_TAB); }
    }
    if (LLView* card = floater->findChild<LLView>("panel_dir_card")) { adopt(ground, card); }

    // looked up once: these are asked every frame
    std::vector<LLHandle<LLView>> details;
    for (const char* name : { "panel_profile_secondlife", "panel_places", "panel_event_info", "panel_dir_card" })
    {
        if (LLView* view = floater->findChild<LLView>(name)) { details.push_back(view->getHandle()); }
    }
    LLView* web = tabs->findChild<LLView>("panel_dir_web");
    const LLHandle<LLView> web_page = web ? web->getHandle() : LLHandle<LLView>();

    ground->setUnderlay([ground, details, web_page](const LLColor4& accent)
    {
        const LLRect rect = ground->getLocalRect();
        const S32 top = rect.mTop - 28;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(4, top, 128, 6), kvpalette::veil(0.03f), true);

        if (const LLView* page = web_page.get(); page && page->getVisible()) { return; }     // the web page has the width

        const LLRect box(rect.mRight - 456, top, rect.mRight - 6, 6);
        dx_rect_2d(box, kvpalette::veil(0.025f), true);
        dx_rect_2d(box, kvpalette::veil(0.13f), false);
        for (const LLHandle<LLView>& handle : details)
        {
            if (const LLView* view = handle.get(); view && view->getVisible()) { return; }
        }
        TextList text;
        addText(text, kvtr("Select a result to see its details"), DXFont::getFontSansSerifSmall(),
                (box.mLeft + box.mRight) / 2, (box.mTop + box.mBottom) / 2, kvpalette::tone(kvpalette::T_TEXT), DXFont::HCENTER, DXFont::VCENTER);
        flushText(text);
    });
}

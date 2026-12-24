/**
 * @file llfloatergroups.cpp
 * @brief LLPanelGroups class implementation
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

/*
 * Shown from Edit -> Groups...
 * Shows the agent's groups and allows the edit window to be invoked.
 * Also overloaded to allow picking of a single group for assigning
 * objects and land to groups.
 */

#include "llviewerprecompiledheaders.h"

#include "llfloatergroups.h"

#include "roles_constants.h"

#include "llagent.h"
#include "llagentbenefits.h"
#include "llbutton.h"
#include "llgroupactions.h"
#include "llscrolllistctrl.h"
#include "llstartup.h"
#include "lltextbox.h"
#include "lluictrlfactory.h"
#include "lltrans.h"

using namespace LLOldEvents;

// helper functions
void init_group_list(LLScrollListCtrl* ctrl, const LLUUID& highlight_id, U64 powers_mask = GP_ALL_POWERS);

///----------------------------------------------------------------------------
/// Class LLFloaterGroupPicker
///----------------------------------------------------------------------------

LLFloaterGroupPicker::LLFloaterGroupPicker(const LLSD& seed)
:   LLFloater(seed),
    mPowersMask(GP_ALL_POWERS),
    mID(seed.asUUID())
{
//  LLUICtrlFactory::getInstance()->buildFloater(this, "floater_choose_group.xml");
}

LLFloaterGroupPicker::~LLFloaterGroupPicker()
{
}

void LLFloaterGroupPicker::setPowersMask(U64 powers_mask)
{
    mPowersMask = powers_mask;
    init_group_list(getChild<LLScrollListCtrl>("group list"), gAgent.getGroupID(), mPowersMask);
}


bool LLFloaterGroupPicker::postBuild()
{
    LLScrollListCtrl* list_ctrl = getChild<LLScrollListCtrl>("group list");
    if (list_ctrl)
    {
        init_group_list(list_ctrl, gAgent.getGroupID(), mPowersMask);
        list_ctrl->setDoubleClickCallback(onBtnOK, this);
        list_ctrl->setContextMenu(LLScrollListCtrl::MENU_GROUP);
    }

    childSetAction("OK", onBtnOK, this);

    childSetAction("Cancel", onBtnCancel, this);

    setDefaultBtn("OK");

    getChildView("OK")->setEnabled(true);

    return true;
}

void LLFloaterGroupPicker::removeNoneOption()
{
    // Remove group "none" from list. Group "none" is added in init_group_list().
    // Some UI elements use group "none", we need to manually delete it here.
    // Group "none" ID is LLUUID:null.
    LLCtrlListInterface* group_list = getChild<LLScrollListCtrl>("group list")->getListInterface();
    if(group_list)
    {
        group_list->selectByValue(LLUUID::null);
        group_list->operateOnSelection(LLCtrlListInterface::OP_DELETE);
    }
}


void LLFloaterGroupPicker::onBtnOK(void* userdata)
{
    LLFloaterGroupPicker* self = (LLFloaterGroupPicker*)userdata;
    if(self) self->ok();
}

void LLFloaterGroupPicker::onBtnCancel(void* userdata)
{
    LLFloaterGroupPicker* self = (LLFloaterGroupPicker*)userdata;
    if(self) self->closeFloater();
}


void LLFloaterGroupPicker::ok()
{
    LLCtrlListInterface *group_list = childGetListInterface("group list");
    LLUUID group_id;
    if (group_list)
    {
        group_id = group_list->getCurrentID();
    }
    mGroupSelectSignal(group_id);

    closeFloater();
}

void init_group_list(LLScrollListCtrl* group_list, const LLUUID& highlight_id, U64 powers_mask)
{
    auto count = gAgent.mGroups.size();
    LLUUID id;
    if (!group_list) return;

    group_list->operateOnAll(LLCtrlListInterface::OP_DELETE);

    for(size_t i = 0; i < count; ++i)
    {
        id = gAgent.mGroups.at(i).mID;
        LLGroupData* group_datap = &gAgent.mGroups.at(i);
        if ((powers_mask == GP_ALL_POWERS) || ((group_datap->mPowers & powers_mask) != 0))
        {
            std::string style = "NORMAL";
            if(highlight_id == id)
            {
                style = "BOLD";
            }

            LLSD element;
            element["id"] = id;
            element["columns"][0]["column"] = "name";
            element["columns"][0]["value"] = group_datap->mName;
            element["columns"][0]["font"]["name"] = "SANSSERIF";
            element["columns"][0]["font"]["style"] = style;

            group_list->addElement(element);
        }
    }

    group_list->sortOnce(0, true);

    // add "none" to list at top
    {
        std::string style = "NORMAL";
        if (highlight_id.isNull())
        {
            style = "BOLD";
        }
        LLSD element;
        element["id"] = LLUUID::null;
        element["columns"][0]["column"] = "name";
        element["columns"][0]["value"] = LLTrans::getString("GroupsNone");
        element["columns"][0]["font"]["name"] = "SANSSERIF";
        element["columns"][0]["font"]["style"] = style;

        group_list->addElement(element, ADD_TOP);
    }

    group_list->selectByValue(highlight_id);
}


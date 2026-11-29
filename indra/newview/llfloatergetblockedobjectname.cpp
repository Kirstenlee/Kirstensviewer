/**
 * @file llfloatergetblockedobjectname.cpp
 * @brief The floater that asks for the name of an object to block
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

#include "llviewerprecompiledheaders.h"

#include "llfloatergetblockedobjectname.h"

#include "llbutton.h"
#include "llfocusmgr.h"
#include "llfloaterreg.h"

//////////////////////////////////////////////////////////////////////////
//          LLFloaterGetBlockedObjectName
//////////////////////////////////////////////////////////////////////////

// Constructor/Destructor
LLFloaterGetBlockedObjectName::LLFloaterGetBlockedObjectName(const LLSD& key)
: LLFloater(key)
, mGetObjectNameCallback(nullptr)
{
}

// Destroys the object
LLFloaterGetBlockedObjectName::~LLFloaterGetBlockedObjectName()
{
    gFocusMgr.releaseFocusIfNeeded( this );
}

bool LLFloaterGetBlockedObjectName::postBuild()
{
    getChild<LLButton>("OK")->      setCommitCallback(boost::bind(&LLFloaterGetBlockedObjectName::applyBlocking, this));
    getChild<LLButton>("Cancel")->  setCommitCallback(boost::bind(&LLFloaterGetBlockedObjectName::cancelBlocking, this));
    center();

    return LLFloater::postBuild();
}

bool LLFloaterGetBlockedObjectName::handleKeyHere(KEY key, MASK mask)
{
    if (key == KEY_RETURN && mask == MASK_NONE)
    {
        applyBlocking();
        return true;
    }
    else if (key == KEY_ESCAPE && mask == MASK_NONE)
    {
        cancelBlocking();
        return true;
    }

    return LLFloater::handleKeyHere(key, mask);
}

// static
LLFloaterGetBlockedObjectName* LLFloaterGetBlockedObjectName::show(get_object_name_callback_t callback)
{
    LLFloaterGetBlockedObjectName* floater = LLFloaterReg::showTypedInstance<LLFloaterGetBlockedObjectName>("mute_object_by_name");

    floater->mGetObjectNameCallback = callback;

    // *TODO: mantipov: should LLFloaterGetBlockedObjectName be closed when panel is closed?
    // old Floater dependency is not enable in panel
    // addDependentFloater(floater);

    return floater;
}

//////////////////////////////////////////////////////////////////////////
// Private Section
void LLFloaterGetBlockedObjectName::applyBlocking()
{
    if (mGetObjectNameCallback)
    {
        const std::string& text = getChild<LLUICtrl>("object_name")->getValue().asString();
        mGetObjectNameCallback(text);
    }
    closeFloater();
}

void LLFloaterGetBlockedObjectName::cancelBlocking()
{
    closeFloater();
}

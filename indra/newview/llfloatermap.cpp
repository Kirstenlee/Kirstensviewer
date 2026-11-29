/**
 * @file llfloatermap.cpp
 * @brief The "mini-map" or radar in the upper right part of the screen.
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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

// self include
#include "llfloatermap.h"

// Library includes
#include "llfloaterreg.h"
#include "llfontdx.h"
#include "llglheaders.h"

// Viewer includes
#include "llagentcamera.h"
#include "llviewercontrol.h"
#include "llnetmap.h"
#include "lltracker.h"
#include "llviewercamera.h"
#include "lldraghandle.h"
#include "lltextbox.h"
#include "llfloaterworldmap.h"
#include "llagent.h"

//
// Constants
//

//
// Member functions
//

LLFloaterMap::LLFloaterMap(const LLSD& key)
    : LLFloater(key),
      mMap(NULL)
{
}

LLFloaterMap::~LLFloaterMap()
{
}

bool LLFloaterMap::postBuild()
{
    mMap = getChild<LLNetMap>("Net Map");
    mMap->setToolTipMsg(getString("ToolTipMsg"));
    mMap->setParcelNameMsg(getString("ParcelNameMsg"));
    mMap->setParcelSalePriceMsg(getString("ParcelSalePriceMsg"));
    mMap->setParcelSaleAreaMsg(getString("ParcelSaleAreaMsg"));
    mMap->setParcelOwnerMsg(getString("ParcelOwnerMsg"));
    mMap->setRegionNameMsg(getString("RegionNameMsg"));
    mMap->setToolTipHintMsg(getString("ToolTipHintMsg"));
    mMap->setAltToolTipHintMsg(getString("AltToolTipHintMsg"));
    sendChildToBack(mMap);

    // S24 : the buttons, the compass ring and the settings drawer are drawn by the map itself
    mMap->setShowControls(true);

    // Get the drag handle all the way in back
    sendChildToBack(getDragHandle());

    // keep onscreen
    gFloaterView->adjustToFitScreen(this, false);

    return true;
}

bool LLFloaterMap::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    // If floater is minimized, minimap should be shown on doubleclick (STORM-299)
    if (isMinimized())
    {
        setMinimized(false);
        return true;
    }

    // S24 : this floater takes the double click before its children do, so a quick second click on one of the map's buttons or on
    // its drawer is handed to the map as another click, and the rest is worked out from where the click is on the map
    const S32 map_x = x - mMap->getRect().mLeft;
    const S32 map_y = y - mMap->getRect().mBottom;
    if (mMap->mShowControls && mMap->handleChip(map_x, map_y))
    {
        return true;
    }

    LLVector3d pos_global = mMap->viewPosToGlobal(map_x, map_y);

    LLTracker::stopTracking(false);
    LLFloaterWorldMap* world_map = LLFloaterWorldMap::getInstance();
    if (world_map)
    {
        world_map->trackLocation(pos_global);
    }

    if (gSavedSettings.getBOOL("DoubleClickTeleport"))
    {
        // If DoubleClickTeleport is on, double clicking the minimap will teleport there
        gAgent.teleportViaLocationLookAt(pos_global);
    }
    else if (gSavedSettings.getBOOL("DoubleClickShowWorldMap"))
    {
        LLFloaterReg::showInstance("world_map");
    }
    return true;
}

// virtual
void LLFloaterMap::draw()
{
    // Note: we can't just gAgent.check cameraMouselook() because the transition states are wrong.
    if(gAgentCamera.cameraMouselook())
    {
        setMouseOpaque(false);
        getDragHandle()->setMouseOpaque(false);
    }
    else
    {
        setMouseOpaque(true);
        getDragHandle()->setMouseOpaque(true);
    }

    LLFloater::draw();
}

LLFloaterMap* LLFloaterMap::getInstance()
{
    return LLFloaterReg::getTypedInstance<LLFloaterMap>("mini_map");
}

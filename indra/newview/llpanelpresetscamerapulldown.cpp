/**
 * @file llpanelpresetscamerapulldown.cpp
 * @brief A panel showing a quick way to pick camera presets
 *
 * $LicenseInfo:firstyear=2017&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2017, Linden Research, Inc.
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

/**
 * [S24] drawn drop-down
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

#include "llpanelpresetscamerapulldown.h"

#include "kvlang.h"
#include "llfloatercamera.h"
#include "llfloaterreg.h"
#include "llpresetsmanager.h"
#include "lltrans.h"
#include "llviewercontrol.h"

// [S24] XUI is the shell only; everything inside is drawn
LLPanelPresetsCameraPulldown::LLPanelPresetsCameraPulldown()
:   KVDropPanel(240)
{
    buildFromFile("panel_presets_camera_pulldown.xml");
}

// [LL] follow the preset list
bool LLPanelPresetsCameraPulldown::postBuild()
{
    LLPresetsManager* presetsMgr = LLPresetsManager::getInstance();
    if (presetsMgr)
    {
        // Make sure there is a default preference file
        presetsMgr->createMissingDefault(PRESETS_CAMERA);
        presetsMgr->startWatching(PRESETS_CAMERA);

        presetsMgr->setPresetListChangeCameraCallback(boost::bind(&LLPanelPresetsCameraPulldown::populatePanel, this));
    }
    populatePanel();

    return LLPanelPulldown::postBuild();
}

// [S24] the names are read from disk here, not while drawing
void LLPanelPresetsCameraPulldown::populatePanel()
{
    LLPresetsManager::getInstance()->loadPresetNamesFromDir(PRESETS_CAMERA, mPresetNames, DEFAULT_BOTTOM);
}

// [S24] a row per view, the one in force lit
void LLPanelPresetsCameraPulldown::layout()
{
    header(kvtr("CAMERA VIEWS"));

    std::string active = gSavedSettings.getString("PresetCameraActive");
    if (active == PRESETS_DEFAULT)
    {
        active = LLTrans::getString(PRESETS_DEFAULT);
    }

    const S32 max_rows = 10;
    const S32 first = scrollFirst((S32)mPresetNames.size(), max_rows);
    S32 row = 0;
    for (const std::string& name : mPresetNames)
    {
        if (row >= first && row < first + max_rows)
        {
            listRow(name, name == active,
                    [this, name]()
                    {
                        setVisible(false);
                        LLFloaterCamera::switchToPreset(name);
                    });
        }
        ++row;
    }

    skip(4);
    pills({ { kvtr("Camera controls"), true, false,
              [this]() { setVisible(false); LLFloaterReg::toggleInstanceOrBringToFront("camera"); } } });
}

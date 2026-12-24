/**
 * @file kvprefsactions.h
 * @brief What Preferences does beyond writing a setting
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

#ifndef KV_PREFSACTIONS_H
#define KV_PREFSACTIONS_H

#include <string>
#include <vector>

namespace kvact
{
    // once at startup: the settings that act as soon as they change
    void init();
    void initDoNotDisturbResponse();

    // online status and search visibility, held until applyAccountInfo()
    void requestAccountInfo();
    void updateUserInfo(const std::string& visibility);
    void applyAccountInfo();
    void cancelAccountInfo();
    bool hideOnlineEditable();
    bool searchEditable();
    bool hideOnlineStatus();
    void setHideOnlineStatus(bool hide);
    bool allowSearchPublish();
    void setAllowSearchPublish(bool allow);

    // graphics
    void setQualityLevel(U32 level);
    void setHardwareDefaults();
    void refreshGraphics();
    void getGraphicsPresetSettings(std::vector<std::string>& names);
    void updateMaxComplexity();
    void updateMaxNonImpostors();

    // cache, chat logs, skin, maturity, clicks
    void clearCache();
    void clearBrowserCache();
    void pickCacheFolder();
    void resetCacheFolder();
    void pickLogFolder();
    void applyLogPathChange();
    void cancelLogPathChange();
    void deleteTranscripts();
    void onChangeMaturity();
    void getClickActions(S32& single, S32& dbl);
    void setClickActions(S32 single, S32 dbl);
}

#endif // KV_PREFSACTIONS_H

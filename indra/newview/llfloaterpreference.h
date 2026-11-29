/**
 * @file llfloaterpreference.h
 * @brief LLPreferenceCore class definition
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
 * App-wide preferences.  Note that these are not per-user,
 * because we need to load many preferences before we have
 * a login name.
 */

#ifndef LL_LLFLOATERPREFERENCE_H
#define LL_LLFLOATERPREFERENCE_H

#include "llfloater.h"
#include "llavatarpropertiesprocessor.h"
#include "llconversationlog.h"
#include "llgamecontrol.h"
#include "llkeyconflict.h"
#include "llscrolllistcell.h"
#include "llscrolllistctrl.h"
#include "llsearcheditor.h"
#include "llsetkeybinddialog.h"
#include "llspinctrl.h"

class LLPanelLCD;
class LLPanelDebug;
class LLMessageSystem;
class LLComboBox;
class LLScrollListCtrl;
class LLScrollListCell;
class LLSliderCtrl;
class LLSD;
class LLTextBox;



typedef enum
    {
        GS_LOW_GRAPHICS,
        GS_MID_GRAPHICS,
        GS_HIGH_GRAPHICS,
        GS_ULTRA_GRAPHICS

    } EGraphicsSettings;

// Floater to control preferences (display, audio, bandwidth, general.
class LLBandwidthUpdater;

class LLFloaterPreference : public LLFloater, public LLAvatarPropertiesObserver
{
public:
    LLFloaterPreference(const LLSD& key);
    ~LLFloaterPreference();

    void apply();
    void cancel(const std::vector<std::string> settings_to_skip = {});
    virtual bool postBuild() override;

    static void refreshInstance();

    // static data update, called from message handler
    static void updateUserInfo(const std::string& visibility);

    // refresh all the graphics preferences menus
    static void refreshEnabledGraphics();

    // translate user's do not disturb response message according to current locale if message is default, otherwise do nothing
    static void initDoNotDisturbResponse();

    // update Show Favorites checkbox

    void processProperties( void* pData, EAvatarProcessorType type ) override;
    void saveAvatarProperties( void );
    static void saveAvatarPropertiesCoro(const std::string url, bool allow_publish);
    void getControlNames(std::vector<std::string>& names);
    // updates click/double-click action controls depending on values from settings.xml

    void        onBtnOK(const LLSD& userdata);
    void        onBtnCancel(const LLSD& userdata);

protected:


    // set value of "DoNotDisturbResponseChanged" in account settings depending on whether do not disturb response
    // string differs from default after user changes.
    // if the custom settings box is clicked
    void onChangeCustom();
    void updateMeterText(LLUICtrl* ctrl);
    // callback for defaults
    void setRecommended();
    // callback for when client modifies a render option
    void onRenderOptionEnable();
    // callback for when client turns on impostors
    void onAvatarImpostorsEnable();

    // callback for commit in the "Single click on land" and "Double click on land" comboboxes.
    // updates click/double-click action keybindngs depending on view values

public:
    // This function squirrels away the current values of the controls so that
    // cancel() can restore them.
    void saveSettings();
    void setHardwareDefaults();   // S24: S24 Preferences calls it


    void onClickClearCache();            // Clear viewer texture cache, file cache on next startup
    void onClickBrowserClearCache();     // Clear web history and caches as well as viewer caches above
    void onDeleteTranscripts();
    void applyLogPathChange();           // S24: moves the transcripts to a new log folder, as OK did
    // S24: S24 Preferences shows and sets the account's online status and search visibility
    bool hideOnlineEditable();
    bool searchEditable() const { return mGotPersonalInfo && mAvatarDataInitialized; }
    bool hideOnlineStatus();
    void setHideOnlineStatus(bool hide);
    bool allowSearchPublish();
    void setAllowSearchPublish(bool allow);
    void applyAccountInfo();             // sends what changed to the grid
    void cancelAccountInfo();            // puts both back to what the grid last said
    void cancelLogPathChange();          // S24: forgets a log folder that was picked and not applied
    void onClickSetCache();
    void changeCachePath(const std::vector<std::string>& filenames, std::string proposed_name);
    void onClickResetCache();
    void applySkinChange();              // S24: a new skin needs a restart; says so
    // S24: the avatar limits are kept as two sliders' values and turned into the real settings here
    void updateMaxNonImpostors();
    void updateMaxComplexity();
    // S24: what a click on the ground does in third person: 0 nothing, 1 walk to, and for a double click 2 teleport to
    void getClickActions(S32& single, S32& dbl);
    void setClickActions(S32 single, S32 dbl);
    void onClickLogPath();
    void changeLogPath(const std::vector<std::string>& filenames, std::string proposed_name);
    bool moveTranscriptsAndLog();
    void setPersonalInfo(const std::string& visibility);
    void onCommitWindowedMode();
    void refresh() override; // Refresh enable/disable
    // if the quality radio buttons are changed
    void onChangeQuality(const LLSD& data);

    void refreshUI();

    void onChangeMaturity();
	// S24
    void saveGraphicsPreset(std::string& preset);

    void setRecommendedSettings();

private:

    void onDeleteTranscriptsResponse(const LLSD& notification, const LLSD& response);
    void updateIndirectMaxNonImpostors(const LLSD& newvalue);
    static bool loadFromFilename(const std::string& filename, std::map<std::string, std::string> &label_map);

    static std::string sSkin;
    bool mGotPersonalInfo;
    bool mAvatarDataInitialized;
    U32 mLastQualityLevel = 0;
    std::string mPriorInstantMessageLogPath;

    bool mOriginalHideOnlineStatus;
    std::string mDirectoryVisibility;

    bool mAllowPublish; // Allow showing agent in search
    bool mAllowPublishNow = false;       // S24: what S24 Preferences shows and sets
    bool mHideOnlineNow = false;
    bool mHideOnlineEditable = false;
    std::string mSavedCameraPreset;
    std::string mSavedGraphicsPreset;
    std::map<std::string, LLSD> mGraphicsSaved;     // S24: the graphics settings kept by saveSettings()
    LOG_CLASS(LLFloaterPreference);
    // S24: true while an async ChatService transcript-delete sweep is in flight.
    bool            mDeleteTranscriptsPending = false;

    boost::signals2::connection	mImpostorsChangedSignal;
    boost::signals2::connection mBandwidthChangedSignal;
    LLBandwidthUpdater* mBandwidthUpdater = nullptr;

};

class LLAvatarComplexityControls
{
  public:
    static void updateMax(LLSliderCtrl* slider, LLTextBox* value_label, bool short_val = false);
    static void setText(U32 value, LLTextBox* text_box, bool short_val = false);
    static void setIndirectControls();
    static void setIndirectMaxNonImpostors();
    static void setIndirectMaxArc();
    LOG_CLASS(LLAvatarComplexityControls);
};

class LLFloaterPreferenceProxy : public LLFloater
{
public:
    LLFloaterPreferenceProxy(const LLSD& key);
    ~LLFloaterPreferenceProxy();

    /// show off our menu
    static void show();
    void cancel();

protected:
    bool postBuild() override;
    void onOpen(const LLSD& key) override;
    void onClose(bool app_quitting) override;
    void saveSettings();
    void onBtnOk();
    void onBtnCancel();
    void onClickCloseBtn(bool app_quitting = false) override;

    void onChangeSocksSettings();

private:

    bool mSocksSettingsDirty;
    typedef std::map<LLControlVariable*, LLSD> control_values_map_t;
    control_values_map_t mSavedValues;
    LOG_CLASS(LLFloaterPreferenceProxy);
};


#endif  // LL_LLPREFERENCEFLOATER_H

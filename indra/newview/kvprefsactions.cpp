/**
 * @file kvprefsactions.cpp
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

// +--------------------------------------------------------------------------+
// | kvprefsactions.cpp                                                       |
// | [S24] The work behind S24 Preferences that needs no window:              |
// |       settings that act on change, account visibility, graphics levels,  |
// |       cache and chat log folders, transcripts and click bindings         |
// | [LL]  Bodies from the retired Preferences window                         |
// +--------------------------------------------------------------------------+

#include "llviewerprecompiledheaders.h"
#include "kvprefsactions.h"

#include "kvprefspage.h"
#include "llagent.h"
#include "llagentcamera.h"
#include "llappviewer.h"
#include "llavatarnamecache.h"
#include "llavatarpropertiesprocessor.h"
#include "llchatservicehistory.h"
#include "llconversationlog.h"
#include "llcorehttputil.h"
#include "llcoros.h"
#include "lldir.h"
#include "lldirpicker.h"
#include "lleventtimer.h"
#include "llfeaturemanager.h"
#include "llfile.h"
#include "llfloaterimsession.h"
#include "llfloaterimsessiontab.h"
#include "llfloaterkvprefs.h"
#include "llfloaterreg.h"
#include "llkeyconflict.h"
#include "lllogchat.h"
#include "llnavigationbar.h"
#include "llnotificationsutil.h"
#include "llpresetsmanager.h"
#include "llsearchcombobox.h"
#include "llstartup.h"
#include "llteleporthistorystorage.h"
#include "lltrans.h"
#include "llviewerchat.h"
#include "llviewercontrol.h"
#include "llviewermedia.h"
#include "llviewerthrottle.h"
#include "llvoavatar.h"

namespace
{
// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+
const char* const VISIBILITY_DEFAULT = "default";
const char* const VISIBILITY_HIDDEN = "hidden";

// the slider position that means no limit, and the complexity range the other positions cover
const U32 INDIRECT_MAX_ARC_OFF = 101;
const U32 MIN_INDIRECT_ARC_LIMIT = 1;
const U32 MAX_INDIRECT_ARC_LIMIT = INDIRECT_MAX_ARC_OFF - 1;
const F32 MIN_ARC_LIMIT = 20000.0f;
const F32 MAX_ARC_LIMIT = 350000.0f;
const F32 MIN_ARC_LOG = log(MIN_ARC_LIMIT);
const F32 MAX_ARC_LOG = log(MAX_ARC_LIMIT);
const F32 ARC_LIMIT_MAP_SCALE = (MAX_ARC_LOG - MIN_ARC_LOG) / (MAX_INDIRECT_ARC_LIMIT - MIN_INDIRECT_ARC_LIMIT);

const F32 BANDWIDTH_UPDATER_TIMEOUT = 0.5f;

std::string sPriorLogPath;          // set while a new chat log folder waits for Done
U32 sLastQualityLevel = 0;

bool sGotPersonalInfo = false;
bool sAvatarDataInitialized = false;
bool sOriginalHideOnlineStatus = false;
bool sHideOnlineNow = false;
bool sHideOnlineEditable = false;
bool sAllowPublish = false;
bool sAllowPublishNow = false;
std::string sDirectoryVisibility;

// +--------------------------------------------------------------------------+
// | SETTINGS THAT ACT ON CHANGE                                              |
// +--------------------------------------------------------------------------+
// [LL] pushes the bandwidth limit to the throttle
bool handleBandwidthChanged(const LLSD& newvalue)
{
    gViewerThrottle.setMaxBandwidth((F32) newvalue.asReal());
    return true;
}

// S24 : the bandwidth setting reaches the viewer's throttle once it has stopped changing for a moment
class LLBandwidthUpdater : public LLEventTimer
{
public:
    LLBandwidthUpdater(F32 period) : LLEventTimer(period) { mEventTimer.stop(); }
    void update(const LLSD& new_value)
    {
        mNewValue = new_value;
        mEventTimer.start();
    }

protected:
    bool tick() override
    {
        handleBandwidthChanged(mNewValue);
        mEventTimer.stop();
        return false;
    }

private:
    LLSD mNewValue;
};

// [LL] name tags follow the username setting
void handleNameTagOptionChanged(const LLSD& newvalue)
{
    LLAvatarNameCache::getInstance()->setUseUsernames(gSavedSettings.getBOOL("NameTagShowUsernames"));
    LLVOAvatar::invalidateNameTags();
}

// [LL] name tags follow the display name setting
void handleDisplayNamesOptionChanged(const LLSD& newvalue)
{
    LLAvatarNameCache::getInstance()->setUseDisplayNames(newvalue.asBoolean());
    LLVOAvatar::invalidateNameTags();
}

// [LL] leaves the appearance camera when automatic movement is switched off
void handleAppearanceCameraMovementChanged(const LLSD& newvalue)
{
    if(!newvalue.asBoolean() && gAgentCamera.getCameraMode() == CAMERA_MODE_CUSTOMIZE_AVATAR)
    {
        gAgentCamera.changeCameraToDefault();
        gAgentCamera.resetView();
    }
}

// +--------------------------------------------------------------------------+
// | ACCOUNT                                                                  |
// +--------------------------------------------------------------------------+
// [LL] tells the grid whether to show the profile in search
void saveAvatarPropertiesCoro(const std::string cap_url, bool allow_publish)
{
    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("put_avatar_properties_coro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpHeaders::ptr_t httpHeaders;

    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();
    httpOpts->setFollowRedirects(true);

    std::string finalUrl = cap_url + "/" + gAgentID.asString();
    LLSD data;
    data["allow_publish"] = allow_publish;

    LLSD result = httpAdapter->putAndSuspend(httpRequest, finalUrl, data, httpOpts, httpHeaders);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        LL_WARNS("Preferences") << "Failed to put agent information " << data << " for id " << gAgentID << LL_ENDL;
        return;
    }

    LL_DEBUGS("Preferences") << "Agent id: " << gAgentID << " Data: " << data << " Result: " << httpResults << LL_ENDL;
}

// [S24] receives the search visibility the grid holds
class AccountObserver : public LLAvatarPropertiesObserver
{
public:
    void processProperties(void* pData, EAvatarProcessorType type) override
    {
        if (APT_PROPERTIES_LEGACY != type) { return; }
        const LLAvatarLegacyData* data = static_cast<const LLAvatarLegacyData*>(pData);
        if (data && data->avatar_id == gAgent.getID() && data->avatar_id.notNull())
        {
            sAllowPublish = (bool)(data->flags & AVATAR_ALLOW_PUBLISH);
            sAvatarDataInitialized = true;
            sAllowPublishNow = sAllowPublish;
        }
    }
};
AccountObserver sAccountObserver;

// +--------------------------------------------------------------------------+
// | GRAPHICS                                                                 |
// +--------------------------------------------------------------------------+
// [LL] the complexity limit an IndirectMaxComplexity value stands for
U32 maxArcForIndirect(U32 indirect_value)
{
    U32 max_arc;

    if (INDIRECT_MAX_ARC_OFF == indirect_value)
    {
        // The 'off' position is when the slider is all the way to the right,
        // which is a value of INDIRECT_MAX_ARC_OFF,
        // so it is necessary to set max_arc to 0 disable muted avatars.
        max_arc = 0;
    }
    else
    {
        // if this is changed, the inverse calculation in setIndirectMaxArc
        // must be changed to match
        max_arc = (U32)ll_round(exp(MIN_ARC_LOG + (ARC_LIMIT_MAP_SCALE * (indirect_value - MIN_INDIRECT_ARC_LIMIT))));
    }
    return max_arc;
}

// [LL] zero means no limit, which is the top of the slider
void setIndirectMaxNonImpostors()
{
    U32 max_non_impostors = gSavedSettings.getU32("RenderAvatarMaxNonImpostors");
    // for this one, we just need to make zero, which means off, the max value of the slider
    U32 indirect_max_non_impostors = (0 == max_non_impostors) ? LLVOAvatar::NON_IMPOSTORS_MAX_SLIDER : max_non_impostors;
    gSavedSettings.setU32("IndirectMaxNonImpostors", indirect_max_non_impostors);
}

// [LL] the inverse of maxArcForIndirect()
void setIndirectMaxArc()
{
    U32 max_arc = gSavedSettings.getU32("RenderAvatarMaxComplexity");
    U32 indirect_max_arc;
    if (0 == max_arc)
    {
        // the off position is all the way to the right, so set to control max
        indirect_max_arc = INDIRECT_MAX_ARC_OFF;
    }
    else
    {
        // This is the inverse of the calculation in updateMaxComplexity
        indirect_max_arc = (U32)ll_round(((log(F32(max_arc)) - MIN_ARC_LOG) / ARC_LIMIT_MAP_SCALE)) + MIN_INDIRECT_ARC_LIMIT;
    }
    gSavedSettings.setU32("IndirectMaxComplexity", indirect_max_arc);
}

// [LL] a non-zero limit set elsewhere moves the slider to match
void onMaxNonImpostorsChanged(const LLSD& newvalue)
{
    const U32 value = newvalue.asInteger();
    if (value != 0 && value != gSavedSettings.getU32("IndirectMaxNonImpostors"))
    {
        gSavedSettings.setU32("IndirectMaxNonImpostors", value);
    }
}

// +--------------------------------------------------------------------------+
// | CACHE, CHAT LOGS, CLICKS                                                 |
// +--------------------------------------------------------------------------+
// [LL] the answer to the confirmation
bool callback_clear_cache(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if ( option == 0 ) // YES
    {
        // flag client texture cache for clearing next time the client runs
        gSavedSettings.setBOOL("PurgeCacheOnNextStartup", true);
        LLNotificationsUtil::add("CacheWillClear");
    }

    return false;
}

// [LL] the answer to the confirmation
bool callback_clear_browser_cache(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
    if ( option == 0 ) // YES
    {
        // clean web
        LLViewerMedia::getInstance()->clearAllCaches();
        LLViewerMedia::getInstance()->clearAllCookies();

        // clean nav bar history
        LLNavigationBar::getInstance()->clearHistoryCache();

        // flag client texture cache for clearing next time the client runs
        gSavedSettings.setBOOL("PurgeCacheOnNextStartup", true);
        LLNotificationsUtil::add("CacheWillClear");

        LLSearchHistory::getInstance()->clearHistory();
        LLSearchHistory::getInstance()->save();
        LLSearchComboBox* search_ctrl = LLNavigationBar::getInstance()->getChild<LLSearchComboBox>("search_combo_box");
        search_ctrl->clearHistory();

        LLTeleportHistoryStorage::getInstance()->purgeItems();
        LLTeleportHistoryStorage::getInstance()->save();
    }

    return false;
}

// [LL] takes the picked cache folder
void changeCachePath(const std::vector<std::string>& filenames, std::string proposed_name)
{
    std::string dir_name = filenames[0];
    // [S24] any folder but the default gets the cache in its own subfolder: clearing the cache deletes its contents
    static const std::string own_folder("S24 Cache");
    if (!dir_name.empty() && dir_name != proposed_name && dir_name != gDirUtilp->getCacheDir(true)
        && LLStringUtil::compareInsensitive(gDirUtilp->getBaseFileName(dir_name), own_folder) != 0)
    {
        dir_name = gDirUtilp->add(dir_name, own_folder);
    }
    if (!dir_name.empty() && dir_name != proposed_name)
    {
        std::string new_top_folder(gDirUtilp->getBaseFileName(dir_name));
        LLNotificationsUtil::add("CacheWillBeMoved");
        gSavedSettings.setString("NewCacheLocation", dir_name);
        gSavedSettings.setString("NewCacheLocationTopFolder", new_top_folder);
    }
    else
    {
        std::string cache_location = gDirUtilp->getCacheDir();
        gSavedSettings.setString("CacheLocation", cache_location);
        std::string top_folder(gDirUtilp->getBaseFileName(cache_location));
        gSavedSettings.setString("CacheLocationTopFolder", top_folder);
    }
}

// [LL] takes the picked chat log folder
void changeLogPath(const std::vector<std::string>& filenames, std::string proposed_name)
{
    //Path changed
    if (proposed_name != filenames[0])
    {
        gSavedPerAccountSettings.setString("InstantMessageLogPath", filenames[0]);
        sPriorLogPath = proposed_name;
    }
}

// [LL] moves transcripts and the conversation log, or leaves both where they were
bool moveTranscriptsAndLog()
{
    std::string instantMessageLogPath(gSavedPerAccountSettings.getString("InstantMessageLogPath"));
    std::string chatLogPath = gDirUtilp->add(instantMessageLogPath, gDirUtilp->getUserName());

    bool madeDirectory = false;

    //Does the directory really exist, if not then make it
    if (!LLFile::isdir(chatLogPath))
    {
        //mkdir success is defined as zero
        if (LLFile::mkdir(chatLogPath) != 0)
        {
            return false;
        }
        madeDirectory = true;
    }

    std::string originalConversationLogDir = LLConversationLog::instance().getFileName();
    std::string targetConversationLogDir = gDirUtilp->add(chatLogPath, "conversation.log");
    //Try to move the conversation log
    if (!LLConversationLog::instance().moveLog(originalConversationLogDir, targetConversationLogDir))
    {
        //Couldn't move the log and created a new directory so remove the new directory
        if (madeDirectory)
        {
            LLFile::rmdir(chatLogPath);
        }
        return false;
    }

    //Attempt to move transcripts
    std::vector<std::string> listOfTranscripts;
    std::vector<std::string> listOfFilesMoved;

    LLLogChat::getListOfTranscriptFiles(listOfTranscripts);

    if (!LLLogChat::moveTranscripts(gDirUtilp->getChatLogsDir(),
                                    instantMessageLogPath,
                                    listOfTranscripts,
                                    listOfFilesMoved))
    {
        //Couldn't move all the transcripts so restore those that moved back to their old location
        LLLogChat::moveTranscripts(instantMessageLogPath,
            gDirUtilp->getChatLogsDir(),
            listOfFilesMoved);

        //Move the conversation log back
        LLConversationLog::instance().moveLog(targetConversationLogDir, originalConversationLogDir);

        if (madeDirectory)
        {
            LLFile::rmdir(chatLogPath);
        }

        return false;
    }

    gDirUtilp->setChatLogsDir(instantMessageLogPath);
    gDirUtilp->updatePerAccountChatLogsDir();

    return true;
}

// [S24] sets or clears one mouse binding
void set_click_binding(LLKeyConflictHandler& handler, const std::string& control, EMouseClickType click, bool set)
{
    if (!handler.canAssignControl(control)) { return; }
    const bool recorded = handler.canHandleControl(control, click, KEY_NONE, MASK_NONE);
    if (set)
    {
        if (recorded) { return; }
        S32 index = 0;
        for (S32 i = 0; i < 3; i++)
        {
            if (handler.getControl(control, i).isEmpty())
            {
                index = i;
                break;
            }
        }
        handler.registerControl(control, index, click, KEY_NONE, MASK_NONE, true);
    }
    else if (recorded)
    {
        for (S32 i = 0; i < 3; i++)
        {
            const LLKeyData data = handler.getControl(control, i);
            if (data.mMouse == click && data.mKey == KEY_NONE && data.mMask == MASK_NONE) { handler.clearControl(control, i); }
        }
    }
}
} // namespace

namespace kvact
{
// +--------------------------------------------------------------------------+
// | STARTUP                                                                  |
// +--------------------------------------------------------------------------+
// [S24] connects the settings that act on change; call once, after the UI is up
void init()
{
    gSavedSettings.getControl("NameTagShowUsernames")->getCommitSignal()->connect(boost::bind(&handleNameTagOptionChanged, _2));
    gSavedSettings.getControl("NameTagShowFriends")->getCommitSignal()->connect(boost::bind(&handleNameTagOptionChanged, _2));
    gSavedSettings.getControl("UseDisplayNames")->getCommitSignal()->connect(boost::bind(&handleDisplayNamesOptionChanged, _2));
    gSavedSettings.getControl("AppearanceCameraMovement")->getCommitSignal()->connect(boost::bind(&handleAppearanceCameraMovementChanged, _2));
    gSavedSettings.getControl("RenderAvatarMaxNonImpostors")->getSignal()->connect(boost::bind(&onMaxNonImpostorsChanged, _2));

    static LLBandwidthUpdater* bandwidth = new LLBandwidthUpdater(BANDWIDTH_UPDATER_TIMEOUT);
    gSavedSettings.getControl("ThrottleBandwidthKBPS")->getSignal()->connect(boost::bind(&LLBandwidthUpdater::update, bandwidth, _2));

    gSavedSettings.getControl("ChatFontSize")->getSignal()->connect(boost::bind(&LLFloaterIMSessionTab::processChatHistoryStyleUpdate, false));
    gSavedSettings.getControl("ChatFontSize")->getSignal()->connect(boost::bind(&LLViewerChat::signalChatFontChanged));
    gSavedSettings.getControl("PreferredMaturity")->getSignal()->connect(boost::bind(&onChangeMaturity));

#ifdef LL_DISCORD
    gSavedSettings.getControl("EnableDiscord")->getCommitSignal()->connect(boost::bind(&LLAppViewer::updateDiscordActivity));
    gSavedSettings.getControl("ShowDiscordActivityDetails")->getCommitSignal()->connect(boost::bind(&LLAppViewer::updateDiscordActivity));
    gSavedSettings.getControl("ShowDiscordActivityState")->getCommitSignal()->connect(boost::bind(&LLAppViewer::updateDiscordActivity));
#endif
}

// [LL] the default message is localized until the user changes it
void initDoNotDisturbResponse()
{
    if (!gSavedPerAccountSettings.getBOOL("DoNotDisturbResponseChanged"))
    {
        gSavedPerAccountSettings.setString("DoNotDisturbModeResponse", LLTrans::getString("DoNotDisturbModeResponseDefault"));
    }
}

// +--------------------------------------------------------------------------+
// | ACCOUNT                                                                  |
// +--------------------------------------------------------------------------+
// [S24] asks the grid for both values; the observer is added here, once the agent is known
void requestAccountInfo()
{
    LLAvatarPropertiesProcessor::getInstance()->addObserver(gAgent.getID(), &sAccountObserver);
    gAgent.sendAgentUserInfoRequest();
    LLAvatarPropertiesProcessor::getInstance()->sendAvatarLegacyPropertiesRequest(gAgent.getID());
}

// [LL] the online status the grid holds
void updateUserInfo(const std::string& visibility)
{
    sGotPersonalInfo = true;
    sDirectoryVisibility = visibility;

    // the other values of the visibility (a liaison's) cannot be set with a switch
    sHideOnlineEditable = (visibility == VISIBILITY_DEFAULT || visibility == VISIBILITY_HIDDEN);
    sOriginalHideOnlineStatus = (visibility != VISIBILITY_DEFAULT);
    sHideOnlineNow = sOriginalHideOnlineStatus;
}

// [LL] sends whatever differs from what the grid last said
void applyAccountInfo()
{
    if (sGotPersonalInfo && sHideOnlineNow != sOriginalHideOnlineStatus)
    {
        sDirectoryVisibility = sHideOnlineNow ? VISIBILITY_HIDDEN : VISIBILITY_DEFAULT;
        sOriginalHideOnlineStatus = sHideOnlineNow;
        gAgent.sendAgentUpdateUserInfo(sDirectoryVisibility);
    }

    if (LLStartUp::getStartupState() == STATE_STARTED && sAvatarDataInitialized && sAllowPublishNow != sAllowPublish)
    {
        const std::string cap_url = gAgent.getRegionCapability("AgentProfile");
        if (!cap_url.empty())
        {
            sAllowPublish = sAllowPublishNow;
            LLCoros::instance().launch("requestAgentUserInfoCoro", boost::bind(saveAvatarPropertiesCoro, cap_url, (bool)sAllowPublish));
        }
    }
}

// [S24] both switches go back
void cancelAccountInfo()
{
    if (sGotPersonalInfo) { sHideOnlineNow = sOriginalHideOnlineStatus; }
    if (sAvatarDataInitialized) { sAllowPublishNow = sAllowPublish; }
}

// [S24] the two switches as S24 Preferences shows and sets them
bool hideOnlineEditable() { return sHideOnlineEditable; }
bool searchEditable() { return sGotPersonalInfo && sAvatarDataInitialized; }
bool hideOnlineStatus() { return sHideOnlineNow; }
void setHideOnlineStatus(bool hide) { sHideOnlineNow = hide; }
bool allowSearchPublish() { return sAllowPublishNow; }
void setAllowSearchPublish(bool allow) { sAllowPublishNow = allow; }

// +--------------------------------------------------------------------------+
// | GRAPHICS                                                                 |
// +--------------------------------------------------------------------------+
// [LL] the indirect avatar limits follow the real ones after a preset or quality change
void refreshGraphics()
{
    setIndirectMaxNonImpostors();
    setIndirectMaxArc();
}

// [LL] applies a quality level, asking first on a machine short of memory
void setQualityLevel(U32 level)
{
    constexpr U32 LVL_HIGH = 4;
    if (level >= LVL_HIGH && sLastQualityLevel < level)
    {
        constexpr U32 LOW_MEM_THRESHOLD = 4097;
        U32 total_mem = (U32Megabytes)LLMemory::getMaxMemKB();
        if (total_mem < LOW_MEM_THRESHOLD)
        {
            LLSD args;
            args["TOTAL_MEM"] = LLSD::Integer(total_mem);
            LLNotificationsUtil::add("PreferenceQualityWithLowMemory", args, LLSD(), [](const LLSD& notification, const LLSD& response)
            {
                S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
                // If cancel pressed
                if (option == 1)
                {
                    constexpr U32 LVL_MED_PLUS = 3;
                    gSavedSettings.setU32("RenderQualityPerformance", LVL_MED_PLUS);
                    sLastQualityLevel = LVL_MED_PLUS;
                    LLFeatureManager::getInstance()->setGraphicsLevel(LVL_MED_PLUS, true);
                    refreshGraphics();
                }
            }
            );
        }
    }
    sLastQualityLevel = level;
    LLFeatureManager::getInstance()->setGraphicsLevel(level, true);
    gSavedSettings.setU32("DebugQualityPerformance", level);
    refreshGraphics();
}

// [LL] back to the settings recommended for this hardware
void setHardwareDefaults()
{
    gSavedSettings.getControl("RenderAvatarMaxART")->resetToDefault(true);
    gSavedSettings.getControl("RenderVSyncEnable")->resetToDefault(true);
    // S24 : DoF is an expensive optional effect (default off), so the reset must switch it off too
    gSavedSettings.getControl("RenderDepthOfField")->resetToDefault(true);

    // RenderHardwareShaderTier lives outside LLFeatureManager's masked-feature
    // system by design (see getEffectiveShaderTier()) - only this deliberate
    // "Reset to recommended settings" action may put it back to Auto.
    gSavedSettings.setS32("RenderHardwareShaderTier", -1);

    LLFeatureManager::getInstance()->applyRecommendedSettings();

    // reset indirects before refresh because we may have changed what they control
    refreshGraphics();
    gSavedSettings.setString("PresetGraphicActive", "");
    LLPresetsManager::getInstance()->triggerChangeSignal();
}

// [S24] the settings a graphics preset saves; a new graphics setting belongs here too
void getGraphicsPresetSettings(std::vector<std::string>& names)
{
    names = {
        "IndirectMaxComplexity", "IndirectMaxNonImpostors", "RenderAnisotropicLevel",
        "RenderAvatarComplexityMode", "RenderAvatarLODFactor", "RenderAvatarMaxComplexity",
        "RenderAvatarMaxNonImpostors", "RenderAvatarPhysicsLODFactor", "RenderCASSharpness",
        "RenderCompressTextures", "RenderDeferredSSAO", "RenderDepthOfField",
        "RenderDisableVintageMode", "RenderExposure", "RenderFSAASamples",
        "RenderFSAAType", "RenderFarClip", "RenderFlexTimeFactor",
        "RenderGlowResolutionPow", "RenderHeroProbeResolution", "RenderHeroProbeUpdateRate",
        "RenderLocalLightCount", "RenderMaxPartCount", "RenderMaxTextureResolution",
        "RenderMirrors", "RenderQualityPerformance", "RenderReflectionBoxProbesEnabled",
        "RenderReflectionProbeCount", "RenderReflectionProbeDetail", "RenderReflectionProbeLevel",
        "RenderScreenSpaceReflections", "RenderShadowDetail", "RenderTerrainLODFactor",
        "RenderTonemapMix", "RenderTonemapType", "RenderTransparentWater",
        "RenderTreeLODFactor", "RenderVSyncEnable", "RenderVolumeLODFactor",
        "WLSkyDetail",
    };
}

// [LL] RenderAvatarMaxComplexity from the slider value
void updateMaxComplexity()
{
    gSavedSettings.setU32("RenderAvatarMaxComplexity", maxArcForIndirect(gSavedSettings.getU32("IndirectMaxComplexity")));
}

// [LL] RenderAvatarMaxNonImpostors from the slider value, effective at once
void updateMaxNonImpostors()
{
    // Called when the IndirectMaxNonImpostors setting changes; sets RenderAvatarMaxNonImpostors
    U32 value = gSavedSettings.getU32("IndirectMaxNonImpostors");

    if (0 == value || LLVOAvatar::NON_IMPOSTORS_MAX_SLIDER <= value)
    {
        value = 0;
    }
    gSavedSettings.setU32("RenderAvatarMaxNonImpostors", value);
    LLVOAvatar::updateImpostorRendering(value); // make it effective immediately
}

// +--------------------------------------------------------------------------+
// | CACHE, CHAT LOGS, SKIN, MATURITY, CLICKS                                 |
// +--------------------------------------------------------------------------+
// [LL] asks, then purges the texture cache on the next start
void clearCache()
{
    LLNotificationsUtil::add("ConfirmClearCache", LLSD(), LLSD(), callback_clear_cache);
}

// [LL] asks, then clears web, search and teleport history too
void clearBrowserCache()
{
    LLNotificationsUtil::add("ConfirmClearBrowserCache", LLSD(), LLSD(), callback_clear_browser_cache);
}

// [LL] folder picker for the cache
void pickCacheFolder()
{
    const std::string current(gSavedSettings.getString("CacheLocation"));
    (new LLDirPickerThread(boost::bind(&changeCachePath, _1, _2), current))->getFile();
}

// [LL] the cache goes back to its default folder
void resetCacheFolder()
{
    if (gDirUtilp->getCacheDir(false) == gDirUtilp->getCacheDir(true))
    {
        // The cache location was already the default.
        return;
    }
    gSavedSettings.setString("NewCacheLocation", "");
    gSavedSettings.setString("NewCacheLocationTopFolder", "");
    LLNotificationsUtil::add("CacheWillBeMoved");
    std::string cache_location = gDirUtilp->getCacheDir(false);
    gSavedSettings.setString("CacheLocation", cache_location);
    std::string top_folder(gDirUtilp->getBaseFileName(cache_location));
    gSavedSettings.setString("CacheLocationTopFolder", top_folder);
}

// [LL] folder picker for the chat logs
void pickLogFolder()
{
    const std::string current(gSavedPerAccountSettings.getString("InstantMessageLogPath"));
    sPriorLogPath.clear();
    (new LLDirPickerThread(boost::bind(&changeLogPath, _1, _2), current))->getFile();
}

// [LL] moves the logs to a folder picked since the window opened
void applyLogPathChange()
{
    if (sPriorLogPath.empty()) { return; }
    if (moveTranscriptsAndLog())
    {
        //When floaters are empty but have a chat history files, reload chat history into them
        LLFloaterIMSessionTab::reloadEmptyFloaters();
    }
    //Couldn't move files so restore the old path and show a notification
    else
    {
        gSavedPerAccountSettings.setString("InstantMessageLogPath", sPriorLogPath);
        LLNotificationsUtil::add("PreferenceChatPathChanged");
    }
    sPriorLogPath.clear();
}

// [S24] forgets a picked folder
void cancelLogPathChange() { sPriorLogPath.clear(); }

// [LL] asks, then deletes the transcripts in the background
void deleteTranscripts()
{
    LLSD args;
    args["FOLDER"] = gDirUtilp->getUserName();
    LLNotificationsUtil::add("PreferenceChatDeleteTranscripts", args, LLSD(), [](const LLSD& notification, const LLSD& response)
    {
        if (0 != LLNotificationsUtil::getSelectedOption(notification, response)) { return; }
        // it can refuse to start: another delete is running, or the runtime is not up
        if (!LLChatServiceHistory::deleteTranscriptsAsync([](bool) {}))
        {
            LLNotificationsUtil::add("PreferenceChatDeleteTranscriptsBusy");
        }
    });
}

// [LL] search filters stay within what the account may see
void onChangeMaturity()
{
    // [LL] before the login response the access is still the PG default, not the account's
    if (LLStartUp::getStartupState() < STATE_LOGIN_PROCESS_RESPONSE)
    {
        return;
    }

    // Update Legacy Search maturity settings
    bool can_access_mature = gAgent.canAccessMature();
    bool can_access_adult  = gAgent.canAccessAdult();
    if (!can_access_mature)
    {
        gSavedSettings.setBOOL("ShowMatureSims", false);
        gSavedSettings.setBOOL("ShowMatureLand", false);
        gSavedSettings.setBOOL("ShowMatureClassifieds", false);
    }
    if (!can_access_adult)
    {
        gSavedSettings.setBOOL("ShowAdultSims", false);
        gSavedSettings.setBOOL("ShowAdultLand", false);
        gSavedSettings.setBOOL("ShowAdultClassifieds", false);
    }
}

// [S24] what a click on the ground does: 0 nothing, 1 walk to, 2 teleport to
void getClickActions(S32& single, S32& dbl)
{
    LLKeyConflictHandler handler;
    handler.loadFromSettings(LLKeyConflictHandler::MODE_THIRD_PERSON);
    const bool click_to_walk = handler.canHandleControl("walk_to", EMouseClickType::CLICK_LEFT, KEY_NONE, MASK_NONE);
    const bool dbl_click_to_walk = handler.canHandleControl("walk_to", EMouseClickType::CLICK_DOUBLELEFT, KEY_NONE, MASK_NONE);
    const bool dbl_click_to_teleport = handler.canHandleControl("teleport_to", EMouseClickType::CLICK_DOUBLELEFT, KEY_NONE, MASK_NONE);
    single = click_to_walk ? 1 : 0;
    dbl = dbl_click_to_teleport ? 2 : (dbl_click_to_walk ? 1 : 0);
}

// [S24] writes the two click settings to the third person key bindings
void setClickActions(S32 single, S32 dbl)
{
    LLKeyConflictHandler handler;
    handler.loadFromSettings(LLKeyConflictHandler::MODE_THIRD_PERSON);
    set_click_binding(handler, "walk_to", EMouseClickType::CLICK_LEFT, single == 1);
    set_click_binding(handler, "walk_to", EMouseClickType::CLICK_DOUBLELEFT, dbl == 1);
    set_click_binding(handler, "teleport_to", EMouseClickType::CLICK_DOUBLELEFT, dbl == 2);
    handler.saveToSettings(true);

    // the Keyboard page of S24 Preferences re-reads its bindings, unless it holds changes of its own
    if (LLFloaterKVPrefs* kvprefs = LLFloaterReg::findTypedInstance<LLFloaterKVPrefs>("kv_preferences"))
    {
        if (KVPrefsPage* keys = kvprefs->page(0)) { if (keys->changeCount() == 0) { keys->cancelChanges(); } }
    }
}
} // namespace kvact

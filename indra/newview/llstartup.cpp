/**
 * @file llstartup.cpp
 * @brief startup routines.
 *
 * $LicenseInfo:firstyear=2004&license=viewerlgpl$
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

#include "llappviewer.h"
#include "llstartup.h"

#	include <process.h>		// _spawnl()

#include <memory>                   // std::unique_ptr

#include "llviewermedia_streamingaudio.h"
#include "llaudioengine.h"

#ifdef LL_FMODSTUDIO
# include "llaudioengine_fmodstudio.h"
#endif

#ifdef LL_OPENAL
#include "llaudioengine_openal.h"
#endif

#include "llavatarnamecache.h"
#include "llexperiencecache.h"
#include "lllandmark.h"
#include "llcachename.h"
#include "lldir.h"
#include "lldonotdisturbnotificationstorage.h"
#include "llerrorcontrol.h"
#include "llfloaterreg.h"
#include "krlvhandler.h" // KRLV: account-ready hook for tamper checks
#include "llfocusmgr.h"
#include "llfloatergridstatus.h"
#include "llfloaterimsession.h"
#include "lllocationhistory.h"
#include "llgltfmateriallist.h"
#include "llimageworker.h"

#include "llloginflags.h"
#include "llmd5.h"
#include "llmemorystream.h"
#include "llmessageconfig.h"
#include "llmoveview.h"
#include "llfloaterimcontainer.h"
#include "llfloaterimnearbychat.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llpersistentnotificationstorage.h"
#include "llpresetsmanager.h"
#include "llteleporthistory.h"
#include "llregionhandle.h"
#include "llsd.h"
#include "llsdserialize.h"
#include "llsdutil_math.h"
#include "llstring.h"
#include "lluserrelations.h"
#include "llversioninfo.h"
#include "llviewercontrol.h"
#include "llviewerhelp.h"
#include "llxorcipher.h"	// saved password, MAC address
#include "llwindow.h"
#include "message.h"
#include "v3math.h"

#include "llagent.h"
#include "lldecodedmessage.h"
#include "llagentbenefits.h"
#include "llagentcamera.h"
#include "llagentpicksinfo.h"
#include "llagentwearables.h"
#include "llagentpilot.h"
#include "llfloateravatarpicker.h"
#include "llcallbacklist.h"
#include "llcallingcard.h"
#include "llclassifiedinfo.h"
#include "llconsole.h"
#include "llcontainerview.h"
#include "llconversationlog.h"
#include "lldebugview.h"
#include "lldrawable.h"
#include "lleventnotifier.h"
#include "llface.h"
#include "llfeaturemanager.h"
 //#include "llfirstuse.h"
#include "llfloaterhud.h"
#include "llfloaterland.h"
#include "llfloatertopobjects.h"
#include "llfloaterworldmap.h"
#include "llgesturemgr.h"
#include "llgroupmgr.h"
#include "llhudeffecttrail.h"
#include "llhudmanager.h"
#include "llimage.h"
#include "llinventorybridge.h"
#include "llinventorymodel.h"
#include "llinventorymodelbackgroundfetch.h"
#include "llkeyboard.h"
#include "llloginhandler.h"			// gLoginHandler, SLURL support
#include "lllogininstance.h" // Host the login module.
#include "llpanellogin.h"
#include "llmutelist.h"
#include "llavatarpropertiesprocessor.h"
#include "llpaneldirbrowser.h"
#include "kvgroup.h"
#include "llparcel.h"
#include "llpreview.h"
#include "llpreviewscript.h"
#include "llproxy.h"
#include "llproductinforequest.h"
#include "llqueryflags.h"
#include "llsecapi.h"
#include "llselectmgr.h"
#include "llsky.h"
#include "llstatview.h"
#include "llstatusbar.h"		// sendMoneyBalanceRequest(), owns L$ balance
#include "llbuycurrencyhtml.h"
#include "llsurface.h"
#include "lltexturecache.h"
#include "lltexturefetch.h"
#include "lltoolmgr.h"
#include "lltrans.h"
#include "llui.h"
#include "lluiusage.h"
#include "llurldispatcher.h"
#include "llurlentry.h"
#include "llslurl.h"
#include "llurlhistory.h"
#include "llurlwhitelist.h"
#include "llvieweraudio.h"
#include "llviewerassetstorage.h"
#include "llviewercamera.h"
#include "llviewerdisplay.h"
#include "llviewergenericmessage.h"
#include "llviewergesture.h"
#include "llviewertexturelist.h"
#include "llviewermedia.h"
#include "llviewermenu.h"
#include "llviewermessage.h"
#include "llviewernetwork.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelaskplay.h"
#include "llviewerparcelmedia.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewerstats.h"
#include "kvblackbox.h"
#include "llviewerstatsrecorder.h"
#include "llviewerthrottle.h"
#include "llviewerwindow.h"
#include "llvoavatar.h"
#include "llvoavatarself.h"
#include "llweb.h"
#include "llworld.h"
#include "llworldmapmessage.h"
#include "llxfermanager.h"
#include "dxpipeline.h"
#include "llappviewer.h"
#include "llfasttimerview.h"
#include "llfloatermap.h"
#include "llweb.h"
#include "llvoiceclient.h"
#include "llnamelistctrl.h"
#include "llnamebox.h"
#include "llnameeditor.h"
#include "llagentlanguage.h"
#include "llwearable.h"
#include "llinventorybridge.h"
#include "llappearancemgr.h"
#include "llavatariconctrl.h"
#include "llvoicechannel.h"
#include "llpathfindingmanager.h"
#include "llremoteparcelrequest.h"

#include "lllogin.h"
#include "llevents.h"
#include "llstartuplistener.h"
#include "lltoolbarview.h"
#include "llexperiencelog.h"
#include "llcleanup.h"

#include "llenvironment.h"

#include "llstacktrace.h"

#include "threadpool.h"

#if LL_WINDOWS
#include "lldxhardware.h"
#endif

// +-------------------------------------------------------------------------+
// | LLSTARTUP                                                               |
// |   Start-up and login: the state machine from launch to in-world, and    |
// |   the helpers it uses.                                                  |
// |                                                                         |
// |   [LL] Linden code kept, [S24] written for S24                          |
// |                                                                         |
// |   STATE                                                                 |
// |   STARTUP FRAME                                                         |
// |   IDLE STARTUP                                                          |
// |   LOGIN PANEL AND PROGRESS                                              |
// |   SIMULATOR CALLBACKS                                                   |
// |   OUTFIT AND SCREENSHOTS                                                |
// |   STARTUP STATE                                                         |
// |   RESET AND SUBSYSTEM INIT                                              |
// |   START LOCATION AND PROXY                                              |
// |   CERTIFICATES                                                          |
// |   LOGIN RESPONSE                                                        |
// +-------------------------------------------------------------------------+

// +-------------------------------------------------------------------------+
// | STATE - globals, file locals, local declarations                        |
// +-------------------------------------------------------------------------+

// exported globals
bool gAgentMovementCompleted = false;

const std::string SCREEN_HOME_FILENAME = "screen_home%s.png";
const std::string SCREEN_LAST_FILENAME = "screen_last%s.png";

LLPointer<LLViewerTexture> gStartTexture;

// imported globals
extern S32 gStartImageWidth;
extern S32 gStartImageHeight;

// file locals
static bool gGotUseCircuitCodeAck = false;
static std::string sInitialOutfit;
static std::string sInitialOutfitGender;	// "male" or "female"

static bool gUseCircuitCallbackCalled = false;

EStartupState LLStartUp::gStartupState = STATE_FIRST;
LLSLURL LLStartUp::sStartSLURL;

static LLPointer<LLCredential> gUserCredential;
static bool gRememberPassword = true;
static bool gRememberUser = true;

static U64 gFirstSimHandle = 0;
static LLHost gFirstSim;
static std::string gFirstSimSeedCap;
static LLVector3 gAgentStartLookAt(1.0f, 0.f, 0.f);
static std::string gAgentStartLocation = "safe";
static bool mLoginStatePastUI = false;
static bool show_connect_box = true;
static bool mBenefitsSuccessfullyInit = false;

const F32 STATE_AGENT_WAIT_TIMEOUT = 240; //seconds
const S32 MAX_SEED_CAP_ATTEMPTS_BEFORE_ABORT = 4; // Give region 4 chances

std::unique_ptr<LLEventPump> LLStartUp::sStateWatcher(new LLEventStream("StartupState"));
std::unique_ptr<LLStartupListener> LLStartUp::sListener(new LLStartupListener());
std::unique_ptr<LLViewerStats::PhaseMap> LLStartUp::sPhases(new LLViewerStats::PhaseMap);

// local declarations

void login_show();
void login_callback(S32 option, void* userdata);
void show_release_notes_if_required();
void set_startup_status(const F32 frac, const std::string& string, const std::string& msg);
void update_tech_status(); // S24
bool login_alert_status(const LLSD& notification, const LLSD& response);
void use_circuit_callback(void**, S32 result);
void register_viewer_callbacks(LLMessageSystem* msg);
bool callback_choose_gender(const LLSD& notification, const LLSD& response);
void release_start_screen();
void reset_login();
LLSD transform_cert_args(LLPointer<LLCertificate> cert);
void general_cert_done(const LLSD& notification, const LLSD& response);
void trust_cert_done(const LLSD& notification, const LLSD& response);
void apply_udp_blacklist(const std::string& csv);
bool process_login_success_response();
void on_benefits_failed_callback(const LLSD& notification, const LLSD& response);
void transition_back_to_login_panel();

// [LL] A name arrived from the cache: refresh everything that shows names.
void callback_cache_name(const LLUUID& id, const std::string& full_name, bool is_group)
{
	LLNameBox::refreshAll(id, full_name, is_group);
	LLNameEditor::refreshAll(id, full_name, is_group);
	// For now, just brute force refresh the dialogs.
	dialog_refresh_all();
}

// +-------------------------------------------------------------------------+
// | STARTUP FRAME - progress frames, network pumping, texture work          |
// +-------------------------------------------------------------------------+

// [S24] A failure after sign-in: always land on the login panel, so autologin cannot retry forever.
static void fail_back_to_login()
{
	reset_login();
	show_connect_box = true;
	gSavedSettings.setBOOL("AutoLogin", false);
}

// [LL] Draw a progress frame; between AGENT_SEND and PRECACHE also service the network.
void do_startup_frame()
{
	// Until after STATE_AGENT_SEND we don't get very many UDP packets to poll the socket,
	// and after STATE_PRECACHE the LLAppViewer::idleNetwork() will do UDP processing,
	// so we only bother to process between those two states.
	EStartupState state = LLStartUp::getStartupState();
	if (state > STATE_AGENT_SEND && state < STATE_PRECACHE)
	{
		// drain the UDP socket...
		U64 t0 = totalTime();
		constexpr U64 MAX_STARTUP_FRAME_TIME = 2000; // usec
		constexpr U64 MAX_STARTUP_FRAME_MESSAGES = 100;
		S32 num_messages = 0;
		std::unique_ptr<LLDecodedMessage> decoded;
		while (gMessageSystem->tryPopDecoded(decoded))
		{
			gMessageSystem->dispatchDecoded(*decoded);

			if (gDoDisconnect)
			{
				// We're disconnecting, don't process any more messages from the server
				// We're usually disconnecting due to either network corruption or a
				// server going down, so this is OK.
				break;
			}
			if (++num_messages >= MAX_STARTUP_FRAME_MESSAGES
				|| (totalTime() - t0) > MAX_STARTUP_FRAME_TIME)
			{
				break;
			}
		}

		gServicePump->pump();
		gServicePump->callback();

		LockMessageChecker lmc(gMessageSystem);
		lmc.processAcks();
		gMessageSystem->resetReceiveCounts();
	}
	// ...then call display_startup()
	display_startup();
}

// [LL] Process the queued messages, then draw one progress frame.
void pump_idle_startup_network(void)
{
	// [S24] process the queued messages, then draw the progress screen once
	{
		std::unique_ptr<LLDecodedMessage> decoded;
		while (gMessageSystem->tryPopDecoded(decoded))
		{
			gMessageSystem->dispatchDecoded(*decoded);

			if (gDoDisconnect)
			{
				break;
			}
		}

		gServicePump->pump();
		gServicePump->callback();

		LockMessageChecker lmc(gMessageSystem);
		lmc.processAcks();
		gMessageSystem->resetReceiveCounts();
	}
	// finally call one last display_startup()
	display_startup();
}

// [LL] Keep texture fetch, decode and cache work moving during start-up.
void update_texture_fetch()
{
	LLAppViewer::getTextureCache()->update(1); // unpauses the texture cache thread
	LLAppViewer::getImageDecodeThread()->update(1); // unpauses the image thread
	LLAppViewer::getTextureFetch()->update(1); // unpauses the texture fetch thread
	gTextureList.updateImages(0.10f);
}

// [LL] Apply the outfit on the main loop; safe to call from a coroutine.
void set_flags_and_update_appearance()
{
	// this may be called from a coroutine but has many side effects
	// in non-thread-safe classes, post to main loop
	auto work = []()
		{
			LLAppearanceMgr::instance().setAttachmentInvLinkEnable(true);
			LLAppearanceMgr::instance().updateAppearanceFromCOF(true, true, no_op);

			LLInventoryModelBackgroundFetch::instance().start();
		};

	LLAppViewer::instance()->postToMainCoro(work);

}

// +-------------------------------------------------------------------------+
// | IDLE STARTUP - the state machine, one block per EStartupState           |
// +-------------------------------------------------------------------------+

// [LL] Runs each idle until in-world. Returns true only when start-up has finished.
bool idle_startup()
{
	if (gViewerWindow == NULL)
	{
		// We expect window to be initialized
		LL_WARNS_ONCE() << "gViewerWindow is not initialized" << LL_ENDL;
		return false; // No world yet
	}

	const F32 PRECACHING_DELAY = gSavedSettings.getF32("PrecachingDelay");
	static LLTimer timeout;

	static LLTimer login_time;

	// until this is encapsulated, this little hack for the
	// auth/transform loop will do.
	static F32 progress = 0.10f;

	static std::string auth_desc;

	static const LLVector3 agent_start_position_region(10.f, 10.f, 10.f);		// [S24] start position until the region places the agent

	// last location by default
	static S32  agent_location_id = START_LOCATION_ID_LAST;

	// HACK: These are things from the main loop that usually aren't done
	// until initialization is complete, but need to be done here for things
	// to work.
	gIdleCallbacks.callFunctions();
	gViewerWindow->updateUI();

	LLMortician::updateClass();

	const std::string delims(" ");
	std::string system;
	size_t begIdx, endIdx;
	std::string osString = LLOSInfo::instance().getOSStringSimple();

	begIdx = osString.find_first_not_of(delims);
	endIdx = osString.find_first_of(delims, begIdx);
	system = osString.substr(begIdx, endIdx - begIdx);
	system += "Locale";

    std::string locale = LLTrans::getString(system);
    if (locale != LLStringUtil::getLocale()) // is there a reason to do this on repeat?
    {
        LLStringUtil::setLocale(locale);

        // Not all locales have AMPM, test it
        if (LLStringOps::sAM.empty()) // Might already be overriden from LLAppViewer::init()
        {
            LLDate datetime(0.0);
            std::string val = datetime.toHTTPDateString("%p");
            if (val.empty())
            {
                LL_DEBUGS("InitInfo") << "Current locale \"" << locale << "\" "
                    << "doesn't support AM/PM time format" << LL_ENDL;
                // fallback to declarations in strings.xml
                LLStringOps::sAM = LLTrans::getString("dateTimeAM");
                LLStringOps::sPM = LLTrans::getString("dateTimePM");
            }
            else
            {
                std::wstring utf16str = ll_convert<std::wstring>(val);
                if (utf16str.size() > 4)
                {
                    LL_DEBUGS("InitInfo") << "Current locale \"" << locale << "\" "
                        << "has impracitcally long AM/PM time format" << LL_ENDL;
                    // fallback to declarations in strings.xml
                    LLStringOps::sAM = LLTrans::getString("dateTimeAM");
                    LLStringOps::sPM = LLTrans::getString("dateTimePM");
                }
            }
        }

        // Some locales (as well some of our own dateTimeAM/PM) return long
        // strings for AM/PM which aren't practical to display in the UI.
        // Hardcode to "AM"/"PM" in those cases.
        std::wstring utf16str = ll_convert<std::wstring>(LLStringOps::sAM);
        if (utf16str.size() > 4)
        {
            LLStringOps::sAM = "AM";
        }
        utf16str = ll_convert<std::wstring>(LLStringOps::sPM);
        if (utf16str.size() > 4)
        {
            LLStringOps::sPM = "PM";
        }
    }

	//note: Removing this line will cause incorrect button size in the login screen. -- bao.
	gTextureList.updateImages(0.01f);

	// [LL] FIRST: settings, messaging, audio, credentials.
	if (STATE_FIRST == LLStartUp::getStartupState())
	{
		static bool first_call = true;
		if (first_call)
		{
			// Other phases get handled when startup state changes,
			// need to capture the initial state as well.
			LLStartUp::getPhases().startPhase(LLStartUp::getStartupStateString());
			first_call = false;
		}

		gViewerWindow->showCursor();
		gViewerWindow->getWindow()->setCursor(UI_CURSOR_WAIT);

		// Set up everything that needs no simulator data.
		std::string lastGPU = gSavedSettings.getString("LastGPUString");
		std::string thisGPU = LLFeatureManager::getInstance()->getGPUString();

		if (LLFeatureManager::getInstance()->isSafe())
		{
			LLNotificationsUtil::add("DisplaySetToSafe");
		}
		else if ((gSavedSettings.getS32("LastFeatureVersion") < LLFeatureManager::getInstance()->getVersion()) &&
			(gSavedSettings.getS32("LastFeatureVersion") != 0))
		{
			LLNotificationsUtil::add("DisplaySetToRecommendedFeatureChange");
		}
		else if (!lastGPU.empty() && (lastGPU != thisGPU))
		{
			LLSD subs;
			subs["LAST_GPU"] = lastGPU;
			subs["THIS_GPU"] = thisGPU;
			LLNotificationsUtil::add("DisplaySetToRecommendedGPUChange", subs);
		}
		else if (!gViewerWindow->getInitAlert().empty())
		{
			LLNotificationsUtil::add(gViewerWindow->getInitAlert());
		}

		// The SOCKS proxy starts early, so the login screen and HTTP can use it.
		LLStartUp::startLLProxy();

		gSavedSettings.setS32("LastFeatureVersion", LLFeatureManager::getInstance()->getVersion());
		gSavedSettings.setString("LastGPUString", thisGPU);

		std::string xml_file = LLUI::locateSkin("xui_version.xml");
		LLXMLNodePtr root;
		bool xml_ok = false;
		if (LLXMLNode::parseFile(xml_file, root, NULL))
		{
			if ((root->hasName("xui_version")))
			{
				std::string value = root->getValue();
				F32 version = 0.0f;
				LLStringUtil::convertToF32(value, version);
				if (version >= 1.0f)
				{
					xml_ok = true;
				}
			}
		}
		if (!xml_ok)
		{
			// notifications.xml may be bad too: then a fatal, untranslated error follows.
			LLAppViewer::instance()->earlyExit("BadInstallation");
		}

		// statistics

		gAgentPilot.load();

		// throttle settings
		gViewerThrottle.load();

		// messaging system
		LL_DEBUGS("AppInit") << "Initializing messaging system..." << LL_ENDL;

		std::string message_template_path = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "message_template.msg");

		LLFILE* found_template = NULL;
		found_template = LLFile::fopen(message_template_path, "r");		/* Flawfinder: ignore */

		// Unpackaged Windows builds keep it in build-vc**/newview/<config>/app_settings.
		if (!found_template)
		{
			message_template_path = gDirUtilp->getExpandedFilename(LL_PATH_EXECUTABLE, "app_settings", "message_template.msg");
			found_template = LLFile::fopen(message_template_path.c_str(), "r");		/* Flawfinder: ignore */
		}

		if (found_template)
		{
			fclose(found_template);

			U32 port = gSavedSettings.getU32("UserConnectionPort");

			if ((NET_USE_OS_ASSIGNED_PORT == port) &&   // if nothing specified on command line (-port)
				(gSavedSettings.getBOOL("ConnectionPortEnabled")))
			{
				port = gSavedSettings.getU32("ConnectionPort");
			}

			const F32 circuit_heartbeat_interval = 5;
			const F32 circuit_timeout = 100;

			const LLUseCircuitCodeResponder* responder = NULL;
			bool failure_is_fatal = true;

			if (!start_messaging_system(
				message_template_path,
				port,
				LLVersionInfo::instance().getMajor(),
				LLVersionInfo::instance().getMinor(),
				LLVersionInfo::instance().getPatch(),
				false,
				std::string(),
				responder,
				failure_is_fatal,
				circuit_heartbeat_interval,
				circuit_timeout))
			{
				std::string diagnostic = llformat(" Error: %d", gMessageSystem->getErrorCode());
				LL_WARNS("AppInit") << diagnostic << LL_ENDL;
				LLAppViewer::instance()->earlyExit("LoginFailedNoNetwork", LLSD().with("DIAGNOSTIC", diagnostic));
			}

			// Unpackaged builds keep message.xml in the same app_settings folder.
			std::string message_path = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "message.xml");

			if (!LLFile::isfile(message_path.c_str()))
			{
				LLMessageConfig::initClass("viewer", gDirUtilp->getExpandedFilename(LL_PATH_EXECUTABLE, "app_settings", ""));
			}
			else
			{
				LLMessageConfig::initClass("viewer", gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, ""));
			}

		}
		else
		{
			LLAppViewer::instance()->earlyExit("MessageTemplateNotFound", LLSD().with("PATH", message_template_path));
		}

		if (gMessageSystem && gMessageSystem->isOK())
		{
			// Register the callbacks in case of bad message data.
			LLMessageSystem* msg = gMessageSystem;
			msg->setExceptionFunc(MX_UNREGISTERED_MESSAGE,
				invalid_message_callback,
				NULL);
			msg->setExceptionFunc(MX_PACKET_TOO_SHORT,
				invalid_message_callback,
				NULL);

			// Running off the end of a packet is valid: a newer template may send more.
			msg->setExceptionFunc(MX_WROTE_PAST_BUFFER_SIZE,
				invalid_message_callback,
				NULL);

			// xfer system, downloads choked
			const S32 VIEWER_MAX_XFER = 3;
			start_xfer_manager();
			gXferManager->setMaxIncomingXfers(VIEWER_MAX_XFER);
			F32 xfer_throttle_bps = gSavedSettings.getF32("XferThrottle");
			if (xfer_throttle_bps > 1.f)
			{
				gXferManager->setUseAckThrottling(true);
				gXferManager->setAckThrottleBPS(xfer_throttle_bps);
			}
			gAssetStorage = new LLViewerAssetStorage(msg, gXferManager);

			F32 dropPercent = gSavedSettings.getF32("PacketDropPercentage");
			msg->setDropPercentage(dropPercent);
		}

		// Audio: may be needed by preferences or login screen cues.

		if (false == gSavedSettings.getBOOL("NoAudio"))
		{
			delete gAudiop;
			gAudiop = NULL;

#ifdef LL_FMODSTUDIO // S24 Do NOT remove this otherwise FMOD we use breaks!

			gAudiop = (LLAudioEngine*) new LLAudioEngine_FMODSTUDIO(gSavedSettings.getBOOL("FMODExProfilerEnable"));

#endif

#ifdef LL_OPENAL
			gAudiop = (LLAudioEngine*) new LLAudioEngine_OpenAL();
#endif

			if (gAudiop)
			{
				// FMOD on Windows needs the window handle to stop audio when minimised.
				void* window_handle = (HWND)gViewerWindow->getPlatformWindow();
				if (gAudiop->init(window_handle, LLAppViewer::instance()->getSecondLifeTitle()))
				{
					// streaming: 0 = media plugins (libVLC), 1 = FMOD (supports metadata)
					S32 streaming_engine = gSavedSettings.getS32("StreamingAudioEngine");

					if (streaming_engine == 0)
					{
						gAudiop->setStreamingAudioImpl(new LLStreamingAudio_MediaPlugins());
					}
					else
					{
						LLStreamingAudioInterface* stream_impl = gAudiop->createDefaultStreamingAudioImpl();
						if (stream_impl)
						{
							gAudiop->setStreamingAudioImpl(stream_impl);
						}
					}
					gAudiop->setMuted(true);

					// [S24] The stream starts at full gain and volumes are not applied until STARTED:
					// silence it now, or autoplay parcel music blips during login.
					gAudiop->setInternetStreamGain(0.f);
				}
				else
				{
					LL_WARNS("AppInit") << "Unable to initialize audio engine" << LL_ENDL;
					delete gAudiop;
					gAudiop = NULL;
				}
			}
		}

		LL_WARNS("AppInit") << (gAudiop ? "Audio Engine Initialized." : "Audio Engine not initialized.") << LL_ENDL;

		if (LLTimer::knownBadTimer())
		{
			LL_WARNS("AppInit") << "Unreliable timers detected (may be bad PCI chipset)!!" << LL_ENDL;
		}

#ifdef LL_DISCORD
        LLAppViewer::initDiscordSocial();
#endif
		// log on
		if (gUserCredential.isNull())
		{
			gUserCredential = gLoginHandler.initializeLoginInfo();
		}
		// Previous initializeLoginInfo may have generated user credentials.  Re-check them.
		if (gUserCredential.isNull())
		{
			show_connect_box = true;
		}
		else if (gSavedSettings.getBOOL("AutoLogin") && gUserCredential->getIdentifier().has("type"))
		{
			// Log into last account
			gRememberPassword = true;
			gRememberUser = true;
			gSavedSettings.setBOOL("RememberPassword", true);
			gSavedSettings.setBOOL("RememberUser", true);
			show_connect_box = false;
		}
		else if (gSavedSettings.getLLSD("UserLoginInfo").size() == 3)
		{
			// Console provided login&password
			gRememberPassword = gSavedSettings.getBOOL("RememberPassword");
			gRememberUser = gSavedSettings.getBOOL("RememberUser");
			show_connect_box = false;
		}
		else
		{
			gRememberPassword = gSavedSettings.getBOOL("RememberPassword");
			gRememberUser = gSavedSettings.getBOOL("RememberUser");
			show_connect_box = true;
		}

		// date and time strings
		LLStringOps::setupDatetimeInfo(false);

		// [S24] a fatal error notice is up: wait at the login screen, so autologin cannot carry on
		if (gDoDisconnect)
		{
			show_connect_box = true;
		}

		// Go to the next startup state
		LLStartUp::setStartupState(STATE_BROWSER_INIT);
		return false;
	}

	// [LL] BROWSER_INIT
	if (STATE_BROWSER_INIT == LLStartUp::getStartupState())
	{
		LL_DEBUGS("AppInit") << "STATE_BROWSER_INIT" << LL_ENDL;
		std::string msg = LLTrans::getString("LoginInitializingBrowser");
		set_startup_status(0.03f, msg.c_str(), gAgent.mMOTD.c_str());
		do_startup_frame();
		LLStartUp::setStartupState(STATE_LOGIN_SHOW);
		return false;
	}

	// [LL] LOGIN_SHOW: put up the login panel.
	if (STATE_LOGIN_SHOW == LLStartUp::getStartupState())
	{
		LL_DEBUGS("AppInit") << "Initializing Window, show_connect_box = "
			<< show_connect_box << LL_ENDL;

		// Gone back to this state from a later one: quit if the debug setting says so.
		if (mLoginStatePastUI && gSavedSettings.getBOOL("QuitOnLoginActivated"))
		{
			LL_DEBUGS("AppInit") << "taking QuitOnLoginActivated exit" << LL_ENDL;
			LLAppViewer::instance()->earlyExitNoNotify();
			return false;
		}

		gViewerWindow->getWindow()->setCursor(UI_CURSOR_ARROW);

		// The login screen needs menus; this state can be entered more than once.
		if (gLoginMenuBarView == NULL)
		{
			LL_DEBUGS("AppInit") << "initializing menu bar" << LL_ENDL;
			initialize_spellcheck_menu();
			init_menus();
		}
		show_release_notes_if_required();

		if (show_connect_box)
		{
			LL_DEBUGS("AppInit") << "show_connect_box on" << LL_ENDL;
			// Warns "no login view shown": login_show() is called below.
			if (gUserCredential.isNull())
			{
				LL_DEBUGS("AppInit") << "loading credentials from gLoginHandler" << LL_ENDL;
				gUserCredential = gLoginHandler.initializeLoginInfo();
			}
			// Make sure the process dialog doesn't hide things
			gViewerWindow->setShowProgress(false);
			// Show the login dialog
			login_show();
			// connect dialog is already shown, so fill in the names
			LLPanelLogin::populateFields(gUserCredential, gRememberUser, gRememberPassword);
			LLPanelLogin::giveFocus();

			do_startup_frame();
			LLStartUp::setStartupState(STATE_LOGIN_WAIT);		// Wait for user input
		}
		else
		{
			LL_DEBUGS("AppInit") << "show_connect_box off, skipping to STATE_LOGIN_CLEANUP" << LL_ENDL;
			// skip directly to message template verification
			LLStartUp::setStartupState(STATE_LOGIN_CLEANUP);
		}

		gViewerWindow->setNormalControlsVisible(false);
		gLoginMenuBarView->setVisible(true);
		gLoginMenuBarView->setEnabled(true);
		show_debug_menus();

		// Hide the splash screen
		LL_DEBUGS("AppInit") << "Hide the splash screen and show window" << LL_ENDL;
		LLSplashScreen::hide();
		// Push our window frontmost
		gViewerWindow->getWindow()->show();

		do_startup_frame();
		timeout.reset();
		return false;
	}

	// [LL] LOGIN_WAIT: login_callback() moves on.
	if (STATE_LOGIN_WAIT == LLStartUp::getStartupState())
	{
		// Past the login UI, so LOGIN_SHOW can tell that it has been gone back to.
		mLoginStatePastUI = true;

		// Nothing to do but wait; sleep so the CPU does not spin.
		ms_sleep(1);
		return false;
	}

	// [LL] LOGIN_CLEANUP: proxy, credentials, per-account settings and history, start location.
	if (STATE_LOGIN_CLEANUP == LLStartUp::getStartupState())
	{
		// Settings may have changed the proxy, and later requests need it.
		if (!LLStartUp::startLLProxy())
		{
			// The proxy failed (already reported): back to the login screen to fix preferences.

			if (show_connect_box && mLoginStatePastUI)
			{
				// [S24] the panel is still up: keep what was typed
				LLStartUp::setStartupState(STATE_LOGIN_WAIT);
			}
			else
			{
				// [S24] no panel to go back to: show one, so autologin cannot loop
				show_connect_box = true;
				gSavedSettings.setBOOL("AutoLogin", false);
				mLoginStatePastUI = true;
				LLStartUp::setStartupState(STATE_LOGIN_SHOW);
			}
			return false;
		}

		// Reset values a SLURL may have changed; never overwrite valid ones with empty.

		if (show_connect_box)
		{
			// Load all the name information out of the login view
			LLPanelLogin::getFields(gUserCredential, gRememberUser, gRememberPassword);

			gKeyboard->resetKeys();
		}

		// flag that the login UI has been passed (see LOGIN_WAIT)
		mLoginStatePastUI = true;

		// save the credentials
		std::string userid = "unknown";
		if (gUserCredential.notNull())
		{
			userid = gUserCredential->userID();
			if (gRememberUser)
			{
				gSecAPIHandler->addToCredentialMap("login_list", gUserCredential, gRememberPassword);
				// Legacy credential storage, still used to remember the last session.
				gSecAPIHandler->saveCredential(gUserCredential, gRememberPassword);
			}
		}
		gSavedSettings.setBOOL("RememberPassword", gRememberPassword);
		gSavedSettings.setBOOL("RememberUser", gRememberUser);
		LL_INFOS("AppInit") << "Attempting login as: " << userid << LL_ENDL;
		gDebugInfo["LoginName"] = userid;

		// necessary directories
		gDirUtilp->setLindenUserDir(userid);
		LLFile::mkdir(gDirUtilp->getLindenUserDir());

		// As soon as directories are ready initialize notification storages
		if (!LLPersistentNotificationStorage::instanceExists())
		{
			// this can run twice after a login failure
			LLPersistentNotificationStorage::initParamSingleton();
			LLDoNotDisturbNotificationStorage::initParamSingleton();
		}
		else
		{
			// reinitialize paths in case user switched grids or accounts
			LLPersistentNotificationStorage::getInstance()->reset();
			LLDoNotDisturbNotificationStorage::getInstance()->reset();
		}

		// Set PerAccountSettingsFile to the default value.
		std::string settings_per_account = gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, LLAppViewer::instance()->getSettingsFilename("Default", "PerAccount"));
		gSavedSettings.setString("PerAccountSettingsFile", settings_per_account);
		gDebugInfo["PerAccountSettingsFilename"] = settings_per_account;

		// Note: can't store warnings files per account because some come up before login

		// [S24] a different account than last loaded starts from the defaults
		static std::string sSettingsUser;
		if (!sSettingsUser.empty() && sSettingsUser != userid)
		{
			gSavedPerAccountSettings.resetToDefaults();
		}
		sSettingsUser = userid;

		// Overwrite default user settings with user settings
		LLAppViewer::instance()->loadSettingsFromDirectory("Account");

		// LogInstantMessages becomes KeepConversationLogTranscripts (CHUI-743).
		LLControlVariablePtr logInstantMessagesControl = gSavedPerAccountSettings.getControl("LogInstantMessages");
		// [S24] converted once: only a saved entry counts, and it is not saved again
		if (logInstantMessagesControl.notNull() && logInstantMessagesControl->isPersisted())
		{
			gSavedPerAccountSettings.setS32("KeepConversationLogTranscripts", logInstantMessagesControl->getValue() ? 2 : 1);
			logInstantMessagesControl->setPersist(LLControlVariable::PERSIST_NO);
		}

		// LastLogoff feeds "Recent Items": start-up time will do if there is none.
		if (gSavedPerAccountSettings.getU32("LastLogoff") == 0)
		{
			gSavedPerAccountSettings.setU32("LastLogoff", (U32)time_corrected());
		}

		// Default the path if unset; the old variable cannot be compared (EXT-6661).
		if (gSavedPerAccountSettings.getString("InstantMessageLogPath").empty())
		{
			gDirUtilp->setChatLogsDir(gDirUtilp->getOSUserAppDir());
			gSavedPerAccountSettings.setString("InstantMessageLogPath", gDirUtilp->getChatLogsDir());
		}
		else
		{
			// S24: a saved path inside the old "Kirstens S24 DX" profile folder follows the rename
			std::string log_path = gSavedPerAccountSettings.getString("InstantMessageLogPath");
			const std::string old_dir = "\\Kirstens S24 DX";
			const size_t pos = log_path.find(old_dir);
			const size_t end = pos == std::string::npos ? pos : pos + old_dir.size();
			if (pos != std::string::npos && (end == log_path.size() || log_path[end] == '\\'))
			{
				log_path.replace(pos, old_dir.size(), "\\Kirstens S24");
				gSavedPerAccountSettings.setString("InstantMessageLogPath", log_path);
			}
			gDirUtilp->setChatLogsDir(log_path);
		}
		gDirUtilp->setPerAccountChatLogsDir(userid);

		LLFile::mkdir(gDirUtilp->getChatLogsDir());
		LLFile::mkdir(gDirUtilp->getPerAccountChatLogsDir());

		// Load URL History File
		LLURLHistory::loadFile("url_history.xml");
		// Load location history
		LLLocationHistory::getInstance()->load();

		// Load Avatars icons cache
		LLAvatarIconIDCache::getInstance()->load();

		LLRenderMuteList::getInstance()->loadFromFile();

		// Start at home, the last location or a given URL.
		switch (LLStartUp::getStartSLURL().getType())
		{
		case LLSLURL::LOCATION:
			agent_location_id = START_LOCATION_ID_URL;
			break;
		case LLSLURL::LAST_LOCATION:
			agent_location_id = START_LOCATION_ID_LAST;
			break;
		default:
			agent_location_id = START_LOCATION_ID_HOME;
			break;
		}

		gViewerWindow->getWindow()->setCursor(UI_CURSOR_WAIT);

		// Display the startup progress bar.
		gViewerWindow->initTextures(agent_location_id);
		gViewerWindow->setShowProgress(true);
		gViewerWindow->setProgressCancelButtonVisible(true, LLTrans::getString("Quit"));

		gViewerWindow->revealIntroPanel();

		LLStartUp::setStartupState(STATE_LOGIN_AUTH_INIT);

		return false;
	}

	// [LL] LOGIN_AUTH_INIT: send the login request.
	if (STATE_LOGIN_AUTH_INIT == LLStartUp::getStartupState())
	{
		gDebugInfo["GridName"] = LLGridManager::getInstance()->getGridId();

		// Update progress status and the display loop.
		progress = 0.10f; // [S24] each attempt starts the bar at the same place
		auth_desc = LLTrans::getString("LoginInProgress");
		set_startup_status(progress, auth_desc, LLStringUtil::null);
		progress += 0.02f;
		do_startup_frame();

		// Setting initial values...
		LLLoginInstance* login = LLLoginInstance::getInstance();

		login->setSerialNumber(LLAppViewer::instance()->getSerialNumber());
		login->setLastExecEvent(gLastExecEvent);
		login->setLastExecDuration(gLastExecDuration);
		login->setLastAgentSessionId(gLastAgentSessionId);

		// connect() starts authentication
		login->connect(gUserCredential);

		LLStartUp::setStartupState(STATE_LOGIN_CURL_UNSTUCK);
		return false;
	}

	// [LL] LOGIN_CURL_UNSTUCK
	if (STATE_LOGIN_CURL_UNSTUCK == LLStartUp::getStartupState())
	{
		// Past the possible curl stall: drop "may appear frozen" from the progress text.
		auth_desc = LLTrans::getString("LoginInProgressNoFrozen");
		set_startup_status(progress, auth_desc, LLStringUtil::null);

		LLStartUp::setStartupState(STATE_LOGIN_PROCESS_RESPONSE);
		return false;
	}

	// [LL] LOGIN_PROCESS_RESPONSE: report a failure, or read the successful response.
	if (STATE_LOGIN_PROCESS_RESPONSE == LLStartUp::getStartupState())
	{
		// Generic failure message
		std::ostringstream emsg;
		emsg << LLTrans::getString("LoginFailedHeader") << "\n";
		if (LLLoginInstance::getInstance()->authFailure())
		{
			LLSD response = LLLoginInstance::getInstance()->getResponse();
			// dig out the specific message
			std::string reason_response = response["reason"];
			std::string message_response = response["message"];
			std::string message_id = response["message_id"];
			// [S24] these two only: the whole response can carry the MFA hash
			LL_WARNS("LLStartUp") << "Login failed: " << reason_response << " " << message_id << LL_ENDL;
			std::string message; // actual string to show the user

			bool localized_by_id = false;
			if (!message_id.empty())
			{
				LLSD message_args = response["message_args"];
				if (message_args.has("TIME")
					&& (message_id == "LoginFailedAcountSuspended"
						|| message_id == "LoginFailedAccountMaintenance"))
				{
					LLDate date;
					std::string time_string;
					if (date.fromString(message_args["TIME"].asString()))
					{
						LLSD args;
						args["datetime"] = (S32)date.secondsSinceEpoch();
						LLTrans::findString(time_string, "LocalTime", args);
					}
					else
					{
						time_string = message_args["TIME"].asString() + " " + LLTrans::getString("PacificTime");
					}

					message_args["TIME"] = time_string;
				}
				// message will be filled in with the template and arguments
				if (LLTrans::findString(message, message_id, message_args))
				{
					localized_by_id = true;
				}
			}

			if (!localized_by_id && !message_response.empty())
			{
				// *HACK: "no_inventory_host" sent as the message itself.
				// Remove this clause when server is sending message_id as well.
				message = LLAgent::sTeleportErrorMessages[message_response];
			}

			if (message.empty())
			{
				// Fallback to server-supplied string; necessary since server
				// may add strings that this viewer is not yet aware of
				message = message_response;
			}

			emsg << message;

			if (reason_response == "key")
			{
				// Couldn't login because user/password is wrong
				// Clear the credential
				gUserCredential->clearAuthenticator();
			}

			if (reason_response == "update"
				|| reason_response == "optional")
			{
				// Update needed: downloading or declined, so quit.

				LLLoginInstance::getInstance()->disconnect();
				LLAppViewer::instance()->forceQuit();
			}
			else
			{
				if (reason_response != "tos" && reason_response != "mfa_challenge")
				{
					// TOS and MFA have their own floaters: no notification.
					std::string error_code;
					if (response.has("errorcode"))
					{
						error_code = response["errorcode"].asString();
					}
					if ((reason_response == "CURLError") &&
						(error_code == "SSL_CACERT" || error_code == "SSL_PEER_CERTIFICATE") &&
						response.has("certificate"))
					{
						// certificate error: show the matching dialog
						LLPointer<LLCertificate> certificate;
						try
						{
							certificate = gSecAPIHandler->getCertificate(response["certificate"]);
						}
						catch (LLCertException& cert_exception)
						{
							LL_WARNS("LLStartUp", "SECAPI") << "Caught " << cert_exception.what() << " certificate expception on getCertificate(" << response["certificate"] << ")" << LL_ENDL;
							LLSD args;
							args["REASON"] = LLTrans::getString(cert_exception.what());

							LLNotificationsUtil::add("GeneralCertificateErrorShort", args, response,
								general_cert_done);
						}
						if (certificate)
						{
							LLSD args = transform_cert_args(certificate);

							if (error_code == "SSL_CACERT")
							{
								// untrusted CA: the dialog with 'trust this CA'
								LLNotificationsUtil::add("TrustCertificateError", args, response,
									trust_cert_done);

								show_connect_box = true;
							}
							else
							{
								// the exception string names the localised text
								args["REASON"] = LLTrans::getString(message_response);

								LLNotificationsUtil::add("GeneralCertificateError", args, response,
									general_cert_done);
							}

						}
					}
					else if (reason_response == "BadType")
					{
						LLNotificationsUtil::add("LoginFailedToParse", LLSD(), LLSD(), login_alert_done);
					}
					else if (!message.empty())
					{
						// not a certificate error: normal notification
						LLSD args;
						args["ERROR_MESSAGE"] = emsg.str();
						LLNotificationsUtil::add("ErrorMessage", args, LLSD(), login_alert_done);
					}
				}
				transition_back_to_login_panel();
				show_connect_box = true;
			}
		}
		else if (LLLoginInstance::getInstance()->authSuccess())
		{
			if (process_login_success_response())
			{
				// Pass the user information to the voice chat server interface.
				LLVoiceClient::getInstance()->userAuthorized(gUserCredential->userID(), gAgentID);
				// create the default proximal channel
				LLVoiceChannel::initClass();
				LLStartUp::setStartupState(STATE_WORLD_INIT);
				LLTrace::get_frame_recording().reset();
			}
			else
			{
				LLSD args;
				args["ERROR_MESSAGE"] = emsg.str();
				LLNotificationsUtil::add("ErrorMessage", args, LLSD(), login_alert_done);
				transition_back_to_login_panel();
				show_connect_box = true;
				return false;
			}
		}
		return false;
	}

	// [LL] WORLD_INIT: agent, camera, tools, the first region.
	if (STATE_WORLD_INIT == LLStartUp::getStartupState())
	{
		set_startup_status(0.30f, LLTrans::getString("LoginInitializingWorld"), gAgent.mMOTD);
		update_tech_status(); // S24: Update tech panel
		do_startup_frame();

		// close login UI before world UI is initialized, if it is still visible
		LLPanelLogin::closePanel();
		// there is an agent id by now
		llassert(!(gAgentID == LLUUID::null));

		// Finish agent initialization.  (Requires gSavedSettings, builds camera)
		gAgent.init();
		do_startup_frame();
		gAgentCamera.init();
		do_startup_frame();

		// Save settings now, so a crash does not lose the name and password.
		gSavedSettings.saveToFile(gSavedSettings.getString("ClientSettingsFile"), true);
		LLUIColorTable::instance().saveUserSettings();

		do_startup_frame();

		// graphics classes

		do_startup_frame();

		LLAvatarAppearance::initClass("avatar_lad.xml", "avatar_skeleton.xml");
		do_startup_frame();

		LLViewerObject::initVOClasses();
		do_startup_frame();

		// Tools: after the saved settings are loaded.
		LLToolMgr::getInstance()->initTools();
		do_startup_frame();

		// floaters that are slow to build, such as the world map
		gViewerWindow->initWorldUI();

		do_startup_frame();

		// World initialization must be done after above window init

		// User might have overridden far clip
		LLWorld::getInstance()->setLandFarClip(gAgentCamera.mDrawDistance);
		do_startup_frame();
		// mOriginGlobal before the first region, or object positions are cached wrong.

		gAgent.initOriginGlobal(from_region_handle(gFirstSimHandle));
		do_startup_frame();

		LLWorld::getInstance()->addRegion(gFirstSimHandle, gFirstSim);
		do_startup_frame();

		LLViewerRegion* regionp = LLWorld::getInstance()->getRegionFromHandle(gFirstSimHandle);

		regionp->setSeedCapability(gFirstSimSeedCap);
		do_startup_frame();
		// Set agent's initial region to be the one we just created.
		gAgent.setRegion(regionp);
		do_startup_frame();
		// Initial position, read when the avatar object is created; needs the region set.
		gAgent.setPositionAgent(agent_start_position_region);

		do_startup_frame();
		LLStartUp::initExperiences();

		do_startup_frame();

		// Turns logging on and loads history; not done at construction, which preferences use before login.
		LLConversationLog::getInstance()->initLoggingState();

		LLStartUp::setStartupState(STATE_MULTIMEDIA_INIT);

		return false;
	}

	// [LL] MULTIMEDIA_INIT: media engines, loaded while the seed capability is on its way.
	if (STATE_MULTIMEDIA_INIT == LLStartUp::getStartupState())
	{
		LLStartUp::multimediaInit();
		LLStartUp::setStartupState(STATE_FONT_INIT);
		do_startup_frame();
		return false;
	}

	// [S24] FONT_INIT: progress message only, the fonts are loaded before this.
	if (STATE_FONT_INIT == LLStartUp::getStartupState())
	{
		LLStartUp::fontInit();
		LLStartUp::setStartupState(STATE_SEED_GRANTED_WAIT);
		do_startup_frame();
		return false;
	}

	// [LL] SEED_GRANTED_WAIT: wait for the region capabilities.
	if (STATE_SEED_GRANTED_WAIT == LLStartUp::getStartupState())
	{
		LLViewerRegion* regionp = LLWorld::getInstance()->getRegionFromHandle(gFirstSimHandle);
		if (regionp->capabilitiesReceived())
		{
			LLStartUp::setStartupState(STATE_SEED_CAP_GRANTED);
		}
		else if (regionp->capabilitiesError())
		{
			LL_WARNS("AppInit") << "Failed to get capabilities. Logging out and backing up to login screen!" << LL_ENDL;
			if (gRememberPassword)
			{
				LLNotificationsUtil::add("LoginPacketNeverReceived", LLSD(), LLSD(), login_alert_status);
			}
			else
			{
				LLNotificationsUtil::add("LoginPacketNeverReceivedNoTP", LLSD(), LLSD(), login_alert_status);
			}

			// Session was created, don't just hang up on server, send a logout request
			LLMessageSystem* msg = gMessageSystem;
			msg->newMessageFast(_PREHASH_LogoutRequest);
			msg->nextBlockFast(_PREHASH_AgentData);
			msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
			msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
			gAgent.sendReliableMessage();

			fail_back_to_login();
		}
		else
		{
			U32 num_retries = regionp->getNumSeedCapRetries();
			if (num_retries > MAX_SEED_CAP_ATTEMPTS_BEFORE_ABORT)
			{
				LL_WARNS("AppInit") << "Failed to get capabilities. Logging out and backing up to login screen!" << LL_ENDL;
				if (gRememberPassword)
				{
					LLNotificationsUtil::add("LoginPacketNeverReceived", LLSD(), LLSD(), login_alert_status);
				}
				else
				{
					LLNotificationsUtil::add("LoginPacketNeverReceivedNoTP", LLSD(), LLSD(), login_alert_status);
				}

				// Session was created, don't just hang up on server, send a logout request
				LLMessageSystem* msg = gMessageSystem;
				msg->newMessageFast(_PREHASH_LogoutRequest);
				msg->nextBlockFast(_PREHASH_AgentData);
				msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
				msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
				gAgent.sendReliableMessage();

				fail_back_to_login();
			}
			else if (num_retries > 0)
			{
				LLStringUtil::format_map_t args;
				args["[NUMBER]"] = llformat("%d", num_retries + 1);
				set_startup_status(0.4f, LLTrans::getString("LoginRetrySeedCapGrant", args), gAgent.mMOTD.c_str());
			}
			else
			{
				set_startup_status(0.4f, LLTrans::getString("LoginRequestSeedCapGrant"), gAgent.mMOTD.c_str());
			}
		}
		do_startup_frame();
		return false;
	}

	// [LL] SEED_CAP_GRANTED: message handlers, camera, sky. No newMessage calls before this.
	if (STATE_SEED_CAP_GRANTED == LLStartUp::getStartupState())
	{
		do_startup_frame();

		gInventory.cancelCacheLoad();
		LLInventoryModel::loadInventoryCacheAsync(gAgentID);

		// Not guaranteed cached, and texture fetch needs the asset capability.
		gTextureList.doPrefetchImages();

		// will init images, should be done with caps, but before gSky.init()
		LLEnvironment::getInstance()->initSingleton();

		do_startup_frame();
		update_texture_fetch();
		do_startup_frame();

		gViewerWindow->setNormalControlsVisible(true);
		gLoginMenuBarView->setVisible(false);
		gLoginMenuBarView->setEnabled(false);
		do_startup_frame();

		// direct logging to the debug console's line buffer
		LLError::logToFixedBuffer(gDebugView->mDebugConsolep);
		do_startup_frame();

		// set initial visibility of debug console
		gDebugView->mDebugConsolep->setVisible(gSavedSettings.getBOOL("ShowDebugConsole"));
		do_startup_frame();

		// message handlers

		// KRLV: saved restrictions and lists load before any chat command can arrive.
		KRlvHandler::instance().beginSession();

		// after the first handshake, so unwanted messages are not caught
		register_viewer_callbacks(gMessageSystem);
		do_startup_frame();

		gXferManager->registerCallbacks(gMessageSystem);
		do_startup_frame();

		LLStartUp::initNameCache();
		do_startup_frame();

		// voice settings after gCacheName: the voice UI uses names
		if (LLVoiceClient::instanceExists())
		{
			LLVoiceClient::getInstance()->updateSettings();
		}
		do_startup_frame();

		// create a container's instance for start a controlling conversation windows
		// by the voice's events
		LLFloaterIMContainer* im_inst = LLFloaterIMContainer::getInstance();
		if (gAgent.isFirstLogin() && im_inst)
		{
			im_inst->openFloater(im_inst->getKey());
		}
		if (gSavedSettings.getS32("ParcelMediaAutoPlayEnable") == 2)
		{
			LLViewerParcelAskPlay::getInstance()->loadSettings();
		}

		// register null callbacks for audio until the audio system is initialized
		gMessageSystem->setHandlerFuncFast(_PREHASH_SoundTrigger, null_message_callback, NULL);
		gMessageSystem->setHandlerFuncFast(_PREHASH_AttachedSound, null_message_callback, NULL);
		do_startup_frame();

		//reset statistics
		LLViewerStats::instance().resetStats();

		do_startup_frame();
		// region and surface defaults

		// Sets up the parameters for the first simulator

		gFrameTime = totalTime();
		F32Seconds last_time = gFrameTimeSeconds;
		gFrameTimeSeconds = (gFrameTime - gStartTime);

		gFrameIntervalSeconds = gFrameTimeSeconds - last_time;
		if (gFrameIntervalSeconds < 0.f)
		{
			gFrameIntervalSeconds = 0.f;
		}

		// aspect ratio first: the field of view limits depend on it
		LLViewerCamera::getInstance()->setViewHeightInPixels(gViewerWindow->getWorldViewHeightRaw());
		LLViewerCamera::getInstance()->setAspect(gViewerWindow->getWorldViewAspectRatio());
		// Initialize FOV
		LLViewerCamera::getInstance()->setDefaultFOV(gSavedSettings.getF32("CameraAngle"));
		do_startup_frame();

		// The server gives global coordinates; the agent frame is region local.

		gAgent.setPositionAgent(agent_start_position_region);
		gAgent.resetAxes(gAgentStartLookAt);
		gAgentCamera.stopCameraAnimation();
		gAgentCamera.resetCamera();
		do_startup_frame();

		// surface data and viewer object classes

		gSky.init();

		do_startup_frame();

		// Set priorities for the preloaded images; must follow sky init.
		const S32 DECODE_TIME_SEC = 2;
		for (int i = 0; i < DECODE_TIME_SEC; i++)
		{
			F32 frac = (F32)i / (F32)DECODE_TIME_SEC;
			set_startup_status(0.45f + frac * 0.1f, LLTrans::getString("LoginDecodingImages"), gAgent.mMOTD);
			do_startup_frame();
			gTextureList.decodeAllImages(1.f);
		}
		LLStartUp::setStartupState(STATE_WORLD_WAIT);

		do_startup_frame();

		LLMessageSystem* msg = gMessageSystem;
		if (!msg->mOurCircuitCode)
		{
			LL_WARNS("AppInit") << "Attempting to connect to simulator with a zero circuit code!" << LL_ENDL;
		}

		gUseCircuitCallbackCalled = false;

		msg->enableCircuit(gFirstSim, true);
		// Tell the simulator about us.
		// [S24] SECURITY: never log the simulator IP, port or circuit code.
		// KL : "the aggregation of excessive information is extremely bad"
		gGotUseCircuitCodeAck = false; // [S24] an ack from an earlier attempt does not count
		msg->newMessageFast(_PREHASH_UseCircuitCode);
		msg->nextBlockFast(_PREHASH_CircuitCode);
		msg->addU32Fast(_PREHASH_Code, msg->mOurCircuitCode);
		msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
		msg->addUUIDFast(_PREHASH_ID, gAgent.getID());
		msg->sendReliable(
			gFirstSim,
			gSavedSettings.getS32("UseCircuitCodeMaxRetries"),
			false,
			(F32Seconds)gSavedSettings.getF32("UseCircuitCodeTimeout"),
			use_circuit_callback,
			NULL);

		timeout.reset();
		do_startup_frame();

		return false;
	}

	// [LL] WORLD_WAIT: wait for the simulator to acknowledge the circuit.
	if (STATE_WORLD_WAIT == LLStartUp::getStartupState())
	{
		set_startup_status(0.59f, LLTrans::getString("LoginWaitingForRegionHandshake"), gAgent.mMOTD);
		if (gGotUseCircuitCodeAck)
		{
			LLStartUp::setStartupState(STATE_AGENT_SEND);
		}
		pump_idle_startup_network();
		return false;
	}

	// [LL] AGENT_SEND: tell the simulator the agent is arriving.
	if (STATE_AGENT_SEND == LLStartUp::getStartupState())
	{
		set_startup_status(0.60f, LLTrans::getString("LoginConnectingToRegion"), gAgent.mMOTD);
		update_tech_status(); // S24: Update tech panel
		do_startup_frame();
		// expect this message
		LLMessageSystem* msg = gMessageSystem;
		msg->setHandlerFuncFast(
			_PREHASH_AgentMovementComplete,
			process_agent_movement_complete);
		LLViewerRegion* regionp = gAgent.getRegion();
		gAgentMovementCompleted = false; // [S24] wait for this attempt's reply
		if (regionp)
		{
			send_complete_agent_movement(regionp->getHost());
			gAssetStorage->setUpstream(regionp->getHost());
			gCacheName->setUpstream(regionp->getHost());
		}

        // Register before the friends list arrives, or online status is missed at login.
		LLAvatarTracker::instance().registerCallbacks(gMessageSystem);

		do_startup_frame();

		// login effect, not on first login (the avatar is not visible then)
		if (!gAgent.isFirstLogin())
		{
			LLHUDEffectSpiral* effectp = (LLHUDEffectSpiral*)LLHUDManager::getInstance()->createViewerEffect(LLHUDObject::LL_HUD_EFFECT_POINT, true);
			effectp->setPositionGlobal(gAgent.getPositionGlobal());
			effectp->setColor(LLColor4U(gAgent.getEffectColor()));
			LLHUDManager::getInstance()->sendEffects();
		}

		LLStartUp::setStartupState(STATE_AGENT_WAIT);     // Go to STATE_AGENT_WAIT

		timeout.reset();
		do_startup_frame();
		return false;
	}

	// [LL] AGENT_WAIT: wait for movement complete.
	if (STATE_AGENT_WAIT == LLStartUp::getStartupState())
	{
		do_startup_frame();

		if (gAgentMovementCompleted)
		{
			LLStartUp::setStartupState(STATE_INVENTORY_SEND);
		}
		do_startup_frame();

		if (!gAgentMovementCompleted && timeout.getElapsedTimeF32() > STATE_AGENT_WAIT_TIMEOUT)
		{
			LL_WARNS("AppInit") << "Timeout on agent movement. Sending logout and backing up to login screen!" << LL_ENDL;
			if (gRememberPassword)
			{
				LLNotificationsUtil::add("LoginPacketNeverReceived", LLSD(), LLSD(), login_alert_status);
			}
			else
			{
				LLNotificationsUtil::add("LoginPacketNeverReceivedNoTP", LLSD(), LLSD(), login_alert_status);
			}

			// Session was created, don't just hang up on server, send a logout request
			LLMessageSystem* msg = gMessageSystem;
			msg->newMessageFast(_PREHASH_LogoutRequest);
			msg->nextBlockFast(_PREHASH_AgentData);
			msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
			msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
			gAgent.sendReliableMessage();

			fail_back_to_login();
		}
		return false;
	}

	// [LL] INVENTORY_SEND: mute list, money, language, inventory roots.
	if (STATE_INVENTORY_SEND == LLStartUp::getStartupState())
	{
			do_startup_frame();

		// request mute list
		LLMuteList::getInstance()->requestFromServer(gAgent.getID());

		// Get L$ and ownership credit information
		LLStatusBar::sendMoneyBalanceRequest();
		LLBuyCurrencyHTML::checkFeatureFlag();

		do_startup_frame();

		// Inform simulator of our language preference
		LLAgentLanguage::update();

		do_startup_frame();
		// unpack thin inventory
		LLSD response = LLLoginInstance::getInstance()->getResponse();

		LLSD inv_lib_root = response["inventory-lib-root"];
		if (inv_lib_root.isDefined())
		{
			// should only be one
			LLSD id = inv_lib_root[0]["folder_id"];
			if (id.isDefined())
			{
				gInventory.setLibraryRootFolderID(id.asUUID());
			}
		}
		do_startup_frame();

		LLSD inv_lib_owner = response["inventory-lib-owner"];
		if (inv_lib_owner.isDefined())
		{
			// should only be one
			LLSD id = inv_lib_owner[0]["agent_id"];
			if (id.isDefined())
			{
				LLUUID library_owner_id = LLUUID(id.asUUID());
				gInventory.setLibraryOwnerID(library_owner_id);
				LLInventoryModel::loadInventoryCacheAsync(library_owner_id);
			}
		}
		LLStartUp::setStartupState(STATE_INVENTORY_SKEL);
		do_startup_frame();
		return false;
	}

	// [LL] INVENTORY_SKEL: load the inventory skeletons.
	if (STATE_INVENTORY_SKEL == LLStartUp::getStartupState())
	{

			LLSD response = LLLoginInstance::getInstance()->getResponse();

		LLSD inv_skel_lib = response["inventory-skel-lib"];
		bool have_lib_skel = inv_skel_lib.isDefined() && gInventory.getLibraryOwnerID().notNull();

		S32 num_ready = 0; // wait for both inventories to be ready before moving on to STATE_INVENTORY_SEND2
		if (have_lib_skel)
		{
			LLInventoryModel::ECacheLoadResult res = gInventory.waitForCacheResult(gInventory.getLibraryOwnerID());
			if (res == LLInventoryModel::CACHE_READY_TO_PROCESS)
			{
				do_startup_frame();
				num_ready++;
				if (!gInventory.loadSkeleton(inv_skel_lib, gInventory.getLibraryOwnerID()))
				{
					LL_WARNS("AppInit") << "Problem loading inventory-skel-lib" << LL_ENDL;
				}
			}
			else if (res == LLInventoryModel::CACHE_PROCESSED)
			{
				num_ready++;
			}
			// else wait for cache to be ready
		}
		else
		{
			// absent in login response, needs no processing.
			num_ready++;
		}

		LLSD inv_skeleton = response["inventory-skeleton"];
		bool have_agent_skel = inv_skeleton.isDefined();
		if (have_agent_skel)
		{
			LLInventoryModel::ECacheLoadResult res = gInventory.waitForCacheResult(gAgentID);
			if (res == LLInventoryModel::CACHE_READY_TO_PROCESS)
			{
				do_startup_frame();
				num_ready++;
				if (!gInventory.loadSkeleton(inv_skeleton, gAgentID))
				{
					LL_WARNS("AppInit") << "Problem loading inventory-skeleton" << LL_ENDL;
				}
			}
			else if (res == LLInventoryModel::CACHE_PROCESSED)
			{
				num_ready++;
			}
			// else wait for cache to be ready
		}
		else
		{
			// absent in login response, needs no processing.
			num_ready++;
		}

		if (num_ready < 2)
		{
			do_startup_frame();
			return false;
		}

		// cancel any skeleton request that was not consumed
		gInventory.cancelCacheLoad();

		LLStartUp::setStartupState(STATE_INVENTORY_SEND2);
		do_startup_frame();
		return false;
	}

	// [LL] INVENTORY_SEND2: buddy list, tutorial, inventory parent/child map.
	if (STATE_INVENTORY_SEND2 == LLStartUp::getStartupState())
	{

			LLSD response = LLLoginInstance::getInstance()->getResponse();

		LLSD buddy_list = response["buddy-list"];
		if (buddy_list.isDefined())
		{
			LLAvatarTracker::buddy_map_t list;
			for (LLSD::array_const_iterator it = buddy_list.beginArray(),
				end = buddy_list.endArray(); it != end; ++it)
			{
				// [S24] nothing carries between entries, and nothing is allocated for a skipped one
				LLSD buddy_id = (*it)["buddy_id"];
				if (!buddy_id.isDefined())
				{
					continue;
				}
				const LLUUID agent_id = buddy_id.asUUID();
				if (list.count(agent_id))
				{
					continue;
				}

				S32 has_rights = 0;
				LLSD buddy_rights_has = (*it)["buddy_rights_has"];
				if (buddy_rights_has.isDefined())
				{
					has_rights = buddy_rights_has.asInteger();
				}

				S32 given_rights = 0;
				LLSD buddy_rights_given = (*it)["buddy_rights_given"];
				if (buddy_rights_given.isDefined())
				{
					given_rights = buddy_rights_given.asInteger();
				}

				list[agent_id] = new LLRelationship(given_rights, has_rights, false);
			}
			LLAvatarTracker::instance().addBuddyList(list);
			do_startup_frame();
		}

		LLSD tutorial_setting = response["tutorial_setting"];
		if (tutorial_setting.isDefined())
		{
			for (LLSD::array_const_iterator it = tutorial_setting.beginArray(),
				end = tutorial_setting.endArray(); it != end; ++it)
			{
				LLSD tutorial_url = (*it)["tutorial_url"];
				if (tutorial_url.isDefined())
				{
					// Tutorial floater will append language code
					gSavedSettings.setString("TutorialURL", tutorial_url.asString());
				}
					
			}
		}
		do_startup_frame();

		// Show the tutorial on first login, or if it was open at quit.
		if (gSavedSettings.getBOOL("ShowTutorial"))
		{
			LLFloaterReg::showInstance("hud", LLSD(), false);
		}
		do_startup_frame();

		LLSD event_notifications = response["event_notifications"];
		if (event_notifications.isDefined())
		{
			gEventNotifier.load(event_notifications);
		}
		do_startup_frame();

		LLSD classified_categories = response["classified_categories"];
		if (classified_categories.isDefined())
		{
			LLClassifiedInfo::loadCategories(classified_categories);
		}
		do_startup_frame();

		// Must run before findCategoryUUIDForType: it marks the inventory usable.
		gInventory.buildParentChildMap();

		// warn if the inventory is unusable
		if (!gInventory.isInventoryUsable())
		{
			LLNotificationsUtil::add("InventoryUnusable");
		}

		LLInventoryModelBackgroundFetch::instance().start();
		gInventory.createCommonSystemCategories();
		LLStartUp::setStartupState(STATE_INVENTORY_CALLBACKS);
		do_startup_frame();

		return false;
	}

	// [LL] INVENTORY_CALLBACKS: system folders, COF, inventory views.
	if (STATE_INVENTORY_CALLBACKS == LLStartUp::getStartupState())
	{
		if (!LLInventoryModel::isSysFoldersReady())
		{
			do_startup_frame();
			return false;
		}

		LLInventoryModelBackgroundFetch::instance().start();
		LLAppearanceMgr::instance().initCOFID();
		LLUUID cof_id = LLAppearanceMgr::instance().getCOF();
		LLViewerInventoryCategory* cof = gInventory.getCategory(cof_id);
		if (cof
			&& cof->getVersion() == LLViewerInventoryCategory::VERSION_UNKNOWN)
		{
			// COF comes through FetchCOF: mark it fetching to stop a recursive fetch.
			cof->setFetching(LLViewerInventoryCategory::FETCH_RECURSIVE);
		}

		// sets every change bit, though not every kind of change happened
		gInventory.addChangedMask(LLInventoryObserver::ALL, LLUUID::null);
		gInventory.notifyObservers();

		do_startup_frame();

        // set up callbacks
        LLMessageSystem* msg = gMessageSystem;
        LLInventoryModel::registerCallbacks(msg);
        LLLandmark::registerCallbacks(msg);
        do_startup_frame();

        // request all group information
        gAgent.sendAgentDataUpdateRequest();
        do_startup_frame();
        // Create the inventory views
        LLFloaterReg::getInstance("inventory");
		LLStartUp::setStartupState(STATE_MISC);
		do_startup_frame();

		return false;
	}

	// [LL] MISC: environment, gestures, window size, start location notices.
	if (STATE_MISC == LLStartUp::getStartupState())
	{
		if (gSavedSettings.getBOOL("FirstLoginThisInstall"))
		{
			if (gSavedSettings.getBOOL("ShowHelpOnFirstLogin"))
			{
				gSavedSettings.setBOOL("HelpFloaterOpen", true);
			}

			// Set the show start location to true, now that the user has logged
			// on with this install.
			gSavedSettings.setBOOL("ShowStartLocation", true);
		}

		do_startup_frame();

		// Load stored local environment if needed.
		LLEnvironment::instance().loadFromSettings();

		do_startup_frame();

		if (gSavedSettings.getBOOL("HelpFloaterOpen"))
		{
			// show default topic
			LLViewerHelp::instance().showTopic("");
		}

		do_startup_frame();

		LLFloaterReg::showInitialVisibleInstances();

		LLFloaterGridStatus::startGridStatusTimer();

		do_startup_frame();

		do_startup_frame();
		// JC: Initializing audio requests many sounds for download.
		init_audio();
		do_startup_frame();

		// Activate gestures; a first run or a purge downloads many.
		LLSD gesture_options
			= LLLoginInstance::getInstance()->getResponse("gestures");
		if (gesture_options.isDefined())
		{
			LL_DEBUGS("AppInit") << "Gesture Manager loading " << gesture_options.size()
				<< LL_ENDL;
			uuid_vec_t item_ids;
			for (LLSD::array_const_iterator resp_it = gesture_options.beginArray(),
				end = gesture_options.endArray(); resp_it != end; ++resp_it)
			{
				// a missing id comes back null
				LLUUID item_id = (*resp_it)["item_id"];
				LLUUID asset_id = (*resp_it)["asset_id"];

				if (item_id.notNull() && asset_id.notNull())
				{
					// Could schedule and delay these for later.
					const bool no_inform_server = false;
					const bool no_deactivate_similar = false;
					LLGestureMgr::instance().activateGestureWithAsset(item_id, asset_id,
						no_inform_server,
						no_deactivate_similar);
					// fetch the items so the UI has their names
					item_ids.push_back(item_id);
				}
			}
			// no need to add gesture to inventory observer, it's already made in constructor
			LLGestureMgr::instance().setFetchIDs(item_ids);
			LLGestureMgr::instance().startFetch();
		}
		gDisplaySwapBuffers = true;
		do_startup_frame();

		LLMessageSystem* msg = gMessageSystem;
		msg->setHandlerFuncFast(_PREHASH_SoundTrigger, process_sound_trigger);
		msg->setHandlerFuncFast(_PREHASH_PreloadSound, process_preload_sound);
		msg->setHandlerFuncFast(_PREHASH_AttachedSound, process_attached_sound);
		msg->setHandlerFuncFast(_PREHASH_AttachedSoundGainChange, process_attached_sound_gain_change);

		LL_DEBUGS("AppInit") << "Initialization complete" << LL_ENDL;

		LL_DEBUGS("SceneLoadTiming", "Start") << "Scene Load Started " << LL_ENDL;
		gRenderStartTime.reset();
		gForegroundTime.reset();

		// Tell the simulator the window size here, clear of RegisterNewAgent.
		gViewerWindow->sendShapeToSim();

		LLPresetsManager::getInstance()->createMissingDefault(PRESETS_CAMERA);
		LLPresetsManager::getInstance()->createMissingDefault(PRESETS_WATER); // S24 - Water shader presets

		// Warn that the start location differs, except on first login (no expectation yet).
        if (!gAgent.isFirstLogin())
        {
            LL_INFOS() << "gAgentStartLocation : " << gAgentStartLocation << LL_ENDL;
            LLSLURL start_slurl = LLStartUp::getStartSLURL();
            LL_DEBUGS("AppInit") << "start slurl "<<start_slurl.asString()<<LL_ENDL;

            if (((start_slurl.getType() == LLSLURL::LOCATION) && (gAgentStartLocation == "url")) ||
                ((start_slurl.getType() == LLSLURL::LAST_LOCATION) && (gAgentStartLocation == "last")) ||
				((start_slurl.getType() == LLSLURL::HOME_LOCATION) && (gAgentStartLocation == "home")))
			{
				if (start_slurl.getType() == LLSLURL::LAST_LOCATION
					&& gAgentStartLocation == "last"
					&& gSavedSettings.getBOOL("RestoreCameraPosOnLogin"))
				{
					// restore old camera pos
					gAgentCamera.setFocusOnAvatar(false, false);
					gAgentCamera.setCameraPosAndFocusGlobal(gSavedSettings.getVector3d("CameraPosOnLogout"), gSavedSettings.getVector3d("FocusPosOnLogout"), LLUUID::null);
					bool limit_hit = false;
					gAgentCamera.calcCameraPositionTargetGlobal(&limit_hit);
					if (limit_hit)
					{
						gAgentCamera.setFocusOnAvatar(true, false);
					}
					gAgentCamera.stopCameraAnimation();
				}
			}
			else
			{
				std::string msg;
				switch (start_slurl.getType())
				{
				case LLSLURL::LOCATION:
				{

					msg = "AvatarMovedDesired";
					break;
				}
				case LLSLURL::HOME_LOCATION:
				{
					msg = "AvatarMovedHome";
					break;
				}
				default:
				{
					msg = "AvatarMovedLast";
				}
				}
				LLNotificationsUtil::add(msg);
			}
		}

		do_startup_frame();
		// DEV-17797: items found in the null folder move to Lost and Found.
		LLInventoryModelBackgroundFetch::instance().findLostItems();
		do_startup_frame();

		LLStartUp::setStartupState(STATE_PRECACHE);
		timeout.reset();
		return false;
	}

	// [LL] PRECACHE: wait for the world and the avatar to start loading.
	if (STATE_PRECACHE == LLStartUp::getStartupState())
	{
		do_startup_frame();
		F32 timeout_frac = timeout.getElapsedTimeF32() / PRECACHING_DELAY;

		// First login: set up clothing now, so the avatar is not the default for long.
		if (gAgent.isFirstLogin()
			&& !sInitialOutfit.empty()    // registration set up an outfit
			&& !sInitialOutfitGender.empty() // and a gender
			&& isAgentAvatarValid()	  // can't wear clothes without object
			&& !gAgent.isOutfitChosen()) // nothing already loading
		{
			// Start loading the wearables, textures, gestures
			LLStartUp::loadInitialOutfit(sInitialOutfit, sInitialOutfitGender);
		}
		// otherwise appearance comes from the COF contents
		if (isAgentAvatarValid() && !gAgent.isFirstLogin() && !gAgent.isOutfitChosen())
		{
			gAgentWearables.notifyLoadingStarted();
			gAgent.setOutfitChosen(true);
			gAgentWearables.sendDummyAgentWearablesUpdate();
			callAfterCOFFetch(set_flags_and_update_appearance);
		}

		// wait precache-delay and for agent's avatar or a lot longer.
		if ((timeout_frac > 1.f) && isAgentAvatarValid())
		{
			LLStartUp::setStartupState(STATE_WEARABLES_WAIT);
		}
		else if (timeout_frac > 10.f)
		{
			// If the wait is exceeded with no avatar the gender chooser follows, so the timeout is high.
			LL_WARNS() << "Wait for valid avatar state exceeded "
				<< timeout.getElapsedTimeF32() << " will invoke gender chooser" << LL_ENDL;
			LLStartUp::setStartupState(STATE_WEARABLES_WAIT);
		}
		else
		{
			update_texture_fetch();
			set_startup_status(0.60f + 0.30f * timeout_frac,
				LLTrans::getString("LoginPrecaching"),
				gAgent.mMOTD.c_str());
		}

		return true;
	}

	// [LL] WEARABLES_WAIT: wait for clothing.
	if (STATE_WEARABLES_WAIT == LLStartUp::getStartupState())
	{
		static LLFrameTimer wearables_timer;

		const F32 wearables_time = wearables_timer.getElapsedTimeF32();
		const F32 MAX_WEARABLES_TIME = 10.f;

		if (!gAgent.isOutfitChosen() && isAgentAvatarValid())
		{
			if (!gAgent.isFirstLogin())
			{
				// [S24] a returning avatar that arrived late keeps its outfit: load it from the COF
				gAgentWearables.notifyLoadingStarted();
				gAgent.setOutfitChosen(true);
				gAgentWearables.sendDummyAgentWearablesUpdate();
				callAfterCOFFetch(set_flags_and_update_appearance);
			}
			else
			{
				// Nothing to wait for: show the gender chooser. Also covers an initial outfit
				// whose load never started.
				LLNotificationsUtil::add("WelcomeChooseSex", LLSD(), LLSD(),
					callback_choose_gender);
				LLStartUp::setStartupState(STATE_CLEANUP);
			}
		}

		do_startup_frame();

		if (gAgent.isOutfitChosen() && (wearables_time > MAX_WEARABLES_TIME))
		{
			if (gInventory.isInventoryUsable())
			{
				LLNotificationsUtil::add("ClothingLoading");
			}
			record(LLStatViewer::LOADING_WEARABLES_LONG_DELAY, wearables_time);
			LLStartUp::setStartupState(STATE_CLEANUP);
		}
		else if (gAgent.isFirstLogin()
			&& isAgentAvatarValid()
			&& gAgentAvatarp->isFullyLoaded())
		{
			// avatar is completely loaded
			LLStartUp::setStartupState(STATE_CLEANUP);
			return true;
		}
		else
		{
			// OK to just get the wearables
			if (gAgentWearables.areWearablesLoaded())
			{
				// We have our clothing, proceed.
				LL_DEBUGS("Avatar") << "wearables loaded" << LL_ENDL;
				LLStartUp::setStartupState(STATE_CLEANUP);
				return true;
			}
		}
		//fall through this frame to STATE_CLEANUP
	}

	// [LL] CLEANUP: final in-world setup, then STARTED.
	if (STATE_CLEANUP == LLStartUp::getStartupState())
	{
		set_startup_status(1.0, "", "");
		do_startup_frame();

		if (!mBenefitsSuccessfullyInit)
		{
			LLNotificationsUtil::add("FailedToGetBenefits", LLSD(), LLSD(), boost::bind(on_benefits_failed_callback, _1, _2));
		}

		// Let the map know about the inventory.
		LLFloaterWorldMap* floater_world_map = LLFloaterWorldMap::getInstance();
		if (floater_world_map)
		{
			floater_world_map->observeInventory(&gInventory);
			floater_world_map->observeFriends();
		}
		gViewerWindow->showCursor();
		gViewerWindow->getWindow()->resetBusyCount();
		gViewerWindow->getWindow()->setCursor(UI_CURSOR_ARROW);
		LL_DEBUGS("AppInit") << "Done releasing bitmap" << LL_ENDL;
		gViewerWindow->setStartupComplete();
		gViewerWindow->setProgressCancelButtonVisible(false);
		do_startup_frame();

		// not away, even if login took a while
		gAgent.clearAFK();

		// Have the agent start watching the friends list so we can update proxies
		gAgent.observeFriends();

		// Start automatic replay if the flag is set.
		if (gSavedSettings.getBOOL("StatsAutoRun") || gAgentPilot.getReplaySession())
		{
			LL_DEBUGS("AppInit") << "Starting automatic playback" << LL_ENDL;
			gAgentPilot.startPlayback();
		}

		show_debug_menus(); // Debug menu visiblity and First Use trigger

		// parcel info: the first access fetches and caches it
		LLProductInfoRequestManager::instance();

		LLStartUp::setStartupState(STATE_STARTED);
		KVBlackbox::markEvent("login");
		// KRLV: in-world, so enforcement that moves the avatar or camera may start.
		KRlvHandler::instance().onLoggedIn();
		do_startup_frame();

		// [S24] apply object derender to everything muted, the same way as a manual block
		LLMuteList::getInstance()->applyObjectDerender();

		// unmute and set volumes (not an uncommon crash site)
		audio_update_volume();
		
       	// reset keyboard focus to sane state of pointing at world
		gFocusMgr.setKeyboardFocus(NULL);

		LLAppViewer::instance()->handleLoginComplete();

		LLAgentPicksInfo::getInstance()->requestNumberOfPicks();

		do_startup_frame();

		llassert(LLPathfindingManager::getInstance() != NULL);
		LLPathfindingManager::getInstance()->initSystem();

		if (isAgentAvatarValid()) // [S24]
		{
			gAgentAvatarp->sendHoverHeight();
		}

		// look for parcels we own
		send_places_query(LLUUID::null,
			LLUUID::null,
			"",
			DFQ_AGENT_OWNED,
			LLParcel::C_ANY,
			"");

		LLUIUsage::instance().clear();

        // Avatar Welcome Pack on first login, or after settings are cleared
        if (gSavedSettings.getBOOL("FirstLoginThisInstall"))
        {
            LLFloater* avatar_welcome_pack_floater = LLFloaterReg::findInstance("avatar_welcome_pack");
            if (avatar_welcome_pack_floater != nullptr)
            {
                // the login page sometimes stays up behind it: always close it
                LLPanelLogin::closePanel();

                avatar_welcome_pack_floater->setVisible(true);
            }
        }

        // STARTED comes late, so the Welcome Pack floater can open.
        gSavedSettings.setBOOL("FirstLoginThisInstall", false);

		return true;
	}

	return true;
}

// +-------------------------------------------------------------------------+
// | LOGIN PANEL AND PROGRESS - panel, release notes, status text, alerts    |
// +-------------------------------------------------------------------------+

// [LL] Show the login panel, hiding the world toolbars.
void login_show()
{
	LL_INFOS("AppInit") << "Initializing Login Screen" << LL_ENDL;

	// Hide the toolbars: may happen to come back here if login fails after login agent but before login in region
	if (gToolBarView)
	{
		gToolBarView->setVisible(false);
	}

	LLPanelLogin::show(gViewerWindow->getWindowRectScaled(), login_callback, NULL);
}

// [LL] Login panel button: option 0 is connect.
void login_callback(S32 option, void* userdata)
{
	const S32 CONNECT_OPTION = 0;
	const S32 QUIT_OPTION = 1;

	if (CONNECT_OPTION == option)
	{
		LLStartUp::setStartupState(STATE_LOGIN_CLEANUP);
		return;
	}
	else
	{
		LL_WARNS("AppInit") << "Unknown login button clicked" << LL_ENDL;
	}
}

// [LL] Wait for the login screen to close, then show the release notes.
void release_notes_coro(const std::string url)
{
    if (url.empty())
    {
        return;
    }

    LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t
        httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("releaseNotesCoro", httpPolicy);
    LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
    LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();

    httpOpts->setHeadersOnly(true); // only making sure it isn't 404 or something like that

    LLSD result = httpAdapter->getAndSuspend(httpRequest, url, httpOpts);

    LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
    LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);

    if (!status)
    {
        return;
    }

    LLWeb::loadURLInternal(url);
}

// [S24] Release notes on a new version, unless UpdaterShowReleaseNotes is off.
void show_release_notes_if_required()
{
	static bool release_notes_shown = false;
	if (!release_notes_shown &&
		LLVersionInfo::instance().getChannelAndVersion() != gLastRunVersion &&
		gSavedSettings.getBOOL("UpdaterShowReleaseNotes") &&
		!gSavedSettings.getBOOL("FirstLoginThisInstall"))
	{
		LLSD info(LLAppViewer::instance()->getViewerInfo());
            std::string url = info["VIEWER_RELEASE_NOTES_URL"].asString();
            LLCoros::instance().launch("releaseNotesCoro",
                                       boost::bind(&release_notes_coro, url));
		release_notes_shown = true;
	}
}

// [LL] Progress bar fraction, text and message.
void set_startup_status(const F32 frac, const std::string& string, const std::string& msg)
{
	gViewerWindow->setProgressPercent(frac * 100);
	gViewerWindow->setProgressString(string);

	gViewerWindow->setProgressMessage(msg);
}

// [S24] GPU and feature lines on the progress screen.
void update_tech_status()
{
	static bool gpu_info_set = false;
	static std::string last_status_text = "⚙ Initializing Graphics...";

	// GPU info (show once detected)
	if (gDXDeviceInfo.mVRAM > 0 && !gpu_info_set)
	{
		std::string gpu_name = gDXDeviceInfo.mGLRenderer;
		if (gpu_name.length() > 35)
		{
			gpu_name = gpu_name.substr(0, 32) + "...";
		}

		// text editor: no line limit
		if (gDXDeviceInfo.mVRAM >= 4096)
		{
			last_status_text = llformat("✓ GPU: %s\n✓ VRAM: %dMB\n⚡ Ultra Graphics • PBR • Shadows • Water", 
				gpu_name.c_str(), gDXDeviceInfo.mVRAM);
		}
		else
		{
			last_status_text = llformat("✓ GPU: %s\n✓ VRAM: %dMB\n⚡ S24 Rendering • PBR • Dynamic Effects", 
				gpu_name.c_str(), gDXDeviceInfo.mVRAM);
		}
		gpu_info_set = true;
	}
	else if (!gpu_info_set)
	{
		last_status_text = "⚙ Initializing Graphics...";
	}
	// else: gpu_info_set is true, keep last_status_text (already has GPU info)

	gViewerWindow->setProgressTechStatus(last_status_text);
}

// [LL] Login alert: teleport home restarts the login.
bool login_alert_status(const LLSD& notification, const LLSD& response)
{
	S32 option = LLNotificationsUtil::getSelectedOption(notification, response);
	// Buttons
	switch (option)
	{
	case 0:     // OK
		break;
		case 1:     // Help, not offered
			break;
	case 2:     // Teleport
		// restart the login at the home location
		LLStartUp::setStartSLURL(LLSLURL(LLSLURL::SIM_LOCATION_HOME));
		LLStartUp::setStartupState(STATE_LOGIN_CLEANUP);
		break;
	default:
		LL_WARNS("AppInit") << "Missing case in login_alert_status switch" << LL_ENDL;
	}

	LLPanelLogin::giveFocus();
	return false;
}

// +-------------------------------------------------------------------------+
// | SIMULATOR CALLBACKS - circuit result and message handlers               |
// +-------------------------------------------------------------------------+

// [LL] Result of UseCircuitCode.
void use_circuit_callback(void**, S32 result)
{
	// bail if we're quitting.
	if (LLApp::isExiting()) return;
	if (!gUseCircuitCallbackCalled)
	{
		gUseCircuitCallbackCalled = true;
		if (result)
		{
			LL_WARNS("AppInit") << "Backing up to login screen!" << LL_ENDL;
			if (gRememberPassword)
			{
				LLNotificationsUtil::add("LoginPacketNeverReceived", LLSD(), LLSD(), login_alert_status);
			}
			else
			{
				LLNotificationsUtil::add("LoginPacketNeverReceivedNoTP", LLSD(), LLSD(), login_alert_status);
			}
			fail_back_to_login();
		}
		else
		{
			gGotUseCircuitCodeAck = true;
		}
	}
}

// [LL] Register the message system handlers.
void register_viewer_callbacks(LLMessageSystem* msg)
{
	msg->setHandlerFuncFast(_PREHASH_LayerData, process_layer_data);
	msg->setHandlerFuncFast(_PREHASH_ObjectUpdate, process_object_update);
	msg->setHandlerFunc("ObjectUpdateCompressed", process_compressed_object_update);
	msg->setHandlerFunc("ObjectUpdateCached", process_cached_object_update);
	msg->setHandlerFuncFast(_PREHASH_ImprovedTerseObjectUpdate, process_terse_object_update_improved);
	msg->setHandlerFunc("SimStats", process_sim_stats);
	msg->setHandlerFuncFast(_PREHASH_HealthMessage, process_health_message);
	msg->setHandlerFuncFast(_PREHASH_EconomyData, process_economy_data);
	msg->setHandlerFunc("RegionInfo", LLViewerRegion::processRegionInfo);

	msg->setHandlerFuncFast(_PREHASH_ChatFromSimulator, process_chat_from_simulator);
	msg->setHandlerFuncFast(_PREHASH_KillObject, process_kill_object, NULL);
	msg->setHandlerFuncFast(_PREHASH_SimulatorViewerTimeMessage, process_time_synch, NULL);
	msg->setHandlerFuncFast(_PREHASH_EnableSimulator, process_enable_simulator);
	msg->setHandlerFuncFast(_PREHASH_DisableSimulator, process_disable_simulator);
	msg->setHandlerFuncFast(_PREHASH_KickUser, process_kick_user, NULL);

	msg->setHandlerFunc("CrossedRegion", process_crossed_region);
	msg->setHandlerFuncFast(_PREHASH_TeleportFinish, process_teleport_finish);

	msg->setHandlerFuncFast(_PREHASH_AlertMessage, process_alert_message);
	msg->setHandlerFunc("AgentAlertMessage", process_agent_alert_message);
	msg->setHandlerFuncFast(_PREHASH_MeanCollisionAlert, process_mean_collision_alert_message, NULL);
	msg->setHandlerFunc("ViewerFrozenMessage", process_frozen_message);

	msg->setHandlerFuncFast(_PREHASH_NameValuePair, process_name_value);
	msg->setHandlerFuncFast(_PREHASH_RemoveNameValuePair, process_remove_name_value);
	msg->setHandlerFuncFast(_PREHASH_AvatarAnimation, process_avatar_animation);
	msg->setHandlerFuncFast(_PREHASH_ObjectAnimation, process_object_animation);
	msg->setHandlerFuncFast(_PREHASH_AvatarAppearance, process_avatar_appearance);
	msg->setHandlerFuncFast(_PREHASH_CameraConstraint, process_camera_constraint);
	msg->setHandlerFuncFast(_PREHASH_AvatarSitResponse, process_avatar_sit_response);
	msg->setHandlerFunc("SetFollowCamProperties", process_set_follow_cam_properties);
	msg->setHandlerFunc("ClearFollowCamProperties", process_clear_follow_cam_properties);

	msg->setHandlerFuncFast(_PREHASH_ImprovedInstantMessage, process_improved_im);
	msg->setHandlerFuncFast(_PREHASH_ScriptQuestion, process_script_question);
	msg->setHandlerFuncFast(_PREHASH_ObjectProperties, LLSelectMgr::processObjectProperties, NULL);
	msg->setHandlerFuncFast(_PREHASH_ObjectPropertiesFamily, LLSelectMgr::processObjectPropertiesFamily, NULL);
	msg->setHandlerFunc("ForceObjectSelect", LLSelectMgr::processForceObjectSelect);

	msg->setHandlerFuncFast(_PREHASH_MoneyBalanceReply, process_money_balance_reply, NULL);
	msg->setHandlerFuncFast(_PREHASH_CoarseLocationUpdate, LLWorld::processCoarseUpdate, NULL);
	msg->setHandlerFuncFast(_PREHASH_ReplyTaskInventory, LLViewerObject::processTaskInv, NULL);
	msg->setHandlerFuncFast(_PREHASH_DerezContainer, process_derez_container, NULL);
	msg->setHandlerFuncFast(_PREHASH_ScriptRunningReply,
		&LLLiveLSLEditor::processScriptRunningReply);

	msg->setHandlerFuncFast(_PREHASH_DeRezAck, process_derez_ack);

	msg->setHandlerFunc("LogoutReply", process_logout_reply);

	msg->setHandlerFuncFast(_PREHASH_AgentDataUpdate,
		&LLAgent::processAgentDataUpdate);
	msg->setHandlerFuncFast(_PREHASH_AgentGroupDataUpdate,
		&LLAgent::processAgentGroupDataUpdate);
	msg->setHandlerFunc("AgentDropGroup",
		&LLAgent::processAgentDropGroup);
	// land ownership messages
	msg->setHandlerFuncFast(_PREHASH_ParcelOverlay,
		LLViewerParcelMgr::processParcelOverlay);
	msg->setHandlerFuncFast(_PREHASH_ParcelProperties,
		LLViewerParcelMgr::processParcelProperties);
	msg->setHandlerFunc("ParcelAccessListReply",
		LLViewerParcelMgr::processParcelAccessListReply);
	msg->setHandlerFunc("ParcelDwellReply",
		LLViewerParcelMgr::processParcelDwellReply);

	msg->setHandlerFunc("AvatarPropertiesReply",
		&LLAvatarPropertiesProcessor::processAvatarLegacyPropertiesReply);
	msg->setHandlerFunc("AvatarInterestsReply",
		&LLAvatarPropertiesProcessor::processAvatarInterestsReply);
	msg->setHandlerFunc("AvatarGroupsReply",
		&LLAvatarPropertiesProcessor::processAvatarGroupsReply);
	msg->setHandlerFunc("AvatarNotesReply",
		&LLAvatarPropertiesProcessor::processAvatarNotesReply);
	msg->setHandlerFunc("AvatarPicksReply",
		&LLAvatarPropertiesProcessor::processAvatarPicksReply);
	msg->setHandlerFunc("AvatarClassifiedReply",
		&LLAvatarPropertiesProcessor::processAvatarClassifiedsReply);

	msg->setHandlerFuncThrdFast(_PREHASH_CreateGroupReply,
		LLGroupMgr::processCreateGroupReply);
	msg->setHandlerFuncThrdFast(_PREHASH_JoinGroupReply,
		LLGroupMgr::processJoinGroupReply);
	msg->setHandlerFuncThrdFast(_PREHASH_EjectGroupMemberReply,
		LLGroupMgr::processEjectGroupMemberReply);
	msg->setHandlerFuncThrdFast(_PREHASH_LeaveGroupReply,
		LLGroupMgr::processLeaveGroupReply);
	msg->setHandlerFuncThrdFast(_PREHASH_GroupProfileReply,
		LLGroupMgr::processGroupPropertiesReply);

	msg->setHandlerFunc("ScriptControlChange",
		LLAgent::processScriptControlChange);

	msg->setHandlerFuncFast(_PREHASH_ViewerEffect, LLHUDManager::processViewerEffect);

	msg->setHandlerFuncFast(_PREHASH_GrantGodlikePowers, process_grant_godlike_powers);

	msg->setHandlerFuncFast(_PREHASH_GroupAccountSummaryReply,
		LLFloaterKVGroup::processAccountSummaryReply);
	msg->setHandlerFuncFast(_PREHASH_GroupAccountDetailsReply,
		LLFloaterKVGroup::processAccountDetailsReply);
	msg->setHandlerFuncFast(_PREHASH_GroupAccountTransactionsReply,
		LLFloaterKVGroup::processAccountTransactionsReply);

	msg->setHandlerFuncFast(_PREHASH_UserInfoReply,
		process_user_info_reply);

	msg->setHandlerFunc("RegionHandshake", process_region_handshake, NULL);

	msg->setHandlerFunc("TeleportStart", process_teleport_start);
	msg->setHandlerFunc("TeleportProgress", process_teleport_progress);
	msg->setHandlerFunc("TeleportFailed", process_teleport_failed, NULL);
	msg->setHandlerFunc("TeleportLocal", process_teleport_local, NULL);

	msg->setHandlerFunc("ImageNotInDatabase", LLViewerTextureList::processImageNotInDatabase, NULL);

	msg->setHandlerFuncFast(_PREHASH_GroupMembersReply,
		LLGroupMgr::processGroupMembersReply);
	msg->setHandlerFunc("GroupRoleDataReply",
		LLGroupMgr::processGroupRoleDataReply);
	msg->setHandlerFunc("GroupRoleMembersReply",
		LLGroupMgr::processGroupRoleMembersReply);
	msg->setHandlerFunc("GroupTitlesReply",
		LLGroupMgr::processGroupTitlesReply);
	// Special handler as this message is sometimes used for group land.
	msg->setHandlerFunc("PlacesReply", process_places_reply);
	msg->setHandlerFunc("GroupNoticesListReply", LLFloaterKVGroup::processNoticesListReply);

	msg->setHandlerFunc("AvatarPickerReply", LLFloaterAvatarPicker::processAvatarPickerReply);

    msg->setHandlerFunc("DirPlacesReply", LLPanelDirBrowser::processDirPlacesReply);
    msg->setHandlerFunc("DirPeopleReply", LLPanelDirBrowser::processDirPeopleReply);
    msg->setHandlerFunc("DirEventsReply", LLPanelDirBrowser::processDirEventsReply);
    msg->setHandlerFunc("DirGroupsReply", LLPanelDirBrowser::processDirGroupsReply);
    msg->setHandlerFunc("DirClassifiedReply", LLPanelDirBrowser::processDirClassifiedReply);
    msg->setHandlerFunc("DirLandReply", LLPanelDirBrowser::processDirLandReply);

	msg->setHandlerFunc("MapBlockReply", LLWorldMapMessage::processMapBlockReply);
	msg->setHandlerFunc("MapItemReply", LLWorldMapMessage::processMapItemReply);
	msg->setHandlerFunc("EventInfoReply", LLEventNotifier::processEventInfoReply);

	msg->setHandlerFunc("PickInfoReply", &LLAvatarPropertiesProcessor::processPickInfoReply);
	msg->setHandlerFunc("ClassifiedInfoReply", LLAvatarPropertiesProcessor::processClassifiedInfoReply);
	msg->setHandlerFunc("ParcelInfoReply", LLRemoteParcelInfoProcessor::processParcelInfoReply);
	msg->setHandlerFunc("ScriptDialog", process_script_dialog);
	msg->setHandlerFunc("LoadURL", process_load_url);
	msg->setHandlerFunc("ScriptTeleportRequest", process_script_teleport_request);
	msg->setHandlerFunc("EstateCovenantReply", process_covenant_reply);

	// calling cards
	msg->setHandlerFunc("OfferCallingCard", process_offer_callingcard);
	msg->setHandlerFunc("AcceptCallingCard", process_accept_callingcard);
	msg->setHandlerFunc("DeclineCallingCard", process_decline_callingcard);

	msg->setHandlerFunc("ParcelObjectOwnersReply", LLPanelLandObjects::processParcelObjectOwnersReply);

	msg->setHandlerFunc("InitiateDownload", process_initiate_download);
	msg->setHandlerFunc("LandStatReply", LLFloaterTopObjects::handle_land_reply);
	msg->setHandlerFunc("GenericMessage", process_generic_message);
	msg->setHandlerFunc("GenericStreamingMessage", process_generic_streaming_message);
	msg->setHandlerFunc("LargeGenericMessage", process_large_generic_message);

	msg->setHandlerFuncFast(_PREHASH_FeatureDisabled, process_feature_disabled_message);
}

const S32 OPT_CLOSED_WINDOW = -1;
const S32 OPT_MALE = 0;
const S32 OPT_FEMALE = 1;
const S32 OPT_TRUST_CERT = 0;
const S32 OPT_CANCEL_TRUST = 1;

// +-------------------------------------------------------------------------+
// | OUTFIT AND SCREENSHOTS - first outfit, screenshot names, user id        |
// +-------------------------------------------------------------------------+

// [LL] Gender chooser answer: wear that starting outfit.
bool callback_choose_gender(const LLSD& notification, const LLSD& response)
{

	S32 option = LLNotification::getSelectedOption(notification, response);
	switch (option)
	{
	case OPT_MALE:
		LLStartUp::loadInitialOutfit(gSavedSettings.getString("DefaultMaleAvatar"), "male");
		break;

	case OPT_FEMALE:
	case OPT_CLOSED_WINDOW:
	default:
		LLStartUp::loadInitialOutfit(gSavedSettings.getString("DefaultFemaleAvatar"), "female");
		break;
	}
	return false;
}

// [LL] Screenshot path for the logged in user.
std::string get_screen_filename(const std::string& pattern)
{
	if (LLGridManager::getInstance()->isInProductionGrid())
	{
		return llformat(pattern.c_str(), "");
	}
	else
	{
		const std::string& grid_id_str = LLGridManager::getInstance()->getGridId();
		const std::string& grid_id_lower = utf8str_tolower(grid_id_str);
		std::string grid = "." + grid_id_lower;
		return llformat(pattern.c_str(), grid.c_str());
	}
}

// [LL] Screenshot shown on the next start when going to the last location.
std::string LLStartUp::getScreenLastFilename()
{
	return get_screen_filename(SCREEN_LAST_FILENAME);
}

// [LL] Screenshot shown on the next start when going home.
std::string LLStartUp::getScreenHomeFilename()
{
	return get_screen_filename(SCREEN_HOME_FILENAME);
}

// [LL] Wear the named outfit from My Outfits or the Library, else standard wearables.
void LLStartUp::loadInitialOutfit(const std::string& outfit_folder_name,
	const std::string& gender_name)
{

	// Not going through the processAgentInitialWearables path, so need to set this here.
	LLAppearanceMgr::instance().setAttachmentInvLinkEnable(true);
	// Initiate creation of COF, since we're also bypassing that.
	gInventory.ensureCategoryForTypeExists(LLFolderType::FT_CURRENT_OUTFIT);
	LLAppearanceMgr::getInstance()->initCOFID();

	ESex gender;
	if (gender_name == "male")
	{
		gender = SEX_MALE;
	}
	else
	{
		gender = SEX_FEMALE;
	}

	if (!isAgentAvatarValid())
	{
		LL_WARNS() << "Trying to load an initial outfit for an invalid agent avatar" << LL_ENDL;
		return;
	}

	gAgentAvatarp->setSex(gender);

	// try to find the requested outfit or folder

	// -- check for existing outfit in My Outfits
	bool do_copy = false;
	LLUUID cat_id = findDescendentCategoryIDByName(
		gInventory.findCategoryUUIDForType(LLFolderType::FT_MY_OUTFITS),
		outfit_folder_name);

	// -- check for existing folder in Library
	if (cat_id.isNull())
	{
		cat_id = findDescendentCategoryIDByName(
			gInventory.getLibraryRootFolderID(),
			outfit_folder_name);
		if (!cat_id.isNull())
		{
			do_copy = true;
		}
	}

	if (cat_id.isNull())
	{
		// -- final fallback: create standard wearables
		gAgentWearables.createStandardWearables();
	}
	else
	{
		bool do_append = false;
		// [S24] the folder is looked up when the task runs: a stored pointer could be freed by then
		auto wear = [cat_id, do_copy, do_append]()
		{
			LLAppearanceMgr::getInstance()->wearInventoryCategory(gInventory.getCategory(cat_id), do_copy, do_append);
		};
		// Need to fetch cof contents before we can wear.
		if (do_copy)
		{
			callAfterCOFFetch(wear);
		}
		else
		{
			callAfterCategoryLinksFetch(cat_id, wear);
		}
	}

	gAgent.setOutfitChosen(true);
	gAgentWearables.sendDummyAgentWearablesUpdate();
}

// [LL] The credential user id, empty before login.
std::string LLStartUp::getUserId()
{
	if (gUserCredential.isNull())
	{
		return "";
	}
	return gUserCredential->userID();
}

// [LL] Free the start screen bitmap.
void release_start_screen()
{
	LL_DEBUGS("AppInit") << "Releasing bitmap..." << LL_ENDL;
	gStartTexture = NULL;
}

// +-------------------------------------------------------------------------+
// | STARTUP STATE - names, changes, notifications                           |
// +-------------------------------------------------------------------------+

// [LL] Name of a startup state.
std::string LLStartUp::startupStateToString(EStartupState state)
{
#define RTNENUM(E) case E: return #E
	switch (state) {
		RTNENUM(STATE_FIRST);
		RTNENUM(STATE_BROWSER_INIT);
		RTNENUM(STATE_LOGIN_SHOW);
		RTNENUM(STATE_LOGIN_WAIT);
		RTNENUM(STATE_LOGIN_CLEANUP);
		RTNENUM(STATE_LOGIN_AUTH_INIT);
		RTNENUM(STATE_LOGIN_CURL_UNSTUCK);
		RTNENUM(STATE_LOGIN_PROCESS_RESPONSE);
		RTNENUM(STATE_WORLD_INIT);
		RTNENUM(STATE_MULTIMEDIA_INIT);
		RTNENUM(STATE_FONT_INIT);
		RTNENUM(STATE_SEED_GRANTED_WAIT);
		RTNENUM(STATE_SEED_CAP_GRANTED);
		RTNENUM(STATE_WORLD_WAIT);
		RTNENUM(STATE_AGENT_SEND);
		RTNENUM(STATE_AGENT_WAIT);
		RTNENUM(STATE_INVENTORY_SEND);
		RTNENUM(STATE_INVENTORY_CALLBACKS);
		RTNENUM(STATE_INVENTORY_SKEL);
		RTNENUM(STATE_INVENTORY_SEND2);
		RTNENUM(STATE_MISC);
		RTNENUM(STATE_PRECACHE);
		RTNENUM(STATE_WEARABLES_WAIT);
		RTNENUM(STATE_CLEANUP);
		RTNENUM(STATE_STARTED);
	default:
		return llformat("(state #%d)", state);
	}
#undef RTNENUM
}

// [LL] Enter a state, record its phase and tell the listeners.
void LLStartUp::setStartupState(EStartupState state)
{
	LL_INFOS("AppInit") << getStartupStateString() << " --> " << startupStateToString(state) << LL_ENDL;

	getPhases().stopPhase(getStartupStateString());
	gStartupState = state;
	getPhases().startPhase(getStartupStateString());

	postStartupState();
}

// [LL] Post the current state to the watchers.
void LLStartUp::postStartupState()
{
	LLSD stateInfo;
	stateInfo["str"] = getStartupStateString();
	stateInfo["enum"] = gStartupState;
	sStateWatcher->post(stateInfo);
	gDebugInfo["StartupState"] = getStartupStateString();
}

// +-------------------------------------------------------------------------+
// | RESET AND SUBSYSTEM INIT - back to login, media, fonts, caches          |
// +-------------------------------------------------------------------------+

// [LL] Undo a login attempt and return to BROWSER_INIT.
void reset_login()
{
	gAgentWearables.cleanup();
	gAgentCamera.cleanup();
	gAgent.cleanup();
	gSky.cleanup(); // mVOSkyp is an inworld object.
	LLWorld::getInstance()->resetClass();
	LLAppearanceMgr::getInstance()->cleanup();
	gInventory.cancelCacheLoad();
	KRlvHandler::instance().endSession(); // KRLV: the account state goes with the session

	if (gViewerWindow)
	{	// Hide menus and normal buttons
		gViewerWindow->setNormalControlsVisible(false);

        if (gLoginMenuBarView)
        {
		gLoginMenuBarView->setVisible(true);
		gLoginMenuBarView->setEnabled(true);
	}
        else
        {
            LL_WARNS("AppInit") << "gLoginMenuBarView not initialized" << LL_ENDL;
        }
    }

	// Hide any other stuff
	LLFloaterReg::hideVisibleInstances();

    if (LLStartUp::getStartupState() > STATE_WORLD_INIT && gViewerWindow)
	{
		gViewerWindow->resetStatusBarContainer();
	}
	LLStartUp::setStartupState(STATE_BROWSER_INIT);

	if (LLVoiceClient::instanceExists())
	{
		LLVoiceClient::getInstance()->terminate();
	}

	// Clear any verified certs and verify them again on next login
	// to ensure cert matches server instead of just getting reused
	LLPointer<LLCertificateStore> store = gSecAPIHandler->getCertificateStore("");
	store->clearSertCache();
}

// [LL] Media plugins, except the web browser started before the login screen.
void LLStartUp::multimediaInit()
{
	LL_DEBUGS("AppInit") << "Initializing Multimedia...." << LL_ENDL;
	std::string msg = LLTrans::getString("LoginInitializingMultimedia");
	set_startup_status(0.42f, msg.c_str(), gAgent.mMOTD.c_str());
	do_startup_frame();
}

// [LL] Progress step for fonts.
void LLStartUp::fontInit()
{
	LL_DEBUGS("AppInit") << "Initializing fonts...." << LL_ENDL;
	std::string msg = LLTrans::getString("LoginInitializingFonts");
	set_startup_status(0.45f, msg.c_str(), gAgent.mMOTD.c_str());
	do_startup_frame();
	// [S24] the default fonts are already loaded by DXFont::initClass()
}

// [LL] Name cache: load it once and start it.
void LLStartUp::initNameCache()
{
	// Can be called multiple times
	if (gCacheName) return;

	gCacheName = new LLCacheName(gMessageSystem);
	gCacheName->addObserver(&callback_cache_name);
	gCacheName->localizeCacheName("waiting", LLTrans::getString("AvatarNameWaiting"));
	gCacheName->localizeCacheName("nobody", LLTrans::getString("AvatarNameNobody"));
	gCacheName->localizeCacheName("none", LLTrans::getString("GroupNameNone"));
	// Load stored cache if possible
	LLAppViewer::instance()->loadNameCache();

	// not running until display name capability is known
	LLAvatarNameCache* cache_inst = LLAvatarNameCache::getInstance();
	cache_inst->setUsePeopleAPI(gSavedSettings.getBOOL("UsePeopleAPI"));
	cache_inst->setUseDisplayNames(gSavedSettings.getBOOL("UseDisplayNames"));
	cache_inst->setUseUsernames(gSavedSettings.getBOOL("NameTagShowUsernames"));
}

// [LL] Start the experience cache.
void LLStartUp::initExperiences()
{
	// Should trigger loading the cache.
	LLExperienceCache::instance().setCapabilityQuery(
		boost::bind(&LLAgent::getRegionCapability, &gAgent, _1));

	LLExperienceLog::instance().initialize();
}

// [LL] Shut the name cache down.
void LLStartUp::cleanupNameCache()
{
	delete gCacheName;
	gCacheName = NULL;
}

// +-------------------------------------------------------------------------+
// | START LOCATION AND PROXY                                                |
// +-------------------------------------------------------------------------+

// [LL] Set where to log in; kept so that a failed login retries the same place.
void LLStartUp::setStartSLURL(const LLSLURL& slurl)
{
	LL_DEBUGS("AppInit") << slurl.asString() << LL_ENDL;

	if (slurl.isSpatial())
	{
		std::string new_start = slurl.getSLURLString();
		LL_DEBUGS("AppInit") << new_start << LL_ENDL;
		sStartSLURL = slurl;
		LLPanelLogin::onUpdateStartSLURL(slurl); // updates grid if needed

		gSavedSettings.setString("NextLoginLocation", new_start);
	}
	else
	{
		LL_WARNS("AppInit") << "Invalid start SLURL (ignored): " << slurl.asString() << LL_ENDL;
	}
}

// [LL] The requested start location.
LLSLURL& LLStartUp::getStartSLURL()
{
	return sStartSLURL;
}

// [LL] Set up the SOCKS and HTTP proxies. False if SOCKS failed (already reported).
bool LLStartUp::startLLProxy()
{
	bool proxy_ok = true;
	std::string httpProxyType = gSavedSettings.getString("HttpProxyType");

	// Set up SOCKS proxy (if needed)
	if (gSavedSettings.getBOOL("Socks5ProxyEnabled"))
	{
		// Determine and update LLProxy with the saved authentication system
		std::string auth_type = gSavedSettings.getString("Socks5AuthType");

		if (auth_type.compare("UserPass") == 0)
		{
			LLPointer<LLCredential> socks_cred = gSecAPIHandler->loadCredential("SOCKS5");
			std::string socks_user = socks_cred->getIdentifier()["username"].asString();
			std::string socks_password = socks_cred->getAuthenticator()["creds"].asString();

			bool ok = LLProxy::getInstance()->setAuthPassword(socks_user, socks_password);

			if (!ok)
			{
				LLNotificationsUtil::add("SOCKS_BAD_CREDS");
				proxy_ok = false;
			}
		}
		else if (auth_type.compare("None") == 0)
		{
			LLProxy::getInstance()->setAuthNone();
		}
		else
		{
			LL_WARNS("Proxy") << "Invalid SOCKS 5 authentication type." << LL_ENDL;

			// Unknown or missing setting.
			gSavedSettings.setString("Socks5AuthType", "None");

			// Clear the SOCKS credentials.
			LLPointer<LLCredential> socks_cred = new LLCredential("SOCKS5");
			gSecAPIHandler->deleteCredential(socks_cred);

			LLProxy::getInstance()->setAuthNone();
		}

		if (proxy_ok)
		{
			// Start the proxy and check for errors
			// If status != SOCKS_OK, stopSOCKSProxy() will already have been called when startSOCKSProxy() returns.
			LLHost socks_host;
			socks_host.setHostByName(gSavedSettings.getString("Socks5ProxyHost"));
			socks_host.setPort(gSavedSettings.getU32("Socks5ProxyPort"));
			int status = LLProxy::getInstance()->startSOCKSProxy(socks_host);

			if (status != SOCKS_OK)
			{
				LLSD subs;
				subs["HOST"] = gSavedSettings.getString("Socks5ProxyHost");
				subs["PORT"] = (S32)gSavedSettings.getU32("Socks5ProxyPort");

				std::string error_string;

				switch (status)
				{
				case SOCKS_CONNECT_ERROR: // TCP Fail
					error_string = "SOCKS_CONNECT_ERROR";
					break;

				case SOCKS_NOT_PERMITTED: // SOCKS 5 server rule set refused connection
					error_string = "SOCKS_NOT_PERMITTED";
					break;

				case SOCKS_NOT_ACCEPTABLE: // Selected authentication is not acceptable to server
					error_string = "SOCKS_NOT_ACCEPTABLE";
					break;

				case SOCKS_AUTH_FAIL: // Authentication failed
					error_string = "SOCKS_AUTH_FAIL";
					break;

				case SOCKS_UDP_FWD_NOT_GRANTED: // UDP forward request failed
					error_string = "SOCKS_UDP_FWD_NOT_GRANTED";
					break;

				case SOCKS_HOST_CONNECT_FAILED: // Failed to open a TCP channel to the socks server
					error_string = "SOCKS_HOST_CONNECT_FAILED";
					break;

				case SOCKS_INVALID_HOST: // Improperly formatted host address or port.
					error_string = "SOCKS_INVALID_HOST";
					break;

				default:
					error_string = "SOCKS_UNKNOWN_STATUS"; // Something strange happened,
					LL_WARNS("Proxy") << "Unknown return from LLProxy::startProxy(): " << status << LL_ENDL;
					break;
				}

				LLNotificationsUtil::add(error_string, subs);
				proxy_ok = false;
			}
		}
	}
	else
	{
		LLProxy::getInstance()->stopSOCKSProxy(); // ensure no UDP proxy is running and it's all cleaned up
	}

	if (proxy_ok)
	{
		// Determine the HTTP proxy type (if any)
		if ((httpProxyType.compare("Web") == 0) && gSavedSettings.getBOOL("BrowserProxyEnabled"))
		{
			LLHost http_host;
			http_host.setHostByName(gSavedSettings.getString("BrowserProxyAddress"));
			http_host.setPort(gSavedSettings.getS32("BrowserProxyPort"));
			if (!LLProxy::getInstance()->enableHTTPProxy(http_host, LLPROXY_HTTP))
			{
				LLSD subs;
				subs["HOST"] = http_host.getIPString();
				subs["PORT"] = (S32)http_host.getPort();
				LLNotificationsUtil::add("PROXY_INVALID_HTTP_HOST", subs);
				proxy_ok = false;
			}
		}
		else if ((httpProxyType.compare("Socks") == 0) && gSavedSettings.getBOOL("Socks5ProxyEnabled"))
		{
			LLHost socks_host;
			socks_host.setHostByName(gSavedSettings.getString("Socks5ProxyHost"));
			socks_host.setPort(gSavedSettings.getU32("Socks5ProxyPort"));
			if (!LLProxy::getInstance()->enableHTTPProxy(socks_host, LLPROXY_SOCKS))
			{
				LLSD subs;
				subs["HOST"] = socks_host.getIPString();
				subs["PORT"] = (S32)socks_host.getPort();
				LLNotificationsUtil::add("PROXY_INVALID_SOCKS_HOST", subs);
				proxy_ok = false;
			}
		}
		else if (httpProxyType.compare("None") == 0)
		{
			LLProxy::getInstance()->disableHTTPProxy();
		}
		else
		{
			LL_WARNS("Proxy") << "Invalid other HTTP proxy configuration: " << httpProxyType << LL_ENDL;

			// Set the missing or wrong configuration back to something valid.
			gSavedSettings.setString("HttpProxyType", "None");
			LLProxy::getInstance()->disableHTTPProxy();

			// Leave proxy_ok alone, since this isn't necessarily fatal.
		}
	}

	return proxy_ok;
}

// [LL] Shared alert close handler for login failures.
bool login_alert_done(const LLSD& notification, const LLSD& response)
{
	LLPanelLogin::giveFocus();
	return false;
}

// +-------------------------------------------------------------------------+
// | CERTIFICATES - dialog arguments and answers                             |
// +-------------------------------------------------------------------------+

// [LL] Certificate fields as notification arguments.
LLSD transform_cert_args(LLPointer<LLCertificate> cert)
{
	LLSD args = LLSD::emptyMap();
	std::string value;
	LLSD cert_info;
	cert->getLLSD(cert_info);
	// convert all of the elements in the cert into
	// args for the xml dialog, so we have flexability to
	// display various parts of the cert by only modifying
	// the cert alert dialog xml.
	for (LLSD::map_iterator iter = cert_info.beginMap();
		iter != cert_info.endMap();
		iter++)
	{
		// key usage fields are arrays: join them with commas
		if ((iter->first == std::string(CERT_KEY_USAGE)) ||
			(iter->first == std::string(CERT_EXTENDED_KEY_USAGE)))
		{
			value = "";
			LLSD usage = cert_info[iter->first];
			for (LLSD::array_iterator usage_iter = usage.beginArray();
				usage_iter != usage.endArray();
				usage_iter++)
			{
				if (usage_iter != usage.beginArray())
				{
					value += ", ";
				}

				value += (*usage_iter).asString();
			}
		}
		else
		{
			value = iter->second.asString();
		}

		std::string name = iter->first;
		std::transform(name.begin(), name.end(), name.begin(),
			(int(*)(int))toupper);
		args[name.c_str()] = value;
	}
	return args;
}

// [LL] Certificate error dismissed: focus the login panel.
void general_cert_done(const LLSD& notification, const LLSD& response)
{
	LLPanelLogin::giveFocus(); // [S24] the failed login has already reset the state
}

// [LL] Trust dialog: on yes, store the certificate and retry.
void trust_cert_done(const LLSD& notification, const LLSD& response)
{
	S32 option = LLNotification::getSelectedOption(notification, response);
	switch (option)
	{
	case OPT_TRUST_CERT:
	{
		LLPointer<LLCertificate> cert = gSecAPIHandler->getCertificate(notification["payload"]["certificate"]);
		LLPointer<LLCertificateStore> store = gSecAPIHandler->getCertificateStore(gSavedSettings.getString("CertStore"));
		store->add(cert);
		store->save();
		LLStartUp::setStartupState(STATE_LOGIN_CLEANUP);
		break;
	}
	case OPT_CANCEL_TRUST:
		reset_login();
		gSavedSettings.setBOOL("AutoLogin", false);
		LLStartUp::setStartupState(STATE_LOGIN_SHOW);
	default:
		LLPanelLogin::giveFocus();
		break;
	}
}

// +-------------------------------------------------------------------------+
// | LOGIN RESPONSE - read the reply to a successful login                   |
// +-------------------------------------------------------------------------+

// [LL] Blacklist the UDP messages the grid names.
void apply_udp_blacklist(const std::string& csv)
{

	std::string::size_type start = 0;
	std::string::size_type comma = 0;
	do
	{
		comma = csv.find(",", start);
		if (comma == std::string::npos)
		{
			comma = csv.length();
		}
		std::string item(csv, start, comma - start);

		LL_DEBUGS() << "udp_blacklist " << item << LL_ENDL;
		gMessageSystem->banUdpMessage(item);

		start = comma + 1;

    }
    while(comma < csv.length());

}

// [LL] Benefits failed: quit.
void on_benefits_failed_callback(const LLSD& notification, const LLSD& response)
{
	LL_WARNS("Benefits") << "Failed to load benefits information" << LL_ENDL;
}

// [LL] Read account and premium package benefits.
bool init_benefits(LLSD& response)
{
	bool succ = true;

	std::string package_name = response["account_type"].asString();
	const LLSD& benefits_sd = response["account_level_benefits"];
	if (!LLAgentBenefitsMgr::init(package_name, benefits_sd) ||
		!LLAgentBenefitsMgr::initCurrent(package_name, benefits_sd))
	{
		succ = false;
	}
	else
	{
		LL_DEBUGS("Benefits") << "Initialized current benefits, level " << package_name << " from " << benefits_sd << LL_ENDL;
	}
	const LLSD& packages_sd = response["premium_packages"];
	for (LLSD::map_const_iterator package_iter = packages_sd.beginMap();
		package_iter != packages_sd.endMap();
		++package_iter)
	{
		std::string package_name = package_iter->first;
		const LLSD& benefits_sd = package_iter->second["benefits"];
		if (LLAgentBenefitsMgr::init(package_name, benefits_sd))
		{
			LL_DEBUGS("Benefits") << "Initialized benefits for package " << package_name << " from " << benefits_sd << LL_ENDL;
		}
		else
		{
			LL_WARNS("Benefits") << "Failed init for package " << package_name << " from " << benefits_sd << LL_ENDL;
			succ = false;
		}
	}

	if (!LLAgentBenefitsMgr::has("Base"))
	{
		LL_WARNS("Benefits") << "Benefits info did not include required package Base" << LL_ENDL;
		succ = false;
	}
	if (!LLAgentBenefitsMgr::has("Premium"))
	{
		LL_WARNS("Benefits") << "Benefits info did not include required package Premium" << LL_ENDL;
		succ = false;
	}

	return succ;
}

// [LL] Apply the response. False if a required value is missing.
bool process_login_success_response()
{
	LLSD response = LLLoginInstance::getInstance()->getResponse();

	mBenefitsSuccessfullyInit = init_benefits(response);

	std::string text(response["udp_blacklist"]);
	if (!text.empty())
	{
		apply_udp_blacklist(text);
	}

	// unpack login data needed by the application
	text = response["agent_id"].asString();
	if (!text.empty()) gAgentID.set(text);
	gDebugInfo["AgentID"] = text;

	// agent and session ids are needed for parcel name lookups
    LLUrlEntryBase::setAgentID(gAgentID);

	text = response["session_id"].asString();
	if (!text.empty()) gAgentSessionID.set(text);
	gDebugInfo["SessionID"] = text;
	LLAppViewer::instance()->recordSessionToMarker(); // S24 testing

	LLUrlEntryParcel::setSessionID(gAgentSessionID);

	text = response["secure_session_id"].asString();
	if (!text.empty()) gAgent.mSecureSessionID.set(text);

	std::string first_name;
	if (response.has("first_name"))
	{
		first_name = response["first_name"].asString();
		LLStringUtil::replaceChar(first_name, '"', ' ');
		LLStringUtil::trim(first_name);
		gAgentUsername = first_name;
	}

	if (response.has("last_name") && !gAgentUsername.empty())
	{
		std::string last_name = response["last_name"].asString();
		if (last_name != "Resident")
		{
			LLStringUtil::replaceChar(last_name, '"', ' ');
			LLStringUtil::trim(last_name);
			gAgentUsername = gAgentUsername + " " + last_name;
		}
	}

	// this is their actual ability to access content
	text = response["agent_access_max"].asString();
	if (!text.empty())
	{
		// agent_access can be 'A', 'M', and 'PG'.
		gAgent.setMaturity(text[0]);
	}

	// this is the value of their preference setting for that content
	// which will always be <= agent_access_max
	text = response["agent_region_access"].asString();
	if (!text.empty())
	{
		U32 preferredMaturity = (U32)LLAgent::convertTextToMaturity(text[0]);

		gSavedSettings.setU32("PreferredMaturity", preferredMaturity);
	}

	text = response["start_location"].asString();
	if (!text.empty())
	{
		gAgentStartLocation.assign(text);
	}

	text = response["circuit_code"].asString();
	if (!text.empty())
	{
		gMessageSystem->mOurCircuitCode = strtoul(text.c_str(), NULL, 10);
	}
	std::string sim_ip_str = response["sim_ip"];
	std::string sim_port_str = response["sim_port"];
	if (!sim_ip_str.empty() && !sim_port_str.empty())
	{
		U32 sim_port = strtoul(sim_port_str.c_str(), NULL, 10);
		gFirstSim.set(sim_ip_str, sim_port);
		if (gFirstSim.isOk())
		{
			gMessageSystem->enableCircuit(gFirstSim, true);
		}
	}
	std::string region_x_str = response["region_x"];
	std::string region_y_str = response["region_y"];
	if (!region_x_str.empty() && !region_y_str.empty())
	{
		U32 region_x = strtoul(region_x_str.c_str(), NULL, 10);
		U32 region_y = strtoul(region_y_str.c_str(), NULL, 10);
		gFirstSimHandle = to_region_handle(region_x, region_y);
	}

	const std::string look_at_str = response["look_at"];
	if (!look_at_str.empty())
	{
		size_t len = look_at_str.size();
		LLMemoryStream mstr((U8*)look_at_str.c_str(), static_cast<S32>(len));
		LLSD sd = LLSDSerialize::fromNotation(mstr, len);
		if (sd.isDefined()) // [S24] an unparsable value would give a zero vector
		{
			gAgentStartLookAt = ll_vector3_from_sd(sd);
		}
	}

	text = response["seed_capability"].asString();
	if (!text.empty()) gFirstSimSeedCap = text;

	text = response["seconds_since_epoch"].asString();
	if (!text.empty())
	{
		U32 server_utc_time = strtoul(text.c_str(), NULL, 10);
		if (server_utc_time)
		{
			time_t now = time(NULL);
			gUTCOffset = (S32)(server_utc_time - now);

		}
	}

	// this is the base used to construct help URLs
	text = response["help_url_format"].asString();
	if (!text.empty())
	{
		// replace the default help URL format
		gSavedSettings.setString("HelpURLFormat", text);
	}

	std::string home_location = response["home"];
	if (!home_location.empty())
	{
		size_t len = home_location.size();
		LLMemoryStream mstr((U8*)home_location.c_str(), static_cast<S32>(len));
		LLSD sd = LLSDSerialize::fromNotation(mstr, len);
		if (sd.has("region_handle") && sd.has("position")) // [S24] or home becomes region 0
		{
			S32 region_x = sd["region_handle"][0].asInteger();
			S32 region_y = sd["region_handle"][1].asInteger();
			U64 region_handle = to_region_handle(region_x, region_y);
			LLVector3 position = ll_vector3_from_sd(sd["position"]);
			gAgent.setHomePosRegion(region_handle, position);
		}
	}

	gAgent.mMOTD.assign(response["message"]);

	// Options...
	// Each 'option' is an array of submaps.
	// It appears that we only ever use the first element of the array.
	LLUUID inv_root_folder_id = response["inventory-root"][0]["folder_id"];
	if (inv_root_folder_id.notNull())
	{
		gInventory.setRootFolderID(inv_root_folder_id);
	}

	LLSD login_flags = response["login-flags"][0];
	if (login_flags.size())
	{
		std::string flag = login_flags["ever_logged_in"];
		if (!flag.empty())
		{
			gAgent.setFirstLogin(flag == "N");
		}

		const bool pacific_daylight_time = login_flags["daylight_savings"].asString() == "Y";

		//setup map of datetime strings to codes and slt & local time offset from utc
		LLStringOps::setupDatetimeInfo(pacific_daylight_time);
	}

	// set up the voice configuration.  Ultimately, we should pass this up as part of each voice
	// channel if we need to move to multiple voice servers per grid.
	LLSD voice_config_info = response["voice-config"];
	if (voice_config_info.has("VoiceServerType"))
	{
		gSavedSettings.setString("VoiceServerType", voice_config_info["VoiceServerType"].asString());
	}

	// Request the map server url
	std::string map_server_url = response["map-server-url"];
	if (!map_server_url.empty())
	{
		// We got an answer from the grid -> use that for map for the current session
		gSavedSettings.setString("CurrentMapServerURL", map_server_url);
	}
	else
	{
		// No answer from the grid -> use the default setting for current session
		map_server_url = gSavedSettings.getString("MapServerURL");
		gSavedSettings.setString("CurrentMapServerURL", map_server_url);
	}

	// Default avatars offered at first login, not the initial outfit below.
	LLSD newuser_config = response["newuser-config"][0];
	if (newuser_config.has("DefaultFemaleAvatar"))
	{
		gSavedSettings.setString("DefaultFemaleAvatar", newuser_config["DefaultFemaleAvatar"].asString());
	}
	if (newuser_config.has("DefaultMaleAvatar"))
	{
		gSavedSettings.setString("DefaultMaleAvatar", newuser_config["DefaultMaleAvatar"].asString());
	}

	// Initial outfit for the user.
	LLSD initial_outfit = response["initial-outfit"][0];
	if (initial_outfit.size())
	{
		std::string flag = initial_outfit["folder_name"];
		if (!flag.empty())
		{
			// an inventory folder name, matched exactly
			sInitialOutfit = flag;
		}

		flag = initial_outfit["gender"].asString();
		if (!flag.empty())
		{
			sInitialOutfitGender = flag;
		}
	}

	std::string fake_initial_outfit_name = gSavedSettings.getString("FakeInitialOutfitName");
	if (!fake_initial_outfit_name.empty())
	{
		gAgent.setFirstLogin(true);
		sInitialOutfit = fake_initial_outfit_name;
		if (sInitialOutfitGender.empty())
		{
			sInitialOutfitGender = "female"; // just guess, will get overridden when outfit is worn anyway.
		}

		LL_WARNS() << "Faking first-time login with initial outfit " << sInitialOutfit << LL_ENDL;
	}

	// appearance service for baked textures
	std::string agent_appearance_url = response["agent_appearance_service"];
	if (!agent_appearance_url.empty())
	{
		LLAppearanceMgr::instance().setAppearanceServiceURL(agent_appearance_url);
	}

	// Set the location of the snapshot sharing config endpoint
	std::string snapshot_config_url = response["snapshot_config_url"];
	if (!snapshot_config_url.empty())
	{
		gSavedSettings.setString("SnapshotConfigURL", snapshot_config_url);
	}

	// Start the process of fetching the OpenID session cookie for this user login
	std::string openid_url = response["openid_url"];
	if (!openid_url.empty())
	{
		std::string openid_token = response["openid_token"];
		LLViewerMedia::getInstance()->openIDSetup(openid_url, openid_token);
	}

    LLLoginInstance::getInstance()->saveMFAHash(response);

	bool success = false;
	// gestures load later; keep gUserCredential until then
	if (gAgentID.notNull()
		&& gAgentSessionID.notNull()
		&& gMessageSystem->mOurCircuitCode
		&& gFirstSim.isOk()
		&& gInventory.getRootFolderID().notNull())
	{
		success = true;
	}
	else
	{
		// [S24] which value is missing; the values themselves are not logged
		LL_WARNS("LLStartUp") << "Login response incomplete. agent " << gAgentID.notNull()
			<< " session " << gAgentSessionID.notNull()
			<< " circuit " << (gMessageSystem->mOurCircuitCode != 0)
			<< " first sim " << gFirstSim.isOk()
			<< " inventory root " << gInventory.getRootFolderID().notNull() << LL_ENDL;
	}
	LLAppViewer* pApp = LLAppViewer::instance();
	pApp->writeDebugInfo();     //Write our static data now that we have username, session_id, etc.
	return success;
}

// [LL] Leave a failed login for the login screen.
void transition_back_to_login_panel()
{
	// Bounce back to the login screen.
	reset_login(); // calls LLStartUp::setStartupState( STATE_BROWSER_INIT ); [S24]
	gSavedSettings.setBOOL("AutoLogin", false);
}

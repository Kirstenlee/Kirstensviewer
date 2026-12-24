/**
 * @file llappviewer.cpp
 * @brief The LLAppViewer class definitions
 *
 * $LicenseInfo:firstyear=2007&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2012, Linden Research, Inc.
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

 // Viewer includes
#include "DXCubeMap.h"
#include "DXSampler.h"
#include "llversioninfo.h"
#include "llfeaturemanager.h"
#include "lluictrlfactory.h"
#include "lltexteditor.h"
#include "llenvironment.h"
#include "llerrorcontrol.h"
#include "lleventtimer.h"
#include "llfile.h"
#include "llviewertexturelist.h"
#include "llgroupmgr.h"
#include "llagent.h"
#include "llgroupactions.h" // KRLV_TOUCHPOINT: @setgroup=force hook below
#include "llagentcamera.h"
#include "llagentlanguage.h"
#include "llagentui.h"
#include "llagentwearables.h"
#include "lldirpicker.h"
#include "llinstantmessage.h"
#include "krlvhandler.h" // KRLV: startup/shutdown hook, see krlv/README.md
#include "krlvintegrity.h" // KRLV: HMAC hook for state-file signatures
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <cstdio>
#include <future>
#include "llfloater.h"   // KRLV: LLFloater::closeFloater() for the floater-close hook below
#include "llfloaterimcontainer.h"
#include "llimprocessing.h"
#include "llwindow.h"
#include "llviewerstats.h"
#include "llviewerstatsrecorder.h"
#include "llkeyconflict.h" // for legacy keybinding support, remove later
#include "llmarketplacefunctions.h"
#include "llmarketplacenotifications.h"
#include "llmd5.h"
#include "llmeshrepository.h"
#include "llpumpio.h"
#include "llmimetypes.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llfocusmgr.h"
#include "llurlfloaterdispatchhandler.h"
#include "llviewerjoystick.h"
#include "llgamecontrol.h"
#include "llcalc.h"
#include "llchatservicehistory.h"
#include "llconversationlog.h"
#include "lldxhardware.h"
#include "lltexturestats.h"
#include "lltrace.h"
#include "lltracethreadrecorder.h"
#include "llviewerwindow.h"
#include "kvj2kgpu.h"
#include "DXSwapChain.h"
#include "llviewerdisplay.h"
#include "llviewermedia.h"
#include "llviewerparcelaskplay.h"
#include "llviewerparcelmedia.h"
#include "llviewershadermgr.h"
#include "llviewermediafocus.h"
#include "llviewermessage.h"
#include "llviewerobjectlist.h"
#include "llworldmap.h"
#include "llmutelist.h"
#include "llviewerhelp.h"
#include "lluicolortable.h"
#include "lluihueshift.h"
#include "kvframemenu.h"
#include "kvtheme.h"
#include "kvthemefile.h"
#include "kvbuttonpaint.h"
#include "llurldispatcher.h"
#include "llurlhistory.h"
#include "DXRender.h"
#include "DXVertexBuffer.h"
#include "llteleporthistory.h"
#include "lltoast.h"
#include "llsdutil_math.h"
#include "lllocationhistory.h"
#include "llfasttimerview.h"
#include "llvector4a.h"
#include "llviewermenufile.h"
#include "llwebsocketmgr.h"
#include "llvoicechannel.h"
#include "llvoavatarself.h"
#include "llviewerjointattachment.h"
#include "llappearancemgr.h"
#include "llwearabletype.h"
#include "krlvattachment.h" // KRLV_TOUCHPOINT: force-detach / getoutfit / getattach hooks below
#include "krlvsharedfolders.h" // KRLV_TOUCHPOINT: shared-folder data hooks below
#include "llurlmatch.h"
#include "lltextutil.h"
#include "lllogininstance.h"
#include "llprogressview.h"
#include "llvocache.h"
#include "lldiskcache.h"
#include "kvblackbox.h"
#include "kvramcache.h"
#include "llvopartgroup.h"
#include "llweb.h"
#include "llvoicewebrtc.h"
#include "llspellcheck.h"
#include "llavatarrenderinfoaccountant.h"
#include "lllocalbitmaps.h"
#include "llgltfmateriallist.h"

// Linden library includes
#include "llavatarnamecache.h"
#include "lldecodedmessage.h"
#include "lldiriterator.h"
#include "llexperiencecache.h"
#include "llimagej2c.h"
#include "llmemory.h"
#include "llprimitive.h"
#include "llurlaction.h"
#include "llurlentry.h"
#include "llvolumemgr.h"
#include "llxfermanager.h"
#include "llphysicsextensions.h"

#include "llnotificationmanager.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"

#include "llleap.h"
#include "stringize.h"
#include "llcoros.h"
#include "llexception.h"

#include "cef/dullahan_version.h"
#include "vlc/libvlc_version.h"

// Third party library includes
#include <boost/bind/bind.hpp>

// Boost.Bind placeholders for C++20 compatibility
using namespace boost::placeholders;
#include <boost/algorithm/string.hpp>
#include <boost/regex.hpp>
#include <boost/throw_exception.hpp>
#include <chrono>

#	include <share.h> // For _SH_DENYWR in processMarkerFiles
#include "llwin32headers.h"
#include <tlhelp32.h>

#include "llapr.h"
#include <boost/lexical_cast.hpp>

#include "llviewerinput.h"
#include "lllfsthread.h"
#include "llworkerthread.h"
#include "lltexturecache.h"
#include "lltexturefetch.h"
#include "llimageworker.h"
#include "llevents.h"

// The files below handle dependencies from cleanup.
#include "AresWin32.h"
#include "llkeyframemotion.h"
#include "llhudmanager.h"
#include "lltoolmgr.h"
#include "llassetstorage.h"
#include "llpolymesh.h"
#include "llproxy.h"
#include "llaudioengine.h"
#include "llstreamingaudio.h"
#include "llviewermenu.h"
#include "llselectmgr.h"
#include "lltrans.h"
#include "lltransutil.h"
#include "lltracker.h"
#include "llviewerparcelmgr.h"
#include "llworldmapview.h"

#include "lldebugview.h"
#include "llconsole.h"
#include "llcontainerview.h"
#include "lltooltip.h"

#include "llsdutil.h"
#include "llsdserialize.h"

#include "llworld.h"
#include "llhudeffecttrail.h"
#include "llurlregistry.h"

// Included so that constants/settings might be initialized
// in save_settings_to_globals()
#include "DXDevice.h"
#include "DXShader.h"
#include "DXImage.h"
#include "llbutton.h"
#include "llstatusbar.h"
#include "llsurface.h"
#include "llvosky.h"
#include "llvotree.h"
#include "llvoavatar.h"
#include "llfolderview.h"
#include "llagentpilot.h"
#include "llvovolume.h"
#include "llflexibleobject.h"
#include "llvosurfacepatch.h"
#include "llviewerfloaterreg.h"
#include "llcommandlineparser.h"
#include "llfloatermemleak.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llfloatersimplesnapshot.h"
#include "llfloatersnapshot.h"
#include "llfloatercamera.h"
#include "llsidepanelinventory.h"

// includes for idle() idleShutdown()
#include "llviewercontrol.h"
#include "lleventnotifier.h"
#include "llcallbacklist.h"
#include "lldeferredsounds.h"
#include "dxpipeline.h"
#include "llgesturemgr.h"
#include "llinventorymodel.h"
#include "llinventoryfunctions.h" // KRLV_TOUCHPOINT: get_is_item_worn() for the shared-folder list-folder hook
#include "llsky.h"
#include "llvlcomposition.h"
#include "llvlmanager.h"
#include "llviewercamera.h"
#include "dxdrawpoolbump.h"
#include "llvieweraudio.h"
#include "llimview.h"
#include "llviewerthrottle.h"
#include "llparcel.h"
#include "llavatariconctrl.h"
#include "llgroupiconctrl.h"
#include "llviewerassetstats.h"
#include "gltfscenemanager.h"

#include "workqueue.h"
using namespace LL;

// Include for security api initialization
#include "llsecapi.h"
#include "llmachineid.h"
#include "llcleanup.h"

#include "llcoproceduremanager.h"
#include "llviewereventrecorder.h"

// *FIX: These extern globals should be cleaned up.
// The globals either represent state/config/resource-storage of either
// this app, or another 'component' of the viewer. App globals should be
// moved into the app class, where as the other globals should be
// moved out of here.
// If a global symbol reference seems valid, it will be included
// via header files above.

//----------------------------------------------------------------------------
// llviewernetwork.h
#include "llviewernetwork.h"
// define a self-registering event API object
#include "llappviewerlistener.h"

#if LL_MSVC
// disable boost::lexical_cast warning
#pragma warning (disable:4702)
#endif

#ifdef LL_DISCORD
#define DISCORDPP_IMPLEMENTATION
#include <discordpp.h>
static std::shared_ptr<discordpp::Client> gDiscordClient;
static uint64_t gDiscordTimestampsStart;
static std::string gDiscordActivityDetails;
static int32_t gDiscordPartyCurrentSize;
static int32_t gDiscordPartyMaxSize;
#endif

static LLAppViewerListener sAppViewerListener(LLAppViewer::instance);

////// Windows-specific includes to the bottom - nasty defines in these pollute the preprocessor
//
//----------------------------------------------------------------------------
// viewer.cpp - these are only used in viewer, should be easily moved.


////////////////////////////////////////////////////////////
// All from the last globals push...

F32 gSimLastTime; // Used in LLAppViewer::init and send_viewer_stats()
F32 gSimFrames;

bool gShowObjectUpdates = false;
bool gNonInteractive = false;
bool gUseQuickTime = true;

eLastExecEvent gLastExecEvent = LAST_EXEC_NORMAL;
S32 gLastExecDuration = -1; // (<0 indicates unknown)
LLUUID gLastAgentSessionId;

#  define LL_PLATFORM_KEY "win"

const char* gPlatform = LL_PLATFORM_KEY;

LLSD gDebugInfo;

U32	gFrameCount = 0;
U32 gForegroundFrameCount = 0; // number of frames that app window was in foreground
LLPumpIO* gServicePump = NULL;

U64MicrosecondsImplicit gFrameTime = 0;
F32SecondsImplicit gFrameTimeSeconds = 0.f;
F32SecondsImplicit gFrameIntervalSeconds = 0.f;
F32 gFPSClamped = 10.f;						// Pretend we start at target rate.
F32 gFrameDTClamped = 0.f;					// Time between adjacent checks to network for packets
U64MicrosecondsImplicit	gStartTime = 0; // gStartTime is "private", used only to calculate gFrameTimeSeconds

LLTimer gRenderStartTime;
LLFrameTimer gForegroundTime;
LLFrameTimer gLoggedInTime;
LLTimer gLogoutTimer;
static const F32 LOGOUT_REQUEST_TIME = 6.f;  // this will be cut short by the LogoutReply msg.
F32 gLogoutMaxTime = LOGOUT_REQUEST_TIME;

S32 gPendingMetricsUploads = 0;

bool gUseWireframe = false;

U64Bytes gMemoryAllocated(0); // updated in display_stats() in llviewerdisplay.cpp

std::string gLastVersionChannel;

LLVector3			gWindVec(3.0, 3.0, 0.0);
LLVector3			gRelativeWindVec(0.0, 0.0, 0.0);

bool gCrashOnStartup = false;
bool gLLErrorActivated = false;
bool gLogoutInProgress = false;

bool gSimulateMemLeak = false;
bool gDoDisconnect = false;

// We don't want anyone, especially threads working on the graphics pipeline,
// to have to block due to this WorkQueue being full.
WorkQueue gMainloopWork("mainloop", 1024 * 1024);

////////////////////////////////////////////////////////////
// Internal globals
static std::string gArgs;
const int MAX_MARKER_LENGTH = 1024;
const std::string MARKER_FILE_NAME("KirstensS24.exec_marker");
const std::string START_MARKER_FILE_NAME("KirstensS24.start_marker");
const std::string ERROR_MARKER_FILE_NAME("KirstensS24.error_marker");
const std::string LOGOUT_MARKER_FILE_NAME("KirstensS24.logout_marker");
static std::string gLaunchFileOnQuit;

// Used on Win32 for other apps to identify our window (eg, win_setup)
// [S24] must match LLAppViewerWin32::sWindowClass: a link given to a new copy is passed to the window of this class
const char* const VIEWER_WINDOW_CLASSNAME = "Kirstens S24";

//----------------------------------------------------------------------------

// List of entries from strings.xml to always replace
static std::set<std::string> default_trans_args;

void sendGameControlData()
{
	LLMessageSystem* msg = gMessageSystem;
	const LLGameControl::ServerState& state = LLGameControl::getServerState();

	msg->newMessageFast(_PREHASH_GameControlData);
	msg->nextBlockFast(_PREHASH_AgentData);
	msg->addUUIDFast(_PREHASH_AgentID, gAgentID);
	msg->addUUIDFast(_PREHASH_SessionID, gAgentSessionID);
	msg->addU8Fast(_PREHASH_Packet, LLGameControl::getNextPacketNum());
	msg->addU8Fast(_PREHASH_ActionMode, state.mActionMode);

	// Non-modal canonical axes/buttons: pack every available value every message,
	// whether or not it changed since the last one (no per-field diffing). Trailing
	// zero axes are truncated and the Buttons block is skipped entirely when zero --
	// the server assumes anything not packed is zero -- to save bytes.
	size_t num_axes = state.mAxes.size();
	while (num_axes > 0 && state.mAxes[num_axes - 1] == 0)
	{
		--num_axes;
	}
	for (size_t i = 0; i < num_axes; ++i)
	{
		msg->nextBlockFast(_PREHASH_Axes);
		msg->addS16Fast(_PREHASH_Value, state.mAxes[i]);
	}
	if (state.mButtons != 0)
	{
		msg->nextBlockFast(_PREHASH_Buttons);
		msg->addU32Fast(_PREHASH_Flags, state.mButtons);
	}

	// Modal semantic axes/buttons: same truncation policy, except the number of
	// axes considered depends on ActionMode -- see message_template.msg's
	// GameControlData doc and LLGameControl::numSemanticAxesForMode() -- since the
	// server computes its own expected axis count from the mode and zeros anything
	// not packed.
	size_t num_mode_axes = LLGameControl::numSemanticAxesForMode((LLGameControl::AgentControlMode)state.mActionMode);
	while (num_mode_axes > 0 && state.mSemanticAxes[num_mode_axes - 1] == 0)
	{
		--num_mode_axes;
	}
	for (size_t i = 0; i < num_mode_axes; ++i)
	{
		msg->nextBlockFast(_PREHASH_ModeAxes);
		msg->addS16Fast(_PREHASH_Value, state.mSemanticAxes[i]);
	}
	if (state.mSemanticButtons != 0)
	{
		msg->nextBlockFast(_PREHASH_ModeButtons);
		msg->addU32Fast(_PREHASH_Flags, state.mSemanticButtons);
	}

	LLGameControl::updateResendPeriod();
	gAgent.sendMessage();
}

void init_default_trans_args()
{
	default_trans_args.insert("SECOND_LIFE"); // World
	default_trans_args.insert("APP_NAME");
	default_trans_args.insert("CAPITALIZED_APP_NAME");
	default_trans_args.insert("SECOND_LIFE_GRID");
	default_trans_args.insert("SUPPORT_SITE");
	// This URL shows up in a surprising number of places in various skin
	// files. We really only want to have to maintain a single copy of it.
	default_trans_args.insert("create_account_url");
}

struct SettingsFile : public LLInitParam::Block<SettingsFile>
{
	Mandatory<std::string>	name;
	Optional<std::string>	file_name;
	Optional<bool>			required,
		persistent;
	Optional<std::string>	file_name_setting;

	SettingsFile()
		: name("name"),
		file_name("file_name"),
		required("required", false),
		persistent("persistent", true),
		file_name_setting("file_name_setting")
	{}
};

struct SettingsGroup : public LLInitParam::Block<SettingsGroup>
{
	Mandatory<std::string>	name;
	Mandatory<S32>			path_index;
	Multiple<SettingsFile>	files;

	SettingsGroup()
		: name("name"),
		path_index("path_index"),
		files("file")
	{}
};

struct SettingsFiles : public LLInitParam::Block<SettingsFiles>
{
	Multiple<SettingsGroup>	groups;

	SettingsFiles()
		: groups("group")
	{}
};

static std::string gWindowTitle;

//----------------------------------------------------------------------------
// Metrics logging control constants
//----------------------------------------------------------------------------
static const F32 METRICS_INTERVAL_DEFAULT = 600.0;
static const F32 METRICS_INTERVAL_QA = 30.0;
static F32 app_metrics_interval = METRICS_INTERVAL_DEFAULT;
static bool app_metrics_qa_mode = false;

void idle_afk_check()
{
	// Don't check AFK status during startup states
	if (LLStartUp::getStartupState() < STATE_STARTED)
	{
		return;
	}

	// check idle timers
	F32 current_idle = gAwayTriggerTimer.getElapsedTimeF32();
	static LLCachedControl<S32> afk_timeout(gSavedSettings, "AFKTimeout", 300);
	S32 krlvEffectiveAfkTimeout = afk_timeout();

	// KRLV_TOUCHPOINT: @allowidle=n - the user can't disable automatic
	// idle-away by setting AFKTimeout to 0; substitute the spec's own
	// stated 30-minute default for this one comparison instead. See
	// krlv/README.md's Unofficial section.
	if (krlvEffectiveAfkTimeout == 0 && gKRlv.isRestricted("allowidle"))
	{
		krlvEffectiveAfkTimeout = 1800;
	}

	if (krlvEffectiveAfkTimeout && (current_idle > krlvEffectiveAfkTimeout))
	{
		if (!gAgent.getAFK())
		{
			LL_INFOS("IdleAway") << "Idle more than " << afk_timeout << " seconds: automatically changing to Away status" << LL_ENDL;
			gAgent.setAFK();
		}
		else
		{
			// Refresh timer so that random one click or hover won't clear the status.
			// But expanding the window still should lift afk status
			gAwayTimer.reset();
		}
	}
}

// A callback set in LLAppViewer::init()
static void ui_audio_callback(const LLUUID& uuid)
{
	if (gAudiop)
	{
		SoundData soundData(uuid, gAgent.getID(), 1.0f, LLAudioEngine::AUDIO_TYPE_UI);
		gAudiop->triggerSound(soundData);
	}
}

// A callback set in LLAppViewer::init()
static void deferred_ui_audio_callback(const LLUUID& uuid)
{
	if (gAudiop)
	{
		SoundData soundData(uuid, gAgent.getID(), 1.0f, LLAudioEngine::AUDIO_TYPE_UI);
		LLDeferredSounds::instance().deferSound(soundData);
	}
}

bool	create_text_segment_icon_from_url_match(LLUrlMatch* match, LLTextBase* base)
{
	if (!match || match->getSkipProfileIcon() || !base || base->getPlainText())
		return false;

	LLUUID match_id = match->getID();

	LLIconCtrl* icon;

	if (match->getMenuName() == "menu_url_group.xml" // See LLUrlEntryGroup constructor
		|| gAgent.isInGroup(match_id, true)) //This check seems unfiting, urls are either /agent or /group
	{
		LLGroupIconCtrl::Params icon_params;
		icon_params.group_id = match_id;
		icon_params.rect = LLRect(0, 16, 16, 0);
		icon_params.visible = true;
		icon = LLUICtrlFactory::instance().create<LLGroupIconCtrl>(icon_params);
	}
	else
	{
		LLAvatarIconCtrl::Params icon_params;
		icon_params.avatar_id = match_id;
		icon_params.rect = LLRect(0, 16, 16, 0);
		icon_params.visible = true;
		icon = LLUICtrlFactory::instance().create<LLAvatarIconCtrl>(icon_params);
	}

	LLInlineViewSegment::Params params;
	params.force_newline = false;
	params.view = icon;
	params.left_pad = 4;
	params.right_pad = 4;
	params.top_pad = -2;
	params.bottom_pad = 2;

	base->appendWidget(params, " ", false);

	return true;
}

// Use these strictly for things that are constructed at startup,
// or for things that are performance critical.  JC
static void settings_to_globals()
{
	LLSurface::setTextureSize(gSavedSettings.getU32("RegionTextureSize"));

	DXRender::sNsightDebugSupport = gSavedSettings.getBOOL("RenderNsightDebugSupport");
	// S24: runtime toggle for the D3D11 debug/validation layer (was hardcoded
	// on unconditionally) - see DXDevice.h's sDebugLayerEnabled comment. Must
	// run before initWindow() (device creation) - settings_to_globals() is
	// called well before that in LLAppViewer::init().
	DXDevice::sDebugLayerEnabled = gSavedSettings.getBOOL("S24DXDebugLayerEnabled");
	// S24: DX-native shader bytecode disk cache master switch - see
	// RenderDXShaderCacheEnabled's comment (settings.xml) and DXShader.h's
	// sShaderCacheEnabled comment. Must run before DXPipeline::init(gPipeline)'s shader
	// compilation, same timing requirement as sDebugLayerEnabled above.
	DXShader::sShaderCacheEnabled = gSavedSettings.getBOOL("RenderDXShaderCacheEnabled");
	DXShader::sAuditEnabled = gSavedSettings.getBOOL("DXShaderAudit");
	DXSampler::setMaxAnisotropy(gSavedSettings.getS32("RenderAnisotropicLevel"));
	// S24: AMD AGS device-creation extension params - read by DXDevice.cpp's
	// own-device-creation branch and llwindowwin32.cpp's
	// selectHighPerformanceAdapter(), same "before device creation" timing
	// requirement as sDebugLayerEnabled above (these fill in
	// AGSDX11ExtensionParams at the agsDriverExtensionsDX11_CreateDevice
	// call sites). RenderAgsBreadcrumbMarkers is a troubleshooting-only
	// toggle, default off; RenderAgsAsyncShaderCompile is a real benefit,
	// default on.
	DXDevice::sAgsAsyncShaderCompileEnabled = gSavedSettings.getBOOL("RenderAgsAsyncShaderCompile");
	DXDevice::sAgsBreadcrumbMarkerCount = gSavedSettings.getBOOL("RenderAgsBreadcrumbMarkers") ? 64 : 0;
	// S24: Depth Bounds Test for the local-light pass (DXPipeline::
	// renderDeferredLighting(), newview/dxpipeline.cpp) - read per-frame
	// there, no device-creation timing requirement, but kept alongside the
	// other AGS/NVAPI feature flags for discoverability.
	DXDevice::sDepthBoundsTestEnabled = gSavedSettings.getBOOL("RenderDepthBoundsTest");
	// S24: DXImage::sCompressTextures (GL-era driver-hint compression) is
	// gone - RenderCompressTextures now drives the real BC7 pipeline instead
	// (DXBC7UploadManager::requestUpgrade() reads it directly from
	// gSavedSettings rather than caching it here).
	// S24: DXImage::scheduleAsyncBuild()'s DXPool-offload master switch -
	// dxrender can't read gSavedSettings directly, same pattern as
	// DXDevice::sDebugLayerEnabled above. No device-creation timing
	// requirement (read per schedule call, not at init), but kept here
	// alongside the other DX_RENDER feature flags for discoverability.
	DXImage::sAsyncRepackEnabled = gSavedSettings.getBOOL("RenderDXAsyncTextureRepack");
	// S24: GPU JPEG 2000 decode (kvj2kgpu.cpp); live-switchable, falls back to the CPU decoder on any problem.
	kvJ2KGpuApplySettings();
	for (const char* key : { "KVGpuJ2KDecode", "KVGpuJ2KMinSize", "KVGpuJ2KInFlight" })
	{
		gSavedSettings.getControl(key)->getCommitSignal()->connect([](LLControlVariable*, const LLSD&, const LLSD&) { kvJ2KGpuApplySettings(); });
	}
	DXImage::sPickMaskEnabled = gSavedSettings.getBOOL("RenderAlphaPickMask");
	LLVOVolume::sLODFactor = llclamp(gSavedSettings.getF32("RenderVolumeLODFactor"), 0.01f, MAX_LOD_FACTOR);
	LLVOVolume::sDistanceFactor = 1.f - LLVOVolume::sLODFactor * 0.1f;
	LLVolumeImplFlexible::sUpdateFactor = gSavedSettings.getF32("RenderFlexTimeFactor");
	LLVOTree::sTreeFactor = gSavedSettings.getF32("RenderTreeLODFactor");
	LLVOAvatar::sLODFactor = llclamp(gSavedSettings.getF32("RenderAvatarLODFactor"), 0.f, MAX_AVATAR_LOD_FACTOR);
	LLVOAvatar::sPhysicsLODFactor = llclamp(gSavedSettings.getF32("RenderAvatarPhysicsLODFactor"), 0.f, MAX_AVATAR_LOD_FACTOR);
	LLVOAvatar::updateImpostorRendering(gSavedSettings.getU32("RenderAvatarMaxNonImpostors"));
	LLVOAvatar::sVisibleInFirstPerson = gSavedSettings.getBOOL("FirstPersonAvatarVisible");
	// clamp auto-open time to some minimum usable value
	LLFolderView::sAutoOpenTime = llmax(0.25f, gSavedSettings.getF32("FolderAutoOpenDelay"));
	LLSelectMgr::sRectSelectInclusive = gSavedSettings.getBOOL("RectangleSelectInclusive");
	LLSelectMgr::sRenderHiddenSelections = gSavedSettings.getBOOL("RenderHiddenSelections");
	LLSelectMgr::sRenderLightRadius = gSavedSettings.getBOOL("RenderLightRadius");

	gAgentPilot.setNumRuns(gSavedSettings.getS32("StatsNumRuns"));
	gAgentPilot.setQuitAfterRuns(gSavedSettings.getBOOL("StatsQuitAfterRuns"));
	gAgent.setHideGroupTitle(gSavedSettings.getBOOL("RenderHideGroupTitle"));

	gShowObjectUpdates = gSavedSettings.getBOOL("ShowObjectUpdates");
	LLWorldMapView::setScaleSetting(gSavedSettings.getF32("MapScale"));
}

static void settings_modify()
{
	DXPipeline::sRenderTransparentWater = gSavedSettings.getBOOL("RenderTransparentWater");
	DXPipeline::sRenderDeferred = true; // false is deprecated
	LLVOSurfacePatch::sLODFactor = gSavedSettings.getF32("RenderTerrainLODFactor");
	LLVOSurfacePatch::sLODFactor *= LLVOSurfacePatch::sLODFactor;  // square lod factor to get exponential range of [1,4]
}

class LLFastTimerLogThread : public LLThread
{
public:
	std::string mFile;

	LLFastTimerLogThread(std::string& test_name) : LLThread("fast timer log")
	{
		std::string file_name = test_name + std::string(".slp");
		mFile = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, file_name);
	}

	void run()
	{
		llofstream os(mFile.c_str());

		while (!LLAppViewer::instance()->isQuitting())
		{
			LLTrace::BlockTimer::writeLog(os);
			os.flush();
			ms_sleep(32);
		}

		os.close();
	}
};

//virtual
bool LLAppViewer::initSLURLHandler()
{
	// does nothing unless subclassed
	return false;
}

//virtual
bool LLAppViewer::sendURLToOtherInstance(const std::string& url)
{
	// does nothing unless subclassed
	return false;
}

// [S24] DXVK start-up handshake: "dxvk_starting" exists from just before window/device creation until
// frames have been presented. Finding it at launch means that start failed, crashed or hung.
static std::string dxvk_file(const char* name)
{
	return gDirUtilp->add(gDirUtilp->add(gDirUtilp->getExecutableDir(), "dxvk"), name);
}

static S32 sDXVKFramesToConfirm = 0; // [S24] non-zero only while this DXVK start is unconfirmed

//----------------------------------------------------------------------------
// LLAppViewer definition

// Static members.
// The single viewer app.
LLAppViewer* LLAppViewer::sInstance = NULL;
LLTextureCache* LLAppViewer::sTextureCache = NULL;
LLImageDecodeThread* LLAppViewer::sImageDecodeThread = NULL;
LLTextureFetch* LLAppViewer::sTextureFetch = NULL;
LLPurgeDiskCacheThread* LLAppViewer::sPurgeDiskCacheThread = NULL;

std::string getRuntime()
{
	return llformat("%.4f", (F32)LLTimer::getElapsedSeconds().value());
}

LLAppViewer::LLAppViewer()
	: mMarkerFile(),
	mLogoutMarkerFile(),
	mReportedCrash(false),
	mNumSessions(0),
	mGeneralThreadPool(nullptr),
	mDXPool(nullptr),
	mPurgeCache(false),
	mPurgeCacheOnExit(false),
	mPurgeUserDataOnExit(false),
	mSecondInstance(false),

	mSavedFinalSnapshot(false),
	mSavePerAccountSettings(false),		// don't save settings on logout unless login succeeded.
	mQuitRequested(false),
	mClosingFloaters(false),
	mFactoryResetArmed(false),
	mShutdownConsolePending(false),
	mLogoutRequestSent(false),
	mAgentRegionLastAlive(false),
	mRandomizeFramerate(LLCachedControl<bool>(gSavedSettings, "Randomize Framerate", false)),
	mPeriodicSlowFrame(LLCachedControl<bool>(gSavedSettings, "Periodic Slow Frame", false)),
	mFastTimerLogThread(NULL),
	mSettingsLocationList(NULL),
	mIsFirstRun(false)
{
	if (NULL != sInstance)
	{
		LL_ERRS() << "Oh no! An instance of LLAppViewer already exists! LLAppViewer is sort of like a singleton." << LL_ENDL;
	}

	mDumpPath = "";

	// Need to do this initialization before we do anything else, since anything
	// that touches files should really go through the lldir API
	// S24: settings/logs dir, matches the cache dir name in lldir.cpp. An existing
	// "Kirstens S24 DX" folder is migrated by LLDir_Win32::initAppDirs.
	gDirUtilp->initAppDirs("Kirstens S24");
	//
	// IMPORTANT! Do NOT put anything that will write
	// into the log files during normal startup until AFTER
	// we run the "program crashed last time" error handler below.
	//
	sInstance = this;

	gLoggedInTime.stop();

	processMarkerFiles();
	//
	// OK to write stuff to logs now, we've now crash reported if necessary
	//

	// [S24] must precede the first D3D11/DXGI call, which is when the dxvkproxy reads its marker
	if (!mSecondInstance && LLFile::isfile(dxvk_file("dxvk_starting")) && LLFile::isfile(dxvk_file("dxvk_enabled")))
	{
		LL_WARNS("InitInfo") << "DXVK start-up did not complete last time, reverting to native Direct3D 11" << LL_ENDL;
		LLFile::remove(dxvk_file("dxvk_enabled"));
	}

	LLLoginInstance::instance().setPlatformInfo(gPlatform, LLOSInfo::instance().getOSVersionString(), LLOSInfo::instance().getOSStringSimple());

	// Under some circumstances we want to read the static_debug_info.log file

}

LLAppViewer::~LLAppViewer()
{
	delete mSettingsLocationList;

	// If we got to this destructor somehow, the app didn't hang.
	removeMarkerFiles();
}

class LLUITranslationBridge : public LLTranslationBridge
{
public:
	virtual std::string getString(const std::string& xml_desc)
	{
		return LLTrans::getString(xml_desc);
	}
};

static std::shared_future<std::string>& driverVersionFuture();

bool LLAppViewer::init()
{
	setupErrorHandling(mSecondInstance);


	// initialize the LLSettingsType translation bridge.
	LLTranslationBridge::ptr_t trans = std::make_shared<LLUITranslationBridge>();
	LLSettingsType::initParamSingleton(trans);

	// initialize SSE options
	LLVector4a::initClass();

	// set skin search path to default, will be overridden later
	// this allows simple skinned file lookups to work
	gDirUtilp->setSkinFolder("default", "en");

	//  initLoggingAndGetLastDuration();
		//
		//
		// OK to write stuff to logs now, we've now crash reported if necessary
		//
	init_default_trans_args();

	// inits from settings.xml and from strings.xml
	if (!initConfiguration())
	{
		LL_WARNS("InitInfo") << "initConfiguration() failed." << LL_ENDL;
		// quit immediately
		return false;
	}

	LL_INFOS("InitInfo") << "Configuration initialized." << LL_ENDL;

	//set the max heap size.
	initMaxHeapSize();
	LLCoros::instance().setStackSize(gSavedSettings.getS32("CoroutineStackSize"));

	// Although initLoggingAndGetLastDuration() is the right place to mess with
	// setFatalFunction(), we can't query gSavedSettings until after
	// initConfiguration().
	S32 rc(gSavedSettings.getS32("QAModeTermCode"));
	if (rc >= 0)
	{
		// QAModeTermCode set, terminate with that rc on LL_ERRS. Use
		// _exit() rather than exit() because normal cleanup depends too
		// much on successful startup!
		LLError::setFatalFunction([rc](const std::string&) { _exit(rc); });
	}

	// Initialize the non-LLCurl libcurl library.  Should be called
	// before consumers (LLTextureFetch).
	mAppCoreHttp.init();

	LL_INFOS("InitInfo") << "LLCore::Http initialized." << LL_ENDL;

	LLMachineID::init();

	if (gSavedSettings.getBOOL("QAModeMetrics"))
	{
		app_metrics_qa_mode = true;
		app_metrics_interval = METRICS_INTERVAL_QA;
	}
	LLViewerAssetStatsFF::init();

	initThreads();
	LL_INFOS("InitInfo") << "Threads initialized." << LL_ENDL;

	// Initialize settings early so that the defaults for ignorable dialogs are
	// picked up and then correctly re-saved after launching the updater (STORM-1268).
	LLUI::settings_map_t settings_map;
	settings_map["config"] = &gSavedSettings;
	settings_map["ignores"] = &gWarningSettings;
	settings_map["floater"] = &gSavedSettings; // *TODO: New settings file
	settings_map["account"] = &gSavedPerAccountSettings;

	LLUI::createInstance(settings_map,
		LLUIImageList::getInstance(),
		ui_audio_callback,
		deferred_ui_audio_callback);

	if (gSavedSettings.getBOOL("SpellCheck"))
	{
		std::list<std::string> dict_list;
		std::string dict_setting = gSavedSettings.getString("SpellCheckDictionary");
		boost::split(dict_list, dict_setting, boost::is_any_of(std::string(",")));
		if (!dict_list.empty())
		{
			LLSpellChecker::setUseSpellCheck(dict_list.front());
			dict_list.pop_front();
			LLSpellChecker::instance().setSecondaryDictionaries(dict_list);
		}
	}

	LL_INFOS("InitInfo") << "UI initialized." << LL_ENDL;

	// NOW LLUI::getLanguage() should work. gDirUtilp must know the language
	// for this session ASAP so all the file-loading commands that follow,
	// that use findSkinnedFilenames(), will include the localized files.
	gDirUtilp->setSkinFolder(gDirUtilp->getSkinFolder(), LLUI::getLanguage());

	// Setup LLTrans after LLUI::initClass has been called.
	initStrings();

	// initialize LLWearableType translation bridge.
	// Will immediately use LLTranslationBridge to init LLWearableDictionary
	LLWearableType::initParamSingleton(trans);

	// Setup notifications after LLUI::initClass() has been called.
	LLNotifications::instance();
	LL_INFOS("InitInfo") << "Notifications initialized." << LL_ENDL;

	/////////////////////////////////////////////////
	//
	// Various introspection concerning the libs we're using - particularly
	// the libs involved in getting to a full login screen.
	//
	LL_INFOS("InitInfo") << "J2C Engine is: " << LLImageJ2C::getEngineInfo() << LL_ENDL;
	LL_INFOS("InitInfo") << "libcurl version is: " << LLCore::LLHttp::getCURLVersion() << LL_ENDL;

	/////////////////////////////////////////////////
	// OS-specific login dialogs
	/////////////////////////////////////////////////

	//test_cached_control();

	// track number of times that app has run
	mNumSessions = gSavedSettings.getS32("NumSessions");
	mNumSessions++;
	gSavedSettings.setS32("NumSessions", mNumSessions);

	// LLKeyboard relies on LLUI to know what some accelerator keys are called.
	LLKeyboard::setStringTranslatorFunc(LLTrans::getKeyboardString);

	// Provide the text fields with callbacks for opening Urls
	LLUrlAction::setOpenURLCallback(boost::bind(&LLWeb::loadURL, _1, LLStringUtil::null, LLStringUtil::null));
	LLUrlAction::setOpenURLInternalCallback(boost::bind(&LLWeb::loadURLInternal, _1, LLStringUtil::null, LLStringUtil::null, false));
	LLUrlAction::setOpenURLExternalCallback(boost::bind(&LLWeb::loadURLExternal, _1, true, LLStringUtil::null));
	LLUrlAction::setExecuteSLURLCallback(&LLURLDispatcher::dispatchFromTextEditor);

	// Let code in llui access the viewer help floater
	LLUI::getInstance()->mHelpImpl = LLViewerHelp::getInstance();

	LL_INFOS("InitInfo") << "UI initialization is done." << LL_ENDL;

	// Load translations for tooltips
	LLFloater::initClass();
	LLUrlFloaterDispatchHandler::registerInDispatcher();

	/////////////////////////////////////////////////

	LLToolMgr::getInstance(); // Initialize tool manager if not already instantiated

	LLViewerFloaterReg::registerFloaters();

	/////////////////////////////////////////////////
	//
	// Load settings files
	//
	//
	LLGroupMgr::parseRoleActions("role_actions.xml");

	LLAgent::parseTeleportMessages("teleport_strings.xml");

	// load MIME type -> media impl mappings
	std::string mime_types_name;
	mime_types_name = "mime_types.xml";

	LLMIMETypes::parseMIMETypes(mime_types_name);

	// Copy settings to globals. *TODO: Remove or move to appropriage class initializers
	settings_to_globals();
	// Setup settings listeners
	settings_setup_listeners();
	// Modify settings based on system configuration and compile options
	settings_modify();

	// Find partition serial number (Windows) or hardware serial (Mac)
	mSerialNumber = generateSerialNumber();

	// do any necessary set-up for accepting incoming SLURLs from apps
	initSLURLHandler();

	if (!initHardwareTest())
	{
		// Early out from user choice.
		LL_WARNS("InitInfo") << "initHardwareTest() failed." << LL_ENDL;
		// quit immediately
		return false;
	}
	LL_INFOS("InitInfo") << "Hardware test initialization done." << LL_ENDL;

	if (!initCache())
	{
		std::string msg = LLTrans::getString("MBUnableToAccessFile");
		OSMessageBox(msg.c_str(), LLStringUtil::null, OSMB_OK);
		LL_WARNS("InitInfo") << "Failed to init cache" << LL_ENDL;
		// quit immediately
		return false;
	}
	LL_INFOS("InitInfo") << "Cache initialization is done." << LL_ENDL;

	// S24: warm KVRAMCache from its own dedicated on-disk snapshot (written by
	// KVRAMCache::finishShutdownFlush() at last logoff) before the window
	// opens - no-ops immediately if KVRAMCacheEnabled is false or no snapshot
	// exists yet.
	if (gSavedSettings.getBOOL("KVRAMCacheEnabled") && KVRAMCache::instanceExists())
	{
		KVRAMCache::getInstance()->loadFromDiskSnapshot();
	}

	// Initialize event recorder
	LLViewerEventRecorder::createInstance();

	// [S24] DXVK handshake, see dxvk_file()
	if (!mSecondInstance)
	{
		if (LLFile::isfile(dxvk_file("dxvk_starting")))
		{
			gSavedSettings.setBOOL("RenderUseDXVK", false);
			// keep the flag while the marker could not be removed, so the next launch retries
			if (!LLFile::isfile(dxvk_file("dxvk_enabled")))
			{
				LLFile::remove(dxvk_file("dxvk_starting"));
			}
		}
		else if (LLFile::isfile(dxvk_file("dxvk_enabled")))
		{
			llofstream flag(dxvk_file("dxvk_starting").c_str());
			if (flag.is_open())
			{
				sDXVKFramesToConfirm = 10;
			}
			else
			{
				LL_WARNS("InitInfo") << "Cannot write DXVK start-up flag, no automatic fallback" << LL_ENDL;
			}
		}
	}

	//
	// Initialize the window
	//
	initWindow();
	LL_INFOS("InitInfo") << "Window is initialized." << LL_ENDL;

	// writeSystemInfo can be called after window is initialized (gViewerWindow non-null)
	writeSystemInfo();

	// initWindow also initializes the Feature List, so now we can initialize this global.
	// S24: featuretable.txt hardcodes RenderCubeMap=1, so isFeatureAvailable() alone would
	// ignore the KVTweaks checkbox; AND it with the saved setting so the user's choice counts.
	// Set once at startup as a plain static bool, not an LLCachedControl, so it's not live-refreshed.
	DXCubeMap::sUseCubeMaps = gSavedSettings.getBOOL("RenderCubeMap") && LLFeatureManager::getInstance()->isFeatureAvailable("RenderCubeMap");

	// call all self-registered classes
	LLInitClassList::instance().fireCallbacks();

	LLFolderViewItem::initClass(); // SJB: Needs to happen after initWindow(), not sure why but related to fonts
	kvthemefile::refreshPictures(); // S24 : the theme was restored before the UI pictures existed

	gDXDeviceInfo.getGLInfo(gDebugInfo);

	// If we don't have the right GL requirements, exit.
	// ? AG: It seems we never set mHasRequirements to false
	if (!gDXDeviceInfo.mHasRequirements)
	{
		// already handled with a MBVideoDrvErr
		LL_WARNS("InitInfo") << "gDXDeviceInfo.mHasRequirements is false." << LL_ENDL;
		// quit immediately
		return false;
	}

	// Without SSE2 support we will crash almost immediately, warn here.
	if (!gSysCPU.hasSSE2())
	{
		// can't use an alert here since we're exiting and
		// all hell breaks lose.
		std::string msg = LLNotifications::instance().getGlobalString("UnsupportedCPUSSE2");
		OSMessageBox(msg.c_str(), LLStringUtil::null, OSMB_OK);
		LL_WARNS("InitInfo") << "SSE2 is not supported" << LL_ENDL;
		// quit immediately
		return false;
	}

	// alert the user if they are using unsupported hardware
	if (!gSavedSettings.getBOOL("AlertedUnsupportedHardware"))
	{
		bool unsupported = false;
		LLSD args;
		std::string minSpecs;

		// get cpu data from xml
		std::stringstream minCPUString(LLNotifications::instance().getGlobalString("UnsupportedCPUAmount"));
		S32 minCPU = 0;
		minCPUString >> minCPU;

		// get RAM data from XML
		std::stringstream minRAMString(LLNotifications::instance().getGlobalString("UnsupportedRAMAmount"));
		U64Bytes minRAM;
		minRAMString >> minRAM;

		if (!LLFeatureManager::getInstance()->isGPUSupported() && LLFeatureManager::getInstance()->getGPUClass() != GPU_CLASS_UNKNOWN)
		{
			minSpecs += LLNotifications::instance().getGlobalString("UnsupportedGPU");
			minSpecs += "\n";
			unsupported = true;
		}

		if (gSysCPU.getMHz() < minCPU)
		{
			minSpecs += LLNotifications::instance().getGlobalString("UnsupportedCPU");
			minSpecs += "\n";
			unsupported = true;
		}

		if (gSysMemory.getPhysicalMemoryKB() < minRAM)
		{
			minSpecs += LLNotifications::instance().getGlobalString("UnsupportedRAM");
			minSpecs += "\n";
			unsupported = true;
		}

		if (LLFeatureManager::getInstance()->getGPUClass() == GPU_CLASS_UNKNOWN)
		{
			LLNotificationsUtil::add("UnknownGPU");
		}

		if (unsupported)
		{
			if (!gSavedSettings.controlExists("WarnUnsupportedHardware")
				|| gSavedSettings.getBOOL("WarnUnsupportedHardware"))
			{
				args["MINSPECS"] = minSpecs;
				LLNotificationsUtil::add("UnsupportedHardware", args);
			}
		}
	}

	// S24: old-graphics-card check disabled - avoids false positives scaring
	// users about unsupported hardware.

	// save the graphics card
	gDebugInfo["GraphicsCard"] = LLFeatureManager::getInstance()->getGPUString();

	// Save the current version to the prefs file
	gSavedSettings.setString("LastRunVersion",
		LLVersionInfo::instance().getChannelAndVersion());

	gSimLastTime = gRenderStartTime.getElapsedTimeF32();
	gSimFrames = (F32)gFrameCount;

	if (gSavedSettings.getBOOL("JoystickEnabled"))
	{
		LLViewerJoystick::getInstance()->init(false);
	}

	// S24 : SDL game controller layer, settings live in the "GameControl" LLSD
	LLGameControl::init(gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "gamecontrollerdb.txt"),
		[](const std::vector<std::string>& keys) -> LLSD
		{
			LLSD result = LLSD::emptyMap();
			for (const std::string& key : keys)
			{
				if (gSavedSettings.controlExists(key))
				{
					result[key] = gSavedSettings.getLLSD(key);
				}
			}
			return result;
		},
		[](const LLSD& key_values)
		{
			for (auto it = key_values.beginMap(); it != key_values.endMap(); ++it)
			{
				if (gSavedSettings.controlExists(it->first))
				{
					gSavedSettings.setLLSD(it->first, it->second);
				}
			}
		},
		[]() {});

	try
	{
		initializeSecHandler();
	}
	catch (LLProtectedDataException&)
	{
		LLNotificationsUtil::add("CorruptedProtectedDataStore");
	}

	if (gSavedSettings.getBOOL("QAMode") && gSavedSettings.getS32("QAModeEventHostPort") > 0)
	{
		LL_WARNS("InitInfo") << "QAModeEventHostPort DEPRECATED: "
			<< "lleventhost no longer supported as a dynamic library"
			<< LL_ENDL;
	}

	LLTextUtil::TextHelpers::iconCallbackCreationFunction = create_text_segment_icon_from_url_match;

	//EXT-7013 - On windows for some locale (Japanese) standard
	//datetime formatting functions didn't support some parameters such as "weekday".
	//Names for days and months localized in xml are also useful for Polish locale(STORM-107).
	std::string language = gSavedSettings.getString("Language");
	if (language == "ja" || language == "pl")
	{
		LLStringOps::setupWeekDaysNames(LLTrans::getString("dateTimeWeekdaysNames"));
		LLStringOps::setupWeekDaysShortNames(LLTrans::getString("dateTimeWeekdaysShortNames"));
		LLStringOps::setupMonthNames(LLTrans::getString("dateTimeMonthNames"));
		LLStringOps::setupMonthShortNames(LLTrans::getString("dateTimeMonthShortNames"));
		LLStringOps::setupDayFormat(LLTrans::getString("dateTimeDayFormat"));

		LLStringOps::sAM = LLTrans::getString("dateTimeAM");
		LLStringOps::sPM = LLTrans::getString("dateTimePM");
	}

	LLAgentLanguage::init();

	/// Tell the Coprocedure manager how to discover and store the pool sizes
	// what I wanted
	LLCoprocedureManager::getInstance()->setPropertyMethods(
		std::bind(&LLControlGroup::getU32, std::ref(gSavedSettings), std::placeholders::_1),
		std::bind(&LLControlGroup::declareU32, std::ref(gSavedSettings), std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, LLControlVariable::PERSIST_ALWAYS));

	// TODO: consider moving proxy initialization here or LLCopocedureManager after proxy initialization, may be implement
	// some other protection to make sure we don't use network before initializng proxy

	// Create IO Pump to use for HTTP Requests.
	gServicePump = new LLPumpIO(gAPRPoolp);

	LLVoiceChannel::initClass();
	LLVoiceClient::initParamSingleton(gServicePump);
	LLVoiceChannel::setCurrentVoiceChannelChangedCallback(boost::bind(&LLFloaterIMContainer::onCurrentChannelChanged, _1), true);

	joystick = LLViewerJoystick::getInstance();
	joystick->setNeedsReset(true);
	/*----------------------------------------------------------------------*/
	// Load User's bindings
	loadKeyBindings();

	//LLSimpleton creations
	LLEnvironment::createInstance();
	LLWorld::createInstance();
	LLViewerStatsRecorder::createInstance();
	LLSelectMgr::createInstance();
	LLViewerCamera::createInstance();
	LL::GLTFSceneManager::createInstance();

	gSavedSettings.setU32("DebugQualityPerformance", gSavedSettings.getU32("RenderQualityPerformance"));

	if (!mSecondInstance)
	{
		gDirUtilp->deleteDirAndContents(gDirUtilp->getDumpLogsDirPath());
	}

	// S24 : starts the graphics driver lookup in the background
	driverVersionFuture();

	return true;
}

void LLAppViewer::initMaxHeapSize()
{
	//set the max heap size.
	//here is some info regarding to the max heap size:
	//------------------------------------------------------------------------------------------
	// OS       | setting | SL address bits | max manageable memory space | max heap size
	// Win 32   | default | 32-bit          | 2GB                         | < 1.7GB
	// Win 32   | /3G     | 32-bit          | 3GB                         | < 1.7GB or 2.7GB
	//64-bit OS |default  | 32-bit          | 4GB                         | < 3.7GB
	//64-bit OS |default  | 64-bit          | N/A (> 4GB)                 | N/A (> 4GB)
	//------------------------------------------------------------------------------------------
	F32Gigabytes max_heap_size_gb = (F32Gigabytes)gSavedSettings.getF32("MaxHeapSize64");

	// S24: RAM cache allocates directly from the heap, so its size must be
	// accounted for here to avoid OOM when the user sets a large cache size.
	if (gSavedSettings.getBOOL("KVRAMCacheEnabled"))
	{
		U32 ram_cache_mb = gSavedSettings.getU32("KVRAMCacheRAMBudgetMB");

		// Overhead calculation:
		// - malloc fragmentation: ~20% of cache size
		// - CacheEntry metadata: ~100MB for large caches
		// - Hash map overhead: ~50MB
		// - Temporary decode buffers: ~200MB
		// Conservative estimate: 25% overhead
		F32 overhead_factor = 1.25f;
		F32Gigabytes ram_cache_gb = (F32Gigabytes)(ram_cache_mb / 1024.0f);
		F32Gigabytes adjusted_cache_size = ram_cache_gb * overhead_factor;

		// Add cache + overhead to base heap size
		max_heap_size_gb += adjusted_cache_size;

		LL_INFOS("Memory") << "KVRAM Cache enabled, adjusting max heap size:" << LL_ENDL;
		LL_INFOS("Memory") << "  Base heap size: " << gSavedSettings.getF32("MaxHeapSize64") << " GB" << LL_ENDL;
		LL_INFOS("Memory") << "  RAM cache size: " << ram_cache_gb << " GB" << LL_ENDL;
		LL_INFOS("Memory") << "  Estimated overhead: " << (adjusted_cache_size - ram_cache_gb) << " GB" << LL_ENDL;
		LL_INFOS("Memory") << "  Adjusted heap size: " << max_heap_size_gb << " GB" << LL_ENDL;

		// Sanity check: don't exceed 90% of system RAM
		U32Kilobytes system_ram_kb = gSysMemory.getPhysicalMemoryKB();
		F32Gigabytes system_ram_gb = (F32Gigabytes)(system_ram_kb.value() / (1024.0f * 1024.0f));
		F32Gigabytes safe_max = system_ram_gb * 0.9f;

		if (max_heap_size_gb > safe_max)
		{
			LL_WARNS("Memory") << "Adjusted heap size (" << max_heap_size_gb << " GB) exceeds 90% of system RAM ("
				<< system_ram_gb << " GB). Clamping to " << safe_max << " GB." << LL_ENDL;
			LL_WARNS("Memory") << "Consider reducing RAM cache size or increasing MaxHeapSize64." << LL_ENDL;
			max_heap_size_gb = safe_max;
		}
	}

	LLMemory::initMaxHeapSizeGB(max_heap_size_gb);
}

// externally visible timers
LLTrace::BlockTimerStatHandle FTM_FRAME("Frame");

bool LLAppViewer::frame()
{
	bool ret = false;

	if (gSimulateMemLeak)
	{
		try
		{
			ret = doFrame();
		}
		catch (const LLContinueError&)
		{
			LOG_UNHANDLED_EXCEPTION("");
		}
		catch (std::bad_alloc&)
		{
			LLMemory::logMemoryInfo(true);
			LLFloaterMemLeak* mem_leak_instance = LLFloaterReg::findTypedInstance<LLFloaterMemLeak>("mem_leaking");
			if (mem_leak_instance)
			{
				mem_leak_instance->stop();
			}
			LL_WARNS() << "Bad memory allocation in LLAppViewer::frame()!" << LL_ENDL;
		}
	}
	else
	{
		try
		{
			const auto start = std::chrono::steady_clock::now();
			ret = doFrame();
			const auto end = std::chrono::steady_clock::now();
			const U64 doframe_time_us = (U64)std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
			LLTrace::sample(LLStatViewer::DOFRAME_TIME_US, doframe_time_us);
		}
		catch (const LLContinueError&)
		{
			LOG_UNHANDLED_EXCEPTION("");
		}
	}

	return ret;
}


bool LLAppViewer::doFrame()
{
#ifdef LL_DISCORD
	{
		discordpp::RunCallbacks();
	}
#endif

	LL_RECORD_BLOCK_TIME(FTM_FRAME);


	if (!LLWorld::instanceExists())
	{
		LLWorld::createInstance();
	}

	LLEventPump& mainloop(LLEventPumps::instance().obtain("mainloop"));
	LLSD newFrame;

	// --- Per-frame stats / trace housekeeping ---
	{

		if (LLFloaterReg::instanceVisible("block_timers"))
		{
			LLTrace::BlockTimer::processTimes();
		}

		LLTrace::get_frame_recording().nextPeriod();
		if (KVBlackbox::active())
		{
			KVBlackbox::onFrame();
		}
		LLTrace::BlockTimer::logStats();
		LLTrace::get_thread_recorder()->pullFromChildren();
	}

	// --- Input / events / coroutines ---
	{

		// S24 : scheduling toggles from the KV Tweaks Scheduling card, applied live
		{
			static LLCachedControl<bool> mmcss_boost(gSavedSettings, "RenderMMCSSHighPriority", true);
			static bool mmcss_applied = false;
			if (gViewerWindow && (bool)mmcss_boost != mmcss_applied)
			{
				mmcss_applied = mmcss_boost;
				gViewerWindow->getWindow()->setMainThreadMMCSSBoost(mmcss_applied);
			}
			static LLCachedControl<bool> low_latency(gSavedSettings, "RenderLowLatencyPresent", false);
			gDXSwapChain.setMaxFrameLatency(low_latency ? 1 : 2);
		}

		// S24 : wait for a free present-queue slot before sampling input, so the frame is built against the freshest
		// input and the render-ahead stays at two frames. Never while hidden/minimised/unfocused, where no
		// frames are being presented at the display rate.
		static LLCachedControl<bool> waitable_swap_chain(gSavedSettings, "RenderWaitableSwapChain"); // [S24]
		if (gViewerWindow
			&& waitable_swap_chain
			&& gViewerWindow->getActive()
			&& gViewerWindow->getWindow()->getVisible()
			&& !gViewerWindow->getWindow()->getMinimized())
		{
			gDXSwapChain.waitForFrame(100);
		}

		if (gViewerWindow)
		{
			gViewerWindow->getWindow()->processMiscNativeEvents();
		}

		if (gViewerWindow)
		{
			if (!restoreErrorTrap())
			{
				LL_WARNS() << " Someone took over my signal/exception handler (post messagehandling)!" << LL_ENDL;
			}

			gViewerWindow->getWindow()->gatherInput(gFocusMgr.getAppHasFocus());
			LLFloaterPopoutManager::idle();
		}

		if (gSimulateMemLeak)
		{
			if (LLFloaterMemLeak* mem_leak_instance =
				LLFloaterReg::findTypedInstance<LLFloaterMemLeak>("mem_leaking"))
			{
				mem_leak_instance->idle();
			}
		}

		mainloop.post(newFrame);

		llcoro::suspend();
		LLCoros::instance().rethrow();
	}

	static LLCachedControl<bool> ram_cache_enabled(gSavedSettings, "KVRAMCacheEnabled"); // [S24]
	if (ram_cache_enabled && KVRAMCache::instanceExists())
	{
		KVRAMCache::getInstance()->updateFrame(gFrameIntervalSeconds.value());
	}

	if (!LLApp::isExiting())
	{
		// --- Joystick / keyboard / mouse ---
		if (gViewerWindow
			&& (DXDeviceInfo::sHeadlessClient || gViewerWindow->getWindow()->getVisible())
			&& gViewerWindow->getActive()
			&& !gViewerWindow->getWindow()->getMinimized()
			&& LLStartUp::getStartupState() == STATE_STARTED
			&& (DXDeviceInfo::sHeadlessClient || !gViewerWindow->getShowProgress())
			&& !gFocusMgr.focusLocked())
		{
			joystick->scanJoystick();
			gKeyboard->scanKeyboard();
			gViewerInput.scanMouse();
		}

		// --- Simulation / idle ---
		{
			idle();
		}

		// Process any pending deferred shader reloads (to avoid blocking during settings changes)
		if (LLViewerShaderMgr::sInitialized)
		{
			LLViewerShaderMgr::instance()->processDeferredShaderReload();
		}

		// --- Disconnect handling ---
		if (gDoDisconnect && LLStartUp::getStartupState() == STATE_STARTED)
		{
			saveFinalSnapshot();

			if (LLVoiceClient::instanceExists())
			{
				LLVoiceClient::getInstance()->terminate();
			}

			disconnectViewer();
		}

		// --- Render scene ---
		if (LLApp::isExiting() || DXDeviceInfo::sHeadlessClient || !gViewerWindow)
		{
			return !LLApp::isRunning();
		}

		display();

		// [S24] DXVK handshake: count only frames that can have presented (same tests as display_startup())
		if (sDXVKFramesToConfirm > 0
			&& gViewerWindow->getActive()
			&& gViewerWindow->getWindow()->getVisible()
			&& !gViewerWindow->getWindow()->getMinimized()
			&& --sDXVKFramesToConfirm == 0)
		{
			LLFile::remove(dxvk_file("dxvk_starting"));
		}

		{
			gPipeline.mSphereProbes.update();
			LLFloaterSnapshot::update();
			LLFloaterSimpleSnapshot::update();
		}

		if (LLViewerStatsRecorder::instanceExists())
		{
			LLViewerStatsRecorder::instance().idle();
		}

		// --- Sleep / background work / IO ---
		{
			static LLCachedControl<S32> yield_time(gSavedSettings, "YieldTime", -1);
			if (yield_time >= 0)
			{
				ms_sleep(yield_time);
			}

			if (gNonInteractive)
			{
				const S32 non_interactive_ms_sleep_time = 100;
				LLAppViewer::getTextureCache()->pause();
				ms_sleep(non_interactive_ms_sleep_time);
			}

			// S24: skip this whole throttle while a floater is popped out
			// (LLFloaterPopoutManager, newview/llfloaterpopout.cpp) - it's
			// a real, independent desktop window the user may still be
			// actively using even while the main window is minimized/
			// backgrounded, and this sleep blocks the ENTIRE main thread,
			// including idle()'s own input dispatch and renderPoppedOut()
			// for it - confirmed live as popped-out windows getting
			// dragged down to the main window's own background framerate
			// while it's minimized to the taskbar.
			if (!LLApp::isExiting()
				&& !LLFloaterPopoutManager::isPoppedOut()
				&& ((gViewerWindow && !gViewerWindow->getWindow()->getVisible())
					|| !gFocusMgr.getAppHasFocus()))
			{
				static LLCachedControl<S32> s_background_yield_time(
					gSavedSettings, "BackgroundYieldTime", 40);
				S32 milliseconds_to_sleep =
					llclamp((S32)s_background_yield_time, 0, 1000);
				if (milliseconds_to_sleep > 0)
				{
					ms_sleep(milliseconds_to_sleep);
					LLAppViewer::getTextureCache()->pause();
				}
			}

			if (mRandomizeFramerate)
			{
				ms_sleep(rand() % 200);
			}

			if (mPeriodicSlowFrame && (gFrameCount % 10 == 0))
			{
				ms_sleep(500);
			}

			S32 total_work_pending = 0;
			S32 total_io_pending = 0;

			{
				S32 work_pending = 0;
				S32 io_pending = 0;
				F32 max_time = llmin(gFrameIntervalSeconds.value() * 10.f, 1.f);

				work_pending += updateTextureThreads(max_time);
				io_pending += LLLFSThread::updateClass(1);

				total_work_pending += work_pending;
				total_io_pending += io_pending;
			}

			gMeshRepo.update();

			if (!total_work_pending)
			{
				LLAppViewer::getTextureCache()->pause();
				LLAppViewer::getTextureFetch()->pause();
			}
			if (!total_io_pending)
			{
				LLLFSThread::sLocal->pause();
			}

		}
	}

	// --- Exit handling ---
	if (LLApp::isExiting())
	{
		if (STATE_STARTED == LLStartUp::getStartupState())
		{
			saveFinalSnapshot();
		}

		if (LLVoiceClient::instanceExists())
		{
			LLVoiceClient::getInstance()->terminate();
		}

		delete gServicePump;
		gServicePump = NULL;

		LL_INFOS() << "Exiting main_loop" << LL_ENDL;
	}

	return !LLApp::isRunning();
}

S32 LLAppViewer::updateTextureThreads(F32 max_time)
{
	size_t work_pending = 0;
	{
		work_pending += LLAppViewer::getTextureCache()->update(max_time); // unpauses the texture cache thread
	}
	{
		work_pending += LLAppViewer::getImageDecodeThread()->update(max_time); // unpauses the image thread
	}
	{
		work_pending += LLAppViewer::getTextureFetch()->update(max_time); // unpauses the texture fetch thread
	}
	return static_cast<S32>(work_pending);
}

void LLAppViewer::flushLFSIO()
{
	S32 pending = LLLFSThread::updateClass(0);
	if (pending > 0)
	{
		LL_INFOS() << "Waiting for pending IO to finish: " << pending << LL_ENDL;
		while (1)
		{
			pending = LLLFSThread::updateClass(0);
			if (!pending)
			{
				break;
			}
			ms_sleep(100);
		}
	}
}

bool LLAppViewer::cleanup()
{
	// Must run before anything else here, and definitely before process
	// exit lets static destructors run - LLFloaterPopoutManager::shutdown()
	// synchronously closes/joins every still-popped-out floater's own host
	// thread. Several quit paths (force-quit while disconnected, quit
	// before STATE_STARTED) never call gFloaterView->closeAllChildren(),
	// so a popped-out floater's host thread would otherwise never be told
	// to stop at all - and destroying a still-joinable std::thread (which
	// is exactly what happens when the anonymous-namespace instance map
	// housing it is statically destroyed) calls std::terminate().
	LLFloaterPopoutManager::shutdown();

	//ditch LLVOAvatarSelf instance
	gAgentAvatarp = NULL;

	LLNotifications::instance().clear();

	// workaround for DEV-35406 crash on shutdown
	LLEventPumps::instance().reset(true);

	LLLeap::instance_snapshot().deleteAll();

	if (KVRAMCache::instanceExists())
	{
		LL_INFOS("AppCache") << "Shutting down KVRAM Cache" << LL_ENDL;
		KVRAMCache::getInstance()->shutdown();
	}

	//flag all elements as needing to be destroyed immediately
	// to ensure shutdown order
	LLMortician::setZealous(true);

	// Give any remaining SLPlugin instances a chance to exit cleanly.
	LLPluginProcessParent::shutdown();

	disconnectViewer();
	LLViewerCamera::deleteSingleton();

	LL_INFOS() << "Viewer disconnected" << LL_ENDL;

	if (gKeyboard)
	{
		gKeyboard->resetKeys();
	}

	display_cleanup();

	release_start_screen(); // just in case

	LLError::logToFixedBuffer(NULL); // stop the fixed buffer recorder

	LL_INFOS() << "Cleaning Up" << LL_ENDL;

	// shut down mesh streamer
	gMeshRepo.shutdown();

	// Must clean up texture references before viewer window is destroyed.
	if (LLHUDManager::instanceExists())
	{
		LLHUDManager::getInstance()->updateEffects();
		LLHUDObject::updateAll();
		LLHUDManager::getInstance()->cleanupEffects();
		LLHUDObject::cleanupHUDObjects();
		LL_INFOS() << "HUD Objects cleaned up" << LL_ENDL;
	}

	LLKeyframeDataCache::clear();

	if (LLHUDManager::instanceExists())
	{
		LLHUDManager::getInstance()->shutdownClass();
	}

	delete gAssetStorage;
	gAssetStorage = NULL;

	LLPolyMesh::freeAllMeshes();

	LLStartUp::cleanupNameCache();

	if (LLWorldMap::instanceExists())
	{
		LLWorldMap::getInstance()->reset(); // release any images
	}

	LLCalc::cleanUp();

	LL_INFOS() << "Global stuff deleted" << LL_ENDL;

	if (gAudiop)
	{
		LL_INFOS() << "Shutting down audio" << LL_ENDL;

		// be sure to stop the internet stream cleanly BEFORE destroying the interface to stop it.
		gAudiop->stopInternetStream();
		// shut down the streaming audio sub-subsystem first, in case it relies on not outliving the general audio subsystem.
		LLStreamingAudioInterface* sai = gAudiop->getStreamingAudioImpl();
		delete sai;
		gAudiop->setStreamingAudioImpl(NULL);

		// shut down the audio subsystem
		gAudiop->shutdown();

		delete gAudiop;
		gAudiop = NULL;
	}

	// Note: this is where LLFeatureManager::getInstance()-> used to be deleted.

	// Patch up settings for next time
	// Must do this before we delete the viewer window,
	// such that we can suck rectangle information out of
	// it.
	cleanupSavedSettings();
	LL_INFOS() << "Settings patched up" << LL_ENDL;

	// delete some of the files left around in the cache.
	removeCacheFiles("*.wav");
	removeCacheFiles("*.tmp");
	removeCacheFiles("*.lso");
	removeCacheFiles("*.out");
	removeCacheFiles("*.dsf");
	removeCacheFiles("*.bodypart");
	removeCacheFiles("*.clothing");

	LL_INFOS() << "Cache files removed" << LL_ENDL;

	LL_INFOS() << "Shutting down Views" << LL_ENDL;

	// Destroy the UI
	if (gViewerWindow)
		gViewerWindow->shutdownViews();

	// Model previews release their decomposition handles while the UI is destroyed.
	gMeshRepo.shutdownDecomposition();

	LL_INFOS() << "Cleaning up Inventory" << LL_ENDL;

	// Cleanup Inventory after the UI since it will delete any remaining observers
	// (Deleted observers should have already removed themselves)
	gInventory.cleanupInventory();


	LL_INFOS() << "Cleaning up Selections" << LL_ENDL;

	// Clean up selection managers after UI is destroyed, as UI may be observing them.
	// Clean up before GL is shut down because we might be holding on to objects with texture references
	LLSelectMgr::cleanupGlobals();

	LL_INFOS() << "Cleaning up Objects" << LL_ENDL;

	LLViewerObject::cleanupVOClasses();

	SUBSYSTEM_CLEANUP(LLAvatarAppearance);

	LLTracker::cleanupInstance();

	LLVolumeMgr* volume_manager = LLPrimitive::getVolumeManager();
	if (!volume_manager->cleanup())
	{
		LL_WARNS() << "Remaining references in the volume manager!" << LL_ENDL;
	}
	LLPrimitive::cleanupVolumeManager();

	LL_INFOS() << "Additional Cleanup..." << LL_ENDL;

	LLViewerParcelMgr::cleanupGlobals();

	SUBSYSTEM_CLEANUP(LLWorldMapView);
	SUBSYSTEM_CLEANUP(LLFolderViewItem);

	LL_INFOS() << "Saving Data" << LL_ENDL;

	// Store the time of our current logoff
	gSavedPerAccountSettings.setU32("LastLogoff", (U32)time_corrected());

	if (LLEnvironment::instanceExists())
	{
		//Store environment settings if necessary
		LLEnvironment::getInstance()->saveToSettings();
	}

	// Must do this after all panels have been deleted because panels that have persistent rects
	// save their rects on delete.
	gSavedSettings.saveToFile(gSavedSettings.getString("ClientSettingsFile"), true);

	LLUIColorTable::instance().saveUserSettings();

	// PerAccountSettingsFile should be empty if no user has been logged on.
	// *FIX:Mani This should get really saved in a "logoff" mode.
	if (gSavedSettings.getString("PerAccountSettingsFile").empty())
	{
		LL_INFOS() << "Not saving per-account settings; don't know the account name yet." << LL_ENDL;
	}
	// Only save per account settings if the previous login succeeded, otherwise
	// we might end up with a cleared out settings file in case a previous login
	// failed after loading per account settings.
	else if (!mSavePerAccountSettings)
	{
		LL_INFOS() << "Not saving per-account settings; last login was not successful." << LL_ENDL;
	}
	else
	{
		gSavedPerAccountSettings.saveToFile(gSavedSettings.getString("PerAccountSettingsFile"), true);
		LL_INFOS() << "Saved settings" << LL_ENDL;

		if (LLViewerParcelAskPlay::instanceExists())
		{
			LLViewerParcelAskPlay::getInstance()->saveSettings();
		}
	}

	std::string warnings_settings_filename = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, getSettingsFilename("Default", "Warnings"));
	gWarningSettings.saveToFile(warnings_settings_filename, true);

	// Save URL history file
	LLURLHistory::saveFile("url_history.xml");

	// save mute list. gMuteList used to also be deleted here too.
	if (gAgent.isInitialized() && LLMuteList::instanceExists())
	{
		LLMuteList::getInstance()->cache(gAgent.getID());
	}

	//save call log list
	if (LLConversationLog::instanceExists())
	{
		LLConversationLog::instance().cache();
	}

	clearSecHandler();

	if (mPurgeCacheOnExit)
	{
		LL_INFOS() << "Purging all cache files on exit" << LL_ENDL;
		removeCacheFiles("*.*");
	}

	writeDebugInfo();

	LLLocationHistory::getInstance()->save();

	LLAvatarIconIDCache::getInstance()->save();

	// Stop the plugin read thread if it's running.
	LLPluginProcessParent::setUseReadThread(false);

	LL_INFOS() << "Shutting down Threads" << LL_ENDL;

	// Let threads finish
	LLTimer idleTimer;
	idleTimer.reset();
	const F64 max_idle_time = 5.f; // Super interesting this is not the cause of the delay in shutdown!
	while (1)
	{
		S32 pending = 0;
		pending += static_cast<S32>(LLAppViewer::getTextureCache()->update(1)); // unpauses the worker thread
		pending += static_cast<S32>(LLAppViewer::getImageDecodeThread()->update(1)); // unpauses the image thread
		pending += static_cast<S32>(LLAppViewer::getTextureFetch()->update(1)); // unpauses the texture fetch thread
		pending += LLLFSThread::updateClass(0);
		F64 idle_time = idleTimer.getElapsedTimeF64();
		if (!pending)
		{
			break; //done
		}
		else if (idle_time >= max_idle_time)
		{
			LL_WARNS() << "Quitting with pending background tasks." << LL_ENDL;
			break;
		}
	}

	if (mPurgeUserDataOnExit)
	{
		// Ideally we should not save anything from this session since it is going to be purged now,
		// but this is a very 'rare' case (user deleting himself), not worth overcomplicating 'save&cleanup' code
		std::string user_path = gDirUtilp->getOSUserAppDir() + gDirUtilp->getDirDelimiter() + LLStartUp::getUserId();
		gDirUtilp->deleteDirAndContents(user_path);
	}

	// Delete workers first
	// shotdown all worker threads before deleting them in case of co-dependencies
	mAppCoreHttp.requestStop();
	sTextureFetch->shutdown();
	sTextureCache->shutdown();
	sImageDecodeThread->shutdown();
	sPurgeDiskCacheThread->shutdown();
	if (mGeneralThreadPool)
	{
		mGeneralThreadPool->close();
	}
	if (mDXPool)
	{
		mDXPool->close();
	}

	sTextureFetch->shutDownTextureCacheThread();
	LLLFSThread::sLocal->shutdown();

	LL_INFOS() << "Shutting down OpenGL" << LL_ENDL;

	// Shut down OpenGL
	if (gViewerWindow)
	{
		gViewerWindow->shutdownGL();

		// Destroy window, and make sure we're not fullscreen
		// This may generate window reshape and activation events.
		// Therefore must do this before destroying the message system.
		delete gViewerWindow;
		gViewerWindow = NULL;
		LL_INFOS() << "ViewerWindow deleted" << LL_ENDL;
	}

	// S24: Ares console already up for a user quit; no LLSplashScreen during shutdown.

	LL_INFOS() << "Cleaning up Keyboard & Joystick" << LL_ENDL;

	// viewer UI relies on keyboard so keep it aound until viewer UI isa gone
	delete gKeyboard;
	gKeyboard = NULL;

	if (LLViewerJoystick::instanceExists())
	{
		// Turn off Space Navigator and similar devices
		LLViewerJoystick::getInstance()->terminate();
	}

	LLGameControl::terminate();

	LL_INFOS() << "Shutting down message system" << LL_ENDL;
	end_messaging_system();

	// Non-LLCurl libcurl library
	mAppCoreHttp.cleanup();

	SUBSYSTEM_CLEANUP(LLFilePickerThread);
	SUBSYSTEM_CLEANUP(LLDirPickerThread);

	// KRLV_TOUCHPOINT: unregisters the idle callback - see krlv/README.md.
	KRlvHandler::instance().shutdown();

	//MUST happen AFTER SUBSYSTEM_CLEANUP(LLCurl)
	delete sTextureCache;
	sTextureCache = NULL;
	if (sTextureFetch)
	{
		sTextureFetch->shutdown();
		sTextureFetch->waitOnPending(10.f);
		delete sTextureFetch;
		sTextureFetch = NULL;
	}
	delete sImageDecodeThread;
	sImageDecodeThread = NULL;
	delete mFastTimerLogThread;
	mFastTimerLogThread = NULL;
	delete sPurgeDiskCacheThread;
	sPurgeDiskCacheThread = NULL;
	delete mGeneralThreadPool;
	mGeneralThreadPool = NULL;
	delete mDXPool;
	mDXPool = NULL;

	if (LLFastTimerView::sAnalyzePerformance)
	{
		LL_INFOS() << "Analyzing performance" << LL_ENDL;

		std::string baseline_name = LLTrace::BlockTimer::sLogName + "_baseline.slp";
		std::string current_name = LLTrace::BlockTimer::sLogName + ".slp";
		std::string report_name = LLTrace::BlockTimer::sLogName + "_report.csv";

		LLFastTimerView::doAnalysis(
			gDirUtilp->getExpandedFilename(LL_PATH_LOGS, baseline_name),
			gDirUtilp->getExpandedFilename(LL_PATH_LOGS, current_name),
			gDirUtilp->getExpandedFilename(LL_PATH_LOGS, report_name));
	}

	SUBSYSTEM_CLEANUP(LLMetricPerformanceTesterBasic);

	LL_INFOS() << "Cleaning up Media and Textures" << LL_ENDL;

	//Note:
	//SUBSYSTEM_CLEANUP(LLViewerMedia) has to be put before gTextureList.shutdown()
	//because some new image might be generated during cleaning up media. --bao
	gTextureList.shutdown(); // shutdown again in case a callback added something
	LLUIImageList::getInstance()->cleanUp();

	SUBSYSTEM_CLEANUP(LLImage);
	SUBSYSTEM_CLEANUP(LLLFSThread);

	LL_INFOS() << "Misc Cleanup" << LL_ENDL;

	// [S24] set only by a confirmed factory reset quit
	bool doFactoryReset = mFactoryResetArmed;
	// S24: shader purge flag also read BEFORE settings cleanup - the control table is
	// wiped a few lines down (gSavedSettings.cleanup()), and a control constructed after
	// that point always gets its default value, never the user's actual setting.
	static LLCachedControl<bool> purge_shader_cache(gSavedSettings, "RenderPurgeShaderCacheOnExit", false);
	bool doPurgeShaderCache = purge_shader_cache;
	if (doFactoryReset)
	{
		LL_WARNS() << "========================================" << LL_ENDL;
		LL_WARNS() << "S24: FACTORY RESET FLAG DETECTED" << LL_ENDL;
		LL_WARNS() << "S24: Will pass to Ares sentinel..." << LL_ENDL;
		LL_WARNS() << "========================================" << LL_ENDL;
	}

	gSavedSettings.cleanup();
	LLUIColorTable::instance().clear();

	LLViewerAssetStatsFF::cleanup();

	if (doPurgeShaderCache)
	{
		LL_INFOS("ShaderCache") << "S24: Purging shader cache on exit (RenderPurgeShaderCacheOnExit enabled)" << LL_ENDL;
		LLViewerShaderMgr::purgeShaderCache();
	}

	// If we're exiting to launch an URL, do that here so the screen
	// is at the right resolution before we launch IE.
	if (!gLaunchFileOnQuit.empty())
	{
		LL_INFOS() << "Launch file on quit." << LL_ENDL;
#if LL_WINDOWS
		// Indicate an application is starting.
		SetCursor(LoadCursor(NULL, IDC_WAIT));
#endif

		// HACK: Attempt to wait until the screen res. switch is complete.
		ms_sleep(1000);

		LLWeb::loadURLExternal(gLaunchFileOnQuit, false);
		LL_INFOS() << "File launched." << LL_ENDL;
	}
	// make sure nothing uses applyProxySettings by this point.
	LL_INFOS() << "Cleaning up LLProxy." << LL_ENDL;
	SUBSYSTEM_CLEANUP(LLProxy);

	// S24: pass the factory-reset flag captured earlier, before
	// gSavedSettings.cleanup() destroyed it.
	AresWin32::RunFinalSweep(false, doFactoryReset); // S24: also kills stray SLPlugin processes
	LL_WARNS() << "All subsystems killed" << LL_ENDL;
	Sleep(250); // Give the LOGS time to catch up! Kirstens closes down in 3 seconds!!

	LLCore::LLHttp::cleanup();

	LLInventoryModel::waitForPendingCacheWrites();

	LL::GLTFSceneManager::deleteSingleton();
	LLEnvironment::deleteSingleton();
	LLSelectMgr::deleteSingleton();
	LLViewerStatsRecorder::deleteSingleton();
	LLViewerEventRecorder::deleteSingleton();
	LLWorld::deleteSingleton();
	LLVoiceClient::deleteSingleton();
	LLUI::deleteSingleton();

	// It's not at first obvious where, in this long sequence, a generic cleanup
	// call OUGHT to go. So let's say this: as we migrate cleanup from
	// explicit hand-placed calls into the generic mechanism, eventually
	// all cleanup will get subsumed into the generic call. So the calls you
	// still see above are calls that MUST happen before the generic cleanup
	// kicks in.

	// S24: must happen before LLSingletonBase::deleteAll() just below, which
	// destroys the KVRAMCache singleton itself - this is the latest safe point
	// to wait for the shutdown flush (kicked off back in requestQuit()) and do
	// its final clearAll(). Still lands after RunFinalSweep() and the explicit
	// subsystem teardowns above, so the flush gets the benefit of a mostly-quiet
	// shutdown sequence, not just whatever time elapsed before KVRAMCache::shutdown().
	if (KVRAMCache::instanceExists())
	{
		KVRAMCache::getInstance()->finishShutdownFlush();
	}

	// This calls every remaining LLSingleton's cleanupSingleton() and
	// deleteSingleton() methods.
	LLSingletonBase::deleteAll();

	LL_INFOS() << "Goodbye!" << LL_ENDL;

	removeDumpDir();

	// Explicit final step: the process ends here on every normal exit, so the
	// self-kill is logged (ARES_SELF_TERMINATE) and not hidden in a sweep pass.
	AresWin32::TerminateSelf(0);
	return 0;
}

void LLAppViewer::initGeneralThread()
{
	if (mGeneralThreadPool)
	{
		return;
	}

	mGeneralThreadPool = new LL::ThreadPool("General", 3);
	mGeneralThreadPool->start();
}

// S24: dedicated worker pool for future CPU-only work, kept separate from
// sImageDecodeThread/gMeshRepo's thread so it never contends with texture
// decode or mesh loading. A small fixed width (not ImageDecode's
// cores-based formula) is deliberate for the same reason. Respects a
// "DXPool" key in the ThreadPoolSizes LLSD setting automatically
// (ThreadPoolBase's constructor does the lookup - see threadpool.h), same
// as every other named ThreadPool - no override wiring needed here.
//
// SAFETY CONTRACT: work posted to this pool's queue
// (LL::WorkQueue::getInstance("DXPool")->post(...), the same idiom used for
// "General"/"mainloop" elsewhere in this codebase) must be pure CPU
// computation only. NEVER call into D3D11/GL directly from work running
// here - DXPipeline::markMoved()/markRebuild() and friends are confirmed NOT
// thread-safe (raw, unlocked container pushes) without going through the
// sTLSDeferredPipelineMarks staging guard (see LLDeferredPipelineMarks in pipeline.h).
// Stage results into task-local data and hand them back to the main thread
// (e.g. via LL::WorkQueue::getInstance("mainloop")) for serial application.
//
// Not yet wired to any actual work - the pool exists and runs, unused,
// until the idleUpdate() parallelization design itself is built.
void LLAppViewer::initDXPool()
{
	if (mDXPool)
	{
		return;
	}

	mDXPool = new LL::ThreadPool("DXPool", 3);
	mDXPool->start();
}

namespace
{
	// KRLV_TOUCHPOINT support: @setenv_<setting>=force / @getenv_<setting>
	// name<->LLSettingsSky field translation - see
	// krlvviewercontrol.cpp's file header for the full research behind
	// every mapping/approximation below, and krlv/README.md's Viewer
	// Control section. Lives here (not krlv/) because krlv/ cannot link
	// llsettingssky.h/llenvironment.h.

	// Plain Second Life platform azimuth/altitude <-> direction-vector
	// geometry - reimplemented locally (not borrowed from RLV/RLVa; this
	// is the same math llsettingssky.cpp's own anonymous-namespace
	// convert_azimuth_and_altitude_to_quat() uses for its legacy
	// east_angle/sun_angle import, reimplemented independently since
	// that function is private to that file).
	LLQuaternion krlv_azimuth_altitude_to_quat(F32 azimuth, F32 altitude)
	{
		F32 sinTheta = sin(azimuth);
		F32 cosTheta = cos(azimuth);
		F32 sinPhi = sin(altitude);
		F32 cosPhi = cos(altitude);

		LLVector3 dir;
		dir.mV[0] = cosTheta * cosPhi;
		dir.mV[1] = sinTheta * cosPhi;
		dir.mV[2] = sinPhi;

		LLVector3 axis = LLVector3::x_axis % dir;
		axis.normalize();
		F32 angle = acos(LLVector3::x_axis * dir);

		LLQuaternion quat;
		quat.setAngleAxis(angle, axis);
		return quat;
	}

	// Inverse of the above - decomposes a live sun/moon rotation back
	// into azimuth/altitude, used when only one of @setenv_eastangle/
	// @setenv_sunmoonposition has been forced (the other is read from
	// whatever the sky's CURRENT sun rotation already is, not a
	// fabricated default).
	void krlv_quat_to_azimuth_altitude(const LLQuaternion& quat, F32& outAzimuth, F32& outAltitude)
	{
		LLVector3 dir = LLVector3::x_axis * quat;
		outAltitude = asin(llclamp(dir.mV[2], -1.f, 1.f));
		outAzimuth = atan2(dir.mV[1], dir.mV[0]);
	}

	// Read-modify-write helper for the ~7 legacy parameter families that
	// pack 3 independent values into one LLColor3 (r/g/b colours AND the
	// x/y/density cloud-position fields alike - both are plain 3-float
	// LLColor3 on LLSettingsSky).
	void krlv_apply_triple(LLColor3& triple, const std::map<std::string, F32>& params,
		const char* name0, const char* name1, const char* name2)
	{
		auto it0 = params.find(name0);
		if (it0 != params.end()) triple.mV[0] = it0->second;
		auto it1 = params.find(name1);
		if (it1 != params.end()) triple.mV[1] = it1->second;
		auto it2 = params.find(name2);
		if (it2 != params.end()) triple.mV[2] = it2->second;
	}

	bool krlv_has_any(const std::map<std::string, F32>& params,
		const char* name0, const char* name1, const char* name2)
	{
		return params.count(name0) || params.count(name1) || params.count(name2);
	}

	void krlv_apply_forced_environment(const std::map<std::string, F32>& params)
	{
		if (!LLEnvironment::instanceExists())
		{
			return;
		}

		LLSettingsSky::ptr_t liveSky = LLEnvironment::instance().getCurrentSky();
		LLSettingsWater::ptr_t liveWater = LLEnvironment::instance().getCurrentWater();
		if (!liveSky)
		{
			return;
		}

		LLSettingsSky::ptr_t sky = std::static_pointer_cast<LLSettingsSky>(liveSky->buildDerivedClone());
		if (!sky)
		{
			return;
		}

		auto has = [&params](const char* name) { return params.count(name) != 0; };
		auto val = [&params](const char* name) { return params.at(name); };

		// Direct scalars.
		if (has("scenegamma")) sky->setGamma(val("scenegamma"));
		if (has("starbrightness")) sky->setStarBrightness(val("starbrightness") * 250.f);
		if (has("densitymultiplier")) sky->setDensityMultiplier(val("densitymultiplier"));
		if (has("distancemultiplier")) sky->setDistanceMultiplier(val("distancemultiplier"));
		if (has("hazedensity")) sky->setHazeDensity(val("hazedensity"));
		if (has("hazehorizon")) sky->setHazeHorizon(val("hazehorizon"));
		if (has("maxaltitude")) sky->setMaxY(val("maxaltitude"));
		if (has("cloudscale")) sky->setCloudScale(val("cloudscale"));
		if (has("cloudcoverage")) sky->setCloudShadow(val("cloudcoverage"));

		// Colour triples - confirmed legacy-haze fields (ambient/
		// bluedensity/bluehorizon) plus cloudcolor/sunmooncolor.
		if (krlv_has_any(params, "ambientr", "ambientg", "ambientb"))
		{
			LLColor3 c = sky->getAmbientColor();
			krlv_apply_triple(c, params, "ambientr", "ambientg", "ambientb");
			sky->setAmbientColor(c);
		}
		if (krlv_has_any(params, "bluedensityr", "bluedensityg", "bluedensityb"))
		{
			LLColor3 c = sky->getBlueDensity();
			krlv_apply_triple(c, params, "bluedensityr", "bluedensityg", "bluedensityb");
			sky->setBlueDensity(c);
		}
		if (krlv_has_any(params, "bluehorizonr", "bluehorizong", "bluehorizonb"))
		{
			LLColor3 c = sky->getBlueHorizon();
			krlv_apply_triple(c, params, "bluehorizonr", "bluehorizong", "bluehorizonb");
			sky->setBlueHorizon(c);
		}
		if (krlv_has_any(params, "cloudcolorr", "cloudcolorg", "cloudcolorb"))
		{
			LLColor3 c = sky->getCloudColor();
			krlv_apply_triple(c, params, "cloudcolorr", "cloudcolorg", "cloudcolorb");
			sky->setCloudColor(c);
		}
		if (krlv_has_any(params, "sunmooncolorr", "sunmooncolorg", "sunmooncolorb"))
		{
			LLColor3 c = sky->getSunlightColor();
			krlv_apply_triple(c, params, "sunmooncolorr", "sunmooncolorg", "sunmooncolorb");
			sky->setSunlightColor(c);
		}

		// Cloud position/density triples.
		if (krlv_has_any(params, "cloudx", "cloudy", "cloudd"))
		{
			LLColor3 c = sky->getCloudPosDensity1();
			krlv_apply_triple(c, params, "cloudx", "cloudy", "cloudd");
			sky->setCloudPosDensity1(c);
		}
		if (krlv_has_any(params, "clouddetailx", "clouddetaily", "clouddetaild"))
		{
			LLColor3 c = sky->getCloudPosDensity2();
			krlv_apply_triple(c, params, "clouddetailx", "clouddetaily", "clouddetaild");
			sky->setCloudPosDensity2(c);
		}

		// Cloud scroll - same -10 legacy offset translateLegacySettings()
		// itself applies when importing old Windlight assets
		// (llsettingssky.cpp) - see krlvviewercontrol.cpp's file header
		// for the documented range discrepancy this resolves.
		if (has("cloudscrollx")) sky->setCloudScrollRateX(val("cloudscrollx") - 10.f);
		if (has("cloudscrolly")) sky->setCloudScrollRateY(val("cloudscrolly") - 10.f);

		// Glow - documented approximation (direct, unscaled passthrough;
		// no packing formula found anywhere in this codebase's history -
		// see krlvviewercontrol.cpp's file header).
		if (has("sunglowsize") || has("sunglowfocus"))
		{
			LLColor3 glow = sky->getGlow();
			if (has("sunglowsize")) glow.mV[0] = val("sunglowsize");
			if (has("sunglowfocus")) glow.mV[2] = val("sunglowfocus");
			sky->setGlow(glow);
		}

		// Sun/moon rotation - eastangle/sunmoonposition (RLV's spec names
		// for this codebase's own internal east_angle/sun_angle legacy
		// keys) and the "daytime" approximation both feed the same
		// quaternion conversion, so they're handled together. Formula
		// (azimuth = -east_angle, altitude = sun_angle, moon diametrically
		// opposed) matches llsettingssky.cpp's own translateLegacySettings()
		// exactly. Whichever of azimuth/altitude wasn't explicitly forced
		// is decomposed from the sky's OWN current sun rotation, not a
		// fabricated default.
		bool hasEastAngle = has("eastangle");
		bool hasSunMoonPosition = has("sunmoonposition");
		bool hasDaytime = has("daytime");
		if (hasEastAngle || hasSunMoonPosition || hasDaytime)
		{
			F32 curAzimuth = 0.f;
			F32 curAltitude = 0.f;
			krlv_quat_to_azimuth_altitude(sky->getSunRotation(), curAzimuth, curAltitude);

			F32 azimuth = hasEastAngle ? -val("eastangle") : curAzimuth;
			F32 altitude = hasSunMoonPosition ? val("sunmoonposition") : curAltitude;

			if (hasDaytime)
			{
				// Approximation: sine arc on altitude only (azimuth left
				// untouched), calibrated to the spec's own unambiguous
				// sunrise=0.25/sunset=0.75 horizon-crossing anchors - see
				// krlvviewercontrol.cpp's file header for the documented
				// divergence from the spec's stated midday=0.567 (this
				// model peaks at 0.5).
				const F32 daytime = val("daytime");
				altitude = sin(F_TWO_PI * (daytime - 0.25f)) * (F_PI * 0.5f);
			}

			LLQuaternion sunQuat = krlv_azimuth_altitude_to_quat(azimuth, altitude);
			LLQuaternion moonQuat = krlv_azimuth_altitude_to_quat(azimuth + F_PI, -altitude);
			sky->setSunRotation(sunQuat);
			sky->setMoonRotation(moonQuat);
		}

		LLEnvironment::instance().setEnvironment(LLEnvironment::ENV_LOCAL, sky, liveWater);
		LLEnvironment::instance().setSelectedEnvironment(LLEnvironment::ENV_LOCAL, LLEnvironment::TRANSITION_INSTANT);
	}

	// GET side of the same table - read-only, so expressed as a lookup
	// table rather than mirrored if-chains. "eastangle"/"sunmoonposition"/
	// "daytime" are deliberately NOT included: reading them back exactly
	// would require inverting the SAME approximation above, which is more
	// likely to confuse than help - @getenv_ for those 3 simply gets no
	// reply, the same as any other genuinely unanswerable query.
	bool krlv_get_live_environment_setting(const std::string& settingName, F32& outValue)
	{
		if (!LLEnvironment::instanceExists())
		{
			return false;
		}
		LLSettingsSky::ptr_t sky = LLEnvironment::instance().getCurrentSky();
		if (!sky)
		{
			return false;
		}

		static const std::map<std::string, std::function<F32(const LLSettingsSky&)>> kGetters =
		{
			{ "scenegamma", [](const LLSettingsSky& s) { return s.getGamma(); } },
			{ "starbrightness", [](const LLSettingsSky& s) { return s.getStarBrightness() / 250.f; } },
			{ "densitymultiplier", [](const LLSettingsSky& s) { return s.getDensityMultiplier(); } },
			{ "distancemultiplier", [](const LLSettingsSky& s) { return s.getDistanceMultiplier(); } },
			{ "hazedensity", [](const LLSettingsSky& s) { return s.getHazeDensity(); } },
			{ "hazehorizon", [](const LLSettingsSky& s) { return s.getHazeHorizon(); } },
			{ "maxaltitude", [](const LLSettingsSky& s) { return s.getMaxY(); } },
			{ "cloudscale", [](const LLSettingsSky& s) { return s.getCloudScale(); } },
			{ "cloudcoverage", [](const LLSettingsSky& s) { return s.getCloudShadow(); } },
			{ "ambientr", [](const LLSettingsSky& s) { return s.getAmbientColor().mV[0]; } },
			{ "ambientg", [](const LLSettingsSky& s) { return s.getAmbientColor().mV[1]; } },
			{ "ambientb", [](const LLSettingsSky& s) { return s.getAmbientColor().mV[2]; } },
			{ "bluedensityr", [](const LLSettingsSky& s) { return s.getBlueDensity().mV[0]; } },
			{ "bluedensityg", [](const LLSettingsSky& s) { return s.getBlueDensity().mV[1]; } },
			{ "bluedensityb", [](const LLSettingsSky& s) { return s.getBlueDensity().mV[2]; } },
			{ "bluehorizonr", [](const LLSettingsSky& s) { return s.getBlueHorizon().mV[0]; } },
			{ "bluehorizong", [](const LLSettingsSky& s) { return s.getBlueHorizon().mV[1]; } },
			{ "bluehorizonb", [](const LLSettingsSky& s) { return s.getBlueHorizon().mV[2]; } },
			{ "cloudcolorr", [](const LLSettingsSky& s) { return s.getCloudColor().mV[0]; } },
			{ "cloudcolorg", [](const LLSettingsSky& s) { return s.getCloudColor().mV[1]; } },
			{ "cloudcolorb", [](const LLSettingsSky& s) { return s.getCloudColor().mV[2]; } },
			{ "sunmooncolorr", [](const LLSettingsSky& s) { return s.getSunlightColor().mV[0]; } },
			{ "sunmooncolorg", [](const LLSettingsSky& s) { return s.getSunlightColor().mV[1]; } },
			{ "sunmooncolorb", [](const LLSettingsSky& s) { return s.getSunlightColor().mV[2]; } },
			{ "cloudx", [](const LLSettingsSky& s) { return s.getCloudPosDensity1().mV[0]; } },
			{ "cloudy", [](const LLSettingsSky& s) { return s.getCloudPosDensity1().mV[1]; } },
			{ "cloudd", [](const LLSettingsSky& s) { return s.getCloudPosDensity1().mV[2]; } },
			{ "clouddetailx", [](const LLSettingsSky& s) { return s.getCloudPosDensity2().mV[0]; } },
			{ "clouddetaily", [](const LLSettingsSky& s) { return s.getCloudPosDensity2().mV[1]; } },
			{ "clouddetaild", [](const LLSettingsSky& s) { return s.getCloudPosDensity2().mV[2]; } },
			{ "cloudscrollx", [](const LLSettingsSky& s) { return s.getCloudScrollRate().mV[0] + 10.f; } },
			{ "cloudscrolly", [](const LLSettingsSky& s) { return s.getCloudScrollRate().mV[1] + 10.f; } },
			{ "sunglowsize", [](const LLSettingsSky& s) { return s.getGlow().mV[0]; } },
			{ "sunglowfocus", [](const LLSettingsSky& s) { return s.getGlow().mV[2]; } },
		};

		auto it = kGetters.find(settingName);
		if (it == kGetters.end())
		{
			return false;
		}
		outValue = it->second(*sky);
		return true;
	}
}

bool LLAppViewer::initThreads()
{
	static const bool enable_threads = true;

	LLImage::initClass(gSavedSettings.getBOOL("TextureNewByteRange"), gSavedSettings.getS32("TextureReverseByteRange"));

	LLLFSThread::initClass(enable_threads && true);

	//auto configure thread count
	LLSD threadCounts = gSavedSettings.getLLSD("ThreadPoolSizes");

	// get the number of concurrent threads that can run
	S32 cores = std::thread::hardware_concurrency();
	U32 max_cores = gSavedSettings.getU32("EmulateCoreCount");
	if (max_cores != 0)
	{
		cores = llmin(cores, (S32)max_cores);
	}

	U32 kvmax_cores = gSavedSettings.getU32("KVmax_cores");
	U32 kvmin_cores = gSavedSettings.getU32("KVmin_cores");
	U32 kvdefault_cores = gSavedSettings.getU32("KVdefault_cores");

	kvmax_cores = kvmax_cores == 0 ? 16 : kvmax_cores;
	kvmin_cores = kvmin_cores == 0 ? 2 : kvmin_cores;
	kvdefault_cores = kvdefault_cores == 0 ? 8 : kvdefault_cores;

	kvmin_cores = kvmin_cores > 0 ? kvmin_cores : 1;

	kvmax_cores = llmin(kvmax_cores, cores);
	kvdefault_cores = llmin(kvdefault_cores, cores);

	if (kvdefault_cores >= kvmax_cores)
	{
		kvdefault_cores = kvmax_cores - 1; // or any other value that makes sense in your context
	}

	// The viewer typically starts around 8 threads not including image decode,
	// so try to leave at least one core free

	S32 image_decode_count = llclamp(cores - kvdefault_cores, kvmin_cores, kvmax_cores);

	threadCounts["ImageDecode"] = image_decode_count;
	gSavedSettings.setLLSD("ThreadPoolSizes", threadCounts);

	// Image decoding
	LLAppViewer::sImageDecodeThread = new LLImageDecodeThread(enable_threads && true);
	LLAppViewer::sTextureCache = new LLTextureCache(enable_threads && true);
	LLAppViewer::sTextureFetch = new LLTextureFetch(LLAppViewer::getTextureCache(),
		enable_threads && true,
		app_metrics_qa_mode);

	// general task background thread
	LLAppViewer::instance()->initGeneralThread();

	// S24: dedicated CPU-only work pool - see initDXPool() for rationale.
	LLAppViewer::instance()->initDXPool();

	LLAppViewer::sPurgeDiskCacheThread = new LLPurgeDiskCacheThread();

	if (LLTrace::BlockTimer::sLog || LLTrace::BlockTimer::sMetricLog)
	{
		LLTrace::BlockTimer::setLogLock(new LLMutex());
		mFastTimerLogThread = new LLFastTimerLogThread(LLTrace::BlockTimer::sLogName);
		mFastTimerLogThread->start();
	}

	// Mesh streaming and caching
	gMeshRepo.init();

	LLFilePickerThread::initClass();
	LLDirPickerThread::initClass();

	// KRLV_TOUCHPOINT: brings the whole KRLV module to life - see
	// krlv/README.md. Everything else it needs (the chat intercept, the
	// console command) is inert until this has run.
	KRlvHandler::instance().init();

	// KRLV_TOUCHPOINT: lets KRLV's own idle-tick floater-gate enforcement
	// (registerFloaterGate(), krlvhandler.cpp) close a named floater
	// without krlv/ itself linking llui/dxrender/llimage just to reach
	// LLFloaterReg - see krlv/README.md and KRlvFloaterCloseRequest in
	// krlvhandler.h. Only reports true (a real closure worth logging) if
	// the floater was actually visible - findInstance() alone returns
	// non-null for an existing-but-hidden instance too.
	KRlvHandler::instance().setFloaterCloseHook([](const std::string& name) -> bool
	{
		// S24 : keyed floaters (previews) never match findInstance()'s default key
		// [S24] a popped-out floater counts as hidden: bring it back first so it is closed too
		LLFloaterPopoutManager::popInInstancesOf(name);
		return LLFloaterReg::closeVisibleInstances(name);
	});

	// KRLV_TOUCHPOINT: lets a KRLV force command (@setrot) command the
	// avatar to rotate, without krlv/ itself linking llagent.h (newview-
	// only) - see krlv/README.md and KRlvForceRotateRequest in
	// krlvhandler.h.
	KRlvHandler::instance().setForceRotateHook([](const LLVector3& lookAtDirection)
	{
		gAgent.resetAxes(lookAtDirection);
	});

	// KRLV_TOUCHPOINT: lets @adjustheight=force adjust the avatar's hover
	// offset, without krlv/ itself linking llvoavatarself.h/
	// llviewercontrol.h - see krlv/README.md and
	// KRlvForceAdjustHeightRequest in krlvhandler.h. Formula is a derived,
	// not spec-confirmed, reading of the command's own parameter names -
	// see krlvmovement.cpp's file header for the full reasoning. Only
	// writes the AvatarHoverOffsetZ setting, same as
	// LLFloaterHoverHeight::onFinalCommit() (llfloaterhoverheight.cpp) -
	// the already-wired handleAvatarHoverOffsetChanged() listener
	// (llviewercontrol.cpp) applies it via setHoverIfRegionEnabled(),
	// which also respects the region-enabled check a direct
	// setHoverOffset() call here would have bypassed.
	KRlvHandler::instance().setForceAdjustHeightHook([](F32 targetPelvisToFoot, F32 factor, F32 delta)
	{
		if (!isAgentAvatarValid())
		{
			return;
		}

		const F32 currentPelvisToFoot = gAgentAvatarp->getPelvisToFoot();
		const F32 hoverDelta = (targetPelvisToFoot - currentPelvisToFoot) * factor + delta;

		const F32 currentOffsetZ = gSavedPerAccountSettings.getF32("AvatarHoverOffsetZ");
		const F32 newOffsetZ = llclamp(currentOffsetZ + hoverDelta, MIN_HOVER_Z, MAX_HOVER_Z);

		gSavedPerAccountSettings.setF32("AvatarHoverOffsetZ", newOffsetZ);
	});

	// KRLV_TOUCHPOINT: lets @setcam_fov=force command the camera's FOV,
	// and @getcam_fov read it back live, without krlv/ itself linking
	// llviewercamera.h - see krlv/README.md and KRlvForceFovRequest/
	// KRlvGetFovRequest in krlvhandler.h.
	KRlvHandler::instance().setForceFovHook([](F32 fovRadians)
	{
		LLViewerCamera::getInstance()->setDefaultFOV(fovRadians);
	});
	KRlvHandler::instance().setGetFovHook([]() -> F32
	{
		return LLViewerCamera::getInstance()->getDefaultFOV();
	});

	// KRLV_TOUCHPOINT: lets @camdistmax=0/@camdistmin>0's Mouselook-forcing
	// side effects (krlvcamera.cpp's pollCamDist()) actually change/read the
	// camera mode without krlv/ itself linking llagentcamera.h - see
	// krlv/README.md and KRlvForceMouselookRequest/
	// KRlvGetMouselookStateRequest in krlvhandler.h.
	KRlvHandler::instance().setForceMouselookHook([](bool enterMouselook)
	{
		if (enterMouselook)
		{
			gAgentCamera.changeCameraToMouselook();
		}
		else
		{
			gAgentCamera.changeCameraToDefault();
		}
	});
	KRlvHandler::instance().setGetMouselookStateHook([]() -> bool
	{
		return gAgentCamera.cameraMouselook();
	});

	// KRLV_TOUCHPOINT: lets @tpto=force (global-coordinate syntax only)
	// command a teleport without krlv/ itself linking llagent.h - see
	// krlv/README.md and KRlvForceTeleportRequest in krlvhandler.h.
	KRlvHandler::instance().setForceTeleportHook([](const LLVector3d& posGlobal)
	{
		gAgent.teleportViaLocation(posGlobal);
	});

	// KRLV_TOUCHPOINT: lets @tpto=force's region-name+local-coordinates
	// syntax resolve a region name to a global position without krlv/
	// itself linking llworld.h/llviewerregion.h - see krlv/README.md and
	// KRlvResolveRegionPositionRequest in krlvhandler.h. Only searches
	// regions the viewer already knows about (current + loaded
	// neighbours) - a real, documented scope limit, not a bug.
	KRlvHandler::instance().setResolveRegionPositionHook([](const std::string& regionName, const LLVector3& localPos, LLVector3d& outGlobalPos) -> bool
	{
		for (LLViewerRegion* region : LLWorld::getInstance()->getRegionList())
		{
			if (region && LLStringUtil::compareInsensitive(region->getName(), regionName) == 0)
			{
				outGlobalPos = region->getOriginGlobal() + LLVector3d(localPos);
				return true;
			}
		}
		return false;
	});

	// KRLV_TOUCHPOINT: lets @sit:<UUID>=force / @unsit=force /
	// @sitground=force command sitting/standing, and @getsitid read the
	// current sit target, without krlv/ itself linking llagent.h/
	// llviewermenu.h - see krlv/README.md and the KRlvForceSit*/
	// KRlvGetSitIdRequest hooks in krlvhandler.h.
	KRlvHandler::instance().setForceSitHook([](const LLUUID& objectId)
	{
		handle_object_sit(objectId);
	});
	KRlvHandler::instance().setForceStandHook([]()
	{
		gAgent.standUp();
	});
	KRlvHandler::instance().setForceSitGroundHook([]()
	{
		gAgent.sitDown();
	});
	KRlvHandler::instance().setGetSitIdHook([]() -> LLUUID
	{
		if (isAgentAvatarValid() && gAgentAvatarp->isSitting() && gAgentAvatarp->getParent())
		{
			return ((LLViewerObject*)gAgentAvatarp->getParent())->getID();
		}
		return LLUUID::null;
	});

	// KRLV_TOUCHPOINT: lets @standtp poll sit-state and position every
	// idle tick without krlv/ itself linking llagent.h/llvoavatarself.h -
	// see krlv/README.md and KRlvGetAgentStateRequest in krlvhandler.h.
	KRlvHandler::instance().setGetAgentStateHook([](LLVector3d& outPositionGlobal) -> bool
	{
		outPositionGlobal = gAgent.getPositionGlobal();
		return isAgentAvatarValid() && gAgentAvatarp->isSitting();
	});

	// KRLV_TOUCHPOINT: lets @detach[:attachpt]=force / @remattach[...]=force
	// / @detachme=force force-detach an attachment (or, when the name
	// matches a wearable-type instead of an attachment point, force-remove
	// a clothing layer for @remoutfit:<part>=force) without krlv/ itself
	// linking llvoavatarself.h/llappearancemgr.h - see krlv/README.md and
	// KRlvForceDetachRequest in krlvhandler.h. Routes through
	// LLAppearanceMgr::removeItemsFromAvatar(), the same already-gated
	// chokepoint the ordinary (non-force) detach/remove paths use, so a
	// force command still honours an active restriction exactly like
	// @sit:<UUID>=force/@tpto=force already do for their own categories -
	// see cmd_0118's own spec text ("@clear,detachme=force") for why that
	// matters.
	KRlvHandler::instance().setForceDetachHook([](const LLUUID& sourceId, const std::string& attachPointName)
	{
		if (!isAgentAvatarValid())
		{
			return;
		}

		uuid_vec_t idsToRemove;

		if (attachPointName.empty())
		{
			LLViewerObject* object = gObjectList.findObject(sourceId);
			if (object)
			{
				idsToRemove.push_back(object->getAttachmentItemID());
			}
		}
		else
		{
			bool matchedPoint = false;
			for (const auto& entry : gAgentAvatarp->mAttachmentPoints)
			{
				LLViewerJointAttachment* attachment = entry.second;
				if (attachment && attachment->getName() == attachPointName)
				{
					matchedPoint = true;
					for (const auto& attachedObj : attachment->mAttachedObjects)
					{
						if (attachedObj)
						{
							idsToRemove.push_back(attachedObj->getAttachmentItemID());
						}
					}
					break;
				}
			}

			if (!matchedPoint)
			{
				// Not an attachment point - try it as a wearable-type
				// name instead (@remoutfit:<part>=force). Only the
				// base/first layer of a multi-layer type (jacket, ...)
				// is removed - a documented simplification, see
				// krlv/README.md.
				const LLWearableType::EType type = LLWearableType::getInstance()->typeNameToType(attachPointName);
				if (type != LLWearableType::WT_INVALID && type != LLWearableType::WT_NONE
					&& LLAgentWearables::selfHasWearable(type))
				{
					const LLUUID itemId = gAgentWearables.getWearableItemID(type, 0);
					if (itemId.notNull())
					{
						idsToRemove.push_back(itemId);
						matchedPoint = true;
					}
				}
			}

			if (!matchedPoint)
			{
				// KRLV_TOUCHPOINT: Shared Folders' @detach:<folder_name>=force
				// - the same command name, a completely different meaning
				// (empty a "#RLV" sub-folder rather than free an attach
				// point/wearable-type) - see krlvattachment.cpp's file
				// header and krlv/README.md for why this collision is
				// resolved here rather than as a second dispatch entry.
				const uuid_vec_t folderIds = KRlv::resolveDetachFolderContents(attachPointName);
				idsToRemove.insert(idsToRemove.end(), folderIds.begin(), folderIds.end());
			}
		}

		if (!idsToRemove.empty())
		{
			LLAppearanceMgr::instance().removeItemsFromAvatar(idsToRemove);
		}
	});

	// KRLV_TOUCHPOINT: bare "@remoutfit=force" (no part) - "removes
	// everything" per the real spec, except body parts (shape/skin/hair/
	// eyes - would leave an unrezzed avatar). Enumerates every worn
	// wearable directly rather than looping the attach-point/wearable-
	// type force-detach hook per type name, both to avoid its folder-name
	// fallback misfiring on any not-currently-worn type and because this
	// needs no attach-point-name string at all. Reuses
	// LLAppearanceMgr::removeItemsFromAvatar() - the same chokepoint
	// already gated per-item for @remoutfit[:part]=n and
	// @unsharedunwear/@sharedunwear, so those restrictions still apply
	// normally even under the bare "strip everything" form.
	KRlvHandler::instance().setForceStripHook([]()
	{
		if (!isAgentAvatarValid())
		{
			return;
		}
		uuid_vec_t idsToRemove;
		for (S32 i = 0; i < LLWearableType::WT_COUNT; ++i)
		{
			const LLWearableType::EType type = static_cast<LLWearableType::EType>(i);
			if (type == LLWearableType::WT_SHAPE || type == LLWearableType::WT_SKIN
				|| type == LLWearableType::WT_HAIR || type == LLWearableType::WT_EYES)
			{
				continue;
			}
			const U32 count = gAgentWearables.getWearableCount(type);
			for (U32 idx = 0; idx < count; ++idx)
			{
				const LLUUID itemId = gAgentWearables.getWearableItemID(type, idx);
				if (itemId.notNull())
				{
					idsToRemove.push_back(itemId);
				}
			}
		}
		if (!idsToRemove.empty())
		{
			LLAppearanceMgr::instance().removeItemsFromAvatar(idsToRemove);
		}
	});

	// KRLV_TOUCHPOINT: lets @getoutfit[:part]/@getattach[:attachpt] read
	// worn-clothing/attachment occupancy without krlv/ linking
	// llagentwearables.h/llvoavatarself.h - see krlvhandler.h's
	// KRlvGetOutfitLayersRequest/KRlvGetAttachPointsRequest.
	KRlvHandler::instance().setGetOutfitLayersHook([](const std::string& partName) -> std::string
	{
		if (!partName.empty())
		{
			const LLWearableType::EType type = LLWearableType::getInstance()->typeNameToType(partName);
			if (type == LLWearableType::WT_INVALID || type == LLWearableType::WT_NONE)
			{
				return std::string();
			}
			return LLAgentWearables::selfHasWearable(type) ? "1" : "0";
		}

		// KRLV: RLVa's documented fixed reply order (not LLWearableType's
		// own enum order) - universal has no spec position, appended past
		// the original 16 entries as an S24 extension.
		static const LLWearableType::EType kGetOutfitOrder[] = {
			LLWearableType::WT_GLOVES, LLWearableType::WT_JACKET, LLWearableType::WT_PANTS,
			LLWearableType::WT_SHIRT, LLWearableType::WT_SHOES, LLWearableType::WT_SKIRT,
			LLWearableType::WT_SOCKS, LLWearableType::WT_UNDERPANTS, LLWearableType::WT_UNDERSHIRT,
			LLWearableType::WT_SKIN, LLWearableType::WT_EYES, LLWearableType::WT_HAIR,
			LLWearableType::WT_SHAPE, LLWearableType::WT_ALPHA, LLWearableType::WT_TATTOO,
			LLWearableType::WT_PHYSICS, LLWearableType::WT_UNIVERSAL
		};
		std::string reply;
		for (LLWearableType::EType type : kGetOutfitOrder)
		{
			reply += LLAgentWearables::selfHasWearable(type) ? "1" : "0";
		}
		return reply;
	});
	KRlvHandler::instance().setGetAttachPointsHook([](const std::string& pointName) -> std::string
	{
		if (!isAgentAvatarValid())
		{
			return std::string();
		}

		if (!pointName.empty())
		{
			for (const auto& entry : gAgentAvatarp->mAttachmentPoints)
			{
				LLViewerJointAttachment* attachment = entry.second;
				if (attachment && attachment->getName() == pointName)
				{
					return (attachment->getNumObjects() > 0) ? "1" : "0";
				}
			}
			return std::string();
		}

		// KRLV: RLVa's documented reply format for the no-point form
		// starts with a literal '0' for point index 0 ("none", not a
		// real attachable point), THEN one digit per real attachment
		// point in order by its ATTACH_* macro value counting from 1.
		// mAttachmentPoints is a std::map<S32,...> keyed by that same
		// numeric point id (avatar_lad.xml's id= attribute), so its own
		// ascending iteration already matches - the only thing missing
		// was the leading placeholder digit, which shifted every real
		// point's digit left by one position relative to what
		// RLVa-aware scripts expect.
		std::string reply = "0";
		for (const auto& entry : gAgentAvatarp->mAttachmentPoints)
		{
			LLViewerJointAttachment* attachment = entry.second;
			reply += (attachment && attachment->getNumObjects() > 0) ? "1" : "0";
		}
		return reply;
	});

	// KRLV_TOUCHPOINT: lets @setgroup:<name>=force change the active
	// group, and @getgroup read it back live, without krlv/ itself
	// linking llagent.h/llgroupactions.h - see krlv/README.md and
	// KRlvForceSetGroupRequest/KRlvGetGroupNameRequest in krlvhandler.h.
	KRlvHandler::instance().setForceSetGroupHook([](const std::string& groupName)
	{
		if (groupName.empty())
		{
			return;
		}
		if (groupName == "none")
		{
			LLGroupActions::activate(LLUUID::null);
			return;
		}
		for (const LLGroupData& group : gAgent.mGroups)
		{
			if (group.mName == groupName)
			{
				LLGroupActions::activate(group.mID);
				return;
			}
		}
	});
	KRlvHandler::instance().setGetGroupNameHook([]() -> std::string
	{
		return gAgent.getGroupID().isNull() ? "none" : gAgent.getGroupName();
	});

	// KRLV_TOUCHPOINT: lets @setenv_<setting>=force (and its self-healing
	// idle-tick reapplication while @setenv is restricted) push a
	// patched clone of the LIVE current sky into ENV_LOCAL, without
	// krlv/ itself linking llenvironment.h/llsettingssky.h - see
	// krlv/README.md's Viewer Control section, krlvviewercontrol.cpp's
	// file header, and KRlvApplyForcedEnvironmentRequest/
	// KRlvGetLiveEnvironmentSettingRequest in krlvhandler.h. All name<->
	// field translation is the free functions defined just above
	// initThreads() in this file.
	KRlvHandler::instance().setApplyForcedEnvironmentHook(krlv_apply_forced_environment);
	KRlvHandler::instance().setGetLiveEnvironmentSettingHook(krlv_get_live_environment_setting);

	// KRLV_TOUCHPOINT: the general-purpose "send a plain text instant
	// message" primitive processInboundIM()'s manual command replies
	// (@version, @getblacklist) are built on - and the intended
	// foundation for a later owner-alert/tamper-notification feature,
	// not a one-off for just those two - without krlv/ itself linking
	// llinstantmessage.h/llagent.h. Mirrors LLIMModel::sendTypingState()/
	// sendLeaveSession()'s own low-level send (llimview.cpp) rather than
	// LLIMModel::sendMessage() - this deliberately does NOT create or
	// touch any visible IM session/history, matching the spec's "neither
	// the message nor the answer appears in the user's IM window"
	// KRLV integrity: HMAC-SHA256 for state-file signatures, supplied here because
	// the viewer already ships OpenSSL and krlv does not link it. Integrity only -
	// an authentication code, not encryption.
	KRlv::setHmacSha256Hook([](const std::string& key, const std::string& data) -> std::string
	{
		unsigned char digest[EVP_MAX_MD_SIZE];
		unsigned int length = 0;
		if (HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
			reinterpret_cast<const unsigned char*>(data.data()), data.size(), digest, &length) == nullptr)
		{
			return std::string();
		}
		std::string hex;
		char pair[3];
		for (unsigned int i = 0; i < length; ++i)
		{
			snprintf(pair, sizeof(pair), "%02x", digest[i]);
			hex += pair;
		}
		return hex;
	});

	// requirement for these commands. See KRlvSendImRequest in
	// krlvhandler.h and krlv/README.md's "IM subsystem" section.
	KRlvHandler::instance().setSendImHook([](const LLUUID& toId, const std::string& message)
	{
		std::string name;
		LLAgentUI::buildFullname(name);
		pack_instant_message(
			gMessageSystem,
			gAgent.getID(),
			false,
			gAgent.getSessionID(),
			toId,
			name,
			message);
		gAgent.sendReliableMessage();
	});

	// KRLV_TOUCHPOINT: Shared Folders' small family of data-fetching
	// hooks - almost everything this category needs (path parsing,
	// depth-first search, the whole folder-restriction scheme) is pure
	// krlv-internal code (krlvsharedfolders.cpp) built on these few
	// primitives, rather than one hook per command like every other
	// category - see krlv/README.md's Shared Folders section.
	//
	// [S24] The top-level "#RLV" folder. Looking it up must never create it: folder
	// lock checks run many times over, with KRLV off too, and each create before the
	// folder arrived made another one. Only the enabled idle tick asks for creation.
	KRlvHandler::instance().setGetSharedRootHook([]() -> LLUUID
	{
		return gInventory.isInventoryUsable() ? gInventory.findCategoryByName(KRLV_SHARED_ROOT_FOLDER) : LLUUID::null;
	});
	KRlvHandler::instance().setCreateSharedRootHook([]()
	{
		if (gInventory.isInventoryUsable() && gInventory.findCategoryByName(KRLV_SHARED_ROOT_FOLDER).isNull())
		{
			gInventory.createNewCategory(gInventory.getRootFolderID(), LLFolderType::FT_NONE, KRLV_SHARED_ROOT_FOLDER);
		}
	});

	// One level of a folder's children (categories AND items).
	KRlvHandler::instance().setListFolderHook([](const LLUUID& folderId) -> std::vector<KRlvInvEntry>
	{
		std::vector<KRlvInvEntry> result;
		if (folderId.isNull())
		{
			return result;
		}
		LLInventoryModel::cat_array_t* categories = nullptr;
		LLInventoryModel::item_array_t* items = nullptr;
		gInventory.getDirectDescendentsOf(folderId, categories, items);
		if (categories)
		{
			for (const auto& cat : *categories)
			{
				KRlvInvEntry entry;
				entry.id = cat->getUUID();
				entry.name = cat->getName();
				entry.isCategory = true;
				result.push_back(entry);
			}
		}
		if (items)
		{
			for (const auto& item : *items)
			{
				KRlvInvEntry entry;
				entry.id = item->getUUID();
				entry.name = item->getName();
				entry.isCategory = false;
				entry.isWorn = get_is_item_worn(item->getUUID());
				result.push_back(entry);
			}
		}
		return result;
	});

	// id -> its own name and its parent's id.
	KRlvHandler::instance().setGetParentHook([](const LLUUID& id, std::string& outSelfName, LLUUID& outParentId) -> bool
	{
		LLInventoryObject* obj = gInventory.getObject(id);
		if (!obj)
		{
			return false;
		}
		outSelfName = obj->getName();
		outParentId = obj->getParentUUID();
		return true;
	});

	// Attach-point name / clothing-layer name / literal UUID string
	// (an in-world attached object's id) -> the underlying WORN
	// inventory item's id.
	KRlvHandler::instance().setResolveWornHook([](const std::string& pointOrLayerOrUuid) -> LLUUID
	{
		if (pointOrLayerOrUuid.empty() || !isAgentAvatarValid())
		{
			return LLUUID::null;
		}

		for (const auto& entry : gAgentAvatarp->mAttachmentPoints)
		{
			LLViewerJointAttachment* attachment = entry.second;
			if (attachment && attachment->getName() == pointOrLayerOrUuid && attachment->getNumObjects() > 0)
			{
				LLViewerObject* obj = attachment->mAttachedObjects.front();
				if (obj)
				{
					return obj->getAttachmentItemID();
				}
			}
		}

		const LLWearableType::EType type = LLWearableType::getInstance()->typeNameToType(pointOrLayerOrUuid);
		if (type != LLWearableType::WT_INVALID && type != LLWearableType::WT_NONE
			&& LLAgentWearables::selfHasWearable(type))
		{
			return gAgentWearables.getWearableItemID(type, 0);
		}

		LLUUID asUuid;
		if (asUuid.set(pointOrLayerOrUuid, false) && asUuid.notNull())
		{
			LLViewerObject* object = gObjectList.findObject(asUuid);
			if (object)
			{
				return object->getAttachmentItemID();
			}
			return asUuid; // treat as a literal inventory item id
		}

		return LLUUID::null;
	});

	// KRLV_TOUCHPOINT: @getpathnew - same resolution as the hook above,
	// but ALL matches instead of just the first, since RLVa v2.1 lets
	// several objects share one attachment point (or clothing layer
	// index >0).
	KRlvHandler::instance().setResolveWornAllHook([](const std::string& pointOrLayerOrUuid) -> std::vector<LLUUID>
	{
		std::vector<LLUUID> result;
		if (pointOrLayerOrUuid.empty() || !isAgentAvatarValid())
		{
			return result;
		}

		for (const auto& entry : gAgentAvatarp->mAttachmentPoints)
		{
			LLViewerJointAttachment* attachment = entry.second;
			if (attachment && attachment->getName() == pointOrLayerOrUuid && attachment->getNumObjects() > 0)
			{
				for (const auto& obj : attachment->mAttachedObjects)
				{
					if (obj)
					{
						result.push_back(obj->getAttachmentItemID());
					}
				}
				return result;
			}
		}

		const LLWearableType::EType type = LLWearableType::getInstance()->typeNameToType(pointOrLayerOrUuid);
		if (type != LLWearableType::WT_INVALID && type != LLWearableType::WT_NONE)
		{
			const U32 count = gAgentWearables.getWearableCount(type);
			for (U32 idx = 0; idx < count; ++idx)
			{
				const LLUUID itemId = gAgentWearables.getWearableItemID(type, idx);
				if (itemId.notNull())
				{
					result.push_back(itemId);
				}
			}
			return result;
		}

		LLUUID asUuid;
		if (asUuid.set(pointOrLayerOrUuid, false) && asUuid.notNull())
		{
			LLViewerObject* object = gObjectList.findObject(asUuid);
			result.push_back(object ? object->getAttachmentItemID() : asUuid);
		}

		return result;
	});

	// True if `itemId` currently lives anywhere under "#RLV".
	KRlvHandler::instance().setIsSharedItemHook([](const LLUUID& itemId) -> bool
	{
		const LLUUID root = KRlvHandler::instance().requestGetSharedRoot();
		return root.notNull() && gInventory.isObjectDescendentOf(itemId, root);
	});

	// Batch wear/detach - one-line forwards to the already-gated
	// LLAppearanceMgr entry points (see krlv/README.md's Attachments
	// section for why calling these directly with a krlv-gathered id
	// list needs no new gating).
	KRlvHandler::instance().setForceWearBatchHook([](const std::vector<LLUUID>& itemIds, bool replace)
	{
		if (!itemIds.empty())
		{
			LLAppearanceMgr::instance().wearItemsOnAvatar(uuid_vec_t(itemIds.begin(), itemIds.end()), true, replace);
		}
	});
	KRlvHandler::instance().setForceDetachBatchHook([](const std::vector<LLUUID>& itemIds)
	{
		if (!itemIds.empty())
		{
			LLAppearanceMgr::instance().removeItemsFromAvatar(uuid_vec_t(itemIds.begin(), itemIds.end()));
		}
	});

	// *FIX: no error handling here!
	return true;
}

// Callback for all LL_ERROR calls
void errorCallback(LLError::ELevel level, const std::string& error_string)
{
	if (level == LLError::LEVEL_ERROR)
	{
#ifndef LL_RELEASE_FOR_DOWNLOAD
		std::string message = error_string +
			"\n\n\nThis is a developer-only notification!\nThis notification won't be present in Release for download build";
		OSMessageBox(message, LLTrans::getString("MBFatalError"), OSMB_OK);
#endif

		gDebugInfo["FatalMessage"] = error_string;
		// We're not already crashing -- we simply *intend* to crash. Since we
		// haven't actually trashed anything yet, we can afford to write the whole
		// static info file.
		LLAppViewer::instance()->writeDebugInfo();

		std::string error_marker_file = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, ERROR_MARKER_FILE_NAME);
		if (!LLAPRFile::isExist(error_marker_file, NULL, LL_APR_RB))
		{
			// If marker doesn't exist, create a marker with llerror code for next launch
			// otherwise don't override existing file
			LLAppViewer::instance()->createErrorMarker(LAST_EXEC_LLERROR_CRASH);
		}
	}
}

// Callback for LLError::LLUserWarningMsg
void errorHandler(const std::string& title_string, const std::string& message_string, S32 code)
{
	// message is going to hang viewer, create marker first
	switch (code)
	{
	case LLError::LLUserWarningMsg::ERROR_OTHER:
		LLAppViewer::instance()->createErrorMarker(LAST_EXEC_OTHER_CRASH);
		break;
	case LLError::LLUserWarningMsg::ERROR_BAD_ALLOC:
		LLAppViewer::instance()->createErrorMarker(LAST_EXEC_BAD_ALLOC);
		// When system run out of memory and errorHandler gets called from a thread,
		// main thread might keep going while OSMessageBox freezes the caller.
		// Todo: handle it better, but for now disconnect to avoid making things worse
		gDisconnected = true;
		break;
	case LLError::LLUserWarningMsg::ERROR_MISSING_FILES:
		LLAppViewer::instance()->createErrorMarker(LAST_EXEC_MISSING_FILES);
		break;
	default:
		break;
	}
	if (!message_string.empty())
	{
		OSMessageBox(message_string, title_string.empty() ? LLTrans::getString("MBFatalError") : title_string, OSMB_OK);
	}
}

void LLAppViewer::initLoggingAndGetLastDuration()
{
	//
	// Set up logging defaults for the viewer
	//
	LLError::initForApplication(gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "")
		, gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "")
	);
	LLError::addGenericRecorder(&errorCallback);
	//LLError::setTimeFunction(getRuntime);

	LLError::LLUserWarningMsg::setHandler(errorHandler);

	if (mSecondInstance)
	{
		LLFile::mkdir(gDirUtilp->getDumpLogsDirPath());

		LLUUID uid;
		uid.generate();
		LLError::logToFile(gDirUtilp->getDumpLogsDirPath(uid.asString() + ".log"));
	}
	else
	{
		// Remove the last ".old" log file.
		std::string old_log_file = gDirUtilp->getExpandedFilename(LL_PATH_LOGS,
			"KirstenS24-LOG.old");
		LLFile::remove(old_log_file);

		// Get name of the log file
		std::string log_file = gDirUtilp->getExpandedFilename(LL_PATH_LOGS,
			"KirstensS24-LOG.log");
		/*
		* Before touching any log files, compute the duration of the last run
		* by comparing the ctime of the previous start marker file with the ctime
		* of the last log file.
		*/
		std::string start_marker_file_name = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, START_MARKER_FILE_NAME);
		llstat start_marker_stat;
		llstat log_file_stat;
		std::ostringstream duration_log_stream; // can't log yet, so save any message for when we can below
		int start_stat_result = LLFile::stat(start_marker_file_name, &start_marker_stat);
		int log_stat_result = LLFile::stat(log_file, &log_file_stat);
		if (0 == start_stat_result && 0 == log_stat_result)
		{
			int elapsed_seconds = (int)(log_file_stat.st_ctime - start_marker_stat.st_ctime);
			// only report a last run time if the last viewer was the same version
			// because this stat will be counted against this version
			if (markerIsSameVersion(start_marker_file_name))
			{
				gLastExecDuration = elapsed_seconds;
			}
			else
			{
				duration_log_stream << "start marker from some other version; duration is not reported";
				gLastExecDuration = -1;
			}
		}
		else
		{
			// at least one of the LLFile::stat calls failed, so we can't compute the run time
			duration_log_stream << "duration stat failure; start: " << start_stat_result << " log: " << log_stat_result;
			gLastExecDuration = -1; // unknown
		}
		std::string duration_log_msg(duration_log_stream.str());

		// Create a new start marker file for comparison with log file time for the next run
		LLAPRFile start_marker_file;
		start_marker_file.open(start_marker_file_name, LL_APR_WB);
		if (start_marker_file.getFileHandle())
		{
			recordMarkerVersion(start_marker_file);
			start_marker_file.close();
		}

		// Rename current log file to ".old"
		LLFile::rename(log_file, old_log_file);

		// Set the log file to SecondLife.log
		LLError::logToFile(log_file);
		LL_INFOS() << "Started logging to " << log_file << LL_ENDL;
		if (!duration_log_msg.empty())
		{
			// Duration stat tracking for LL telemetry - missing marker files on first run or after cleanup is normal.
			// This is internal bookkeeping, not a user-actionable warning.
			LL_DEBUGS("MarkerFile") << duration_log_msg << LL_ENDL;
		}

		std::string user_data_path_cef_log = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "cef.log");
		if (gDirUtilp->fileExists(user_data_path_cef_log))
		{
			std::string user_data_path_cef_old = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "cef.old");
			LLFile::rename(user_data_path_cef_log, user_data_path_cef_old);
		}
	}
}

bool LLAppViewer::loadSettingsFromDirectory(const std::string& location_key,
	bool set_defaults)
{
	if (!mSettingsLocationList)
	{
		LL_ERRS() << "Invalid settings location list" << LL_ENDL;
	}

	for (const SettingsGroup& group : mSettingsLocationList->groups)
	{
		// skip settings groups that aren't the one we requested
		if (group.name() != location_key) continue;

		ELLPath path_index = (ELLPath)group.path_index();
		if (path_index <= LL_PATH_NONE || path_index >= LL_PATH_LAST)
		{
			LL_ERRS() << "Out of range path index in app_settings/settings_files.xml" << LL_ENDL;
			return false;
		}

		for (const SettingsFile& file : group.files)
		{
			LL_INFOS("Settings") << "Attempting to load settings for the group " << file.name()
				<< " - from location " << location_key << LL_ENDL;

			auto settings_group = LLControlGroup::getInstance(file.name);
			if (!settings_group)
			{
				LL_WARNS("Settings") << "No matching settings group for name " << file.name() << LL_ENDL;
				continue;
			}

			std::string full_settings_path;

			if (file.file_name_setting.isProvided()
				&& gSavedSettings.controlExists(file.file_name_setting()))
			{
				// try to find filename stored in file_name_setting control
				full_settings_path = gSavedSettings.getString(file.file_name_setting());
				if (full_settings_path.empty())
				{
					continue;
				}
				else if (!gDirUtilp->fileExists(full_settings_path)
					&& gDirUtilp->getDirName(full_settings_path).empty())
				{
					// S24: file_name_setting values (e.g. ClientSettingsFile) are
					// already-expanded absolute paths - only expand here if there's
					// no directory component of its own, else this doubles the
					// user_settings prefix on first run (settings.xml doesn't exist
					// yet) and produces an unopenable path.
					full_settings_path = gDirUtilp->getExpandedFilename((ELLPath)path_index, full_settings_path);
				}
			}
			else
			{
				// by default, use specified file name
				full_settings_path = gDirUtilp->getExpandedFilename((ELLPath)path_index, file.file_name());
			}

			// Be softer for files in the user's folders, user can't just reinstall those
			bool error_when_no_comment = !set_defaults && location_key != "User";

			if (settings_group->loadFromFile(full_settings_path, set_defaults, file.persistent, error_when_no_comment))
			{   // success!
				LL_INFOS("Settings") << "Loaded settings file " << full_settings_path << LL_ENDL;
			}
			else
			{	// failed to load
				if (file.required)
				{
					LLError::LLUserWarningMsg::showMissingFiles();
					LL_ERRS() << "Error: Cannot load required settings file from: " << full_settings_path << LL_ENDL;
					return false;
				}
				else
				{
					// only complain if we actually have a filename at this point
					if (!full_settings_path.empty())
					{
						LL_INFOS("Settings") << "Cannot load " << full_settings_path << " - No settings found." << LL_ENDL;
					}
				}
			}
		}
	}

	return true;
}

std::string LLAppViewer::getSettingsFilename(const std::string& location_key,
	const std::string& file)
{
	for (const SettingsGroup& group : mSettingsLocationList->groups)
	{
		if (group.name() == location_key)
		{
			for (const SettingsFile& settings_file : group.files)
			{
				if (settings_file.name() == file)
				{
					return settings_file.file_name;
				}
			}
		}
	}

	return std::string();
}

void LLAppViewer::loadColorSettings()
{
	LLUIColorTable::instance().loadFromSettings();
}

namespace
{
	void handleCommandLineError(LLControlGroupCLP& clp)
	{
		LL_WARNS() << "Error parsing command line options. Command Line options ignored." << LL_ENDL;

		LL_INFOS() << "Command line usage:\n" << clp << LL_ENDL;

		OSMessageBox(STRINGIZE(LLTrans::getString("MBCmdLineError") << clp.getErrorMessage()),
			LLStringUtil::null,
			OSMB_OK);
	}
} // anonymous namespace

// Set a named control temporarily for this session, as when set via the command line --set option.
// Name can be specified as "<control_group>.<control_name>", with default group being Global.
bool tempSetControl(const std::string& name, const std::string& value)
{
	std::string name_part;
	std::string group_part;
	LLControlVariable* control = NULL;

	// Name can be further split into ControlGroup.Name, with the default control group being Global
	size_t pos = name.find('.');
	if (pos != std::string::npos)
	{
		group_part = name.substr(0, pos);
		name_part = name.substr(pos + 1);
		LL_INFOS() << "Setting " << group_part << "." << name_part << " to " << value << LL_ENDL;
		auto g = LLControlGroup::getInstance(group_part);
		if (g) control = g->getControl(name_part);
	}
	else
	{
		LL_INFOS() << "Setting Global." << name << " to " << value << LL_ENDL;
		control = gSavedSettings.getControl(name);
	}

	if (control)
	{
		control->setValue(value, false);
		return true;
	}
	return false;
}

bool LLAppViewer::initConfiguration()
{
	//Load settings files list
	std::string settings_file_list = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "settings_files.xml");
	LLXMLNodePtr root;
	bool success = LLXMLNode::parseFile(settings_file_list, root, NULL);
	if (!success)
	{
		LL_WARNS() << "Cannot load default configuration file " << settings_file_list << LL_ENDL;
		LLError::LLUserWarningMsg::showMissingFiles();
		if (gDirUtilp->fileExists(settings_file_list))
		{
			LL_ERRS() << "Cannot load default configuration file settings_files.xml. "
				<< "Please reinstall viewer from https://secondlife.com/support/downloads/ "
				<< "and contact https://support.secondlife.com if issue persists after reinstall."
				<< LL_ENDL;
		}
		else
		{
			LL_ERRS() << "Default configuration file settings_files.xml not found. "
				<< "Please reinstall viewer from https://secondlife.com/support/downloads/ "
				<< "and contact https://support.secondlife.com if issue persists after reinstall."
				<< LL_ENDL;
		}
	}

	mSettingsLocationList = new SettingsFiles();

	LLXUIParser parser;
	parser.readXUI(root, *mSettingsLocationList, settings_file_list);

	if (!mSettingsLocationList->validateBlock())
	{
		LLError::LLUserWarningMsg::showMissingFiles();
		LL_ERRS() << "Invalid settings file list " << settings_file_list << LL_ENDL;
	}

	// The settings and command line parsing have a fragile
	// order-of-operation:
	// - load defaults from app_settings
	// - set procedural settings values
	// - read command line settings
	// - selectively apply settings needed to load user settings.
	// - load overrides from user_settings
	// - apply command line settings (to override the overrides)
	// - load per account settings (happens in llstartup

	// - load defaults
	bool set_defaults = true;
	if (!loadSettingsFromDirectory("Default", set_defaults))
	{
		OSMessageBox(
			"Unable to load default settings file. The installation may be corrupted.",
			LLStringUtil::null, OSMB_OK);
		LLAppViewer::instance()->createErrorMarker(LAST_EXEC_MISSING_FILES);
		return false;
	}

	initStrings(); // setup paths for LLTrans based on settings files only
	// - set procedural settings
	// Note: can't use LL_PATH_PER_SL_ACCOUNT for any of these since we haven't logged in yet
	gSavedSettings.setString("ClientSettingsFile",
		gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, getSettingsFilename("Default", "Global")));

#ifndef LL_RELEASE_FOR_DOWNLOAD
	// provide developer build only overrides for these control variables that are not
	// persisted to settings.xml
	if (LLControlVariable* c = gSavedSettings.getControl("AllowMultipleViewers"))
	{
		c->setValue(true, false);
	}

	gSavedSettings.setBOOL("QAMode", true);
#endif

	// - read command line settings.
	LLControlGroupCLP clp;
	std::string	cmd_line_config = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS,
		"cmd_line.xml");

	clp.configure(cmd_line_config, &gSavedSettings);

	if (!initParseCommandLine(clp))
	{
		handleCommandLineError(clp);
		return false;
	}

	// - selectively apply settings

	// If the user has specified a alternate settings file name.
	// Load	it now before loading the user_settings/settings.xml
	if (clp.hasOption("settings"))
	{
		std::string	user_settings_filename =
			gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS,
				clp.getOption("settings")[0]);
		gSavedSettings.setString("ClientSettingsFile", user_settings_filename);
		LL_INFOS("Settings") << "Using command line specified settings filename: "
			<< user_settings_filename << LL_ENDL;
	}

	// - load overrides from user_settings
	loadSettingsFromDirectory("User");

	if (gSavedSettings.getBOOL("FirstRunThisInstall"))
	{
		// Set firstrun flag to indicate that some further init actiona should be taken
		// like determining screen DPI value and so on
		mIsFirstRun = true;

		gSavedSettings.setBOOL("FirstRunThisInstall", false);
	}

	if (clp.hasOption("sessionsettings"))
	{
		std::string session_settings_filename = clp.getOption("sessionsettings")[0];
		gSavedSettings.setString("SessionSettingsFile", session_settings_filename);
		LL_INFOS("Settings") << "Using session settings filename: "
			<< session_settings_filename << LL_ENDL;
	}
	loadSettingsFromDirectory("Session");

	if (clp.hasOption("usersessionsettings"))
	{
		std::string user_session_settings_filename = clp.getOption("usersessionsettings")[0];
		gSavedSettings.setString("UserSessionSettingsFile", user_session_settings_filename);
		LL_INFOS("Settings") << "Using user session settings filename: "
			<< user_session_settings_filename << LL_ENDL;
	}
	loadSettingsFromDirectory("UserSession");

	// - apply command line settings
	if (!clp.notify())
	{
		handleCommandLineError(clp);
		return false;
	}

	// Register the core crash option as soon as we can
	// if we want gdb post-mortem on cores we need to be up and running
	// ASAP or we might miss init issue etc.
	if (gSavedSettings.getBOOL("DisableCrashLogger"))
	{
		LL_WARNS() << "Crashes will be handled by system, stack trace logs and crash logger are both disabled" << LL_ENDL;
		disableCrashlogger();
	}

	gNonInteractive = gSavedSettings.getBOOL("NonInteractive");
	// Handle initialization from settings.
	// Start up the debugging console before handling other options.
	if (gSavedSettings.getBOOL("ShowConsoleWindow") && !gNonInteractive)
	{
		initConsole();
	}

	if (clp.hasOption("help"))
	{
		std::ostringstream msg;
		msg << LLTrans::getString("MBCmdLineUsg") << "\n" << clp;
		LL_INFOS() << msg.str() << LL_ENDL;

		OSMessageBox(
			msg.str(),
			LLStringUtil::null,
			OSMB_OK);

		return false;
	}

	if (clp.hasOption("set"))
	{
		const LLCommandLineParser::token_vector_t& set_values = clp.getOption("set");
		if (0x1 & set_values.size())
		{
			LL_WARNS() << "Invalid '--set' parameter count." << LL_ENDL;
		}
		else
		{
			LLCommandLineParser::token_vector_t::const_iterator itr = set_values.begin();
			for (; itr != set_values.end(); ++itr)
			{
				const std::string& name = *itr;
				const std::string& value = *(++itr);
				if (!tempSetControl(name, value))
				{
					LL_WARNS() << "Failed --set " << name << ": setting name unknown." << LL_ENDL;
				}
			}
		}
	}

	if (clp.hasOption("logevents"))
	{
		LLViewerEventRecorder::instance().setEventLoggingOn();
	}

	std::string CmdLineChannel(gSavedSettings.getString("CmdLineChannel"));
	if (!CmdLineChannel.empty())
	{
		LLVersionInfo::instance().resetChannel(CmdLineChannel);
	}

	// If we have specified crash on startup, set the global so we'll trigger the crash at the right time
	gCrashOnStartup = gSavedSettings.getBOOL("CrashOnStartup");

	if (gSavedSettings.getBOOL("LogPerformance"))
	{
		LLTrace::BlockTimer::sLog = true;
		LLTrace::BlockTimer::sLogName = std::string("performance");
	}

	std::string test_name(gSavedSettings.getString("LogMetrics"));
	if (!test_name.empty())
	{
		LLTrace::BlockTimer::sMetricLog = true;
		// '--logmetrics' is specified with a named test metric argument so the data gathering is done only on that test
		// In the absence of argument, every metric would be gathered (makes for a rather slow run and hard to decipher report...)
		LL_INFOS() << "'--logmetrics' argument : " << test_name << LL_ENDL;
		LLTrace::BlockTimer::sLogName = test_name;
	}

	if (clp.hasOption("graphicslevel"))
	{
		// User explicitly requested --graphicslevel on the command line. We
		// expect this switch has already set RenderQualityPerformance. Check
		// that value for validity later.
		// Capture the requested value separately from the settings variable
		// because, if this is the first run, LLViewerWindow's constructor
		// will call LLFeatureManager::applyRecommendedSettings(), which
		// overwrites this settings variable!
		mForceGraphicsLevel = gSavedSettings.getU32("RenderQualityPerformance");
	}

	LLFastTimerView::sAnalyzePerformance = gSavedSettings.getBOOL("AnalyzePerformance");
	gAgentPilot.setReplaySession(gSavedSettings.getBOOL("ReplaySession"));

	if (gSavedSettings.getBOOL("DebugSession"))
	{
		DXDevice::sDebugDX = true;
		gValidateOctrees = true;
	}

	// S24 : only the default skin ships now; a settings file from before may still name a retired one
	if (gSavedSettings.getString("SkinCurrent") != "default")
	{
		gSavedSettings.setString("SkinCurrent", "default");
	}

	const LLControlVariable* skinfolder = gSavedSettings.getControl("SkinCurrent");
	if (skinfolder && LLStringUtil::null != skinfolder->getValue().asString())
	{
		// Examining "Language" may not suffice -- see LLUI::getLanguage()
		// logic. Unfortunately LLUI::getLanguage() doesn't yet do us much
		// good because we haven't yet called LLUI::initClass().
		gDirUtilp->setSkinFolder(skinfolder->getValue().asString(),
			gSavedSettings.getString("Language"));
	}

	if (gNonInteractive)
	{
		tempSetControl("AllowMultipleViewers", "true");
		tempSetControl("SLURLPassToOtherInstance", "false");
		tempSetControl("RenderWater", "false");
		tempSetControl("FlyingAtExit", "false");
		tempSetControl("WindowWidth", "1024");
		tempSetControl("WindowHeight", "200");
		LLError::setEnabledLogTypesMask(0);
		llassert_always(!gSavedSettings.getBOOL("SLURLPassToOtherInstance"));
	}

	// Handle slurl use. NOTE: Don't let SL-55321 reappear.
	// This initial-SLURL logic, up through the call to
	// sendURLToOtherInstance(), must precede LLSplashScreen::show() --
	// because if sendURLToOtherInstance() succeeds, we take a fast exit,
	// SKIPPING the splash screen and everything else.

	// *FIX: This init code should be made more robust to prevent
	// the issue SL-55321 from returning. One thought is to allow
	// only select options to be set from command line when a slurl
	// is specified. More work on the settings system is needed to
	// achieve this. For now...

	// *NOTE:Mani The command line parser parses tokens and is
	// setup to bail after parsing the '--url' option or the
	// first option specified without a '--option' flag (or
	// any other option that uses the 'last_option' setting -
	// see LLControlGroupCLP::configure())

	// What can happen is that someone can use IE (or potentially
	// other browsers) and do the rough equivalent of command
	// injection and steal passwords. Phoenix. SL-55321

	std::string starting_location;

	std::string cmd_line_login_location(gSavedSettings.getString("CmdLineLoginLocation"));
	if (!cmd_line_login_location.empty())
	{
		starting_location = cmd_line_login_location;
	}
	else
	{
		std::string default_login_location(gSavedSettings.getString("DefaultLoginLocation"));
		if (!default_login_location.empty())
		{
			starting_location = default_login_location;
		}
	}

	LLSLURL start_slurl;
	if (!starting_location.empty())
	{
		start_slurl = starting_location;
		LLStartUp::setStartSLURL(start_slurl);
		if (start_slurl.getType() == LLSLURL::LOCATION)
		{
			LLGridManager::getInstance()->setGridChoice(start_slurl.getGrid());
		}
	}

	// NextLoginLocation is set as a side effect of LLStartUp::setStartSLURL()
	std::string nextLoginLocation = gSavedSettings.getString("NextLoginLocation");
	if (!nextLoginLocation.empty())
	{
		LL_DEBUGS("AppInit") << "set start from NextLoginLocation: " << nextLoginLocation << LL_ENDL;
		LLStartUp::setStartSLURL(LLSLURL(nextLoginLocation));
	}
	else if ((clp.hasOption("login") || clp.hasOption("autologin"))
		&& gSavedSettings.getString("CmdLineLoginLocation").empty())
	{
		// If automatic login from command line with --login switch
		// init StartSLURL location.
		std::string start_slurl_setting = gSavedSettings.getString("LoginLocation");
		LL_DEBUGS("AppInit") << "start slurl setting '" << start_slurl_setting << "'" << LL_ENDL;
		LLStartUp::setStartSLURL(LLSLURL(start_slurl_setting));
	}
	else
	{
		// the login location will be set by the login panel (see LLPanelLogin)
	}

	//RN: if we received a URL, hand it off to the existing instance.
	// don't call anotherInstanceRunning() when doing URL handoff, as
	// it relies on checking a marker file which will not work when running
	// out of different directories

	if (start_slurl.isValid() &&
		(gSavedSettings.getBOOL("SLURLPassToOtherInstance")))
	{
		if (sendURLToOtherInstance(start_slurl.getSLURLString()))
		{
			// successfully handed off URL to existing instance, exit
			return false;
		}
	}

	// Display splash screen.  Must be after above check for previous
	// crash as this dialog is always frontmost.
	std::string splash_msg;
	LLStringUtil::format_map_t args;
	args["[APP_NAME]"] = LLTrans::getString("SECOND_LIFE");
	splash_msg = LLTrans::getString("StartupLoading", args);
	LLSplashScreen::show();
	LLSplashScreen::update(splash_msg);

	//LLVolumeMgr::initClass();
	LLVolumeMgr* volume_manager = new LLVolumeMgr();
	volume_manager->useMutex();	// LLApp and LLMutex magic must be manually enabled
	LLPrimitive::setVolumeManager(volume_manager);

	// Note: this is where we used to initialize gFeatureManagerp.

	gStartTime = totalTime();

	//
	// Set the name of the window
	//
	gWindowTitle = LLTrans::getString("APP_NAME");
#if LL_DEBUG
	gWindowTitle += std::string(" [DEBUG]");
#endif
	{
		const LLVersionInfo& version = LLVersionInfo::instance();
		gArgs = "(" + std::to_string(version.getPatch()) + ") - " + version.getCodename();
		gWindowTitle += std::string(" ") + gArgs;
	}
	LLStringUtil::truncate(gWindowTitle, 255);

	//
	// Check for another instance of the app running
	// This happens AFTER LLSplashScreen::show(). That may or may not be
	// important.
	//
	if (mSecondInstance && !gSavedSettings.getBOOL("AllowMultipleViewers"))
	{
		OSMessageBox(
			LLTrans::getString("MBAlreadyRunning"),
			LLStringUtil::null,
			OSMB_OK);
		return false;
	}

	if (mSecondInstance)
	{
		// This is the second instance of SL. Mute voice,
		// but make sure the setting is *not* persisted.
		// Also see LLVivoxVoiceClient::voiceEnabled()
		LLControlVariable* enable_voice = gSavedSettings.getControl("EnableVoiceChat");
		if (enable_voice)
		{
			const bool DO_NOT_PERSIST = false;
			enable_voice->setValue(LLSD(false), DO_NOT_PERSIST);
		}
	}

	gLastRunVersion = gSavedSettings.getString("LastRunVersion");

	loadColorSettings();

	// S24: must run after loadColorSettings() - snapshots the skin-authored color table before
	// applying any saved RenderUIHueShift* values, see lluihueshift.h.
	LLUIHueShift::init();
	kvtheme::enable();
	kvframemenu::install();    // [S24] drawn window frames
	// [S24] drawn buttons take the theme's accent and ground; Match Skin uses the skin's emphasis colour
	kvbutton::setThemeFunc([](LLColor4& accent, LLColor4& ground)
	{
		LLColor4 second;
		if (!kvtheme::accents(accent, second)) { accent = LLUIColorTable::instance().getColor("EmphasisColor").get(); }
		ground = kvtheme::color(kvtheme::R_GROUND);
	});

	// Let anyone else who cares know that we've populated our settings
	// variables.
	for (const auto& key : LLControlGroup::key_snapshot())
	{
		// For each named instance of LLControlGroup, send an event saying
		// we've initialized an LLControlGroup instance by that name.
		LLEventPumps::instance().obtain("LLControlGroup").post(LLSDMap("init", key));
	}

	LLError::LLUserWarningMsg::setOutOfMemoryStrings(LLTrans::getString("MBOutOfMemoryTitle"), LLTrans::getString("MBOutOfMemoryErr"));

	return true; // Config was successful.
}

// The following logic is replicated in initConfiguration() (to be able to get
// some initial strings before we've finished initializing enough to know the
// current language) and also in init() (to initialize for real). Somehow it
// keeps growing, necessitating a method all its own.
void LLAppViewer::initStrings()
{
	std::string strings_file = "strings.xml";
	std::string strings_path_full = gDirUtilp->findSkinnedFilenameBaseLang(LLDir::XUI, strings_file);
	if (strings_path_full.empty() || !LLFile::isfile(strings_path_full))
	{
		std::string crash_reason;
		if (strings_path_full.empty())
		{
			crash_reason = "The file '" + strings_file + "' is not found";
		}
		else
		{
			llstat st;
			int rc = LLFile::stat(strings_path_full, &st);
			if (rc != 0)
			{
				crash_reason = "The file '" + strings_path_full + "' failed to get status. Error code: " + std::to_string(rc);
			}
			else if (S_ISDIR(st.st_mode))
			{
				crash_reason = "The filename '" + strings_path_full + "' is a directory name";
			}
			else
			{
				crash_reason = "The filename '" + strings_path_full + "' doesn't seem to be a regular file name";
			}
		}

		// initial check to make sure files are there failed
		gDirUtilp->dumpCurrentDirectories(LLError::LEVEL_WARN);
		LLError::LLUserWarningMsg::showMissingFiles();
		LL_ERRS() << "Viewer failed to open some of localization and UI files."
			<< " " << crash_reason << "." << LL_ENDL;
	}
	LLTransUtil::parseStrings(strings_file, default_trans_args);
	LLTransUtil::parseLanguageStrings("language_settings.xml");

	// parseStrings() sets up the LLTrans substitution table. Add this one item.
	LLTrans::setDefaultArg("[sourceid]", gSavedSettings.getString("sourceid"));

	// Now that we've set "[sourceid]", have to go back through
	// default_trans_args and reinitialize all those other keys because some
	// of them, in turn, reference "[sourceid]".
	for (const std::string& key : default_trans_args)
	{
		std::string brackets(key), nobrackets(key);
		// Invalid to inspect key[0] if key is empty(). But then, the entire
		// body of this loop is pointless if key is empty().
		if (key.empty())
			continue;

		if (key[0] != '[')
		{
			// key was passed without brackets. That means that 'nobrackets'
			// is correct but 'brackets' is not.
			brackets = STRINGIZE('[' << brackets << ']');
		}
		else
		{
			// key was passed with brackets. That means that 'brackets' is
			// correct but 'nobrackets' is not. Erase the left bracket.
			nobrackets.erase(0, 1);
			std::string::size_type length(nobrackets.length());
			if (length && nobrackets[length - 1] == ']')
			{
				nobrackets.erase(length - 1);
			}
		}
		// Calling LLTrans::getString() is what embeds the other default
		// translation strings into this one.
		LLTrans::setDefaultArg(brackets, LLTrans::getString(nobrackets));
	}
}

bool LLAppViewer::meetsRequirementsForMaximizedStart()
{
	bool maximizedOk = (gSysMemory.getPhysicalMemoryKB() >= U32Gigabytes(1));

	return maximizedOk;
}

// virtual
void LLAppViewer::sendOutOfDiskSpaceNotification()
{
	LL_WARNS() << "Out of disk space notification requested" << LL_ENDL;
	LLNotificationsUtil::add("OutOfDiskSpace");
}

bool LLAppViewer::initWindow()
{
	LL_INFOS("AppInit") << "Initializing window..." << LL_ENDL;

	// store setting in a global for easy access and modification
	DXDeviceInfo::sHeadlessClient = gSavedSettings.getBOOL("HeadlessClient");

	// always start windowed
	bool ignorePixelDepth = gSavedSettings.getBOOL("IgnorePixelDepth");

	LLViewerWindow::Params window_params;
	window_params
		.title(gWindowTitle)
		.name(VIEWER_WINDOW_CLASSNAME)
		.x(gSavedSettings.getS32("WindowX"))
		.y(gSavedSettings.getS32("WindowY"))
		.width(gSavedSettings.getU32("WindowWidth"))
		.height(gSavedSettings.getU32("WindowHeight"))
		.min_width(gSavedSettings.getU32("MinWindowWidth"))
		.min_height(gSavedSettings.getU32("MinWindowHeight"))
		.fullscreen(gSavedSettings.getBOOL("FullScreen"))
		.ignore_pixel_depth(ignorePixelDepth)
		.first_run(mIsFirstRun);

	gViewerWindow = new LLViewerWindow(window_params);

	LL_INFOS("AppInit") << "gViewerwindow created." << LL_ENDL;

	LLNotificationsUI::LLNotificationManager::getInstance();

	// S24: don't maximize() here (before DXPipeline::init(gPipeline)) - it snaps the
	// window to full-screen well before there's anything to present, which
	// occludes LLSplashScreenWin32's loading dialog behind an unpainted white
	// DWM surface for the whole init block. Maximizing is deferred to the
	// post-init block below instead, right before real content presents.

	//
	// Initialize GL stuff
	//

	if (mForceGraphicsLevel && (LLFeatureManager::instance().isValidGraphicsLevel(*mForceGraphicsLevel)))
	{
		LLFeatureManager::getInstance()->setGraphicsLevel(*mForceGraphicsLevel, false);
		gSavedSettings.setU32("RenderQualityPerformance", *mForceGraphicsLevel);
	}

	// Set this flag in case we crash while initializing GL
	gSavedSettings.setBOOL("RenderInitError", true);
	gSavedSettings.saveToFile(gSavedSettings.getString("ClientSettingsFile"), true);

	DXPipeline::init(gPipeline);
	LL_INFOS("AppInit") << "gPipeline Initialized" << LL_ENDL;

	gViewerWindow->initGLDefaults();

	gSavedSettings.setBOOL("RenderInitError", false);
	gSavedSettings.saveToFile(gSavedSettings.getString("ClientSettingsFile"), true);

	//If we have a startup crash, it's usually near GL initialization, so simulate that.
	if (gCrashOnStartup)
	{
		LLAppViewer::instance()->forceErrorLLError();
	}

	//
	// Determine if the window should start maximized on initial run based
	// on graphics capability
	//
	if (gSavedSettings.getBOOL("FirstLoginThisInstall") && meetsRequirementsForMaximizedStart())
	{
		LL_INFOS("AppInit") << "This client met the requirements for a maximized initial screen." << LL_ENDL;
		gSavedSettings.setBOOL("WindowMaximized", true);
	}

	if (gSavedSettings.getBOOL("WindowMaximized"))
	{
		gViewerWindow->getWindow()->maximize();
	}

	LLUI::getInstance()->mWindow = gViewerWindow->getWindow();

	// Show watch cursor
	gViewerWindow->setCursor(UI_CURSOR_WAIT);

	// Finish view initialization
	gViewerWindow->initBase();

	// show viewer window
	//gViewerWindow->getWindow()->show();

	LL_INFOS("AppInit") << "Window initialization done." << LL_ENDL;

	return true;
}

void LLAppViewer::writeDebugInfo(bool isStatic)
{
	//Try to do the minimum when writing data during a crash.
	std::string* debug_filename;
	debug_filename = (isStatic
		? getStaticDebugFile()
		: getDynamicDebugFile());

	LL_INFOS() << "Writing debug file " << *debug_filename << LL_ENDL;
	llofstream out_file(debug_filename->c_str());

	isStatic ? LLSDSerialize::toPrettyXML(gDebugInfo, out_file)
		: LLSDSerialize::toPrettyXML(gDebugInfo["Dynamic"], out_file);
}

// S24 : version of the installed WebView2 (Edge) runtime, from the registry key the Evergreen
// runtime's updater maintains ("not installed" on machines without it).
static std::string get_webview2_runtime_version()
{
	static const wchar_t* kKey = L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
	const HKEY roots[] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
	const REGSAM views[] = { KEY_WOW64_32KEY, KEY_WOW64_64KEY };
	for (HKEY root : roots)
	{
		for (REGSAM view : views)
		{
			HKEY key = nullptr;
			if (RegOpenKeyExW(root, kKey, 0, KEY_QUERY_VALUE | view, &key) != ERROR_SUCCESS)
			{
				continue;
			}
			wchar_t buf[64] = {};
			DWORD size = sizeof(buf) - sizeof(wchar_t); // leave room for a terminator
			DWORD type = 0;
			const LONG result = RegQueryValueExW(key, L"pv", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
			RegCloseKey(key);
			if (result == ERROR_SUCCESS && type == REG_SZ && buf[0] && wcscmp(buf, L"0.0.0.0") != 0)
			{
				std::string out;
				for (const wchar_t* c = buf; *c; ++c) out += (char)*c; // version strings are ASCII
				return out;
			}
		}
	}
	return "not installed";
}

// [S24] The plugin's loader also honours an administrator's runtime folder override (environment or policy,
// matched against the plugin host exe), so that counts as present even without an installed runtime.
static bool is_webview2_runtime_available()
{
	if (get_webview2_runtime_version() != "not installed"
		|| GetEnvironmentVariableW(L"WEBVIEW2_BROWSER_EXECUTABLE_FOLDER", nullptr, 0) > 1)
	{
		return true;
	}
	static const wchar_t* kPolicyKey = L"SOFTWARE\\Policies\\Microsoft\\Edge\\WebView2\\BrowserExecutableFolder";
	const HKEY roots[] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
	const wchar_t* names[] = { L"SLPlugin.exe", L"*" };
	for (HKEY root : roots)
	{
		for (const wchar_t* name : names)
		{
			if (RegGetValueW(root, kPolicyKey, name, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS)
			{
				return true;
			}
		}
	}
	return false;
}

bool s24_use_webview2()
{
	if (!gSavedSettings.getBOOL("MediaUseWebView2"))
	{
		return false;
	}
	// looked up once; the stored setting is left alone
	static const bool sAvailable = []()
	{
		const bool available = is_webview2_runtime_available();
		if (!available)
		{
			LL_WARNS("Media") << "WebView2 runtime not found, using the CEF media plugin" << LL_ENDL;
		}
		return available;
	}();
	return sAvailable;
}

// S24 : the graphics driver version comes from WMI (slow, a few hundred ms) and cannot change while the viewer runs;
// it is looked up once on a worker thread, started at the end of init(), with the slower DxDiag provider as the fallback.
static std::shared_future<std::string>& driverVersionFuture()
{
	static std::shared_future<std::string> sFuture = std::async(std::launch::async, []() -> std::string
	{
		std::string drvinfo;
		if (gDXDeviceInfo.mIsIntel)
		{
			drvinfo = gDXHardware.getDriverVersionWMI(LLDXHardware::GPU_INTEL);
		}
		else if (gDXDeviceInfo.mIsNVIDIA)
		{
			drvinfo = gDXHardware.getDriverVersionWMI(LLDXHardware::GPU_NVIDIA);
		}
		else if (gDXDeviceInfo.mIsAMD)
		{
			drvinfo = gDXHardware.getDriverVersionWMI(LLDXHardware::GPU_AMD);
		}
		if (drvinfo.empty())
		{
			drvinfo = gDXHardware.getDriverVersionWMI(LLDXHardware::GPU_ANY);
		}
		if (drvinfo.empty())
		{
			LL_WARNS("DriverVersion") << "Cannot get driver version from getDriverVersionWMI" << LL_ENDL;
			LLSD driver_info = gDXHardware.getDisplayInfo();
			if (driver_info.has("DriverVersion"))
			{
				drvinfo = driver_info["DriverVersion"].asString();
			}
		}
		return drvinfo;
	}).share();
	return sFuture;
}

LLSD LLAppViewer::getViewerInfo() const
{
	// The point of having one method build an LLSD info block and the other
	// construct the user-visible About string is to ensure that the same info
	// is available to a getInfo() caller as to the user opening
	// LLFloaterAbout.
	LLSD info;
	auto& versionInfo(LLVersionInfo::instance());
	// With GitHub builds, the build number is too big to fit in a 32-bit int,
	// and LLSD doesn't deal with integers wider than int. Use string.
	info["VIEWER_VERSION"] = llsd::array(versionInfo.getMajor(), versionInfo.getMinor(),
		versionInfo.getPatch(), stringize(versionInfo.getBuild()));
	info["VIEWER_VERSION_STR"] = versionInfo.getVersion();
	info["CHANNEL"] = versionInfo.getChannel();
	info["ADDRESS_SIZE"] = ADDRESS_SIZE;
	std::string build_config = versionInfo.getBuildConfig();
	if (build_config != "Release")
	{
		info["BUILD_CONFIG"] = build_config;
	}

	// return a URL to the release notes for this viewer, such as:
	// https://sourceforge.net/projects/kirstensviewers/files/
	std::string url = versionInfo.getReleaseNotes(); // VVM supplied
	if (url.empty())
	{
		url = LLTrans::getString("RELEASE_NOTES_BASE_URL");
		if (!LLStringUtil::endsWith(url, "/"))
			url += "/";
		url += LLURI::escape(versionInfo.getVersion()) + ".html";
	}
	info["VIEWER_RELEASE_NOTES_URL"] = url;

	// Position
	LLViewerRegion* region = gAgent.getRegion();
	if (region)
	{
		LLVector3d pos = gAgent.getPositionGlobal();
		info["POSITION"] = ll_sd_from_vector3d(pos);
		info["POSITION_LOCAL"] = ll_sd_from_vector3(gAgent.getPosAgentFromGlobal(pos));
		info["REGION"] = region->getName();

		boost::regex regex("\\.(secondlife|lindenlab)\\..*");
		info["HOSTNAME"] = boost::regex_replace(region->getSimHostName(), regex, "");
		info["SERVER_VERSION"] = gLastVersionChannel;
		LLSLURL slurl;
		LLAgentUI::buildSLURL(slurl);
		info["SLURL"] = slurl.getSLURLString();
	}

	// CPU
	info["CPU"] = gSysCPU.getCPUString();
	info["MEMORY_MB"] = LLSD::Integer(gSysMemory.getPhysicalMemoryKB().valueInUnits<LLUnits::Megabytes>());
	// Moved hack adjustment to Windows memory size into llsys.cpp
	info["OS_VERSION"] = LLOSInfo::instance().getOSString();
	// S24: gDXDeviceInfo.mGLVendor/mGLRenderer are populated for both backends
	// (initGL() for GL, DXDeviceInfo::initGLDX() for DX_RENDER, llgl.cpp) - use
	// those instead of calling glGetString() directly, which would crash
	// under DX_RENDER (no GL context exists); this floater is reachable from
	// the Help menu at any time.
	info["GRAPHICS_CARD_VENDOR"] = gDXDeviceInfo.mGLVendor;
	info["GRAPHICS_CARD"] = gDXDeviceInfo.mGLRenderer;

	// S24: found once, in the background from startup, so opening About does not run the slow WMI query
	const std::string drvinfo = driverVersionFuture().get();
	if (!drvinfo.empty())
	{
		info["GRAPHICS_DRIVER_VERSION"] = drvinfo;
	}

	// S24: mGLVersionString is a real driver-reported string under GL and a
	// real D3D11 feature-level string under DX_RENDER (DXDeviceInfo::initGLDX(),
	// llgl.cpp). Key name stays OPENGL_VERSION (matches strings.xml), though
	// the label text was reworded to be backend-neutral.
	info["OPENGL_VERSION"] = gDXDeviceInfo.mGLVersionString;

	// Settings

	LLRect window_rect = gViewerWindow->getWindowRectRaw();
	info["WINDOW_WIDTH"] = window_rect.getWidth();
	info["WINDOW_HEIGHT"] = window_rect.getHeight();
	info["FONT_SIZE_ADJUSTMENT"] = gSavedSettings.getF32("FontScreenDPI");
	info["UI_SCALE"] = gSavedSettings.getF32("UIScaleFactor");
	info["DRAW_DISTANCE"] = gSavedSettings.getF32("RenderFarClip");
	info["NET_BANDWITH"] = LLViewerThrottle::getMaxBandwidthKbps();
	info["LOD_FACTOR"] = gSavedSettings.getF32("RenderVolumeLODFactor");
	info["RENDER_QUALITY"] = (F32)gSavedSettings.getU32("RenderQualityPerformance");
	info["TEXTURE_MEMORY"] = LLSD::Integer(gDXDeviceInfo.mVRAM);

	// Libraries

	info["J2C_VERSION"] = LLImageJ2C::getEngineInfo();
	bool want_fullname = true;
	info["AUDIO_DRIVER_VERSION"] = gAudiop ? LLSD(gAudiop->getDriverName(want_fullname)) : "Undefined";
	if (LLVoiceClient::getInstance()->voiceEnabled())
	{
		LLVoiceVersionInfo version = LLVoiceClient::getInstance()->getVersion();
		const std::string build_version = version.mBuildVersion;
		std::ostringstream version_string;
		if (std::equal(version.mBuildVersion.begin(), version.mBuildVersion.begin() + version.serverVersion.size(),
			version.serverVersion.begin()))
		{  // Normal case: Show type and build version.
			version_string << version.voiceServerType << " " << version.mBuildVersion << std::endl;
		}
		else
		{  // Mismatch: Show both versions.
			version_string << version.voiceServerType << " " << version.serverVersion << "/" << version.mBuildVersion << std::endl;
		}
		info["VOICE_VERSION"] = version_string.str();
	}
	else
	{
		info["VOICE_VERSION"] = LLTrans::getString("NotConnected");
	}

	std::ostringstream cef_ver_codec;
	if (s24_use_webview2())
	{
		// S24 : the web engine is the Windows-maintained WebView2 runtime, not CEF/Dullahan
		cef_ver_codec << "WebView2 Runtime: " << get_webview2_runtime_version();
	}
	else
	{
	cef_ver_codec << "Dullahan: ";
	cef_ver_codec << DULLAHAN_VERSION_MAJOR;
	cef_ver_codec << ".";
	cef_ver_codec << DULLAHAN_VERSION_MINOR;
	cef_ver_codec << ".";
	cef_ver_codec << DULLAHAN_VERSION_POINT;
	cef_ver_codec << ".";
	cef_ver_codec << DULLAHAN_VERSION_BUILD;

	cef_ver_codec << std::endl;
	cef_ver_codec << "  CEF: ";
	cef_ver_codec << CEF_VERSION;

	cef_ver_codec << std::endl;
	cef_ver_codec << "  Chromium: ";
	cef_ver_codec << CHROME_VERSION_MAJOR;
	cef_ver_codec << ".";
	cef_ver_codec << CHROME_VERSION_MINOR;
	cef_ver_codec << ".";
	cef_ver_codec << CHROME_VERSION_BUILD;
	cef_ver_codec << ".";
	cef_ver_codec << CHROME_VERSION_PATCH;

	}

	info["LIBCEF_VERSION"] = cef_ver_codec.str();
	// [S24] the engine actually in use, as one line for the About window
	info["WEB_ENGINE"] = s24_use_webview2()
		? "WebView2 " + get_webview2_runtime_version()
		: llformat("CEF (Chromium %d.%d.%d.%d)", CHROME_VERSION_MAJOR, CHROME_VERSION_MINOR, CHROME_VERSION_BUILD, CHROME_VERSION_PATCH);

	std::ostringstream vlc_ver_codec;
	vlc_ver_codec << LIBVLC_VERSION_MAJOR;
	vlc_ver_codec << ".";
	vlc_ver_codec << LIBVLC_VERSION_MINOR;
	vlc_ver_codec << ".";
	vlc_ver_codec << LIBVLC_VERSION_REVISION;
	info["LIBVLC_VERSION"] = vlc_ver_codec.str();

	S32 packets_in = (S32)LLViewerStats::instance().getRecording().getSum(LLStatViewer::PACKETS_IN);
	if (packets_in > 0)
	{
		info["PACKETS_LOST"] = LLViewerStats::instance().getRecording().getSum(LLStatViewer::PACKETS_LOST);
		info["PACKETS_IN"] = packets_in;
		info["PACKETS_PCT"] = 100.f * info["PACKETS_LOST"].asReal() / info["PACKETS_IN"].asReal();
	}

	if (mServerReleaseNotesURL.empty())
	{
		if (gAgent.getRegion())
		{
			info["SERVER_RELEASE_NOTES_URL"] = LLTrans::getString("RetrievingData");
		}
		else
		{
			info["SERVER_RELEASE_NOTES_URL"] = LLTrans::getString("NotConnected");
		}
	}
	else if (LLStringUtil::startsWith(mServerReleaseNotesURL, "http")) // it's an URL
	{
		info["SERVER_RELEASE_NOTES_URL"] = "[" + LLWeb::escapeURL(mServerReleaseNotesURL) + " " + LLTrans::getString("ReleaseNotes") + "]";
	}
	else
	{
		info["SERVER_RELEASE_NOTES_URL"] = mServerReleaseNotesURL;
	}

	// populate field for new local disk cache with some details
	info["DISK_CACHE_INFO"] = LLDiskCache::getInstance()->getCacheInfo();

	return info;
}

std::string LLAppViewer::getViewerInfoString(bool default_string) const
{
	std::ostringstream support;

	LLSD info(getViewerInfo());

	// Render the LLSD from getInfo() as a format_map_t
	LLStringUtil::format_map_t args;

	// allow the "Release Notes" URL label to be localized
	args["ReleaseNotes"] = LLTrans::getString("ReleaseNotes", default_string);

	for (LLSD::map_const_iterator ii(info.beginMap()), iend(info.endMap());
		ii != iend; ++ii)
	{
		if (!ii->second.isArray())
		{
			// Scalar value
			if (ii->second.isUndefined())
			{
				args[ii->first] = LLTrans::getString("none_text", default_string);
			}
			else if (ii->second.isBoolean())
			{
				// LLSD intentionally renders false as an empty string to
				// preserve string-to-boolean round trips. Viewer info is
				// human-readable, so show both boolean states explicitly.
				args[ii->first] = ii->second.asBoolean() ? "true" : "false";
			}
			else
			{
				// don't forget to render value asString()
				args[ii->first] = ii->second.asString();
			}
		}
		else
		{
			// array value: build KEY_0, KEY_1 etc. entries
			for (LLSD::Integer n(0), size(static_cast<LLSD::Integer>(ii->second.size())); n < size; ++n)
			{
				args[STRINGIZE(ii->first << '_' << n)] = ii->second[n].asString();
			}
		}
	}

	// Now build the various pieces
	support << LLTrans::getString("AboutHeader", args, default_string);
	if (info.has("BUILD_CONFIG"))
	{
		support << "\n" << LLTrans::getString("BuildConfig", args, default_string);
	}
	if (info.has("REGION"))
	{
		support << "\n\n" << LLTrans::getString("AboutPosition", args, default_string);
	}
	support << "\n\n" << LLTrans::getString("AboutSystem", args, default_string);
	support << "\n";
	if (info.has("GRAPHICS_DRIVER_VERSION"))
	{
		support << "\n" << LLTrans::getString("AboutDriver", args, default_string);
	}
	support << "\n" << LLTrans::getString("AboutOGL", args, default_string);
	support << "\n\n" << LLTrans::getString("AboutSettings", args, default_string);

	support << "\n\n" << LLTrans::getString("AboutLibs", args, default_string);
	if (info.has("COMPILER"))
	{
		support << "\n" << LLTrans::getString("AboutCompiler", args, default_string);
	}
	if (info.has("PACKETS_IN"))
	{
		support << '\n' << LLTrans::getString("AboutTraffic", args, default_string);
	}

	// SLT timestamp
	LLSD substitution;
	substitution["datetime"] = (S32)time(NULL);//(S32)time_corrected();
	support << "\n" << LLTrans::getString("AboutTime", substitution, default_string);

	return support.str();
}

void LLAppViewer::cleanupSavedSettings()
{
	gSavedSettings.setBOOL("UseEnergy", true);              // force toggle to turn off, since sends message to simulator


	gSavedSettings.setBOOL("ShowObjectUpdates", gShowObjectUpdates);

	if (gDebugView)
	{
		gSavedSettings.setBOOL("ShowDebugConsole", gDebugView->mDebugConsolep->getVisible());
	}

	// save window position if not maximized
	// as we don't track it in callbacks
	if (NULL != gViewerWindow)
	{
		bool maximized = gViewerWindow->getWindow()->getMaximized();
		if (!maximized)
		{
			LLCoordScreen window_pos;

			if (gViewerWindow->getWindow()->getPosition(&window_pos))
			{
				gSavedSettings.setS32("WindowX", window_pos.mX);
				gSavedSettings.setS32("WindowY", window_pos.mY);
			}
		}
	}

	gSavedSettings.setF32("MapScale", LLWorldMapView::getScaleSetting());

	// Some things are cached in LLAgent.
	if (gAgent.isInitialized())
	{
		gSavedSettings.setF32("RenderFarClip", gAgentCamera.mDrawDistance);
	}
}

// [S24] The cache can be any folder the user picked (a drive root, Documents), so outside the default folder
// only files named the way the viewer names its own cache files are deleted from the top level.
static bool is_default_cache_location()
{
	return gDirUtilp->getCacheDir() == gDirUtilp->getCacheDir(true);
}

static bool is_viewer_cache_file(const std::string& name)
{
	std::string rest = name;
	for (const char* prefix : { "mute_", "inventory_", "syntax_" })
	{
		if (LLStringUtil::startsWith(name, prefix))
		{
			rest = name.substr(strlen(prefix));
			break;
		}
	}
	const size_t uuid_len = UUID_STR_LENGTH - 1;
	if (rest.size() >= uuid_len && LLUUID::validate(rest.substr(0, uuid_len)))
	{
		// assets, sounds, notecards, wearables, mute lists, task inventory, syntax files, inventory caches
		const std::string ext = rest.substr(uuid_len);
		return ext.empty() || ext == ".dsf" || ext == ".tmp" || ext == ".wbl" || ext == ".cached_mute"
			|| ext == ".bodypart" || ext == ".clothing" || ext == ".notecard" || ext == ".lsltext" || ext == ".gesture"
			|| ext == ".animatn" || ext == ".landmark"
			|| (ext[0] == '.' && (LLStringUtil::endsWith(ext, ".inv.llsd") || LLStringUtil::endsWith(ext, ".inv.llsd.gz")));
	}
	auto named = [&name](const char* start, const char* end)
	{
		return LLStringUtil::startsWith(name, start) && LLStringUtil::endsWith(name, end);
	};
	return name == "experience_cache.xml" || name == "avatar_icons_cache.txt" || name == "kvramcache.bin"
		|| name == "kvbench_tmp.dat" || name == "texture.entries" || name == "texture.cache"
		|| named("avatar_name_cache", ".xml") || named("name.", ".cache") || named("texture_list_", ".xml");
}

static void delete_cache_top_level_files(const std::string& mask)
{
	const std::string cache_dir = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "");
	if (is_default_cache_location())
	{
		gDirUtilp->deleteFilesInDir(cache_dir, mask);
		return;
	}
	std::vector<std::string> owned;
	std::string name;
	LLDirIterator iter(cache_dir, mask);
	while (iter.next(name))
	{
		if (is_viewer_cache_file(name) && !LLFile::isdir(gDirUtilp->add(cache_dir, name)))
		{
			owned.push_back(name);
		}
	}
	for (const std::string& file : owned)
	{
		LLFile::remove(gDirUtilp->add(cache_dir, file));
	}
}

void LLAppViewer::removeCacheFiles(const std::string& file_mask)
{
	delete_cache_top_level_files(file_mask);
}

void LLAppViewer::writeSystemInfo()
{
	if (!gDebugInfo.has("Dynamic"))
		gDebugInfo["Dynamic"] = LLSD::emptyMap();

	gDebugInfo["SLLog"] = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "KV-S24.old");  //LLError::logFileName();

	gDebugInfo["ClientInfo"]["Name"] = LLVersionInfo::instance().getChannel();
	gDebugInfo["ClientInfo"]["MajorVersion"] = LLVersionInfo::instance().getMajor();
	gDebugInfo["ClientInfo"]["MinorVersion"] = LLVersionInfo::instance().getMinor();
	gDebugInfo["ClientInfo"]["PatchVersion"] = LLVersionInfo::instance().getPatch();
	gDebugInfo["ClientInfo"]["BuildVersion"] = std::to_string(LLVersionInfo::instance().getBuild());
	gDebugInfo["ClientInfo"]["AddressSize"] = LLVersionInfo::instance().getAddressSize();

	gDebugInfo["CAFilename"] = gDirUtilp->getCAFile();

	gDebugInfo["CPUInfo"]["CPUString"] = gSysCPU.getCPUString();
	gDebugInfo["CPUInfo"]["CPUFamily"] = gSysCPU.getFamily();
	gDebugInfo["CPUInfo"]["CPUMhz"] = (S32)gSysCPU.getMHz();
	gDebugInfo["CPUInfo"]["CPUSSE"] = gSysCPU.hasSSE();
	gDebugInfo["CPUInfo"]["CPUSSE2"] = gSysCPU.hasSSE2();

	gDebugInfo["RAMInfo"]["Physical"] = LLSD::Integer(gSysMemory.getPhysicalMemoryKB().value());
	gDebugInfo["RAMInfo"]["Allocated"] = LLSD::Integer(gMemoryAllocated.valueInUnits<LLUnits::Kilobytes>());
	gDebugInfo["OSInfo"] = LLOSInfo::instance().getOSStringSimple();

	// The user is not logged on yet, but record the current grid choice login url
	// which may have been the intended grid.
	gDebugInfo["GridName"] = LLGridManager::getInstance()->getGridId();

	DWORD thread_id = GetCurrentThreadId();
	gDebugInfo["MainloopThreadID"] = (S32)thread_id;

	// "CrashNotHandled" is set here, while things are running well,
	// in case of a freeze. If there is a freeze, the crash logger will be launched
	// and can read this value from the debug_info.log.
	gDebugInfo["CrashNotHandled"] = LLSD::Boolean(true);

	// Insert crash host url (url to post crash log to) if configured. This insures
	// that the crash report will go to the proper location in the case of a
	// prior freeze.
	std::string crashHostUrl = gSavedSettings.get<std::string>("CrashHostUrl");
	if (crashHostUrl != "")
	{
		gDebugInfo["CrashHostUrl"] = crashHostUrl;
	}

	// Dump some debugging info (not for S24 this info will skew LL stats)
	LL_INFOS("SystemInfo") << "Application: " << LLTrans::getString("APP_NAME") << LL_ENDL;
	LL_INFOS("SystemInfo") << "Version: " << LLVersionInfo::instance().getChannelAndVersion() << LL_ENDL;

	// Dump the local time and time zone
	time_t now;
	time(&now);
	char tbuffer[256];		/* Flawfinder: ignore */
	strftime(tbuffer, 256, "%Y-%m-%dT%H:%M:%S %Z", localtime(&now));
	LL_INFOS("SystemInfo") << "Local time: " << tbuffer << LL_ENDL;

	// query some system information
	LL_INFOS("SystemInfo") << "CPU info:\n" << gSysCPU << LL_ENDL;
	LL_INFOS("SystemInfo") << "Memory info:\n" << gSysMemory << LL_ENDL;
	LL_INFOS("SystemInfo") << "OS: " << LLOSInfo::instance().getOSStringSimple() << LL_ENDL;
	LL_INFOS("SystemInfo") << "OS info: " << LLOSInfo::instance() << LL_ENDL;

	gDebugInfo["SettingsFilename"] = gSavedSettings.getString("ClientSettingsFile");
	gDebugInfo["ViewerExePath"] = gDirUtilp->getExecutablePathAndName();
	gDebugInfo["CurrentPath"] = gDirUtilp->getCurPath();
	gDebugInfo["FirstLogin"] = LLSD::Boolean(gAgent.isFirstLogin());
	gDebugInfo["FirstRunThisInstall"] = gSavedSettings.getBOOL("FirstRunThisInstall");
	gDebugInfo["StartupState"] = LLStartUp::getStartupStateString();

	if (gViewerWindow)
	{
		std::vector<std::string> resolutions = gViewerWindow->getWindow()->getDisplaysResolutionList();
		for (auto res_iter : resolutions)
		{
			gDebugInfo["DisplayInfo"].append(res_iter);
		}
	}

	writeDebugInfo(); // Save out debug_info.log early, in case of crash.
}

//For whatever reason, in Windows when using OOP server for breakpad, the callback to get the
//name of the dump file is not getting triggered by the breakpad library.   Unfortunately they
//also didn't see fit to provide a simple query request across the pipe to get this name either.
//Since we are putting our output in a runtime generated directory and we know the header data in
//the dump format, we can however use the following hack to identify our file.
// TODO make this a member function.
void getFileList()
{
	std::stringstream filenames;

	typedef std::vector<std::string> vec;
	std::string pathname = gDirUtilp->getExpandedFilename(LL_PATH_DUMP, "");
	vec file_vec = gDirUtilp->getFilesInDir(pathname);
	for (vec::const_iterator iter = file_vec.begin(); iter != file_vec.end(); ++iter)
	{
		filenames << *iter << " ";
		if ((iter->length() > 30) && (iter->rfind(".dmp") == (iter->length() - 4)))
		{
			std::string fullname = pathname + *iter;
			llifstream fdat(fullname.c_str(), std::ifstream::binary);
			if (fdat)
			{
				char buf[5];
				fdat.read(buf, 4);
				fdat.close();
				if (!strncmp(buf, "MDMP", 4))
				{
					gDebugInfo["Dynamic"]["MinidumpPath"] = fullname;
					break;
				}
			}
		}
	}
	filenames << std::endl;
	gDebugInfo["Dynamic"]["DumpDirContents"] = filenames.str();
}

// static
void LLAppViewer::recordMarkerVersion(LLAPRFile& marker_file)
{
	std::string marker_version(LLVersionInfo::instance().getChannelAndVersion());
	if (marker_version.length() > MAX_MARKER_LENGTH)
	{
		LL_WARNS_ONCE("MarkerFile") << "Version length (" << marker_version.length() << ")"
			<< " greater than maximum (" << MAX_MARKER_LENGTH << ")"
			<< ": marker matching may be incorrect"
			<< LL_ENDL;
	}

	// record the viewer version in the marker file
	marker_file.write(marker_version.data(), static_cast<S32>(marker_version.length()));
}

bool LLAppViewer::markerIsSameVersion(const std::string& marker_name) const
{
	bool sameVersion = false;

	std::string my_version(LLVersionInfo::instance().getChannelAndVersion());
	char marker_data[MAX_MARKER_LENGTH];
	S32  marker_version_length;

	LLAPRFile marker_file;
	marker_file.open(marker_name, LL_APR_RB);
	if (marker_file.getFileHandle())
	{
		marker_version_length = marker_file.read(marker_data, sizeof(marker_data));
		std::string marker_string(marker_data, marker_version_length);
		size_t pos = marker_string.find('\n');
		if (pos != std::string::npos)
		{
			marker_string = marker_string.substr(0, pos);
		}
		if (0 == my_version.compare(0, my_version.length(), marker_string, 0, marker_string.length()))
		{
			sameVersion = true;
		}
		LL_DEBUGS("MarkerFile") << "Compare markers for '" << marker_name << "': "
			<< "\n   mine '" << my_version << "'"
			<< "\n marker '" << marker_string << "'"
			<< "\n " << (sameVersion ? "same" : "different") << " version"
			<< LL_ENDL;
		marker_file.close();
	}
	return sameVersion;
}

void LLAppViewer::recordSessionToMarker()
{
	std::string marker_version(LLVersionInfo::instance().getChannelAndVersion());
	std::string uuid_str = "\n" + gAgentSessionID.asString();
	if (marker_version.length() + uuid_str.length() > MAX_MARKER_LENGTH)
	{
		LL_WARNS_ONCE("MarkerFile") << "Version length (" << marker_version.length() << ")"
			<< " greater than maximum (" << MAX_MARKER_LENGTH << ")"
			<< ": marker matching may be incorrect"
			<< LL_ENDL;
	}

	mMarkerFile.seek(APR_SET, (S32)marker_version.length());
	mMarkerFile.write(uuid_str.data(), (S32)uuid_str.length());
}

LLUUID LLAppViewer::getMarkerSessionId(const std::string& marker_name) const
{
	std::string data;
	if (getMarkerData(marker_name, data))
	{
		return LLUUID(data);
	}
	return LLUUID();
}

S32 LLAppViewer::getMarkerErrorCode(const std::string& marker_name) const
{
	std::string data;
	if (getMarkerData(marker_name, data))
	{
		if (data.empty())
		{
			return 0;
		}
		else
		{
			return std::stoi(data);
		}
	}
	return -1;
}

bool LLAppViewer::getMarkerData(const std::string& marker_name, std::string& data) const
{
	bool sameVersion = false;

	std::string my_version(LLVersionInfo::instance().getChannelAndVersion());
	char marker_data[MAX_MARKER_LENGTH];
	S32  marker_version_length;

	LLAPRFile marker_file;
	marker_file.open(marker_name, LL_APR_RB);
	if (marker_file.getFileHandle())
	{
		marker_version_length = marker_file.read(marker_data, sizeof(marker_data));
		marker_file.close();
		std::string marker_string(marker_data, marker_version_length);
		size_t pos = marker_string.find('\n');
		if (pos != std::string::npos)
		{
			data = marker_string.substr(pos + 1, marker_version_length - pos - 1);
			marker_string = marker_string.substr(0, pos);
		}
		if (0 == my_version.compare(0, my_version.length(), marker_string, 0, marker_string.length()))
		{
			sameVersion = true;
		}
		else
		{
			return false;
		}
		LL_DEBUGS("MarkerFile") << "Compare markers for '" << marker_name << "': "
			<< "\n   mine '" << my_version << "'"
			<< "\n marker '" << marker_string << "'"
			<< "\n " << (sameVersion ? "same" : "different") << " version"
			<< LL_ENDL;
		return true;
	}
	return false;
}

void LLAppViewer::processMarkerFiles()
{
	//We've got 4 things to test for here
	// - Other Process Running (SecondLife.exec_marker present, locked)
	// - Freeze (SecondLife.exec_marker present, not locked)
	// - LLError Crash (SecondLife.llerror_marker present)
	// - Other Crash (SecondLife.error_marker present)
	// These checks should also remove these files for the last 2 cases if they currently exist

	std::ostringstream marker_log_stream;
	bool marker_is_same_version = true;
	// first, look for the marker created at startup and deleted on a clean exit
	mMarkerFileName = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, MARKER_FILE_NAME);
	if (LLAPRFile::isExist(mMarkerFileName, NULL, LL_APR_RB))
	{
		// File exists...
		// first, read it to see if it was created by the same version (we need this later)
		marker_is_same_version = markerIsSameVersion(mMarkerFileName);
		if (marker_is_same_version)
		{
			gLastAgentSessionId = getMarkerSessionId(mMarkerFileName);
		}

		// now test to see if this file is locked by a running process (try to open for write)
		marker_log_stream << "Checking exec marker file for lock...";
		mMarkerFile.open(mMarkerFileName, LL_APR_WB);
		apr_file_t* fMarker = mMarkerFile.getFileHandle();
		if (!fMarker)
		{
			marker_log_stream << "Exec marker file open failed - assume it is locked.";
			mSecondInstance = true; // lock means that instance is running.
		}
		else
		{
			// We were able to open it, now try to lock it ourselves...
			if (apr_file_lock(fMarker, APR_FLOCK_NONBLOCK | APR_FLOCK_EXCLUSIVE) != APR_SUCCESS)
			{
				marker_log_stream << "Locking exec marker failed.";
				mSecondInstance = true; // lost a race? be conservative
			}
			else
			{
				// No other instances; we've locked this file now, so record our version; delete on quit.
				recordMarkerVersion(mMarkerFile);
				marker_log_stream << "Exec marker file existed but was not locked; rewritten.";
			}
		}
		initLoggingAndGetLastDuration();

		std::string marker_log_msg(marker_log_stream.str());
		LL_INFOS("MarkerFile") << marker_log_msg << LL_ENDL;

		if (mSecondInstance)
		{
			LL_INFOS("MarkerFile") << "Exec marker '" << mMarkerFileName << "' owned by another instance" << LL_ENDL;
		}
		else if (marker_is_same_version)
		{
			// S24 no bugsplat
			LL_INFOS("MarkerFile") << "Exec marker '" << mMarkerFileName << "' found; last exec crashed or froze" << LL_ENDL;

			gLastExecEvent = LAST_EXEC_OTHER_CRASH;
		}
		else
		{
			LL_INFOS("MarkerFile") << "Exec marker '" << mMarkerFileName << "' found, but versions did not match" << LL_ENDL;
		}
	}
	else // marker did not exist... last exec (if any) did not freeze
	{
		initLoggingAndGetLastDuration();
		// Create the marker file for this execution & lock it; it will be deleted on a clean exit
		apr_status_t s;
		s = mMarkerFile.open(mMarkerFileName, LL_APR_WB, true);

		if (s == APR_SUCCESS && mMarkerFile.getFileHandle())
		{
			LL_DEBUGS("MarkerFile") << "Exec marker file '" << mMarkerFileName << "' created." << LL_ENDL;
			if (APR_SUCCESS == apr_file_lock(mMarkerFile.getFileHandle(), APR_FLOCK_NONBLOCK | APR_FLOCK_EXCLUSIVE))
			{
				recordMarkerVersion(mMarkerFile);
				LL_DEBUGS("MarkerFile") << "Exec marker file locked." << LL_ENDL;
			}
			else
			{
				LL_WARNS("MarkerFile") << "Exec marker file cannot be locked." << LL_ENDL;
			}
		}
		else
		{
			LL_WARNS("MarkerFile") << "Failed to create exec marker file '" << mMarkerFileName << "'." << LL_ENDL;
		}
	}

	// now check for cases in which the exec marker may have been cleaned up by crash handlers

	// check for any last exec event report based on whether or not it happened during logout
	// (the logout marker is created when logout begins)
	std::string logout_marker_file = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, LOGOUT_MARKER_FILE_NAME);
	if (LLAPRFile::isExist(logout_marker_file, NULL, LL_APR_RB))
	{
		if (markerIsSameVersion(logout_marker_file))
		{
			// Either froze, got killed or somehow crash was not caught
			gLastExecEvent = LAST_EXEC_LOGOUT_UNKNOWN;
			LL_INFOS("MarkerFile") << "Logout crash marker '" << logout_marker_file << "', changing LastExecEvent to LOGOUT_FROZE" << LL_ENDL;
		}
		else
		{
			LL_INFOS("MarkerFile") << "Logout crash marker '" << logout_marker_file << "' found, but versions did not match" << LL_ENDL;
		}
		LLAPRFile::remove(logout_marker_file);
	}
	// and last refine based on whether or not a marker created during a non-llerr crash is found
	std::string error_marker_file = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, ERROR_MARKER_FILE_NAME);
	if (LLAPRFile::isExist(error_marker_file, NULL, LL_APR_RB))
	{
		S32 marker_code = getMarkerErrorCode(error_marker_file);
		if (marker_code >= 0)
		{
			if (gLastExecEvent == LAST_EXEC_LOGOUT_FROZE)
			{
				gLastExecEvent = LAST_EXEC_LOGOUT_CRASH;
				LL_INFOS("MarkerFile") << "Error marker '" << error_marker_file << "' crashed, setting LastExecEvent to LOGOUT_CRASH" << LL_ENDL;
			}
			else if (marker_code > 0 && marker_code < (S32)LAST_EXEC_COUNT)
			{
				gLastExecEvent = (eLastExecEvent)marker_code;
				LL_INFOS("MarkerFile") << "Error marker '" << error_marker_file << "' crashed, setting LastExecEvent to " << gLastExecEvent << LL_ENDL;
			}
			else
			{
				gLastExecEvent = LAST_EXEC_OTHER_CRASH;
				LL_INFOS("MarkerFile") << "Error marker '" << error_marker_file << "' crashed, setting LastExecEvent to " << gLastExecEvent << LL_ENDL;
			}
		}
		else
		{
			LL_INFOS("MarkerFile") << "Error marker '" << error_marker_file << "' marker found, but versions did not match" << LL_ENDL;
		}
		LLAPRFile::remove(error_marker_file);
	}
}

void LLAppViewer::removeMarkerFiles()
{
	if (!mSecondInstance)
	{
		if (mMarkerFile.getFileHandle())
		{
			mMarkerFile.close();
			LLAPRFile::remove(mMarkerFileName);
			LL_DEBUGS("MarkerFile") << "removed exec marker '" << mMarkerFileName << "'" << LL_ENDL;
		}
		else
		{
			LL_WARNS("MarkerFile") << "marker '" << mMarkerFileName << "' not open" << LL_ENDL;
		}

		if (mLogoutMarkerFile.getFileHandle())
		{
			mLogoutMarkerFile.close();
			LLAPRFile::remove(mLogoutMarkerFileName);
			LL_DEBUGS("MarkerFile") << "removed logout marker '" << mLogoutMarkerFileName << "'" << LL_ENDL;
		}
		else
		{
			LL_WARNS("MarkerFile") << "logout marker '" << mLogoutMarkerFileName << "' not open" << LL_ENDL;
		}
	}
	else
	{
		LL_WARNS("MarkerFile") << "leaving markers because this is a second instance" << LL_ENDL;
	}
}

void LLAppViewer::removeDumpDir()
{
	//Call this routine only on clean exit.  Crash reporter will clean up
	//its locking table for us.
	if (gDirUtilp->dumpDirExists()) // Check if dump dir was created this run
	{
		std::string dump_dir = gDirUtilp->getExpandedFilename(LL_PATH_DUMP, "");
		gDirUtilp->deleteDirAndContents(dump_dir);
	}

	if (mSecondInstance && !isError())
	{
		std::string log_filename = LLError::logFileName();
		LLError::logToFile("");
		LLFile::remove(log_filename);
	}
}

// [S24] only from points past which abortQuit() cannot stop the quit: the console has no close button
void LLAppViewer::showPendingShutdownConsole()
{
	if (mShutdownConsolePending)
	{
		mShutdownConsolePending = false;
		LL_WARNS() << "S24: launching Ares console..." << LL_ENDL;
		AresWin32::ShowAresShutdownDialog();
	}
}

void LLAppViewer::forceQuit()
{
	showPendingShutdownConsole(); // [S24]
	LLApp::setQuitting();
}

void LLAppViewer::fastQuit(S32 error_code)
{
	// finish pending transfers
	flushLFSIO();
	// let sim know we're logging out
	sendLogoutRequest();
	// flush network buffers by shutting down messaging system
	end_messaging_system();
	// figure out the error code
	S32 final_error_code = error_code ? error_code : (S32)isError();
	// this isn't a crash
	removeMarkerFiles();
	// get outta here
	_exit(final_error_code);
}

void LLAppViewer::requestQuit()
{
	LL_INFOS() << "requestQuit" << LL_ENDL;

	// Quit already in progress: ignore repeats so gLogoutTimer is not reset
	// and metrics/stats are not resent. Also covers outOfMemorySoftQuit(),
	// which sets mQuitRequested directly - shutdown is already running via
	// idleShutdown() in that case, so a redundant user quit is just skipped.
	if (mQuitRequested)
	{
		LL_WARNS() << "requestQuit: quit already in progress, ignoring" << LL_ENDL;
		return;
	}

	LLViewerRegion* region = gAgent.getRegion();

	// S24: if already disconnected, skip graceful shutdown entirely - waiting
	// for server responses when disconnected leads to hangs and crashes.
	if (gDisconnected)
	{
		LL_WARNS() << "requestQuit called while disconnected - forcing immediate quit" << LL_ENDL;
		forceQuit();
		return;
	}

	if ((LLStartUp::getStartupState() < STATE_STARTED) || !region)
	{
		// If we have a region, make some attempt to send a logout request first.
		// This prevents the halfway-logged-in avatar from hanging around inworld for a couple minutes.
		if (region)
		{
			sendLogoutRequest();
		}

		// Quit immediately
		forceQuit();
		return;
	}

	// Try to send metrics back to the grid
	metricsSend(!gDisconnected);

	// Try to send last batch of avatar rez metrics.
	if (!gDisconnected && isAgentAvatarValid())
	{
		gAgentAvatarp->updateAvatarRezMetrics(true); // force a last packet to be sent.
	}

	LLHUDEffectSpiral* effectp = (LLHUDEffectSpiral*)LLHUDManager::getInstance()->createViewerEffect(LLHUDObject::LL_HUD_EFFECT_POINT, true);
	effectp->setPositionGlobal(gAgent.getPositionGlobal());
	effectp->setColor(LLColor4U(gAgent.getEffectColor()));
	LLHUDManager::getInstance()->sendEffects();
	effectp->markDead();//remove it.

	// Attempt to close all floaters that might be
	// editing things.
	if (gFloaterView)
	{
		// application is quitting
		LLFloaterPopoutManager::popInForQuit(); // [S24]
		gFloaterView->closeAllChildren(true);
		mClosingFloaters = true;
	}

	// Send preferences once, when exiting
	bool include_preferences = true;
	send_viewer_stats(include_preferences);

	gLogoutTimer.reset();
	mQuitRequested = true;

	// S24: kick off the RAM-cache shutdown flush as early as possible, so it
	// runs in parallel with the rest of this quit sequence instead of only
	// getting whatever time is left once cleanup() reaches KVRAMCache::shutdown().
	if (gSavedSettings.getBOOL("KVRAMCacheEnabled") && KVRAMCache::instanceExists())
	{
		KVRAMCache::getInstance()->beginShutdownFlush();
	}
}

static bool finish_quit(const LLSD& notification, const LLSD& response)
{
	S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

	if (option == 0)
	{
		LL_WARNS() << "S24: User confirmed quit" << LL_ENDL;
		LLAppViewer::instance()->armShutdownConsole();

		// [S24] before requestQuit(), so an abort during it still disarms
		if (notification["payload"]["factory_reset"].asBoolean())
		{
			LLAppViewer::instance()->armFactoryReset();
		}

		LLAppViewer::instance()->requestQuit();
	}
	return false;
}
static LLNotificationFunctorRegistration finish_quit_reg("ConfirmQuit", finish_quit);

void LLAppViewer::userQuit(bool factory_reset)
{
	LL_WARNS() << "User requested quit" << LL_ENDL;

	// Quit already in progress: skip the confirm dialog and the second Ares
	// console. Shutdown is already running through idleShutdown().
	if (mQuitRequested)
	{
		LL_WARNS() << "userQuit: quit already in progress, ignoring" << LL_ENDL;
		return;
	}

	if (gDisconnected
		|| !gViewerWindow
		|| !gViewerWindow->getProgressView()
		|| gViewerWindow->getProgressView()->getVisible())
	{
		LL_WARNS() << "S24: Direct quit" << LL_ENDL;
		armShutdownConsole();

		if (factory_reset)
		{
			armFactoryReset();
		}
		requestQuit();
	}
	else
	{
		// S24: Ares console is armed after the user confirms, in finish_quit().
		// [S24] the reset request travels with this prompt; declining it arms nothing
		LLNotificationsUtil::add("ConfirmQuit", LLSD(), LLSD().with("factory_reset", factory_reset));
	}
}

static bool finish_early_exit(const LLSD& notification, const LLSD& response)
{
	LLAppViewer::instance()->forceQuit();
	return false;
}

void LLAppViewer::earlyExit(const std::string& name, const LLSD& substitutions)
{
	LL_WARNS() << "app_early_exit: " << name << LL_ENDL;
	gDoDisconnect = true;
	LLNotificationsUtil::add(name, substitutions, LLSD(), finish_early_exit);
}

// case where we need the viewer to exit without any need for notifications
void LLAppViewer::earlyExitNoNotify()
{
	LL_WARNS() << "app_early_exit with no notification." << LL_ENDL;
	gDoDisconnect = true;
	finish_early_exit(LLSD(), LLSD());
}

void LLAppViewer::abortQuit()
{
	LL_INFOS() << "abortQuit()" << LL_ENDL;
	mQuitRequested = false;
	mClosingFloaters = false;
	mFactoryResetArmed = false; // [S24]
	mShutdownConsolePending = false; // [S24]
}

void LLAppViewer::migrateCacheDirectory()
{
	if (gSavedSettings.getBOOL("MigrateCacheDirectory"))
	{
		gSavedSettings.setBOOL("MigrateCacheDirectory", false);

		std::string old_cache_dir = gDirUtilp->add(gDirUtilp->getOSUserAppDir(), "cache");
		std::string new_cache_dir = gDirUtilp->getCacheDir(true);

		if (gDirUtilp->fileExists(old_cache_dir))
		{
			LL_INFOS() << "Migrating cache from " << old_cache_dir << " to " << new_cache_dir << LL_ENDL;

			// Migrate inventory cache to avoid pain to inventory database after mass update
			S32 file_count = 0;
			std::string file_name;
			std::string mask = "*.*";

			LLDirIterator iter(old_cache_dir, mask);
			while (iter.next(file_name))
			{
				if (file_name == "." || file_name == "..") continue;
				std::string source_path = gDirUtilp->add(old_cache_dir, file_name);
				std::string dest_path = gDirUtilp->add(new_cache_dir, file_name);
				if (!LLFile::rename(source_path, dest_path))
				{
					file_count++;
				}
			}
			LL_INFOS() << "Moved " << file_count << " files" << LL_ENDL;

			// Nuke the old cache
			gDirUtilp->setCacheDir(old_cache_dir);
			purgeCache();
			gDirUtilp->setCacheDir(new_cache_dir);

			if (LLFile::rmdir(old_cache_dir) != 0)
			{
				LL_WARNS() << "could not delete old cache directory " << old_cache_dir << LL_ENDL;
			}
		}
	}
}

//static
U32 LLAppViewer::getTextureCacheVersion()
{
	// Viewer texture cache version, change if the texture cache format changes.
	// 2021-03-10 Bumping up by one to help obviate texture cache issues with
	//            Simple Cache Viewer - see SL-14985 for more information
	//const U32 TEXTURE_CACHE_VERSION = 8;
	const U32 TEXTURE_CACHE_VERSION = 9;

	return TEXTURE_CACHE_VERSION;
}

//static
U32 LLAppViewer::getDiskCacheVersion()
{
	// Viewer disk cache version introduced in Simple Cache Viewer, change if the cache format changes.
	const U32 DISK_CACHE_VERSION = 3;

	return DISK_CACHE_VERSION;
}

//static
U32 LLAppViewer::getObjectCacheVersion()
{
	// Viewer object cache version, change if object update
	// format changes. JC
	const U32 INDRA_OBJECT_CACHE_VERSION = 17;

	return INDRA_OBJECT_CACHE_VERSION;
}

bool LLAppViewer::initCache()
{
	mPurgeCache = false;
	bool read_only = mSecondInstance;
	LLAppViewer::getTextureCache()->setReadOnly(read_only);
	LLVOCache::initParamSingleton(read_only);

	// initialize the new disk cache using saved settings
	const std::string cache_dir_name = gSavedSettings.getString("DiskCacheDirName");

	const U32 MB = 1024 * 1024;
	const uintmax_t MIN_CACHE_SIZE = 896 * MB;
	const uintmax_t MAX_CACHE_SIZE = 32768ll * MB;
	const uintmax_t setting_cache_total_size = uintmax_t(gSavedSettings.getU32("CacheSize")) * MB;
	const uintmax_t cache_total_size = llclamp(setting_cache_total_size, MIN_CACHE_SIZE, MAX_CACHE_SIZE);
	const F64 disk_cache_percent = gSavedSettings.getF32("DiskCachePercentOfTotal");
	const F64 texture_cache_percent = 100.0 - disk_cache_percent;

	// note that the maximum size of this cache is defined as a percentage of the
	// total cache size - the 'CacheSize' pref - for all caches.
	const uintmax_t disk_cache_size = uintmax_t(cache_total_size * disk_cache_percent / 100);
	const bool enable_cache_debug_info = gSavedSettings.getBOOL("EnableDiskCacheDebugInfo");

	bool texture_cache_mismatch = false;
	bool remove_vfs_files = false;
	if (gSavedSettings.getS32("LocalCacheVersion") != LLAppViewer::getTextureCacheVersion())
	{
		texture_cache_mismatch = true;
		if (!read_only)
		{
			gSavedSettings.setS32("LocalCacheVersion", LLAppViewer::getTextureCacheVersion());

			//texture cache version was bumped up in Simple Cache Viewer, and at this point old vfs files are not needed
			remove_vfs_files = true;
		}
	}

	if (!read_only)
	{
		// Purge cache if user requested it
		if (gSavedSettings.getBOOL("PurgeCacheOnStartup") ||
			gSavedSettings.getBOOL("PurgeCacheOnNextStartup"))
		{
			LL_INFOS("AppCache") << "Startup cache purge requested: " << (gSavedSettings.getBOOL("PurgeCacheOnStartup") ? "ALWAYS" : "ONCE") << LL_ENDL;
			gSavedSettings.setBOOL("PurgeCacheOnNextStartup", false);
			mPurgeCache = true;
			// STORM-1141 force purgeAllTextures to get called to prevent a crash here. -brad
			texture_cache_mismatch = true;
		}

		// S24: purge logs if requested, before the logging system opens files
		if (gSavedSettings.getBOOL("PurgeLogsOnNextStartup"))
		{
			LL_INFOS("AppCache") << "S24: Startup logs purge requested" << LL_ENDL;
			gSavedSettings.setBOOL("PurgeLogsOnNextStartup", false);

			std::string logs_dir = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "");
			if (LLFile::isdir(logs_dir))
			{
				// Delete all log files - safe because logging hasn't opened files yet
				S32 deleted = gDirUtilp->deleteFilesInDir(logs_dir, "*");
				LL_INFOS("AppCache") << "S24: Deleted " << deleted << " log files from " << logs_dir << LL_ENDL;
			}
		}

		// We have moved the location of the cache directory over time.
		migrateCacheDirectory();

		// Setup and verify the cache location
		std::string cache_location = gSavedSettings.getString("CacheLocation");
		std::string new_cache_location = gSavedSettings.getString("NewCacheLocation");
		if (new_cache_location != cache_location)
		{
			LL_INFOS("AppCache") << "Cache location changed, cache needs purging" << LL_ENDL;
			gDirUtilp->setCacheDir(gSavedSettings.getString("CacheLocation"));
			purgeCache(); // purge old cache
			const std::string old_disk_cache = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, cache_dir_name);
			if (is_default_cache_location())
			{
				gDirUtilp->deleteDirAndContents(old_disk_cache);
			}
			else if (LLFile::isdir(old_disk_cache))
			{
				// [S24] a chosen folder's "cache" subfolder may be the user's own: only LLDiskCache's files go
				gDirUtilp->deleteFilesInDir(old_disk_cache, "24_cache_*");
				LLFile::rmdir(old_disk_cache, 1);
			}
			gSavedSettings.setString("CacheLocation", new_cache_location);
			gSavedSettings.setString("CacheLocationTopFolder", gDirUtilp->getBaseFileName(new_cache_location));
		}
	}

	if (!gDirUtilp->setCacheDir(gSavedSettings.getString("CacheLocation")))
	{
		LL_WARNS("AppCache") << "Unable to set cache location" << LL_ENDL;
		gSavedSettings.setString("CacheLocation", "");
		gSavedSettings.setString("CacheLocationTopFolder", "");
		gSavedSettings.setString("NewCacheLocation", "");
		gSavedSettings.setString("NewCacheLocationTopFolder", "");
	}

	const std::string cache_dir = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, cache_dir_name);
	LLDiskCache::initParamSingleton(cache_dir, disk_cache_size, enable_cache_debug_info);

	// S24: Initialize KVRAMCache (passive texture buffer)
	if (gSavedSettings.getBOOL("KVRAMCacheEnabled"))
	{
		U32 ram_cache_mb = gSavedSettings.getU32("KVRAMCacheRAMBudgetMB");
		LL_INFOS("AppCache") << "Initializing KVRAM Cache (passive texture buffer)" << LL_ENDL;
		LL_INFOS("AppCache") << "  RAM Cache Budget: " << ram_cache_mb << " MB" << LL_ENDL;
		LL_INFOS("AppCache") << "  NOTE: Ensure system has sufficient RAM beyond this allocation" << LL_ENDL;
		LL_INFOS("AppCache") << "  Recommended: 16GB+ total system RAM when cache enabled" << LL_ENDL;

		KVRAMCache::getInstance()->initializeFromSettings();

		// FIFO deck handles aging naturally through grace-period rotation
		// No need for explicit region-change aging
	}
	else
	{
		LL_INFOS("AppCache") << "KVRAM Cache disabled in settings" << LL_ENDL;
	}

	if (!read_only)
	{
		if (gSavedSettings.getS32("DiskCacheVersion") != LLAppViewer::getDiskCacheVersion())
		{
			LLDiskCache::getInstance()->clearCache();
			remove_vfs_files = true;
			gSavedSettings.setS32("DiskCacheVersion", LLAppViewer::getDiskCacheVersion());
		}

		// [S24] matches on part of a name, so never in a user-chosen folder
		if (remove_vfs_files && is_default_cache_location())
		{
			LLDiskCache::getInstance()->removeOldVFSFiles();
		}

		if (mPurgeCache)
		{
			LLSplashScreen::update(LLTrans::getString("StartupClearingCache"));
			purgeCache();

			// clear the new C++ file system based cache
			LLDiskCache::getInstance()->clearCache();
		}
		else if (gSavedSettings.getBOOL("PurgeDiskCacheOnStartup"))
		{
			// purge excessive files from the new file system based cache
			LLDiskCache::getInstance()->purge();
		}

		// Start disk cache purge thread to
		// purge excessive files from the file system based cache
		LLAppViewer::getPurgeDiskCacheThread()->start();
	}

	LLSplashScreen::update(LLTrans::getString("StartupInitializingTextureCache"));

	// Init the texture cache
	// Allocate 80% of the cache size for textures
	const S64 texture_cache_size = S64(cache_total_size * texture_cache_percent / 100);

	LLAppViewer::getTextureCache()->initCache(LL_PATH_CACHE, texture_cache_size, texture_cache_mismatch);

	const U32 CACHE_NUMBER_OF_REGIONS_FOR_OBJECTS = 128;
	LLVOCache::getInstance()->initCache(LL_PATH_CACHE, CACHE_NUMBER_OF_REGIONS_FOR_OBJECTS, getObjectCacheVersion());

	// Remove old, stale CEF cache folders
	purgeCefStaleCaches();

	return true;
}

void LLAppViewer::addOnIdleCallback(const std::function<void()>& cb)
{
	gMainloopWork.post(cb);
}

void LLAppViewer::loadKeyBindings()
{
	std::string key_bindings_file = gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "key_bindings.xml");
	if (!gDirUtilp->fileExists(key_bindings_file) || !gViewerInput.loadBindingsXML(key_bindings_file))
	{
		// Failed to load custom bindings, try default ones
		key_bindings_file = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "key_bindings.xml");
		if (!gViewerInput.loadBindingsXML(key_bindings_file))
		{
			LLError::LLUserWarningMsg::showMissingFiles();
			LL_ERRS("InitInfo") << "Unable to open default key bindings from " << key_bindings_file << LL_ENDL;
		}
	}
	LLUrlRegistry::instance().setKeybindingHandler(&gViewerInput);
}

// S24: deliberately a no-op, not a selective clean. CEF manages a full
// Chrome-profile layout (<hostname>\Default\Network\Cookies) under each
// cache folder, not a flat one - a prior version of this function deleted
// anything not named "Cookies"/"Cookies-journal"/"Local Storage" directly
// inside each folder, which meant the whole "Default" directory (never
// matching that allowlist) was wiped every startup. Hostname-keying already
// bounds the folder count to the small, stable set of domains actually
// visited, so purging contents isn't worth the risk of guessing CEF's
// internal layout wrong again. Left as a named function, not removed, so a
// future real need to reclaim disk space has an obvious place to add a
// clean scoped to CEF's documented profile folder names.
void LLAppViewer::purgeCefStaleCaches()
{
	// TODO: we really shouldn't use a hard coded name for the cache folder here...
	const std::string browser_parent_cache = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "cef_cache");
	if (!LLFile::isdir(browser_parent_cache))
	{
		return;
	}
}

void LLAppViewer::purgeCache()
{
	LL_INFOS("AppCache") << "Purging Cache and Texture Cache..." << LL_ENDL;
	LLAppViewer::getTextureCache()->purgeCache(LL_PATH_CACHE);
	LLVOCache::getInstance()->removeCache(LL_PATH_CACHE);
	LLViewerShaderMgr::instance()->clearShaderCache();
	purgeCefStaleCaches();
	removeCacheFiles("*");
}

//purge cache immediately, do not wait until the next login.
void LLAppViewer::purgeCacheImmediate()
{
	LL_INFOS("AppCache") << "Purging Object Cache and Texture Cache immediately..." << LL_ENDL;
	LLAppViewer::getTextureCache()->purgeCache(LL_PATH_CACHE, false);
	if (LLVOCache::instanceExists())
	{
		LLVOCache::getInstance()->removeCache(LL_PATH_CACHE, true);
	}
	else if (!mSecondInstance)
	{
		// LLVOCache requires parameters to be initialized, if it's not there, try manually
		std::string mask = "*";
		std::string cache_dir = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "objectcache");
		LL_INFOS() << "Removing cache at " << cache_dir << LL_ENDL;
		gDirUtilp->deleteFilesInDir(cache_dir, mask); //delete all files
		LLFile::rmdir(cache_dir);
	}
}

std::string LLAppViewer::getSecondLifeTitle() const
{
	return LLTrans::getString("APP_NAME");
}

std::string LLAppViewer::getWindowTitle() const
{
	return gWindowTitle;
}

// Callback from a dialog indicating user was logged out.
bool finish_disconnect(const LLSD& notification, const LLSD& response)
{
	S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

	if (1 == option)
	{
		LLAppViewer::instance()->forceQuit();
	}
	return false;
}

// Callback from an early disconnect dialog, force an exit
bool finish_forced_disconnect(const LLSD& notification, const LLSD& response)
{
	LLAppViewer::instance()->forceQuit();
	return false;
}

void LLAppViewer::forceDisconnect(const std::string& mesg)
{
	if (gDoDisconnect)
	{
		// Already popped up one of these dialogs, don't
		// do this again.
		return;
	}

	// *TODO: Translate the message if possible
	std::string big_reason = LLAgent::sTeleportErrorMessages[mesg];
	if (big_reason.size() == 0)
	{
		big_reason = mesg;
	}

	LLSD args;
	gDoDisconnect = true;

	if (LLStartUp::getStartupState() < STATE_STARTED)
	{
		// Tell users what happened
		args["ERROR_MESSAGE"] = big_reason;
		LLNotificationsUtil::add("ErrorMessage", args, LLSD(), &finish_forced_disconnect);
	}
	else
	{
		sendSimpleLogoutRequest();
		args["MESSAGE"] = big_reason;
		LLNotificationsUtil::add("YouHaveBeenLoggedOut", args, LLSD(), &finish_disconnect);
	}
}

void LLAppViewer::badNetworkHandler()
{
	// Dump the packet
	gMessageSystem->dumpPacketToLog();

	// Flush all of our caches on exit in the case of disconnect due to
	// invalid packets.

	mPurgeCacheOnExit = true;

	std::ostringstream message;
	message <<
		"The viewer has detected mangled network data indicative\n"
		"of a bad upstream network connection or an incomplete\n"
		"local installation of " << LLAppViewer::instance()->getSecondLifeTitle() << ". \n"
		" \n"
		"Try uninstalling and reinstalling to see if this resolves \n"
		"the issue. \n"
		" \n"
		"If the problem continues, see the Tech Support FAQ at: \n"
		"www.secondlife.com/support";
	forceDisconnect(message.str());

	LLApp::instance()->writeMiniDump();
}

// This routine may get called more than once during the shutdown process.
// This can happen because we need to get the screenshot before the window
// is destroyed.
void LLAppViewer::saveFinalSnapshot()
{
	if (!mSavedFinalSnapshot)
	{
		gSavedSettings.setVector3d("FocusPosOnLogout", gAgentCamera.calcFocusPositionTargetGlobal());
		gSavedSettings.setVector3d("CameraPosOnLogout", gAgentCamera.calcCameraPositionTargetGlobal());
		gViewerWindow->setCursor(UI_CURSOR_WAIT);
		gAgentCamera.changeCameraToThirdPerson(false);    // don't animate, need immediate switch
		gSavedSettings.setBOOL("ShowParcelOwners", false);
		idle();

		std::string snap_filename = gDirUtilp->getLindenUserDir();
		snap_filename += gDirUtilp->getDirDelimiter();
		snap_filename += LLStartUp::getScreenLastFilename();
		// use full pixel dimensions of viewer window (not post-scale dimensions)
		gViewerWindow->saveSnapshot(snap_filename,
			gViewerWindow->getWindowWidthRaw(),
			gViewerWindow->getWindowHeightRaw(),
			false,
			gSavedSettings.getBOOL("RenderHUDInSnapshot"),
			true,
			false,
			LLSnapshotModel::SNAPSHOT_TYPE_COLOR,
			LLSnapshotModel::SNAPSHOT_FORMAT_PNG);
		mSavedFinalSnapshot = true;

		if (gAgent.isInHomeRegion())
		{
			LLVector3d home;
			if (gAgent.getHomePosGlobal(&home) && dist_vec(home, gAgent.getPositionGlobal()) < 10)
			{
				// We are at home position or close to it, see if we need to create home screenshot
				// Notes:
				// 1. It might be beneficial to also replace home if file is too old
				// 2. This is far from best way/place to update screenshot since location might be not fully loaded,
				// but we don't have many options
				std::string snap_home = gDirUtilp->getLindenUserDir();
				snap_home += gDirUtilp->getDirDelimiter();
				snap_home += LLStartUp::getScreenHomeFilename();
				if (!gDirUtilp->fileExists(snap_home))
				{
					// We are at home position yet no home image exist, fix it
					LLFile::copy(snap_filename, snap_home);
				}
			}
		}
	}
}

static const char PRODUCTION_CACHE_FORMAT_STRING[] = "%s.%s";
static const char GRID_CACHE_FORMAT_STRING[] = "%s.%s.%s";
std::string get_name_cache_filename(const std::string& base_file, const std::string& extention)
{
	std::string filename;
	std::string path(gDirUtilp->getExpandedFilename(LL_PATH_CACHE, base_file));
	if (LLGridManager::getInstance()->isInProductionGrid())
	{
		filename = llformat(PRODUCTION_CACHE_FORMAT_STRING, path.c_str(), extention.c_str());
	}
	else
	{
		// NOTE: The inventory cache filenames now include the grid name.
		// Add controls against directory traversal or problematic pathname lengths
		// if your viewer uses grid names from an untrusted source.
		const std::string& grid_id_str = LLGridManager::getInstance()->getGridId();
		const std::string& grid_id_lower = utf8str_tolower(grid_id_str);
		filename = llformat(GRID_CACHE_FORMAT_STRING, path.c_str(), grid_id_lower.c_str(), extention.c_str());
	}
	return filename;
}

void LLAppViewer::loadNameCache()
{
	// display names cache
	std::string filename = get_name_cache_filename("avatar_name_cache", "xml");
	LL_INFOS("AvNameCache") << filename << LL_ENDL;
	llifstream name_cache_stream(filename.c_str());
	if (name_cache_stream.is_open())
	{
		if (!LLAvatarNameCache::getInstance()->importFile(name_cache_stream))
		{
			LL_WARNS("AppInit") << "removing invalid '" << filename << "'" << LL_ENDL;
			name_cache_stream.close();
			LLFile::remove(filename);
		}
	}

	if (!gCacheName) return;

	// is there a reason for the "cache" extention?
	std::string name_cache = get_name_cache_filename("name", "cache");
	llifstream cache_file(name_cache.c_str());
	if (cache_file.is_open())
	{
		if (gCacheName->importFile(cache_file)) return;
	}
}

void LLAppViewer::saveNameCache()
{
	// display names cache
	std::string filename = get_name_cache_filename("avatar_name_cache", "xml");
	llofstream name_cache_stream(filename.c_str());
	if (name_cache_stream.is_open())
	{
		LLAvatarNameCache::getInstance()->exportFile(name_cache_stream);
	}

	// real names cache
	if (gCacheName)
	{
		std::string name_cache = get_name_cache_filename("name", "cache");
		llofstream cache_file(name_cache.c_str());
		if (cache_file.is_open())
		{
			gCacheName->exportFile(cache_file);
		}
	}
}

/*!	@brief		This class is an LLFrameTimer that can be created with
				an elapsed time that starts counting up from the given value
				rather than 0.0.

				Otherwise it behaves the same way as LLFrameTimer.
*/
class LLFrameStatsTimer : public LLFrameTimer
{
public:
	LLFrameStatsTimer(F64 elapsed_already = 0.0)
		: LLFrameTimer()
	{
		mStartTime -= elapsed_already;
	}
};

static LLTrace::BlockTimerStatHandle FTM_AUDIO_UPDATE("Update Audio");
static LLTrace::BlockTimerStatHandle FTM_CLEANUP("Cleanup");
static LLTrace::BlockTimerStatHandle FTM_CLEANUP_DRAWABLES("Drawables");
static LLTrace::BlockTimerStatHandle FTM_LOD_UPDATE("Update LOD");
static LLTrace::BlockTimerStatHandle FTM_OBJECTLIST_UPDATE("Update Objectlist");
static LLTrace::BlockTimerStatHandle FTM_REGION_UPDATE("Update Region");
static LLTrace::BlockTimerStatHandle FTM_WORLD_UPDATE("Update World");
static LLTrace::BlockTimerStatHandle FTM_NETWORK("Network");
static LLTrace::BlockTimerStatHandle FTM_AGENT_POSITION("Agent Position");
static LLTrace::BlockTimerStatHandle FTM_HUD_EFFECTS("HUD Effects");

///////////////////////////////////////////////////////
// idle()
//
// Called every time the window is not doing anything.
// Receive packets, update statistics, and schedule a redisplay.
///////////////////////////////////////////////////////
	// S24: idle() runs every frame - avoid unnecessary branching/logging here.

void LLAppViewer::idle()
{
	// ─────────────────────────────────────────────────────────────────────────
// SECTION 1: Frame Timing & Core Updates (~0.1–0.2ms)
// Modernised structure, identical behaviour.
// ─────────────────────────────────────────────────────────────────────────

// Frame delta timer
	static LLTimer sIdleTimer;

	// -------------------------------------------------------------------------
	// 1. Core timing updates
	// -------------------------------------------------------------------------
	LLFrameTimer::updateFrameTime();     // global frame clock
	LLFrameTimer::updateFrameCount();    // increments global frame index
	LLEventTimer::updateClass();         // drives event timers

	// NOTE: LLApp::stepFrame() would do some of this, but LLRunner is unused.
	// Keeping explicit calls avoids hidden behaviour changes.

	// -------------------------------------------------------------------------
	// 2. UI / animation / lifecycle updates
	// -------------------------------------------------------------------------
	LLNotificationsUI::LLToast::updateClass();   // toast lifecycle
	LLSmoothInterpolation::updateInterpolants(); // smooth motion
	LLMortician::updateClass();                  // deferred deletes

	// Background picker threads (file dialogs)
	LLFilePickerThread::clearDead();
	LLDirPickerThread::clearDead();

	// S24 : per-frame websocket server housekeeping (JSON-RPC request and handshake
	// timeouts); nothing else drives LLWebsocketMgr::update()
	if (LLWebsocketMgr::instanceExists())
	{
		LLWebsocketMgr::instance().update();
	}

	// Raw frame delta (unclamped; Section 3 handles dt sanity)
	F32 dt_raw = sIdleTimer.getElapsedTimeAndResetF32();

	// -------------------------------------------------------------------------
	// 3. Rendering‑related state updates
	// -------------------------------------------------------------------------
	LLGLTFMaterialList::flushUpdates();  // GLTF material sync

	// -------------------------------------------------------------------------
	// 4. Misc. viewer systems
	// -------------------------------------------------------------------------

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 2: Main Work Queue Processing (~0.5–1ms)
	// Modernised, deterministic, and precision‑safe.
	// ─────────────────────────────────────────────────────────────────────────
	//
	// We run the main-thread work queue for a bounded time slice.
	// The user setting "MainWorkTime" is in fractional milliseconds.
	// We convert it once per setting change, not per frame.
	//

	// Cached timeslice in nanoseconds (updated only when the setting changes)
	static std::chrono::nanoseconds sMainWorkTimeslice{ 0 };

	// Track last seen setting to detect changes
	static F32 sLastMainWorkTimeRaw = -1.f;

	// Fetch current setting
	static LLCachedControl<F32> main_work_time(gSavedSettings, "MainWorkTime"); // [S24]
	F32 mainWorkTimeRaw = main_work_time;

	// Update cached timeslice only if the setting changed
	if (mainWorkTimeRaw != sLastMainWorkTimeRaw)
	{
		sLastMainWorkTimeRaw = mainWorkTimeRaw;

		// Convert ms → ns with full precision
		// (float → double → int64 avoids truncation drift)
		const double ns = static_cast<double>(mainWorkTimeRaw) * 1'000'000.0;
		sMainWorkTimeslice = std::chrono::nanoseconds{
			static_cast<std::chrono::nanoseconds::rep>(ns)
		};
	}

	// Run the work queue for the configured slice
	gMainloopWork.runFor(sMainWorkTimeslice);


	// S24: dt is clamped only to guard against pathological spikes (debugger
	// halts, alt-tab, driver resets), not to shape performance. gFPSClamped is
	// smoothed for UI/telemetry only and does not affect simulation/rendering.

	// Reasonable dt bounds (protect against nonsense, not real frames)
	static constexpr F32 MIN_REASONABLE_DT = 0.0005f;   // 2000 FPS ceiling
	static constexpr F32 MAX_REASONABLE_DT = 0.25f;     // 4 FPS floor

	// Clamp dt to sane values (not performance shaping, just sanity shaping)
	F32 dt_safe = llclamp(dt_raw, MIN_REASONABLE_DT, MAX_REASONABLE_DT);

	// Stable global frame delta (used by systems that need a predictable dt)
	gFrameDTClamped = dt_safe;

	// Instantaneous FPS from the safe dt
	F32 fps_instant = 1.f / dt_safe;

	// Smooth FPS for UI/debug overlays (first‑order IIR low‑pass)
	static constexpr F32 FPS_SMOOTHING = 0.2f;  // 20% new, 80% history
	gFPSClamped = lerp(gFPSClamped, fps_instant, FPS_SMOOTHING);

	// Must wait until both have avatar object and mute list, so poll
	// here.
	LLIMProcessing::requestOfflineMessages();

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 4: Startup State Check - Early Exit Path (~0.1ms or return)
	// ─────────────────────────────────────────────────────────────────────────
	///////////////////////////////////
	//
	// Special case idle if still starting up
	//
	if (LLStartUp::getStartupState() < STATE_STARTED)
	{
		// Skip rest if idle startup returns false (essentially, no world yet)
		if (!idle_startup())
		{
			return;
		}
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 5: Agent State & Network Updates (~1-2ms)
	// ─────────────────────────────────────────────────────────────────────────
	F32 yaw = 0.f;				// radians

	if (!gDisconnected)
	{
		LL_RECORD_BLOCK_TIME(FTM_NETWORK);
		// Update spaceserver timeinfo
		LLWorld::getInstance()->setSpaceTimeUSec(LLWorld::getInstance()->getSpaceTimeUSec() + (U64)(dt_raw * USEC_PER_SEC));

		//////////////////////////////////////
		//
		// Update simulator agent state
		//

		static LLCachedControl<bool> rotate_right(gSavedSettings, "RotateRight"); // [S24]
		if (rotate_right)
		{
			gAgent.moveYaw(-1.f);
		}

		{
			// Handle automatic walking towards points
			gAgentPilot.updateTarget();
			gAgent.autoPilot(&yaw);
		}

		// S24 : game controller input -> agent actions
		gAgent.updateGameControlMode();

		// Read the control flags before applyExternalActions() folds controller
		// movement into them, so keyboard-derived state never echoes controller output.
		LLGameControl::setExternalInput(gAgent.getControlFlags(), gAgent.getGameControlButtonsFromKeys(), gAgent.getRunning());

		if (LLGameControl::getAgentControlMode() == LLGameControl::CONTROL_MODE_CURSOR)
		{
			LLCoordYUp cursor_pos = gViewerWindow->getCurrentMouse();
			S32 rect_width = gViewerWindow->getWindowWidthScaled();
			S32 rect_height = gViewerWindow->getWindowHeightScaled();
			S32 pixel_x = llclamp(cursor_pos.mX, 0, rect_width);
			S32 pixel_y = llclamp(rect_height - cursor_pos.mY, 0, rect_height);
			LLGameControl::setMouseCursorPosition(pixel_x, pixel_y, rect_width, rect_height);
			LLGameControl::setMouseCursorButtons(gViewerWindow->getLeftMouseDown(), gViewerWindow->getRightMouseDown());
		}

		// Recompute canonical controller state and send it when it changed, but
		// only if the region advertises "GameControlEnabled".  While unsupported
		// the resend deadline is left alone, so the first frame after the feature
		// appears sends immediately.
		if (LLGameControl::computeFinalStateAndCheckForChanges())
		{
			LLViewerRegion* regionp = gAgent.getRegion();
			if (regionp && regionp->gameControlEnabled())
			{
				sendGameControlData();
			}
		}
		if (LLGameControl::willControlAvatar() || LLGameControl::willControlFlycam())
		{
			LLGameControl::AgentActions game_control_actions = LLGameControl::computeAgentActions();
			gAgent.applyExternalActions(game_control_actions);
		}

		// S24 : a simulated button held when the controller stops driving the agent is released
		if (!(LLGameControl::willControlAvatar() || LLGameControl::willControlFlycam()))
		{
			gAgent.releaseSimulatedMouseButtons();
		}

		send_agent_update(false);

		// When appropriate, update agent location to the simulator.
		// the agent's ephemeral ControlFlags (whether an AgentUpdate was
		// actually sent or not) because these will be recomputed based on
		// timing out doesn't warranty that an update will be sent,
		gAgent.resetControlFlags();
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 6: Statistics Management (~0.1-0.5ms)
	// ─────────────────────────────────────────────────────────────────────────
	//////////////////////////////////////
	//
	// Manage statistics
	//
	//
	{
		// Initialize the viewer_stats_timer with an already elapsed time
		// of SEND_STATS_PERIOD so that the initial stats report will
		// be sent immediately.
		static LLFrameStatsTimer viewer_stats_timer(SEND_STATS_PERIOD);

		// Update session stats every large chunk of time
		// *FIX: (?) SAMANTHA
		if (viewer_stats_timer.getElapsedTimeF32() >= SEND_STATS_PERIOD && !gDisconnected)
		{
			bool include_preferences = false;
			send_viewer_stats(include_preferences);
			viewer_stats_timer.reset();
		}

		// S24: disabled - was spammy per-5-second debug-only logging.
		// Print the object debugging stats
		// static LLFrameTimer object_debug_timer;
		// if (object_debug_timer.getElapsedTimeF32() > 5.f)
		// {
		// 	   object_debug_timer.reset();
		// 	   if (gObjectList.mNumDeadObjectUpdates) { LL_INFOS() << ... }
		// 	   if (gObjectList.mNumUnknownUpdates) { LL_INFOS() << ... }
		// }
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 7: Network Processing (~1-2ms)
	// ─────────────────────────────────────────────────────────────────────────
	if (!gDisconnected)
	{
		////////////////////////////////////////////////
		//
		// Network processing
		//
		// NOTE: Starting at this point, we may still have pointers to "dead" objects
		// floating throughout the various object lists.
		//
		idleNameCache();
		idleNetwork();

		// Check for away from keyboard, kick idle agents.
		idle_afk_check();

		//  Update statistics for this frame
		update_statistics();
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 8: UI & Event Processing (~1-2ms)
	// ─────────────────────────────────────────────────────────────────────────
	//
	// Handle the regular UI idle callbacks as well as
	// hover callbacks
	//

	{
		// Do event notifications if necessary.  Yes, we may want to move this elsewhere.
		gEventNotifier.update();

		gIdleCallbacks.callFunctions();
		gInventory.idleNotifyObservers();
		LLAvatarTracker::instance().idleNotifyObservers();
	}

	// S24: metricsSend() (periodic usage telemetry to LL servers) intentionally
	// removed for privacy - do not re-add.

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 10: UI Updates (~1-2ms)
	// ─────────────────────────────────────────────────────────────────────────
	// Update layonts, handle mouse events, tooltips, e t c
	// updateUI() needs to be called even in case viewer disconected
	// since related notification still needs handling and allows
	// opening chat.
	gViewerWindow->updateUI();

	if (gDisconnected)
	{
		return;  // Early exit if disconnected
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 11: Teleport Processing (~varies, can be expensive)
	// ─────────────────────────────────────────────────────────────────────────
	if (gTeleportDisplay)
	{
		if (gAgent.getTeleportState() == LLAgent::TELEPORT_ARRIVING)
		{
			// Teleported, but waiting for things to load, start processing surface data
			{
				LL_RECORD_BLOCK_TIME(FTM_NETWORK);
				gVLManager.unpackData();
			}
			{
				LL_RECORD_BLOCK_TIME(FTM_REGION_UPDATE);
				const F32 max_region_update_time = .001f; // 1ms
				LLWorld::getInstance()->updateRegions(max_region_update_time);
			}
		}

		return;
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 12: Agent & Camera Movement (~1-2ms)
	// ─────────────────────────────────────────────────────────────────────────
	///////////////////////////////////////
	// Agent and camera movement
	//
	LLCoordYUp current_mouse = gViewerWindow->getCurrentMouse();

	{
		// After agent and camera moved, figure out if we need to
		// deselect objects.
		LLSelectMgr::getInstance()->deselectAllIfTooFar();
	}

	{
		// Handle pending gesture processing
		LL_RECORD_BLOCK_TIME(FTM_AGENT_POSITION);
		LLGestureMgr::instance().update();

		gAgent.updateAgentPosition(gFrameDTClamped, yaw, current_mouse.mX, current_mouse.mY);
	}

	{
		// S24: update independent of UI visibility so playback continues
		// smoothly even when the UI is hidden (Ctrl+Shift+F1).
		LLFloaterCamera::updateCameraRecorder(gFrameDTClamped);
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 13: Object Updates & Scene Graph (~2-4ms - EXPENSIVE)
	// ─────────────────────────────────────────────────────────────────────────
	{
		LL_RECORD_BLOCK_TIME(FTM_OBJECTLIST_UPDATE);

		if (!(logoutRequestSent() && hasSavedFinalSnapshot()))
		{
			gObjectList.update(gAgent);
			LL::GLTFSceneManager::instance().update();
		}
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 14: Dead Object Cleanup (~0.5-1ms)
	// ─────────────────────────────────────────────────────────────────────────
	//////////////////////////////////////
	//
	// Deletes objects...
	// Has to be done after doing idleUpdates (which can kill objects)
	//

	{
		LL_RECORD_BLOCK_TIME(FTM_CLEANUP);
		gObjectList.cleanDeadObjects();
	}

	{
		LL_RECORD_BLOCK_TIME(FTM_CLEANUP_DRAWABLES);
		LLDrawable::cleanupDeadDrawables();
	}

	//
	// After this point, in theory we should never see a dead object
	// in the various object/drawable lists.
	//

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 15: HUD Effects (~0.2-0.5ms)
	// ─────────────────────────────────────────────────────────────────────────
	//////////////////////////////////////
	//
	// Update/send HUD effects
	//
	// At this point, HUD effects may clean up some references to
	// dead objects.
	//

	{
		LL_RECORD_BLOCK_TIME(FTM_HUD_EFFECTS);
		LLSelectMgr::getInstance()->updateEffects();
		LLHUDManager::getInstance()->cleanupEffects();
		LLHUDManager::getInstance()->sendEffects();
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 16: Network Data Processing (~0.5-1ms)
	// ─────────────────────────────────────────────────────────────────────────
	////////////////////////////////////////
	//
	// Unpack layer data that we've received
	//

	{
		LL_RECORD_BLOCK_TIME(FTM_NETWORK);
		gVLManager.unpackData();
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 17: Surface & Region Updates (~0.5-1ms)
	// ─────────────────────────────────────────────────────────────────────────
	/////////////////////////
	//
	// Update surfaces, and surface textures as well.
	//

	LLWorld::getInstance()->updateVisibilities();
	{
		const F32 max_region_update_time = .001f; // 1ms
		LL_RECORD_BLOCK_TIME(FTM_REGION_UPDATE);
		LLWorld::getInstance()->updateRegions(max_region_update_time);
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 18: Weather & Environmental Effects (~0.2–0.5ms)
	// Modernised, branch‑predictor friendly, and fully valid viewer code.
	// ─────────────────────────────────────────────────────────────────────────

	// This receives the agent's position in region-local coordinates.
	LLVector3 wind_position_region;

	// Resolve region once (fills wind_position_region as a side effect)
	LLViewerRegion* const regionp =
		LLWorld::getInstance()->resolveRegionGlobal(
			wind_position_region,
			gAgent.getPositionGlobal()
		);

	// Fast path: no region → no wind
	if (!regionp)
	{
		gWindVec.setVec(0.f, 0.f, 0.f);
		return;
	}

	// Cache reference to region wind system
	LLWind& wind = regionp->mWind;

	// Instantaneous wind vector
	gWindVec = wind.getVelocity(wind_position_region);


	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 19: World Update & Particle Systems (~1-3ms - CAN BE EXPENSIVE)
	// ─────────────────────────────────────────────────────────────────────────
	//////////////////////////////////////
	//
	// Sort and cull in the new renderer are moved to pipeline.cpp
	// Here, particles are updated and drawables are moved.
	//

	{
		LL_RECORD_BLOCK_TIME(FTM_WORLD_UPDATE);
		DXPipeline::updateMove(gPipeline);
	}

	LLWorld::getInstance()->updateParticles();

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 20: Camera Control (~0.2–0.5ms)
	// Modernised: branch‑predictor friendly, avoids redundant virtual calls.
	// ─────────────────────────────────────────────────────────────────────────

	auto& joystick = *LLViewerJoystick::getInstance();
	const bool pilot_playing = gAgentPilot.isPlaying();
	const bool pilot_override = pilot_playing && gAgentPilot.getOverrideCamera();
	const bool joy_override = joystick.getOverrideCamera();
	const bool build_mode = LLToolMgr::getInstance()->inBuildMode();

	if (pilot_override)
	{
		gAgentPilot.moveCamera();
	}
	else if (joy_override)
	{
		joystick.moveFlycam();
	}
	else if (gAgent.isUsingFlycam())
	{
		// game-control / keyboard flycam
		gAgent.updateFlycam();
	}
	else
	{
		if (build_mode)
		{
			joystick.moveObjects();
		}

		gAgentCamera.updateCamera();
	}


	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 21: Media, Marketplace & Misc Updates (~0.5-1ms)
	// ─────────────────────────────────────────────────────────────────────────
	// update media focus
	LLViewerMediaFocus::getInstance()->update();

	// Update marketplace
	LLMarketplaceInventoryImporter::update();
	LLMarketplaceInventoryNotifications::update();

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 22: LOD Calculations (~0.5-1ms)
	// ─────────────────────────────────────────────────────────────────────────
	// objects and camera should be in sync, do LOD calculations now
	{
		LL_RECORD_BLOCK_TIME(FTM_LOD_UPDATE);
		gObjectList.updateApparentAngles(gAgent);
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 23: Avatar Rendering & Audio (~0.5-1.5ms)
	// ─────────────────────────────────────────────────────────────────────────
	// Update AV render info
	LLAvatarRenderInfoAccountant::getInstance()->idle();

	{
		LL_RECORD_BLOCK_TIME(FTM_AUDIO_UPDATE);

		if (gAudiop)
		{
			audio_update_volume(false);
			audio_update_listener();
			audio_update_wind(false);
			audio_update_stream_metadata();
			audio_update_equalizer();

			// this line actually commits the changes we've made to source positions, etc.
			gAudiop->idle();
		}
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 24: Shutdown Processing (conditional)
	// ─────────────────────────────────────────────────────────────────────────
	// Handle shutdown process, for example,
	// wait for floaters to close, send quit message,
	// forcibly quit if it has taken too long
	if (mQuitRequested)
	{
		idleShutdown();
	}

}

void LLAppViewer::idleShutdown()
{
	// Wait for all modal alerts to get resolved
	if (LLModalDialog::activeCount() > 0)
	{
		return;
	}

	// close IM interface
	if (gIMMgr)
	{
		gIMMgr->disconnectAllSessions();
	}

	// Wait for all floaters to get resolved
	if (gFloaterView)
	{
		if (!mClosingFloaters)
		{
			LLFloaterPopoutManager::popInForQuit(); // [S24]
			gFloaterView->closeAllChildren(true);
			mClosingFloaters = true;
			return;
		}
		if (!gFloaterView->allChildrenClosed())
		{
			return;
		}
	}

	// ProductEngine: Try moving this code to where we shut down sTextureCache in cleanup()
	// *TODO: ugly
	static bool saved_teleport_history = false;
	if (!saved_teleport_history)
	{
		saved_teleport_history = true;
		LLLocationHistory::getInstance()->save(); // *TODO: find a better place for doing this
		return;
	}

	static bool saved_snapshot = false;
	if (!saved_snapshot)
	{
		saved_snapshot = true;
		saveFinalSnapshot();
		return;
	}

	const F32 SHUTDOWN_UPLOAD_SAVE_TIME = 5.f;

	S32 pending_uploads = gAssetStorage->getNumPendingUploads();
	if (pending_uploads > 0
		&& gLogoutTimer.getElapsedTimeF32() < SHUTDOWN_UPLOAD_SAVE_TIME
		&& !logoutRequestSent())
	{
		static S32 total_uploads = 0;
		// Sometimes total upload count can change during logout.
		total_uploads = llmax(total_uploads, pending_uploads);
		gViewerWindow->setShowProgress(true);
		S32 finished_uploads = total_uploads - pending_uploads;
		F32 percent = 100.f * finished_uploads / total_uploads;
		gViewerWindow->setProgressPercent(percent);
		gViewerWindow->setProgressString(LLTrans::getString("SavingSettings"));
		return;
	}

	// S24: logout is not delayed waiting for telemetry uploads (that wait,
	// up to SHUTDOWN_UPLOAD_SAVE_TIME, was removed).

	// All floaters are closed.  Tell server we want to quit.
	if (!logoutRequestSent())
	{
		// Fence outstanding history work before logout tears down its account and capability context.
		LLChatServiceHistory::stop();

		// S24: if disconnected during shutdown (e.g. from a failed TP), don't
		// try to send logout - just force quit immediately.
		if (gDisconnected)
		{
			LL_WARNS() << "idleShutdown: disconnected before logout sent - forcing immediate quit" << LL_ENDL;
			forceQuit();
			return;
		}

		showPendingShutdownConsole(); // [S24] floaters resolved, logout cannot be taken back
		sendLogoutRequest();

		// Wait for a LogoutReply message
		gViewerWindow->setShowProgress(true);
		gViewerWindow->setProgressPercent(100.f);
		gViewerWindow->setProgressString(LLTrans::getString("LoggingOut"));
		return;
	}

	// S24: reduce timeout when disconnected - no point waiting for replies.
	F32 effectiveTimeout = gDisconnected ? 1.0f : gLogoutMaxTime;

	// Make sure that we quit if we haven't received a reply from the server.
	if (logoutRequestSent()
		&& gLogoutTimer.getElapsedTimeF32() > effectiveTimeout)
	{
		if (gDisconnected)
		{
			LL_WARNS() << "idleShutdown: disconnected state detected - forcing quit after 1s" << LL_ENDL;
		}
		forceQuit();
		return;
	}
}

void LLAppViewer::sendLogoutRequest()
{
	if (!mLogoutRequestSent && gMessageSystem)
	{
		//Set internal status variables and marker files before actually starting the logout process
		gLogoutInProgress = true;
		if (!mSecondInstance)
		{
			mLogoutMarkerFileName = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, LOGOUT_MARKER_FILE_NAME);
			try
			{
				if (!mLogoutMarkerFile.getFileHandle())
				{
					mLogoutMarkerFile.open(mLogoutMarkerFileName, LL_APR_WB);
					if (mLogoutMarkerFile.getFileHandle())
					{
						LL_INFOS("MarkerFile") << "Created logout marker file '" << mLogoutMarkerFileName << "' " << LL_ENDL;
						recordMarkerVersion(mLogoutMarkerFile);
					}
					else
					{
						LL_WARNS("MarkerFile") << "Cannot create logout marker file " << mLogoutMarkerFileName << LL_ENDL;
					}
				}
				else
				{
					LL_WARNS("MarkerFile") << "Atempted to reopen file '" << mLogoutMarkerFileName << "' " << LL_ENDL;
				}
			}
			catch (...)
			{
				LL_WARNS("MarkerFile") << "Cannot create logout marker file " << mLogoutMarkerFileName << LL_ENDL;
			}
		}
		else
		{
			LL_INFOS("MarkerFile") << "Did not logout marker file because this is a second instance" << LL_ENDL;
		}

		LLMessageSystem* msg = gMessageSystem;
		msg->newMessageFast(_PREHASH_LogoutRequest);
		msg->nextBlockFast(_PREHASH_AgentData);
		msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
		msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
		gAgent.sendReliableMessage();

		LL_INFOS("Agent") << "Logging out as agent: " << gAgent.getID() << " Session: " << gAgent.getSessionID() << LL_ENDL;

		gLogoutTimer.reset();
		gLogoutMaxTime = LOGOUT_REQUEST_TIME;
		mLogoutRequestSent = true;

		LLVoiceClient::setVoiceEnabled(false);
	}
}

void LLAppViewer::sendSimpleLogoutRequest()
{
	if (!mLogoutRequestSent && gMessageSystem)
	{
		gLogoutInProgress = true;

		LLMessageSystem* msg = gMessageSystem;
		msg->newMessageFast(_PREHASH_LogoutRequest);
		msg->nextBlockFast(_PREHASH_AgentData);
		msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
		msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
		gAgent.sendReliableMessage();

		LL_INFOS("Agent") << "Logging out as agent: " << gAgent.getID() << " Session: " << gAgent.getSessionID() << LL_ENDL;

		gLogoutTimer.reset();
		gLogoutMaxTime = LOGOUT_REQUEST_TIME;
		mLogoutRequestSent = true;
	}
}

void LLAppViewer::updateNameLookupUrl(const LLViewerRegion* regionp)
{
	if (!regionp || !regionp->capabilitiesReceived())
	{
		return;
	}

	LLAvatarNameCache* name_cache = LLAvatarNameCache::getInstance();
	bool had_capability = LLAvatarNameCache::getInstance()->hasNameLookupURL();
	std::string name_lookup_url;
	name_lookup_url.reserve(128); // avoid a memory allocation below
	name_lookup_url = regionp->getCapability("GetDisplayNames");
	bool have_capability = !name_lookup_url.empty();
	if (have_capability)
	{
		// we have support for display names, use it
		auto url_size = name_lookup_url.size();
		// capabilities require URLs with slashes before query params:
		// https://<host>:<port>/cap/<uuid>/?ids=<blah>
		// but the caps are granted like:
		// https://<host>:<port>/cap/<uuid>
		if (url_size > 0 && name_lookup_url[url_size - 1] != '/')
		{
			name_lookup_url += '/';
		}
		name_cache->setNameLookupURL(name_lookup_url);
	}
	else
	{
		// Display names not available on this region
		name_cache->setNameLookupURL(std::string());
	}

	// Error recovery - did we change state?
	if (had_capability != have_capability)
	{
		// name tags are persistant on screen, so make sure they refresh
		LLVOAvatar::invalidateNameTags();
	}
}

void LLAppViewer::postToMainCoro(const LL::WorkQueue::Work& work)
{
	gMainloopWork.post(work);
}

void LLAppViewer::createErrorMarker(eLastExecEvent error_code) const
{
	if (!mSecondInstance)
	{
		std::string error_marker = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, ERROR_MARKER_FILE_NAME);

		LLAPRFile file;
		file.open(error_marker, LL_APR_WB);
		if (file.getFileHandle())
		{
			recordMarkerVersion(file);
			std::string data = "\n" + std::to_string((S32)error_code);
			file.write(data.data(), static_cast<S32>(data.length()));
			file.close();
		}
	}
}

bool LLAppViewer::errorMarkerExists() const
{
	std::string error_marker_file = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, ERROR_MARKER_FILE_NAME);
	return LLAPRFile::isExist(error_marker_file, NULL, LL_APR_RB);
}

void LLAppViewer::outOfMemorySoftQuit()
{
	if (!mQuitRequested)
	{
		// Todo:
		// Find a way to free at least some memory to make it safer
		// Pause decoding and mesh repositorie
		getTextureCache()->pause();
		getTextureFetch()->pause();
		LLLFSThread::sLocal->pause();
		gLogoutTimer.reset();
		mQuitRequested = true;

		LLError::LLUserWarningMsg::showOutOfMemory();
	}
}

void LLAppViewer::idleNameCache()
{
	// Neither old nor new name cache can function before agent has a region
	LLViewerRegion* region = gAgent.getRegion();
	if (!region)
	{
		return;
	}

	// deal with any queued name requests and replies.
	gCacheName->processPending();

	// Can't run the new cache until we have the list of capabilities
	// for the agent region, and can therefore decide whether to use
	// display names or fall back to the old name system.
	if (!region->capabilitiesReceived())
	{
		return;
	}

	LLAvatarNameCache::getInstance()->idle();
}

//
// Handle messages, and all message related stuff
//

constexpr F32 CHECK_MESSAGES_DEFAULT_MAX_TIME = 0.020f; // 50 ms = 50 fps (just for messages!)
static F32 CheckMessagesMaxTime = CHECK_MESSAGES_DEFAULT_MAX_TIME;

// S24: idleNetwork() runs every frame and processes all network traffic -
// latency-critical hot path. Message processing is capped by
// CHECK_MESSAGES_DEFAULT_MAX_TIME to avoid starving rendering.

void LLAppViewer::idleNetwork()
{
	gObjectList.mNumNewObjects = 0;
	S32 total_decoded = 0;

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 1: Message Processing Loop (~0.5-1.5ms)
	// ─────────────────────────────────────────────────────────────────────────
	{
		LLTimer check_message_timer;

		// Drain messages already decoded by the UDP receiver thread.
		std::unique_ptr<LLDecodedMessage> decoded;
		while (gMessageSystem->tryPopDecoded(decoded))
		{
			gMessageSystem->dispatchDecoded(*decoded);
			++total_decoded;

			// Prevent slow packets from completely destroying the frame rate.
			if (check_message_timer.getElapsedTimeF32() >= CheckMessagesMaxTime)
			{
				// S24: ramp the budget only while a backlog remains, and clamp it - a
				// sustained backlog must not inflate this into a multi-hundred-ms stall.
				// 3.5% ~= x2 in 20 frames, capped at 80 ms
				if (gMessageSystem->getNumDecodedPending() > (size_t)total_decoded)
				{
					CheckMessagesMaxTime = llmin(CheckMessagesMaxTime * 1.035f, 0.080f);
				}
				break;
			}

			if (total_decoded > MESSAGE_MAX_PER_FRAME)
			{
				break;
			}

			if (gDoDisconnect)
			{
				// disconnecting, don't process any more messages from the server
				break;
			}
		}

		// No backlog left: back to the default budget
		if (gMessageSystem->getNumDecodedPending() == 0)
		{
			CheckMessagesMaxTime = CHECK_MESSAGES_DEFAULT_MAX_TIME;
		}

		gServicePump->pump();
		gServicePump->callback();

		// ─────────────────────────────────────────────────────────────────────────
		// SECTION 2: ACK Processing (~0.1-0.3ms)
		// ─────────────────────────────────────────────────────────────────────────
		// Process message acknowledgments to track reliable delivery
		static LLCachedControl<F32> ack_collection_time(gSavedSettings, "AckCollectTime", 0.1f);
		LockMessageChecker lmc(gMessageSystem);
		lmc.processAcks(ack_collection_time());
		gMessageSystem->resetReceiveCounts();
	}

	// S24 : one avatar cull for all the object updates just processed
	LLVOAvatar::flushPendingCullAvatars();

	if (gObjectList.mNumNewObjects > 0)
	{
		add(LLStatViewer::NUM_NEW_OBJECTS, gObjectList.mNumNewObjects);
	}

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 3: Retransmit & Timeout Handling (~0.05-0.15ms)
	// ─────────────────────────────────────────────────────────────────────────
	// Retransmit unacknowledged packets.
	if (gXferManager)
	{
		gXferManager->retransmitUnackedPackets();
	}
	gAssetStorage->checkForTimeouts();

	// ─────────────────────────────────────────────────────────────────────────
	// SECTION 5: Region Circuit Health Check (~0.05-0.1ms)
	// ─────────────────────────────────────────────────────────────────────────
	// Check that the circuit between the viewer and the agent's current
	// region is still alive
	LLViewerRegion* agent_region = gAgent.getRegion();
	if (agent_region && (LLStartUp::getStartupState() == STATE_STARTED))
	{
		LLUUID this_region_id = agent_region->getRegionID();
		bool this_region_alive = agent_region->isAlive();
		if ((mAgentRegionLastAlive && !this_region_alive) // newly dead
			&& (mAgentRegionLastID == this_region_id)) // same region
		{
			forceDisconnect(LLTrans::getString("AgentLostConnection"));
		}
		mAgentRegionLastID = this_region_id;
		mAgentRegionLastAlive = this_region_alive;
	}
}

void LLAppViewer::disconnectViewer()
{
	// This is idempotent and also covers disconnect paths that bypass the normal logout request.
	LLChatServiceHistory::stop();

	if (gDisconnected)
	{
		return;
	}

	// S24: kill network connections aggressively before cleanup - prevents
	// hangs in the crash handler (ARES) when the viewer crashes during
	// a failed teleport with stale network state.
	if (gMessageSystem)
	{
		LL_INFOS() << "disconnectViewer: Stopping message system" << LL_ENDL;
	}

	//
	// Cleanup after quitting.
	//
	// Save snapshot for next time, if we made it through initialization

	LL_INFOS() << "Disconnecting viewer!" << LL_ENDL;

	// Dump our frame statistics

	// Remember if we were flying
	gSavedSettings.setBOOL("FlyingAtExit", gAgent.getFlying());

	// Un-minimize all windows so they don't get saved minimized
	if (gFloaterView)
	{
		gFloaterView->restoreAll();
	}

	if (LLSelectMgr::instanceExists())
	{
		LLSelectMgr::getInstance()->deselectAll();
	}

	// save inventory if appropriate
	if (gInventory.isInventoryUsable()
		&& gAgent.getID().notNull()) // Shouldn't be null at this stage
	{
		gInventory.cache(gInventory.getRootFolderID(), gAgent.getID());
		if (gInventory.getLibraryRootFolderID().notNull()
			&& gInventory.getLibraryOwnerID().notNull()
			&& !mSecondInstance) // agent is unique, library isn't
		{
			gInventory.cache(
				gInventory.getLibraryRootFolderID(),
				gInventory.getLibraryOwnerID());
		}
	}

	saveNameCache();
	if (LLExperienceCache::instanceExists())
	{
		// TODO: LLExperienceCache::cleanup() logic should be moved to
		// cleanupSingleton().
		LLExperienceCache::instance().cleanup();
	}

	// close inventory interface, close all windows
	LLSidepanelInventory::cleanup();

	gAgentWearables.cleanup();
	gAgentCamera.cleanup();
	// Also writes cached agent settings to gSavedSettings
	gAgent.cleanup();

	// This is where we used to call gObjectList.destroy() and then delete gWorldp.
	// Now we just ask the LLWorld singleton to cleanly shut down.
	if (LLWorld::instanceExists())
	{
		LLWorld::getInstance()->resetClass();
	}

	LLVOCache::deleteSingleton();

	// call all self-registered classes
	LLDestroyClassList::instance().fireCallbacks();

	cleanup_xfer_manager();
	gDisconnected = true;

	// Pass the connection state to LLUrlEntryParcel not to attempt
	// parcel info requests while disconnected.
	LLUrlEntryParcel::setDisconnected(gDisconnected);
}

void LLAppViewer::forceErrorLLError()
{
	LL_ERRS() << "This is a deliberate llerror" << LL_ENDL;
}

void LLAppViewer::forceErrorLLErrorMsg()
{
	LLError::LLUserWarningMsg::show("Deliberate error");
	// Note: under debug this will show a message as well,
	// but release won't show anything and will quit silently
	LL_ERRS() << "This is a deliberate llerror with a message" << LL_ENDL;
}

void LLAppViewer::forceErrorBreakpoint()
{
	LL_WARNS() << "Forcing a deliberate breakpoint" << LL_ENDL;
	DebugBreak();

	return;
}

void LLAppViewer::forceErrorBadMemoryAccess()
{
	LL_WARNS() << "Forcing a deliberate bad memory access" << LL_ENDL;
	S32* crash = NULL;
	*crash = 0xDEADBEEF;
	return;
}

void LLAppViewer::forceErrorInfiniteLoop()
{
	LL_WARNS() << "Forcing a deliberate infinite loop" << LL_ENDL;
	// Loop is intentionally complicated to fool basic loop detection
	LLTimer timer_total;
	LLTimer timer_expiry;
	const S32 report_frequency = 10;
	timer_expiry.setTimerExpirySec(report_frequency);
	while (true)
	{
		if (timer_expiry.hasExpired())
		{
			LL_INFOS() << "Infinite loop time : " << timer_total.getElapsedSeconds() << LL_ENDL;
			timer_expiry.setTimerExpirySec(report_frequency);
		}
	}
	return;
}

void LLAppViewer::forceErrorSoftwareException()
{
	LL_WARNS() << "Forcing a deliberate exception" << LL_ENDL;
	LLTHROW(LLException("User selected Force Software Exception"));
}

void LLAppViewer::forceErrorOSSpecificException()
{
	// Virtual, MacOS only
	const std::string exception_text = "User selected Force OS Exception, Not implemented on this OS";
	throw std::runtime_error(exception_text);
}

void LLAppViewer::forceErrorDriverCrash()
{
	LL_WARNS() << "Forcing a deliberate driver crash" << LL_ENDL;
	// S24: glDeleteTextures(1, NULL) was the GL version of this - nothing renders
	// through a real GL context anymore under DX_RENDER, so that call stopped
	// actually crashing anything (forceErrorBadMemoryAccess() already covers a
	// plain application-side null deref). Real DX11 equivalent: pass a garbage
	// (non-null but invalid) resource pointer into a real D3D11 call, so the
	// crash still originates from inside the graphics API/driver itself, same
	// intent as the original.
	ID3D11ShaderResourceView* bogus_srv = reinterpret_cast<ID3D11ShaderResourceView*>((uintptr_t)0xDEADBEEFull);
	gDXDevice.getContext()->PSSetShaderResources(0, 1, &bogus_srv);
}

void LLAppViewer::forceErrorCoroutineCrash()
{
	LL_WARNS() << "Forcing a crash in LLCoros" << LL_ENDL;
	LLCoros::instance().launch("LLAppViewer::crashyCoro", [] {throw LLException("A deliberate crash from LLCoros"); });
}

void LLAppViewer::forceErrorCoroprocedureCrash()
{
	LL_WARNS() << "Forcing a crash in LLCoprocedureManager" << LL_ENDL;
	LLCoprocedureManager::instance().enqueueCoprocedure("Upload", "DeliberateCrash",
		[](LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t&, const LLUUID&)
		{
			LL_WARNS() << "Forcing a deliberate bad memory access from LLCoprocedureManager" << LL_ENDL;
			S32* crash = NULL;
			*crash = 0xDEADBEEF;
		});
}

void LLAppViewer::forceErrorWorkQueueCrash()
{
	LL::WorkQueue::ptr_t workqueue = LL::WorkQueue::getInstance("General");
	if (workqueue)
	{
		// [S24] LL_ERRS, because the queue logs and survives a thrown exception
		workqueue->post([]() { LL_ERRS("Debug") << "This is a deliberate crash from General Queue" << LL_ENDL; });
	}
}

void LLAppViewer::forceErrorThreadCrash()
{
	class LLCrashTestThread : public LLThread
	{
	public:

		LLCrashTestThread() : LLThread("Crash logging test thread")
		{}

		void run()
		{
			LL_ERRS() << "This is a deliberate llerror in thread" << LL_ENDL;
		}
	};

	LL_WARNS() << "This is a deliberate crash in a thread" << LL_ENDL;
	LLCrashTestThread* thread = new LLCrashTestThread();
	thread->start();
}

void LLAppViewer::forceExceptionThreadCrash()
{
	class LLCrashTestThread : public LLThread
	{
	public:

		LLCrashTestThread() : LLThread("Crash logging test thread")
		{}

		void run()
		{
			const std::string exception_text = "This is a deliberate exception in a thread";
			throw std::runtime_error(exception_text);
		}
	};

	LL_WARNS() << "This is a deliberate exception in a thread" << LL_ENDL;
	LLCrashTestThread* thread = new LLCrashTestThread();
	thread->start();
}

void LLAppViewer::handleLoginComplete()
{
	gLoggedInTime.start();

	// Store some data to DebugInfo in case of a freeze.
	gDebugInfo["ClientInfo"]["Name"] = LLVersionInfo::instance().getChannel();

	gDebugInfo["ClientInfo"]["MajorVersion"] = LLVersionInfo::instance().getMajor();
	gDebugInfo["ClientInfo"]["MinorVersion"] = LLVersionInfo::instance().getMinor();
	gDebugInfo["ClientInfo"]["PatchVersion"] = LLVersionInfo::instance().getPatch();
	gDebugInfo["ClientInfo"]["BuildVersion"] = std::to_string(LLVersionInfo::instance().getBuild());

	LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
	if (parcel && parcel->getMusicURL()[0])
	{
		gDebugInfo["ParcelMusicURL"] = parcel->getMusicURL();
	}
	if (parcel && parcel->getMediaURL()[0])
	{
		gDebugInfo["ParcelMediaURL"] = parcel->getMediaURL();
	}

	gDebugInfo["SettingsFilename"] = gSavedSettings.getString("ClientSettingsFile");
	gDebugInfo["CAFilename"] = gDirUtilp->getCAFile();
	gDebugInfo["ViewerExePath"] = gDirUtilp->getExecutablePathAndName();
	gDebugInfo["CurrentPath"] = gDirUtilp->getCurPath();

	if (gAgent.getRegion())
	{
		gDebugInfo["CurrentSimHost"] = gAgent.getRegion()->getSimHostName();
		gDebugInfo["CurrentRegion"] = gAgent.getRegion()->getName();
	}

	// Start only after login has established the per-account storage and region capability context.
	LLChatServiceHistory::start();
	mOnLoginCompleted();

	writeDebugInfo();

	// we logged in successfully, so save settings on logout
	LL_INFOS() << "Login successful, per account settings will be saved on log out." << LL_ENDL;
	mSavePerAccountSettings = true;
}

//virtual
void LLAppViewer::setMasterSystemAudioMute(bool mute)
{
	gSavedSettings.setBOOL("MuteAudio", mute);
}

//virtual
bool LLAppViewer::getMasterSystemAudioMute()
{
	return gSavedSettings.getBOOL("MuteAudio");
}

//----------------------------------------------------------------------------
// Metrics-related methods (static and otherwise)
//----------------------------------------------------------------------------

/**
 * LLViewerAssetStats collects data on a per-region (as defined by the agent's
 * location) so we need to tell it about region changes which become a kind of
 * hidden variable/global state in the collectors.  For collectors not running
 * on the main thread, we need to send a message to move the data over safely
 * and cheaply (amortized over a run).
 */
void LLAppViewer::metricsUpdateRegion(U64 region_handle)
{
	if (0 != region_handle)
	{
		LLViewerAssetStatsFF::set_region(region_handle);
	}
}

/**
 * Attempts to start a multi-threaded metrics report to be sent back to
 * the grid for consumption.
 */
void LLAppViewer::metricsSend(bool enable_reporting)
{
	if (!gViewerAssetStats)
		return;

	if (LLAppViewer::sTextureFetch)
	{
		LLViewerRegion* regionp = gAgent.getRegion();

		if (enable_reporting && regionp)
		{
			std::string	caps_url = regionp->getCapability("ViewerMetrics");

			LLSD sd = gViewerAssetStats->asLLSD(true);

			// Send a report request into 'thread1' to get the rest of the data
			// and provide some additional parameters while here.
			LLAppViewer::sTextureFetch->commandSendMetrics(caps_url,
				gAgentSessionID,
				gAgentID,
				sd);
		}
		else
		{
			LLAppViewer::sTextureFetch->commandDataBreak();
		}
	}

	// Reset even if we can't report.  Rather than gather up a huge chunk of
	// data, we'll keep to our sampling interval and retain the data
	// resolution in time.
	gViewerAssetStats->restart();
}

#ifdef LL_DISCORD

void LLAppViewer::initDiscordSocial()
{
	gDiscordPartyCurrentSize = 1;
	gDiscordPartyMaxSize = 0;
	gDiscordTimestampsStart = time(nullptr);
	gDiscordClient = std::make_shared<discordpp::Client>();
	gDiscordClient->SetApplicationId(1394782217405862001);
	updateDiscordActivity();
}

void LLAppViewer::updateDiscordActivity()
{
	static LLCachedControl<bool> integration_enabled(gSavedSettings, "EnableDiscord", true);
	if (!integration_enabled)
	{
		gDiscordClient->ClearRichPresence();
		return;
	}

	discordpp::Activity activity;
	activity.SetType(discordpp::ActivityTypes::Playing);
	discordpp::ActivityTimestamps timestamps;
	timestamps.SetStart(gDiscordTimestampsStart);
	activity.SetTimestamps(timestamps);

	if (gAgent.getID() == LLUUID::null)
	{
		gDiscordClient->UpdateRichPresence(activity, [](discordpp::ClientResult) {});
		return;
	}

	static LLCachedControl<bool> show_details(gSavedSettings, "ShowDiscordActivityDetails", false);
	if (show_details)
	{
		if (gDiscordActivityDetails.empty())
		{
			LLAvatarName av_name;
			LLAvatarNameCache::get(gAgent.getID(), &av_name);
			gDiscordActivityDetails = av_name.getUserName();
			auto displayName = av_name.getDisplayName();
			if (gDiscordActivityDetails != displayName)
				gDiscordActivityDetails = displayName + " (" + gDiscordActivityDetails + ")";
		}
		activity.SetDetails(gDiscordActivityDetails);
	}

	auto agent_pos_region = gAgent.getPositionAgent();
	S32 pos_x = S32(agent_pos_region.mV[VX] + 0.5f);
	S32 pos_y = S32(agent_pos_region.mV[VY] + 0.5f);
	S32 pos_z = S32(agent_pos_region.mV[VZ] + 0.5f);
	F32 velocity_mag_sq = gAgent.getVelocity().magVecSquared();
	const F32 FLY_CUTOFF = 6.f;
	const F32 FLY_CUTOFF_SQ = FLY_CUTOFF * FLY_CUTOFF;
	const F32 WALK_CUTOFF = 1.5f;
	const F32 WALK_CUTOFF_SQ = WALK_CUTOFF * WALK_CUTOFF;
	if (velocity_mag_sq > FLY_CUTOFF_SQ)
	{
		pos_x -= pos_x % 4;
		pos_y -= pos_y % 4;
	}
	else if (velocity_mag_sq > WALK_CUTOFF_SQ)
	{
		pos_x -= pos_x % 2;
		pos_y -= pos_y % 2;
	}

	std::string location = "Hidden Region";
	static LLCachedControl<bool> show_state(gSavedSettings, "ShowDiscordActivityState", false);
	if (show_state)
	{
		location = llformat("%s (%d, %d, %d)", gAgent.getRegion()->getName().c_str(), pos_x, pos_y, pos_z);
	}
	activity.SetState(location);

	discordpp::ActivityParty party;
	party.SetId(location);
	party.SetCurrentSize(gDiscordPartyCurrentSize);
	party.SetMaxSize(gDiscordPartyMaxSize);
	activity.SetParty(party);

	gDiscordClient->UpdateRichPresence(activity, [](discordpp::ClientResult) {});
}

void LLAppViewer::updateDiscordPartyCurrentSize(int32_t size)
{
	gDiscordPartyCurrentSize = size;
	updateDiscordActivity();
}

void LLAppViewer::updateDiscordPartyMaxSize(int32_t size)
{
	gDiscordPartyMaxSize = size;
	updateDiscordActivity();
}

#endif
/**
* @file media_plugin_libvlc.cpp
* @brief LibVLC plugin for LLMedia API plugin system
*
* @cond
* $LicenseInfo:firstyear=2008&license=viewerlgpl$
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
* @endcond
*/

#include "linden_common.h"

#include "llplugininstance.h"
#include "llpluginmessage.h"
#include "llpluginmessageclasses.h"
#include "media_plugin_base.h"

#if defined(_MSC_VER)
#include <basetsd.h>
typedef SSIZE_T ssize_t;
#endif

#include "vlc/vlc.h"
#include "vlc/libvlc_version.h"

#if LL_WINDOWS
// needed for waveOut call - see below for description
#include <mmsystem.h>
#endif

////////////////////////////////////////////////////////////////////////////////
//
class MediaPluginLibVLC :
	public MediaPluginBase
{
public:
	MediaPluginLibVLC(LLPluginInstance::sendMessageFunction host_send_func, void *host_user_data);
	~MediaPluginLibVLC();

	/*virtual*/ void receiveMessage(const char* message_string);

private:
	bool init();

	void initVLC();
	void playMedia();
	void resetVLC();
	void setVolume(const F64 volume);
	void setVolumeVLC();
	void createEqualizer();
	void updateTitle(const char* title);

	static void* lock(void* data, void** p_pixels);
	static void unlock(void* data, void* id, void* const* raw_pixels);
	static void display(void* data, void* id);

	/*virtual*/ void setDirty(int left, int top, int right, int bottom) /* override, but that is not supported in gcc 4.6 */;
    void setDurationDirty();

	static void eventCallbacks(const libvlc_event_t* event, void* ptr);

	libvlc_instance_t* mLibVLC;
	libvlc_media_t* mLibVLCMedia;
	libvlc_media_player_t* mLibVLCMediaPlayer;
	libvlc_equalizer_t* mLibVLCEqualizer; // S24 - 10-band equalizer
	bool mEQEnabled; // [S24] a new player starts without it, so playMedia() needs to know

	struct mLibVLCContext
	{
		unsigned char* texture_pixels;
		libvlc_media_player_t* mp;
		MediaPluginLibVLC* parent;
	};
	struct mLibVLCContext mLibVLCCallbackContext;

	std::string mURL;
	F64 mCurVolume;

	bool mIsLooping;

	F64 mCurTime;
	F64 mDuration;
	EStatus mVlcStatus;

	// S24 - Metadata tracking
	std::string mLastMetadataTitle;
	std::string mLastMetadataArtist;
	void sendMetadataUpdate();
};

// +-------------------------------------------------------------------------+
// | SETUP AND TEARDOWN                                                      |
// +-------------------------------------------------------------------------+

////////////////////////////////////////////////////////////////////////////////
//
MediaPluginLibVLC::MediaPluginLibVLC(LLPluginInstance::sendMessageFunction host_send_func, void *host_user_data) :
MediaPluginBase(host_send_func, host_user_data)
{
	mTextureWidth = 0;
	mTextureHeight = 0;
	mWidth = 0;
	mHeight = 0;
	mDepth = 4;
	mPixels = 0;

	mLibVLC = 0;
	mLibVLCMedia = 0;
	mLibVLCMediaPlayer = 0;
	mLibVLCEqualizer = 0; // S24
	mEQEnabled = false;

	mCurVolume = 0.0;

	mIsLooping = false;

	mCurTime = 0.0;
	mDuration = 0.0;

	mURL = std::string();

	mVlcStatus = STATUS_NONE;
	setStatus(STATUS_NONE);

	// S24 - Initialize metadata
	mLastMetadataTitle = std::string();
	mLastMetadataArtist = std::string();
}

////////////////////////////////////////////////////////////////////////////////
//
MediaPluginLibVLC::~MediaPluginLibVLC()
{
	// S24 - Clean up equalizer
	if (mLibVLCEqualizer)
	{
		libvlc_audio_equalizer_release(mLibVLCEqualizer);
		mLibVLCEqualizer = NULL;
	}
}

// +-------------------------------------------------------------------------+
// | VIDEO CALLBACKS                                                         |
// +-------------------------------------------------------------------------+

/////////////////////////////////////////////////////////////////////////////////
//
void* MediaPluginLibVLC::lock(void* data, void** p_pixels)
{
	struct mLibVLCContext* context = (mLibVLCContext*)data;

	*p_pixels = context->texture_pixels;

	return NULL;
}

/////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::unlock(void* data, void* id, void* const* raw_pixels)
{
	// nothing to do here for the moment
	// we *could* modify pixels here to, for example, Y flip, but this is done with
	// a VLC video filter transform. 
}

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::display(void* data, void* id)
{
	struct mLibVLCContext* context = (mLibVLCContext*)data;

	context->parent->setDirty(0, 0, context->parent->mWidth, context->parent->mHeight);
}

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::initVLC()
{
	char const* vlc_argv[] =
	{
		"--no-xlib",
		"--video-filter=transform{type=vflip}",  // MAINT-6578 Y flip textures in plugin vs client
	};

	int vlc_argc = sizeof(vlc_argv) / sizeof(*vlc_argv);
	mLibVLC = libvlc_new(vlc_argc, vlc_argv);

	if (!mLibVLC)
	{
		// for the moment, if this fails, the plugin will fail and 
		// the media sub-system will tell the viewer something went wrong.
	}
}

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::resetVLC()
{
	libvlc_media_player_stop(mLibVLCMediaPlayer);
	libvlc_media_player_release(mLibVLCMediaPlayer);
	libvlc_release(mLibVLC);
}

////////////////////////////////////////////////////////////////////////////////
// *virtual*
void MediaPluginLibVLC::setDirty(int left, int top, int right, int bottom)
{
	LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "updated");

	message.setValueS32("left", left);
	message.setValueS32("top", top);
	message.setValueS32("right", right);
	message.setValueS32("bottom", bottom);

	message.setValueReal("current_time", mCurTime);
	message.setValueReal("duration", mDuration);
	message.setValueReal("current_rate", 1.0f);

	sendMessage(message);
}

////////////////////////////////////////////////////////////////////////////////
// *virtual*
void MediaPluginLibVLC::setDurationDirty()
{
    LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "updated");

    message.setValueReal("current_time", mCurTime);
    message.setValueReal("duration", mDuration);
    message.setValueReal("current_rate", 1.0f);

    sendMessage(message);
}

// +-------------------------------------------------------------------------+
// | PLAYER EVENTS                                                           |
// +-------------------------------------------------------------------------+

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::eventCallbacks(const libvlc_event_t* event, void* ptr)
{
	MediaPluginLibVLC* parent = (MediaPluginLibVLC*)ptr;
	if (parent == 0)
	{
		return;
	}

	switch (event->type)
	{
	case libvlc_MediaPlayerOpening:
		parent->mVlcStatus = STATUS_LOADING;
		break;

	case libvlc_MediaPlayerPlaying:
		parent->mDuration = (float)(libvlc_media_get_duration(parent->mLibVLCMedia)) / 1000.0f;
		parent->mVlcStatus = STATUS_PLAYING;
		parent->setVolumeVLC();
		parent->setDurationDirty();
		break;

	case libvlc_MediaPlayerPaused:
		parent->mVlcStatus = STATUS_PAUSED;
		break;

	case libvlc_MediaPlayerStopped:
		parent->mVlcStatus = STATUS_DONE;
		break;

	case libvlc_MediaPlayerEndReached:
		parent->mVlcStatus = STATUS_DONE;
        parent->mCurTime = parent->mDuration;
        parent->setDurationDirty();
		break;

	case libvlc_MediaPlayerEncounteredError:
		parent->mVlcStatus = STATUS_ERROR;
		break;

	case libvlc_MediaPlayerTimeChanged:
		parent->mCurTime = (float)libvlc_media_player_get_time(parent->mLibVLCMediaPlayer) / 1000.0f;
		if (parent->mVlcStatus == STATUS_DONE && libvlc_media_player_is_playing(parent->mLibVLCMediaPlayer))
		{
			parent->mVlcStatus = STATUS_PLAYING;
		}
		parent->setDurationDirty();

		// S24 - Poll metadata periodically for streaming audio (every ~5 seconds)
		// VLC doesn't always fire TitleChanged for Shoutcast/Icecast metadata updates
		{
			static int poll_counter = 0;
			if (++poll_counter >= 50) // ~5 seconds at 10 fps time updates
			{
				poll_counter = 0;

				char* title = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_Title);
				char* artist = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_Artist);
				char* nowplaying = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_NowPlaying);

				bool metadata_changed = false;
				std::string new_title, new_artist;

				// Priority 1: NowPlaying (dynamic Shoutcast/Icecast metadata)
				if (nowplaying && strlen(nowplaying) > 0)
				{
					std::string nowplaying_str = nowplaying;
					size_t separator = nowplaying_str.find(" - ");
					if (separator != std::string::npos)
					{
						new_artist = nowplaying_str.substr(0, separator);
						new_title = nowplaying_str.substr(separator + 3);
					}
					else
					{
						new_title = nowplaying_str;
						new_artist.clear();
					}

					// Only send update if metadata actually changed
					if (new_title != parent->mLastMetadataTitle || new_artist != parent->mLastMetadataArtist)
					{
						parent->mLastMetadataTitle = new_title;
						parent->mLastMetadataArtist = new_artist;
						metadata_changed = true;
					}
				}
				// Priority 2: Static Title/Artist as fallback
				else
				{
					if (title && strlen(title) > 0)
					{
						new_title = title;
					}
					if (artist && strlen(artist) > 0)
					{
						new_artist = artist;
					}

					if ((new_title != parent->mLastMetadataTitle || new_artist != parent->mLastMetadataArtist) &&
						(!new_title.empty() || !new_artist.empty()))
					{
						parent->mLastMetadataTitle = new_title;
						parent->mLastMetadataArtist = new_artist;
						metadata_changed = true;
					}
				}

				if (metadata_changed)
				{
					parent->sendMetadataUpdate();
				}

				if (title) libvlc_free(title);
				if (artist) libvlc_free(artist);
				if (nowplaying) libvlc_free(nowplaying);
			}
		}
		break;

	case libvlc_MediaPlayerPositionChanged:
		break;

	case libvlc_MediaPlayerLengthChanged:
		parent->mDuration = (float)libvlc_media_get_duration(parent->mLibVLCMedia) / 1000.0f;
		parent->setDurationDirty();
		break;

	// S24 - MediaMetaChanged fires when Shoutcast/Icecast sends new metadata
	case libvlc_MediaMetaChanged:
	{
		// Extract metadata - Title often contains "Artist - Track" for streaming audio
		char* title = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_Title);
		char* artist = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_Artist);
		char* nowplaying = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_NowPlaying);

		std::string new_title, new_artist;
		bool metadata_found = false;

		// Priority 1: NowPlaying field (if populated)
		if (nowplaying && strlen(nowplaying) > 0)
		{
			std::string nowplaying_str = nowplaying;
			size_t separator = nowplaying_str.find(" - ");
			if (separator != std::string::npos)
			{
				new_artist = nowplaying_str.substr(0, separator);
				new_title = nowplaying_str.substr(separator + 3);
			}
			else
			{
				new_title = nowplaying_str;
			}
			metadata_found = true;
		}
		// Priority 2: Title field (often contains "Artist - Track" for Shoutcast)
		else if (title && strlen(title) > 0)
		{
			std::string title_str = title;
			size_t separator = title_str.find(" - ");
			if (separator != std::string::npos)
			{
				new_artist = title_str.substr(0, separator);
				new_title = title_str.substr(separator + 3);
			}
			else
			{
				new_title = title_str;
			}
			metadata_found = true;
		}

		// Priority 3: Separate Artist field (fallback)
		if (artist && strlen(artist) > 0 && new_artist.empty())
		{
			new_artist = artist;
			metadata_found = true;
		}

		// Only send update if metadata actually changed
		if (metadata_found && (new_title != parent->mLastMetadataTitle || new_artist != parent->mLastMetadataArtist))
		{
			parent->mLastMetadataTitle = new_title;
			parent->mLastMetadataArtist = new_artist;
			parent->sendMetadataUpdate();
		}

		if (title) libvlc_free(title);
		if (artist) libvlc_free(artist);
		if (nowplaying) libvlc_free(nowplaying);
	}
	break;

	case libvlc_MediaPlayerTitleChanged:
	{
		// S24 - Also check here as backup (MediaMetaChanged is primary for streaming)
		char* title = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_Title);
		char* artist = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_Artist);
		char* nowplaying = libvlc_media_get_meta(parent->mLibVLCMedia, libvlc_meta_NowPlaying);

		std::string new_title, new_artist;
		bool metadata_changed = false;

		// Priority 1: NowPlaying
		if (nowplaying && strlen(nowplaying) > 0)
		{
			std::string nowplaying_str = nowplaying;
			size_t separator = nowplaying_str.find(" - ");
			if (separator != std::string::npos)
			{
				new_artist = nowplaying_str.substr(0, separator);
				new_title = nowplaying_str.substr(separator + 3);
			}
			else
			{
				new_title = nowplaying_str;
			}
			metadata_changed = true;
		}
		// Priority 2: Parse Title field for "Artist - Track"
		else if (title && strlen(title) > 0)
		{
			std::string title_str = title;
			size_t separator = title_str.find(" - ");
			if (separator != std::string::npos)
			{
				new_artist = title_str.substr(0, separator);
				new_title = title_str.substr(separator + 3);
			}
			else
			{
				new_title = title_str;
			}
			parent->updateTitle(title);
			metadata_changed = true;
		}

		// Priority 3: Separate Artist field
		if (artist && strlen(artist) > 0 && new_artist.empty())
		{
			new_artist = artist;
			metadata_changed = true;
		}

		// Only send update if metadata actually changed
		if (metadata_changed && (new_title != parent->mLastMetadataTitle || new_artist != parent->mLastMetadataArtist))
		{
			parent->mLastMetadataTitle = new_title;
			parent->mLastMetadataArtist = new_artist;
			parent->sendMetadataUpdate();
		}

		if (title) libvlc_free(title);
		if (artist) libvlc_free(artist);
		if (nowplaying) libvlc_free(nowplaying);
	}
	break;
	}
}

// +-------------------------------------------------------------------------+
// | PLAYBACK                                                                |
// +-------------------------------------------------------------------------+

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::playMedia()
{
	if (mURL.length() == 0)
	{
		return;
	}

	// A new call to play the media is received after the initial one. Typically
	// this is due to a size change request either as the media naturally resizes
	// to the size of the prim container, or else, as a 2D window is resized by the
	// user.  Stopping the media, helps avoid a race condition where the media pixel
	// buffer size is out of sync with the declared size (width/height) for a frame
	// or two and the plugin crashes as VLC tries to decode a frame into unallocated
	// memory.
	//
	// S24: libvlc_media_player_stop() is ASYNCHRONOUS - its real
	// libvlc_MediaPlayerStopped event can arrive on VLC's own event thread
	// well after the NEW player below is already created and playing.
	// eventCallbacks() can't tell which player an event came from - it just
	// stomps the single shared mVlcStatus field - so that late stop event
	// for this OLD, already-discarded player was silently resetting a
	// brand-new, already-playing track's status back to STATUS_DONE right
	// after every track change. A caller polling for STATUS_DONE to
	// auto-advance a playlist (S24's own music player floater) saw that as
	// the new track finishing instantly, and skipped straight past it -
	// "next skips every other track". Detaching this player's callbacks
	// before stopping it means its event manager has no listener left by
	// the time that late event arrives, so it can no longer corrupt state
	// for whatever loads next. release()+null also fixes what was an
	// unconditional per-track-change leak of the old player object.
	if (mLibVLCMediaPlayer)
	{
		libvlc_event_manager_t* old_player_em = libvlc_media_player_event_manager(mLibVLCMediaPlayer);
		if (old_player_em)
		{
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerOpening, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerPlaying, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerPaused, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerStopped, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerEndReached, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerEncounteredError, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerTimeChanged, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerPositionChanged, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerLengthChanged, eventCallbacks, this);
			libvlc_event_detach(old_player_em, libvlc_MediaPlayerTitleChanged, eventCallbacks, this);
		}

		libvlc_media_player_stop(mLibVLCMediaPlayer);
		libvlc_media_player_release(mLibVLCMediaPlayer);
		mLibVLCMediaPlayer = 0;
	}

	if (mLibVLCMedia)
	{
		// S24 - same leak: the previous media object was never released
		// either, it was just overwritten below on every track change.
		libvlc_event_manager_t* old_media_em = libvlc_media_event_manager(mLibVLCMedia);
		if (old_media_em)
		{
			libvlc_event_detach(old_media_em, libvlc_MediaMetaChanged, eventCallbacks, this);
		}
		libvlc_media_release(mLibVLCMedia);
		mLibVLCMedia = 0;
	}

	mLibVLCMedia = libvlc_media_new_location(mLibVLC, mURL.c_str());
	if (!mLibVLCMedia)
	{
		setStatus(STATUS_ERROR);
		return;
	}

	// S24 - Parse metadata for network streams (required for Shoutcast/Icecast)
	// Note: metadata will be null until VLC receives first ICY block during playback
	libvlc_media_parse_with_options(mLibVLCMedia, libvlc_media_parse_network, -1);

	mLibVLCMediaPlayer = libvlc_media_player_new_from_media(mLibVLCMedia);
	if (!mLibVLCMediaPlayer)
	{
		setStatus(STATUS_ERROR);
		return;
	}

	// listen to events
	libvlc_event_manager_t* em = libvlc_media_player_event_manager(mLibVLCMediaPlayer);
	if (em)
	{
		libvlc_event_attach(em, libvlc_MediaPlayerOpening, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerPlaying, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerPaused, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerStopped, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerEndReached, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerEncounteredError, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerTimeChanged, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerPositionChanged, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerLengthChanged, eventCallbacks, this);
		libvlc_event_attach(em, libvlc_MediaPlayerTitleChanged, eventCallbacks, this);
	}

	// S24 - Listen for metadata changes (Shoutcast/Icecast sends metadata every icy-metaint bytes)
	libvlc_event_manager_t* media_em = libvlc_media_event_manager(mLibVLCMedia);
	if (media_em)
	{
		libvlc_event_attach(media_em, libvlc_MediaMetaChanged, eventCallbacks, this);
	}

	libvlc_video_set_callbacks(mLibVLCMediaPlayer, lock, unlock, display, &mLibVLCCallbackContext);
	libvlc_video_set_format(mLibVLCMediaPlayer, "RV32", mWidth, mHeight, mWidth * mDepth);

	mLibVLCCallbackContext.parent = this;
	mLibVLCCallbackContext.texture_pixels = mPixels;
	mLibVLCCallbackContext.mp = mLibVLCMediaPlayer;

	// Send a "navigate begin" event.
	// This is really a browser message but the QuickTime plugin did it and 
	// the media system relies on this message to update internal state so we must send it too
	// Note: see "navigate_complete" message below too
	// https://jira.secondlife.com/browse/MAINT-6528
	LLPluginMessage message_begin(LLPLUGIN_MESSAGE_CLASS_MEDIA_BROWSER, "navigate_begin");
	message_begin.setValue("uri", mURL);
	message_begin.setValueBoolean("history_back_available", false);
	message_begin.setValueBoolean("history_forward_available", false);
	sendMessage(message_begin);

	// volume level gets set before VLC is initialized (thanks media system) so we have to record
	// it in mCurVolume and set it again here so that volume levels are correctly initialized
	setVolume(mCurVolume);

	// [S24] the player is new each time and does not inherit the equalizer
	if (mEQEnabled && mLibVLCEqualizer)
	{
		libvlc_media_player_set_equalizer(mLibVLCMediaPlayer, mLibVLCEqualizer);
	}

	setStatus(STATUS_LOADED);

	// note this relies on the "set_loop" message arriving before the "start" (play) one
	// but that appears to always be the case
	if (mIsLooping)
	{
		libvlc_media_add_option(mLibVLCMedia, "input-repeat=65535");
	}

	libvlc_media_player_play(mLibVLCMediaPlayer);

	// send a "location_changed" message - this informs the media system
	// that a new URL is the 'current' one and is used extensively.
	// Again, this is really a browser message but we will use it here.
	LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA_BROWSER, "location_changed");
	message.setValue("uri", mURL);
	sendMessage(message);

	// Send a "navigate complete" event.
	// This is really a browser message but the QuickTime plugin did it and 
	// the media system relies on this message to update internal state so we must send it too
	// Note: see "navigate_begin" message above too
	// https://jira.secondlife.com/browse/MAINT-6528
	LLPluginMessage message_complete(LLPLUGIN_MESSAGE_CLASS_MEDIA_BROWSER, "navigate_complete");
	message_complete.setValue("uri", mURL);
	message_complete.setValueS32("result_code", 200);
	message_complete.setValue("result_string", "OK");
	sendMessage(message_complete);
}

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::updateTitle(const char* title)
{
	LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "name_text");
	message.setValue("name", title);
	sendMessage(message);
}

////////////////////////////////////////////////////////////////////////////////
// S24 - Send metadata update to viewer
void MediaPluginLibVLC::sendMetadataUpdate()
{
	if (mLastMetadataTitle.empty() && mLastMetadataArtist.empty())
		return;

	LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "metadata_update");
	message.setValue("title", mLastMetadataTitle);
	message.setValue("artist", mLastMetadataArtist);
	sendMessage(message);
}

void MediaPluginLibVLC::setVolumeVLC()
{
	if (mLibVLCMediaPlayer)
	{
		int vlc_vol = (int)(mCurVolume * 100);

		int result = libvlc_audio_set_volume(mLibVLCMediaPlayer, vlc_vol);
		if (result == 0)
		{
			// volume change was accepted by LibVLC
		}
		else
		{
			// volume change was NOT accepted by LibVLC and not actioned
		}

#if LL_WINDOWS
		// https ://jira.secondlife.com/browse/MAINT-8119
		// CEF media plugin uses code in media_plugins/cef/windows_volume_catcher.cpp to
		// set the actual output volume of the plugin process since there is no API in 
		// CEF to otherwise do this.
		// There are explicit calls to change the volume in LibVLC but sometimes they
		// are ignored SLPlugin.exe process volume is set to 0 so you never heard audio
		// from the VLC media stream.
		// The right way to solve this is to move the volume catcher stuff out of 
		// the CEF plugin and into it's own folder under media_plugins and have it referenced
		// by both CEF and VLC. That's for later. The code there boils down to this so for 
                // now, as we approach a release, the less risky option is to do it directly vs
                // calls to volume catcher code.
		DWORD left_channel = (DWORD)(mCurVolume * 65535.0f);
		DWORD right_channel = (DWORD)(mCurVolume * 65535.0f);
		DWORD hw_volume = left_channel << 16 | right_channel;
		waveOutSetVolume(NULL, hw_volume);
#endif
	}
	else
	{
		// volume change was requested but VLC wasn't ready.
		// that's okay though because we saved the value in mCurVolume and 
		// the next volume change after the VLC system is initilzied  will set it
	}
}

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::setVolume(const F64 volume)
{
	mCurVolume = volume;

	setVolumeVLC();
}

// +-------------------------------------------------------------------------+
// | EQUALIZER                                                               |
// +-------------------------------------------------------------------------+

// [S24] flat until the host sends its settings
void MediaPluginLibVLC::createEqualizer()
{
	if (!mLibVLCEqualizer)
	{
		mLibVLCEqualizer = libvlc_audio_equalizer_new();
	}
}

// +-------------------------------------------------------------------------+
// | HOST MESSAGES                                                           |
// +-------------------------------------------------------------------------+

////////////////////////////////////////////////////////////////////////////////
//
void MediaPluginLibVLC::receiveMessage(const char* message_string)
{
	LLPluginMessage message_in;

	if (message_in.parse(message_string) >= 0)
	{
		std::string message_class = message_in.getClass();
		std::string message_name = message_in.getName();
		if (message_class == LLPLUGIN_MESSAGE_CLASS_BASE)
		{
			if (message_name == "init")
			{
				initVLC();

				LLPluginMessage message("base", "init_response");
				LLSD versions = LLSD::emptyMap();
				versions[LLPLUGIN_MESSAGE_CLASS_BASE] = LLPLUGIN_MESSAGE_CLASS_BASE_VERSION;
				versions[LLPLUGIN_MESSAGE_CLASS_MEDIA] = LLPLUGIN_MESSAGE_CLASS_MEDIA_VERSION;
				versions[LLPLUGIN_MESSAGE_CLASS_MEDIA_TIME] = LLPLUGIN_MESSAGE_CLASS_MEDIA_TIME_VERSION;
				message.setValueLLSD("versions", versions);

				std::ostringstream s;
				s << "LibVLC plugin ";
				s << LIBVLC_VERSION_MAJOR;
				s << ".";
				s << LIBVLC_VERSION_MINOR;
				s << ".";
				s << LIBVLC_VERSION_REVISION;

				message.setValue("plugin_version", s.str());
				sendMessage(message);
			}
			else if (message_name == "idle")
			{
				setStatus(mVlcStatus);
			}
			else if (message_name == "cleanup")
			{
				resetVLC();
			}
			else if (message_name == "force_exit")
			{
				mDeleteMe = true;
			}
			else if (message_name == "shm_added")
			{
				SharedSegmentInfo info;
				info.mAddress = message_in.getValuePointer("address");
				info.mSize = (size_t)message_in.getValueS32("size");
				std::string name = message_in.getValue("name");

				mSharedSegments.insert(SharedSegmentMap::value_type(name, info));

			}
			else if (message_name == "shm_remove")
			{
				std::string name = message_in.getValue("name");

				SharedSegmentMap::iterator iter = mSharedSegments.find(name);
				if (iter != mSharedSegments.end())
				{
					if (mPixels == iter->second.mAddress)
					{
						libvlc_media_player_stop(mLibVLCMediaPlayer);
						libvlc_media_player_release(mLibVLCMediaPlayer);
						mLibVLCMediaPlayer = 0;

						mPixels = NULL;
						mTextureSegmentName.clear();
					}
					mSharedSegments.erase(iter);
				}
				else
				{
					//std::cerr << "MediaPluginWebKit::receiveMessage: unknown shared memory region!" << std::endl;
				}

				// Send the response so it can be cleaned up.
				LLPluginMessage message("base", "shm_remove_response");
				message.setValue("name", name);
				sendMessage(message);
			}
			else
			{
				//std::cerr << "MediaPluginWebKit::receiveMessage: unknown base message: " << message_name << std::endl;
			}
		}
		else if (message_class == LLPLUGIN_MESSAGE_CLASS_MEDIA)
		{
			if (message_name == "init")
			{
				LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "texture_params");
				message.setValueS32("default_width", 1024);
				message.setValueS32("default_height", 1024);
				message.setValueS32("depth", mDepth);
				message.setValueU32("internalformat", LLPLUGIN_TEXTURE_RGB);
				message.setValueU32("format", LLPLUGIN_TEXTURE_BGRA);
				message.setValueU32("type", LLPLUGIN_TEXTURE_UNSIGNED_BYTE);
				message.setValueBoolean("coords_opengl", true);
				sendMessage(message);
			}
			else if (message_name == "size_change")
			{
				std::string name = message_in.getValue("name");
				S32 width = message_in.getValueS32("width");
				S32 height = message_in.getValueS32("height");
				S32 texture_width = message_in.getValueS32("texture_width");
				S32 texture_height = message_in.getValueS32("texture_height");

				if (!name.empty())
				{
					// Find the shared memory region with this name
					SharedSegmentMap::iterator iter = mSharedSegments.find(name);
					if (iter != mSharedSegments.end())
					{
						mPixels = (unsigned char*)iter->second.mAddress;
						mWidth = width;
						mHeight = height;
						mTextureWidth = texture_width;
						mTextureHeight = texture_height;

                        libvlc_time_t time = (libvlc_time_t)(1000.0 * mCurTime);

						playMedia();

                        if (mLibVLCMediaPlayer)
                        {
                            libvlc_media_player_set_time(mLibVLCMediaPlayer, time);
                            time = libvlc_media_player_get_time(mLibVLCMediaPlayer);
                            if (time < 0)
                            {
                                // -1 if there is no media
                                mCurTime = 0;
                            }
                            else
                            {
                                mCurTime = (F64)time / 1000.0;
                            }
                        }
					};
				};

				LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "size_change_response");
				message.setValue("name", name);
				message.setValueS32("width", width);
				message.setValueS32("height", height);
				message.setValueS32("texture_width", texture_width);
				message.setValueS32("texture_height", texture_height);
				sendMessage(message);
			}
			else if (message_name == "load_uri")
			{
				mURL = message_in.getValue("uri");
				playMedia();
			}
			// S24 - Metadata request
			else if (message_name == "get_metadata")
			{
				if (mLibVLCMedia)
				{
					char* title = libvlc_media_get_meta(mLibVLCMedia, libvlc_meta_Title);
					char* artist = libvlc_media_get_meta(mLibVLCMedia, libvlc_meta_Artist);

					LLPluginMessage response(LLPLUGIN_MESSAGE_CLASS_MEDIA, "metadata_update");
					if (title && strlen(title) > 0)
					{
						response.setValue("title", std::string(title));
						libvlc_free(title);
					}
					if (artist && strlen(artist) > 0)
					{
						response.setValue("artist", std::string(artist));
						libvlc_free(artist);
					}
					sendMessage(response);
				}
			}
			// S24 - Equalizer init
			else if (message_name == "eq_init")
			{
				createEqualizer();
			}
			// S24 - Equalizer cleanup
			else if (message_name == "eq_cleanup")
			{
				mEQEnabled = false;
				if (mLibVLCEqualizer)
				{
					if (mLibVLCMediaPlayer)
					{
						libvlc_media_player_set_equalizer(mLibVLCMediaPlayer, NULL);
					}
					libvlc_audio_equalizer_release(mLibVLCEqualizer);
					mLibVLCEqualizer = NULL;
				}
			}
			// S24 - Equalizer update
			else if (message_name == "eq_update")
			{
				// [S24] kept even with no player yet, for playMedia() to apply
				createEqualizer();
				if (mLibVLCEqualizer)
				{
					bool enabled = message_in.getValueBoolean("enabled");
					F32 preamp = (F32)message_in.getValueReal("preamp");
					LLSD bands = message_in.getValueLLSD("bands");

					// Clamp preamp to VLC range
					preamp = llclamp(preamp, -20.0f, 20.0f);
					libvlc_audio_equalizer_set_preamp(mLibVLCEqualizer, preamp);

					// Update 10 bands
					for (unsigned i = 0; i < 10 && i < (unsigned)bands.size(); ++i)
					{
						F32 gain = llclamp((F32)bands[i].asReal(), -20.0f, 20.0f);
						libvlc_audio_equalizer_set_amp_at_index(mLibVLCEqualizer, gain, i);
					}

					// Apply or disable EQ
					mEQEnabled = enabled;
					if (mLibVLCMediaPlayer)
					{
						libvlc_media_player_set_equalizer(mLibVLCMediaPlayer, enabled ? mLibVLCEqualizer : NULL);
					}
				}
			}
		}
		else
			if (message_class == LLPLUGIN_MESSAGE_CLASS_MEDIA_TIME)
			{
				if (message_name == "stop")
				{
					if (mLibVLCMediaPlayer)
					{
						libvlc_media_player_stop(mLibVLCMediaPlayer);
					}
				}
				else if (message_name == "start")
				{
					if (mLibVLCMediaPlayer)
					{
                        if (mVlcStatus == STATUS_DONE && !libvlc_media_player_is_playing(mLibVLCMediaPlayer))
                        {
                            // stop or vlc will ignore 'play', it will just
                            // make an MediaPlayerEndReached event even if
                            // seek was used
                            libvlc_media_player_stop(mLibVLCMediaPlayer);
                        }
						libvlc_media_player_play(mLibVLCMediaPlayer);
					}
				}
				else if (message_name == "pause")
				{
					if (mLibVLCMediaPlayer)
					{
						libvlc_media_player_set_pause(mLibVLCMediaPlayer, 1);
					}
				}
				else if (message_name == "seek")
				{
                    if (mLibVLCMediaPlayer)
                    {
                        libvlc_time_t time = (libvlc_time_t)(1000.0 * message_in.getValueReal("time"));
                        libvlc_media_player_set_time(mLibVLCMediaPlayer, time);
                        time = libvlc_media_player_get_time(mLibVLCMediaPlayer);
                        if (time < 0)
                        {
                            // -1 if there is no media
                            mCurTime = 0;
                        }
                        else
                        {
                            mCurTime = (F64)time / 1000.0;
                        }

                        if (!libvlc_media_player_is_playing(mLibVLCMediaPlayer))
                        {
                            // if paused, won't trigger update, update now
                            setDurationDirty();
                        }
                    }
				}
				else if (message_name == "set_loop")
				{
					bool loop = message_in.getValueBoolean("loop");
					mIsLooping = loop;
				}
				else if (message_name == "set_volume")
				{
					// volume comes in 0 -> 1.0
					F64 volume = message_in.getValueReal("volume");
					setVolume(volume);
				}
			}
	}
}

////////////////////////////////////////////////////////////////////////////////
//
bool MediaPluginLibVLC::init()
{
	LLPluginMessage message(LLPLUGIN_MESSAGE_CLASS_MEDIA, "name_text");
	message.setValue("name", "LibVLC Plugin");
	sendMessage(message);

	return true;
};

////////////////////////////////////////////////////////////////////////////////
//
int init_media_plugin(LLPluginInstance::sendMessageFunction host_send_func,
	void* host_user_data,
	LLPluginInstance::sendMessageFunction *plugin_send_func,
	void **plugin_user_data)
{
	MediaPluginLibVLC* self = new MediaPluginLibVLC(host_send_func, host_user_data);
	*plugin_send_func = MediaPluginLibVLC::staticReceiveMessage;
	*plugin_user_data = (void*)self;

	return 0;
}

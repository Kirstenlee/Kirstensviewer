/**
 * @file llfloatermusicplayer.h
 * @brief S24 standalone music player floater - VLC-backed (media_plugin_libvlc),
 * playlist of local files and/or stream URLs, does not fight parcel audio.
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

#ifndef LL_LLFLOATERMUSICPLAYER_H
#define LL_LLFLOATERMUSICPLAYER_H

#include "llfloater.h"
#include "llhandle.h"
#include "kvaudiometer.h"

#include <map>
#include <string>
#include <vector>

class LLLineEditor;
class LLPluginClassMedia;

// S24: VLC's own fixed 10-band layout (media_plugin_libvlc.cpp never
// exposes any other count or set of frequencies).
#define S24_MUSIC_PLAYER_EQ_BANDS 10

// S24: standalone playlist-driven music player. Playback engine is a raw
// LLPluginClassMedia (the SAME media-plugin/libvlc pipeline parcel audio
// itself can be backed by - see LLStreamingAudio_MediaPlugins,
// llviewermedia_streamingaudio.cpp, this class's own direct template),
// NOT an LLMediaCtrl - a visual texture-rendering widget is unnecessary
// for audio-only playback, and this is the codebase's own proven
// "headless" pattern already used for exactly this purpose.
//
// The window itself is one custom-drawn view (KVMediaView, in the .cpp)
// plus two real text fields (playlist filter, stream URL) that the view
// positions; this class owns the playlist, the playback, the equalizer and
// the saved state, and the view only draws them and forwards input.
class LLFloaterMusicPlayer : public LLFloater
{
public:
    LLFloaterMusicPlayer(const LLSD& key);
    ~LLFloaterMusicPlayer();

    bool postBuild() override;
    void onOpen(const LLSD& key) override;
    void onClose(bool app_quitting) override;

    // Registered with gIdleCallbacks in postBuild()/removed in onClose() -
    // pumps the plugin's own message queue (mMediaPlugin->idle(), same
    // call LLStreamingAudio_MediaPlugins::update() makes every frame) and
    // polls getStatus() for MEDIA_DONE to auto-advance the playlist.
    static void idle(void* user_data);

    // Used by MusicFilePicker (llfloatermusicplayer.cpp) to hand back
    // picked local file paths on the main thread.
    void addFiles(const std::vector<std::string>& paths);

    struct Track
    {
        std::string label;       // display name shown in the playlist
        std::string uri;         // file:// or http(s):// - whatever loadURI() takes directly
        std::string sourceLabel; // "Local file" / "Stream" / "Folder: X" - shown in the Source column
        std::string folderPath;  // grouping + persistence key for folder-added tracks; empty otherwise
        S32 id = 0;              // stable row identity for this session - never reused, never persisted
        S32 folderGroupId = -1;  // -1 = not part of an added folder
    };

    // "02 - Artist - Title.mp3" into artist and title, for the now-playing card and the playlist rows
    static void splitLabel(const std::string& label, std::string& title, std::string& artist);

    // ---- what the view draws -------------------------------------------------
    const std::vector<Track>& playlist() const { return mPlaylist; }
    // bumped whenever the playlist's contents or order change, so the view re-derives its rows only then
    U32 playlistRevision() const { return mPlaylistRevision; }
    std::string folderLabel(S32 group_id) const;

    S32 currentTrack() const { return mCurrentTrack; }
    bool isPaused() const { return mIsPaused; }
    bool isPlaying() const { return mMediaPlugin && mCurrentTrack >= 0 && !mIsPaused; }
    // title and artist of the playing track: what the stream announces, else taken from the file name
    void nowPlaying(std::string& title, std::string& artist, std::string& source) const;
    F64 position() const;
    F64 duration() const;

    F32 volume() const { return mVolume; }
    bool shuffle() const { return mShuffle; }
    S32 repeatMode() const { return mRepeat; }   // 0 off, 1 all, 2 one

    // selection: 0 none, a track id (> 0), or -(folderGroupId + 1) for a folder's header
    S32 selectedValue() const { return mSelectedValue; }

    bool eqEnabled() const { return mEqEnabled; }
    F32 eqPreamp() const { return mEqPreamp; }
    F32 eqBand(S32 index) const { return mEqBands[index]; }

    // latest left and right peak level of the player's audio, 0 to 1; false when the meter is not available
    bool levels(F32& left, F32& right) const { left = mLevelLeft; right = mLevelRight; return mLevelsAvailable; }
    // the mean of the two channels, twenty samples a second, oldest first
    const std::vector<F32>& levelHistory() const { return mLevelHistory; }
    static constexpr S32 kLevelHistory = 400;

    LLLineEditor* filterEditor() const { return mFilterEntry; }
    LLLineEditor* urlEditor() const { return mUrlEntry; }

    // ---- what the view does --------------------------------------------------
    // grows or shrinks the window downward by dh pixels, its top edge staying put (used when a section is folded or
    // compact mode is switched, so the rest of the window keeps its size)
    void resizeBy(S32 dh);

    void togglePlayPause();
    void stop();
    void next();
    void prev();
    void seekFraction(F32 fraction);
    void setVolume(F32 volume);
    void toggleShuffle();
    void cycleRepeat();

    void selectValue(S32 value);
    void playValue(S32 value);          // a track id, or a folder header (plays its first track)
    void removeSelected();
    void addFileDialog();
    void addFolderDialog();
    void addUrlFromEntry();

    void setEqEnabled(bool enabled);
    void setEqPreamp(F32 preamp);
    void setEqBand(S32 index, F32 gain);
    void setEqBands(const F32 gains[S24_MUSIC_PLAYER_EQ_BANDS]);

private:
    // Static trampoline for LLDirPickerThread's callback - kept static (not
    // bound directly to `this`) so a folder dialog left open past this
    // floater's own close/destroy can never call back into a freed object;
    // the LLHandle is the only thing that has to survive, same discipline
    // MusicFilePicker::notify() already uses for the file picker above.
    static void onFolderPicked(const std::vector<std::string>& dirs, LLHandle<LLFloater> floater_handle);
    void addFolder(const std::string& dir_path);

    void playTrack(S32 index);
    // relinquish_parcel_audio: false only for the auto-advance path inside
    // playTrack() itself (which immediately re-asserts the guard for the
    // NEXT track) - every user-facing Stop keeps it true, handing parcel
    // audio back its normal behavior.
    void stopPlayback(bool relinquish_parcel_audio_guard);
    // a track finished: repeat-one restarts it, otherwise the next one (or the end of the list, repeat off)
    void autoAdvance(bool failed);
    void ensureMediaPlugin();
    // S24: re-sends the current EQ settings to the plugin - needed after
    // every new track starts, not just when a slider moves, because
    // media_plugin_libvlc.cpp creates a fresh libvlc_media_player_t per
    // track (see playMedia()) and never re-attaches a previously-set
    // equalizer to it on its own; only an explicit eq_update message does.
    void sendEqualizerUpdate();

    S32 findTrackIndexById(S32 id) const;
    S32 getOrCreateFolderGroupId(const std::string& folder_path, const std::string& folder_label);

    void savePlaylist();
    void loadPlaylist();

    // S24: EQ enable/preamp/10 bands - same LLSD-XML-to-LL_PATH_USER_SETTINGS
    // shape as savePlaylist()/loadPlaylist() above, own file. Saved once on
    // close (onClose()), not on every slider commit - EQ changes have no
    // discrete "action" boundary the way a playlist add/remove does, so
    // saving continuously while dragging a slider would just be I/O churn
    // for no benefit; loaded once in postBuild(), before playTrack()'s own
    // sendEqualizerUpdate() ever has a reason to run.
    void saveEqSettings();
    void loadEqSettings();

    std::vector<Track> mPlaylist;
    U32 mPlaylistRevision = 1;
    S32 mCurrentTrack = -1;
    bool mIsPaused = false;
    S32 mSelectedValue = 0;

    S32 mNextTrackId = 1;
    S32 mNextFolderGroupId = 0;
    std::map<std::string, S32> mFolderPathToGroupId;
    std::map<S32, std::string> mFolderGroupLabels;

    // S24: loadURI()/start() only send async messages to the out-of-process
    // plugin - mMediaPlugin->getStatus() keeps reporting the PREVIOUS
    // track's MEDIA_DONE for one or more idle() ticks until the plugin
    // replies. Without this guard, idle()'s MEDIA_DONE check re-fires on
    // that stale status and chains straight through the rest of the
    // playlist near-instantly. Set true whenever playTrack() issues a new
    // load; cleared the first time a post-load status arrives.
    bool mAwaitingFreshStatus = false;
    // tracks in a row that ended in an error, so repeat-all over a folder of unreadable files cannot spin forever
    S32 mConsecutiveFailures = 0;

    LLPluginClassMedia* mMediaPlugin = nullptr;

    F32 mVolume = 0.5f;
    bool mShuffle = false;
    S32 mRepeat = 0;

    bool mEqEnabled = false;
    F32 mEqPreamp = 0.f;
    F32 mEqBands[S24_MUSIC_PLAYER_EQ_BANDS] = {};

    LLLineEditor* mFilterEntry = nullptr;
    LLLineEditor* mUrlEntry = nullptr;

    KVAudioMeter mMeter;
    std::vector<F32> mLevelHistory;
    F32 mLevelLeft = 0.f;
    F32 mLevelRight = 0.f;
    bool mLevelsAvailable = false;
    F64 mLastLevelSample = 0.0;

    class MusicFilePicker;
};

#endif // LL_LLFLOATERMUSICPLAYER_H

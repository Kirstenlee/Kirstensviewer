/**
 * @file llfloatermusicplayer.cpp
 * @brief S24 standalone music player floater implementation.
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

#include "llfloatermusicplayer.h"

#include <filesystem>
#include <set>

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llcallbacklist.h"
#include "lldir.h"
#include "lldirpicker.h"
#include "llfocusmgr.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llpluginclassmedia.h"
#include "llpluginclassmediaowner.h"
#include "llrand.h"
#include "llsdserialize.h"
#include "lltimer.h"
#include "lluicolortable.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "llviewermedia.h"
#include "llviewermenufile.h" // LLFilePickerThread
#include "llvieweraudio.h"

namespace
{
    // S24: global to the viewer install, not per-SL-account - a local music
    // library isn't tied to which avatar you're logged in as, and this way
    // the playlist is even there to browse before login.
    std::string musicPlayerPlaylistPath()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "music_player_playlist.xml");
    }

    // S24: same "global to the viewer install, not per-SL-account" reasoning
    // as musicPlayerPlaylistPath() above - EQ taste isn't tied to which
    // avatar is logged in either.
    std::string musicPlayerEqPath()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "music_player_eq.xml");
    }

    constexpr F32 kEqRange = 12.f;                 // dB shown and set from the curve
    constexpr F64 kLevelSampleSeconds = 0.05;      // twenty level samples a second

    // S24: no MP3-specific extension list exists anywhere else in this
    // codebase (LLFilePicker's own filters are by dialog-type, not a
    // reusable extension set) - kept minimal and audio-only, matching what
    // media_plugin_libvlc.cpp is actually exercised against.
    bool isAudioFile(const std::filesystem::path& path)
    {
        static const char* const kAudioExts[] =
        {
            ".mp3", ".ogg", ".oga", ".wav", ".flac", ".m4a", ".aac", ".wma", ".opus"
        };
        std::string ext = path.extension().string();
        LLStringUtil::toLower(ext);
        for (const char* candidate : kAudioExts)
        {
            if (ext == candidate)
            {
                return true;
            }
        }
        return false;
    }

    bool hasAudioExtension(const std::string& name)
    {
        const size_t dot = name.find_last_of('.');
        if (dot == std::string::npos || name.size() - dot > 6)
        {
            return false;
        }
        return isAudioFile(std::filesystem::path(name.substr(dot)));
    }
}

// +--------------------------------------------------------------------------+
// | Media player - playlist, playback, equalizer, saved state                |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     PICKER | LIFECYCLE | PLAYBACK | PLAYLIST | EQUALIZER |     |
// |               PERSISTENCE | IDLE | VIEW                                   |
// +--------------------------------------------------------------------------+

// S24: nested picker for "add a local file" - mirrors LLThumbnailImagePicker
// (llfloaterchangeitemthumbnail.cpp), the established pattern for this
// exact class in this codebase: allocate on the heap, kick off with
// getFile(), receive the result via notify() (marshaled to the main
// thread by LLFilePickerThread's own base class - safe to touch UI
// directly there), and hold only a weak LLHandle<LLFloater> so a closed
// floater is never touched after the fact.
class LLFloaterMusicPlayer::MusicFilePicker : public LLFilePickerThread
{
public:
    MusicFilePicker(LLHandle<LLFloater> floater_handle)
        : LLFilePickerThread(LLFilePicker::FFLOAD_ALL, true)
        , mFloaterHandle(floater_handle)
    {
    }

    void notify(const std::vector<std::string>& filenames) override
    {
        if (filenames.empty())
        {
            return;
        }
        if (LLFloater* floater = mFloaterHandle.get())
        {
            static_cast<LLFloaterMusicPlayer*>(floater)->addFiles(filenames);
        }
    }

private:
    LLHandle<LLFloater> mFloaterHandle;
};

// +--------------------------------------------------------------------------+
// | LIFECYCLE                                                                |
// +--------------------------------------------------------------------------+

LLFloaterMusicPlayer::LLFloaterMusicPlayer(const LLSD& key)
    : LLFloater(key)
{
}

LLFloaterMusicPlayer::~LLFloaterMusicPlayer()
{
    // S24: stopPlayback() already runs from onClose() (LLFloater's own
    // close path always runs before real destruction - see LLMortician
    // discipline noted elsewhere in this codebase), but a defensive
    // second cleanup here costs nothing and guards against any path that
    // destroys this floater without onClose() having run first.
    if (mMediaPlugin)
    {
        mMediaPlugin->stop();
        delete mMediaPlugin;
        mMediaPlugin = nullptr;
    }
}

bool LLFloaterMusicPlayer::postBuild()
{
    mFilterEntry = getChild<LLLineEditor>("filter_entry");
    mUrlEntry = getChild<LLLineEditor>("url_entry");
    mUrlEntry->setCommitCallback([this](LLUICtrl*, const LLSD&) { addUrlFromEntry(); });
    // the view decides when each field is shown and where
    mFilterEntry->setVisible(false);
    mUrlEntry->setVisible(false);

    mShuffle = gSavedSettings.getBOOL("KVMediaShuffle");
    mRepeat = std::clamp(gSavedSettings.getS32("KVMediaRepeat"), 0, 2);

    loadEqSettings();

    loadPlaylist();

    gIdleCallbacks.addFunction(idle, this);

    return LLFloater::postBuild();
}

void LLFloaterMusicPlayer::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    // The old player was a fixed 400x610 window and its saved rect still says so; once, open at the new default size.
    if (!gSavedSettings.getBOOL("KVMediaLayoutV2"))
    {
        gSavedSettings.setBOOL("KVMediaLayoutV2", true);
        const LLRect r = getRect();
        setShape(LLRect(r.mLeft, r.mTop, r.mLeft + 440, r.mTop - 720), true);
    }
}

void LLFloaterMusicPlayer::onClose(bool app_quitting)
{
    gIdleCallbacks.deleteFunction(idle, this);
    stopPlayback(true);
    mMeter.reset();
    savePlaylist();
    saveEqSettings();
}

void LLFloaterMusicPlayer::ensureMediaPlugin()
{
    if (mMediaPlugin)
    {
        return;
    }

    // S24: same construction this codebase's own headless streaming-audio
    // client uses (LLStreamingAudio_MediaPlugins::initializeMedia(),
    // llviewermedia_streamingaudio.cpp) - default_width/height=1 (audio-
    // only, the video callbacks this plugin always wires up simply never
    // fire for content with no video track - confirmed directly in
    // media_plugin_libvlc.cpp), no owner (this floater polls getStatus()
    // itself from idle() rather than implementing LLPluginClassMediaOwner).
    mMediaPlugin = LLViewerMediaImpl::newSourceFromMediaType("audio/mpeg", nullptr, 1, 1, 1.0);
    if (mMediaPlugin)
    {
        mMediaPlugin->setLoop(false); // this floater drives track-advance itself
        mMediaPlugin->setVolume(mVolume);
        // S24: eq_update (sendEqualizerUpdate(), called after every track
        // starts) is a no-op plugin-side unless the equalizer object
        // already exists - eq_init creates it once, up front, on this
        // fresh plugin instance.
        mMediaPlugin->initEqualizer();
    }
}

// +--------------------------------------------------------------------------+
// | PLAYBACK                                                                 |
// +--------------------------------------------------------------------------+

void LLFloaterMusicPlayer::playTrack(S32 index)
{
    if (index < 0 || index >= (S32)mPlaylist.size())
    {
        return;
    }

    ensureMediaPlugin();
    if (!mMediaPlugin)
    {
        return;
    }

    // S24: claim the parcel-audio guard for as long as THIS floater owns
    // playback (set once here, cleared only by stopPlayback(true) - never
    // toggled per-track, see that function's own comment) - stopping
    // parcel audio's OWN current stream is a one-time courtesy for
    // whatever was already playing; the guard is what actually keeps it
    // from restarting on a later parcel crossing while we're still active.
    LLViewerAudio::getInstance()->setExternalPlayerActive(true);
    LLViewerAudio::getInstance()->stopInternetStreamWithAutoFade();

    mCurrentTrack = index;
    mIsPaused = false;
    mAwaitingFreshStatus = true;
    mMediaPlugin->loadURI(mPlaylist[index].uri);
    mMediaPlugin->start();

    // S24: media_plugin_libvlc.cpp creates a fresh libvlc_media_player_t
    // for every track (playMedia()) and never re-attaches a previously-set
    // equalizer to it on its own - only an explicit eq_update message does.
    // Re-sending here is what keeps the EQ actually applying across track
    // changes instead of silently going flat on every Next/Prev.
    sendEqualizerUpdate();

    mSelectedValue = mPlaylist[index].id;
}

void LLFloaterMusicPlayer::stopPlayback(bool relinquish_parcel_audio_guard)
{
    if (mMediaPlugin)
    {
        mMediaPlugin->stop();
    }
    mCurrentTrack = -1;
    mIsPaused = false;

    if (relinquish_parcel_audio_guard)
    {
        LLViewerAudio::getInstance()->setExternalPlayerActive(false);
    }
}

void LLFloaterMusicPlayer::resizeBy(S32 dh)
{
    const LLRect r = getRect();
    const S32 height = std::max(r.getHeight() + dh, 360);
    setShape(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - height), true);
}

void LLFloaterMusicPlayer::togglePlayPause()
{
    if (!mMediaPlugin || mCurrentTrack < 0)
    {
        // Nothing loaded yet - play whatever's selected (a folder header
        // plays its first track), or the first track if nothing is.
        S32 idx = -1;
        if (mSelectedValue < 0)
        {
            const S32 group_id = -mSelectedValue - 1;
            for (S32 i = 0; i < (S32)mPlaylist.size(); ++i)
            {
                if (mPlaylist[i].folderGroupId == group_id)
                {
                    idx = i;
                    break;
                }
            }
        }
        else if (mSelectedValue > 0)
        {
            idx = findTrackIndexById(mSelectedValue);
        }
        if (idx < 0 && !mPlaylist.empty())
        {
            idx = 0;
        }
        if (idx >= 0)
        {
            playTrack(idx);
        }
        return;
    }

    if (mIsPaused)
    {
        mMediaPlugin->start();
        mIsPaused = false;
    }
    else
    {
        mMediaPlugin->pause();
        mIsPaused = true;
    }
}

void LLFloaterMusicPlayer::stop()
{
    stopPlayback(true);
}

// [S24] a random track other than the one playing
void LLFloaterMusicPlayer::next()
{
    if (mPlaylist.empty())
    {
        return;
    }
    const S32 count = (S32)mPlaylist.size();
    S32 n;
    if (mShuffle && count > 1)
    {
        n = std::clamp((S32)(ll_frand() * (F32)count), 0, count - 1);
        if (n == mCurrentTrack)
        {
            n = (n + 1) % count;
        }
    }
    else
    {
        n = (mCurrentTrack < 0) ? 0 : (mCurrentTrack + 1) % count;
    }
    playTrack(n);
}

// [S24] more than three seconds in, the previous button restarts the track, as on any player
void LLFloaterMusicPlayer::prev()
{
    if (mPlaylist.empty())
    {
        return;
    }
    if (mCurrentTrack >= 0 && position() > 3.0)
    {
        seekFraction(0.f);
        return;
    }
    S32 prev = (mCurrentTrack <= 0) ? (S32)mPlaylist.size() - 1 : mCurrentTrack - 1;
    playTrack(prev);
}

void LLFloaterMusicPlayer::seekFraction(F32 fraction)
{
    const F64 length = duration();
    if (!mMediaPlugin || mCurrentTrack < 0 || length <= 0.0)
    {
        return;
    }
    mMediaPlugin->seek((F32)(std::clamp(fraction, 0.f, 1.f) * length));
}

F64 LLFloaterMusicPlayer::position() const
{
    return (mMediaPlugin && mCurrentTrack >= 0) ? mMediaPlugin->getCurrentTime() : 0.0;
}

F64 LLFloaterMusicPlayer::duration() const
{
    return (mMediaPlugin && mCurrentTrack >= 0) ? mMediaPlugin->getDuration() : 0.0;
}

void LLFloaterMusicPlayer::setVolume(F32 volume)
{
    mVolume = std::clamp(volume, 0.f, 1.f);
    if (mMediaPlugin)
    {
        mMediaPlugin->setVolume(mVolume);
    }
}

void LLFloaterMusicPlayer::toggleShuffle()
{
    mShuffle = !mShuffle;
    gSavedSettings.setBOOL("KVMediaShuffle", mShuffle);
}

void LLFloaterMusicPlayer::cycleRepeat()
{
    mRepeat = (mRepeat + 1) % 3;
    gSavedSettings.setS32("KVMediaRepeat", mRepeat);
}

// [S24] a track ended. Repeat-one restarts it; otherwise on to the next, and with repeat off the list ends after the
// last track. A track that failed to load counts as finished, but a whole list of them stops instead of spinning.
void LLFloaterMusicPlayer::autoAdvance(bool failed)
{
    if (failed)
    {
        if (++mConsecutiveFailures >= (S32)mPlaylist.size())
        {
            mConsecutiveFailures = 0;
            stopPlayback(true);
            return;
        }
    }
    else
    {
        mConsecutiveFailures = 0;
        if (mRepeat == 2)
        {
            playTrack(mCurrentTrack);
            return;
        }
    }

    const bool last = mCurrentTrack == (S32)mPlaylist.size() - 1;
    if (!mShuffle && last && mRepeat == 0)
    {
        stopPlayback(true);
        return;
    }
    next();
}

// [S24] the playing track's title and artist: what the stream announces, else taken from the file name
void LLFloaterMusicPlayer::nowPlaying(std::string& title, std::string& artist, std::string& source) const
{
    title.clear();
    artist.clear();
    source.clear();
    if (!mMediaPlugin || mCurrentTrack < 0 || mCurrentTrack >= (S32)mPlaylist.size())
    {
        return;
    }
    const Track& track = mPlaylist[mCurrentTrack];
    title = mMediaPlugin->getMetadataTitle();
    artist = mMediaPlugin->getMetadataArtist();
    if (title.empty())
    {
        splitLabel(track.label, title, artist);
    }
    source = track.sourceLabel;
}

// [S24] "02 - Artist - Title.mp3" into artist and title: the extension and a leading track number go, underscores
// become spaces, and the first " - " separates the artist. A name with no separator is all title.
void LLFloaterMusicPlayer::splitLabel(const std::string& label, std::string& title, std::string& artist)
{
    std::string s = label;
    title.clear();
    artist.clear();

    if (hasAudioExtension(s))
    {
        s.erase(s.find_last_of('.'));
    }
    if (s.compare(0, 4, "http") == 0)
    {
        title = s;
        return;
    }

    size_t i = 0;
    while (i < s.size() && i < 3 && s[i] >= '0' && s[i] <= '9') { ++i; }
    if (i > 0 && i < s.size() && (s[i] == ' ' || s[i] == '.' || s[i] == '-' || s[i] == '_' || s[i] == ')'))
    {
        size_t j = i;
        while (j < s.size() && (s[j] == ' ' || s[j] == '.' || s[j] == '-' || s[j] == '_' || s[j] == ')')) { ++j; }
        if (j < s.size())
        {
            s.erase(0, j);
        }
    }
    std::replace(s.begin(), s.end(), '_', ' ');

    const size_t sep = s.find(" - ");
    if (sep != std::string::npos && sep > 0 && sep + 3 < s.size())
    {
        artist = s.substr(0, sep);
        title = s.substr(sep + 3);
    }
    else
    {
        title = s;
    }
}

// +--------------------------------------------------------------------------+
// | PLAYLIST                                                                 |
// +--------------------------------------------------------------------------+

void LLFloaterMusicPlayer::selectValue(S32 value)
{
    mSelectedValue = value;
}

void LLFloaterMusicPlayer::playValue(S32 value)
{
    if (value < 0)
    {
        // Folder header double-clicked - play its first track.
        const S32 group_id = -value - 1;
        for (S32 i = 0; i < (S32)mPlaylist.size(); ++i)
        {
            if (mPlaylist[i].folderGroupId == group_id)
            {
                playTrack(i);
                return;
            }
        }
        return;
    }

    const S32 idx = findTrackIndexById(value);
    if (idx >= 0)
    {
        playTrack(idx);
    }
}

void LLFloaterMusicPlayer::addFileDialog()
{
    (new MusicFilePicker(getHandle()))->getFile();
}

void LLFloaterMusicPlayer::addFiles(const std::vector<std::string>& paths)
{
    bool added = false;
    for (const std::string& path : paths)
    {
        if (path.empty())
        {
            continue;
        }

        Track track;
        track.uri = "file:///" + path;
        // S24: display just the filename, not the full path - matches
        // how every other file-driven list in this UI (inventory,
        // texture picker, etc) presents local files.
        size_t slash = path.find_last_of("/\\");
        track.label = (slash == std::string::npos) ? path : path.substr(slash + 1);
        track.sourceLabel = "Local file";
        track.id = mNextTrackId++;

        mPlaylist.push_back(track);
        added = true;
    }

    if (added)
    {
        ++mPlaylistRevision;
        savePlaylist();
    }
}

// static
void LLFloaterMusicPlayer::onFolderPicked(const std::vector<std::string>& dirs, LLHandle<LLFloater> floater_handle)
{
    if (dirs.empty() || dirs[0].empty())
    {
        return;
    }
    if (LLFloater* floater = floater_handle.get())
    {
        static_cast<LLFloaterMusicPlayer*>(floater)->addFolder(dirs[0]);
    }
}

void LLFloaterMusicPlayer::addFolderDialog()
{
    (new LLDirPickerThread(boost::bind(&LLFloaterMusicPlayer::onFolderPicked, _1, getHandle()), std::string()))->getFile();
}

void LLFloaterMusicPlayer::addFolder(const std::string& dir_path)
{
    // S24: dir_path arrived from LLDirPicker already UTF-8 (it does its own
    // ll_convert_wide_to_string() on the raw IFileDialog result - see
    // lldirpicker.cpp) - constructing std::filesystem::path from a narrow
    // std::string reinterprets those bytes through the Windows ANSI
    // codepage, not UTF-8, silently mangling any non-ASCII folder/artist
    // name. Round-tripping back through wide via this codebase's own
    // ll_convert_string_to_wide() avoids that mismatch entirely and keeps
    // every filesystem::path below built from real UTF-16, unambiguous
    // regardless of codepage.
    std::filesystem::path dir(ll_convert_string_to_wide(dir_path));

    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec) || ec)
    {
        return;
    }

    // S24: folder-add is explicitly meant to be represented as a folder,
    // not silently flattened into a pile of "Local file" rows indistinguish-
    // able from single Add File picks - every track pulled from this
    // directory is grouped under one header row, so the whole folder can
    // be selected and removed as a unit, same as Remove already does for a
    // single track.
    std::wstring wfolder_label = dir.filename().wstring();
    if (wfolder_label.empty())
    {
        // A path with a trailing slash makes filename() return empty -
        // fall back one level up for a usable display name.
        wfolder_label = dir.parent_path().filename().wstring();
    }
    std::string folder_label = ll_convert_wide_to_string(wfolder_label);

    // S24: collect matches first, then append to mPlaylist only if we
    // actually found something - an empty/no-match folder gets no header
    // and no group id burned on it.
    std::vector<Track> found;

    // S24: the (path, error_code) constructor above only makes the INITIAL
    // open non-throwing - operator++ inside this range-for still throws
    // std::filesystem::filesystem_error on a mid-scan failure (a locked
    // file, a OneDrive/cloud-sync placeholder, a permission-denied entry).
    // That's an uncaught C++ exception straight out of a button-click
    // callback - one bad entry now just ends the scan instead of taking
    // the whole viewer down.
    try
    {
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
        {
            if (ec)
            {
                break;
            }
            if (!entry.is_regular_file() || !isAudioFile(entry.path()))
            {
                continue;
            }

            // S24: path::string()/u8string() on a path built from real
            // non-ASCII text (unlike the plain-ASCII extension check above)
            // is the OTHER half of this same encoding problem - MSVC's
            // narrow conversion is locale-dependent and throws
            // std::system_error (not filesystem_error - NOT caught by the
            // catch below) for any character that can't round-trip through
            // the current codepage. Confirmed the real cause of a folder-add
            // CTD on a real music library (non-ASCII artist/track names are
            // common). Staying in wide/UTF-16 via .wstring() and converting
            // with this codebase's own ll_convert_wide_to_string() (never
            // locale-dependent, never throws) avoids it entirely.
            Track track;
            track.uri = "file:///" + ll_convert_wide_to_string(entry.path().wstring());
            track.label = ll_convert_wide_to_string(entry.path().filename().wstring());
            found.push_back(track);
        }
    }
    catch (const std::exception&)
    {
        // S24: catches std::filesystem::filesystem_error (a mid-scan
        // enumeration failure) and any stray std::system_error (an
        // encoding conversion that still couldn't round-trip) alike - the
        // whole point of this guard is "one bad entry ends the scan",
        // regardless of which of the two throws it.
        LL_WARNS() << "Music player: folder scan aborted on an unreadable entry in " << dir_path << LL_ENDL;
    }

    if (found.empty())
    {
        return;
    }

    S32 group_id = getOrCreateFolderGroupId(dir_path, folder_label);
    std::string source_label = "Folder: " + folder_label;
    for (Track& track : found)
    {
        track.id = mNextTrackId++;
        track.folderGroupId = group_id;
        track.folderPath = dir_path;
        track.sourceLabel = source_label;
        mPlaylist.push_back(track);
    }

    ++mPlaylistRevision;
    savePlaylist();
}

void LLFloaterMusicPlayer::addUrlFromEntry()
{
    if (!mUrlEntry)
    {
        return;
    }

    std::string url = mUrlEntry->getText();
    LLStringUtil::trim(url);
    if (url.empty())
    {
        return;
    }

    Track track;
    track.uri = url;
    track.label = url;
    track.sourceLabel = "Stream";
    track.id = mNextTrackId++;
    mPlaylist.push_back(track);

    mUrlEntry->clear();

    ++mPlaylistRevision;
    savePlaylist();
}

void LLFloaterMusicPlayer::removeSelected()
{
    if (mSelectedValue == 0)
    {
        return;
    }
    const S32 raw = mSelectedValue;

    if (raw < 0)
    {
        // S24: a folder header was selected - remove every track in that
        // group as one unit, exactly what the header row exists to let
        // you do (rather than only ever being able to prune one track at
        // a time out of a folder you added as a batch).
        const S32 group_id = -raw - 1;
        bool removed_current = false;
        std::vector<Track> kept;
        kept.reserve(mPlaylist.size());
        S32 new_current = -1;
        for (S32 i = 0; i < (S32)mPlaylist.size(); ++i)
        {
            if (mPlaylist[i].folderGroupId == group_id)
            {
                if (i == mCurrentTrack)
                {
                    removed_current = true;
                }
                continue;
            }
            if (i == mCurrentTrack)
            {
                new_current = (S32)kept.size();
            }
            kept.push_back(mPlaylist[i]);
        }
        mPlaylist.swap(kept);

        if (removed_current)
        {
            stopPlayback(true);
        }
        else
        {
            mCurrentTrack = new_current;
        }
    }
    else
    {
        const S32 idx = findTrackIndexById(raw);
        if (idx < 0)
        {
            return;
        }

        if (idx == mCurrentTrack)
        {
            stopPlayback(true);
        }
        else if (idx < mCurrentTrack)
        {
            --mCurrentTrack;
        }

        mPlaylist.erase(mPlaylist.begin() + idx);
    }

    mSelectedValue = 0;
    ++mPlaylistRevision;
    savePlaylist();
}

S32 LLFloaterMusicPlayer::findTrackIndexById(S32 id) const
{
    for (S32 i = 0; i < (S32)mPlaylist.size(); ++i)
    {
        if (mPlaylist[i].id == id)
        {
            return i;
        }
    }
    return -1;
}

S32 LLFloaterMusicPlayer::getOrCreateFolderGroupId(const std::string& folder_path, const std::string& folder_label)
{
    std::map<std::string, S32>::const_iterator it = mFolderPathToGroupId.find(folder_path);
    if (it != mFolderPathToGroupId.end())
    {
        return it->second;
    }

    S32 group_id = mNextFolderGroupId++;
    mFolderPathToGroupId[folder_path] = group_id;
    mFolderGroupLabels[group_id] = folder_label;
    return group_id;
}

std::string LLFloaterMusicPlayer::folderLabel(S32 group_id) const
{
    std::map<S32, std::string>::const_iterator it = mFolderGroupLabels.find(group_id);
    return it != mFolderGroupLabels.end() ? it->second : std::string("?");
}

// +--------------------------------------------------------------------------+
// | EQUALIZER                                                                |
// +--------------------------------------------------------------------------+

void LLFloaterMusicPlayer::setEqEnabled(bool enabled)
{
    mEqEnabled = enabled;
    sendEqualizerUpdate();
}

void LLFloaterMusicPlayer::setEqPreamp(F32 preamp)
{
    mEqPreamp = std::clamp(preamp, -kEqRange, kEqRange);
    sendEqualizerUpdate();
}

void LLFloaterMusicPlayer::setEqBand(S32 index, F32 gain)
{
    if (index < 0 || index >= S24_MUSIC_PLAYER_EQ_BANDS)
    {
        return;
    }
    mEqBands[index] = std::clamp(gain, -kEqRange, kEqRange);
    sendEqualizerUpdate();
}

void LLFloaterMusicPlayer::setEqBands(const F32 gains[S24_MUSIC_PLAYER_EQ_BANDS])
{
    for (S32 i = 0; i < S24_MUSIC_PLAYER_EQ_BANDS; ++i)
    {
        mEqBands[i] = std::clamp(gains[i], -kEqRange, kEqRange);
    }
    sendEqualizerUpdate();
}

void LLFloaterMusicPlayer::sendEqualizerUpdate()
{
    if (!mMediaPlugin)
    {
        return;
    }
    mMediaPlugin->updateEqualizer(mEqEnabled, mEqPreamp, mEqBands);
}

// +--------------------------------------------------------------------------+
// | PERSISTENCE                                                              |
// +--------------------------------------------------------------------------+

void LLFloaterMusicPlayer::savePlaylist()
{
    LLSD root = LLSD::emptyArray();
    for (const Track& track : mPlaylist)
    {
        LLSD entry;
        entry["uri"] = track.uri;
        entry["label"] = track.label;
        entry["source_label"] = track.sourceLabel;
        entry["folder_path"] = track.folderPath;
        root.append(entry);
    }

    std::string path = musicPlayerPlaylistPath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "Music player: could not save playlist to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}

void LLFloaterMusicPlayer::loadPlaylist()
{
    std::string path = musicPlayerPlaylistPath();
    llifstream in(path.c_str());
    if (!in.is_open())
    {
        return;
    }

    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (!root.isArray())
    {
        return;
    }

    for (LLSD::array_const_iterator it = root.beginArray(); it != root.endArray(); ++it)
    {
        const LLSD& entry = *it;

        Track track;
        track.uri = entry["uri"].asString();
        track.label = entry["label"].asString();
        track.sourceLabel = entry["source_label"].asString();
        track.folderPath = entry["folder_path"].asString();
        if (track.uri.empty())
        {
            continue;
        }
        track.id = mNextTrackId++;

        if (!track.folderPath.empty())
        {
            // S24: re-derive the folder's display label from its own path
            // rather than persisting it separately - same wide/UTF-8-safe
            // conversion addFolder() itself uses, so a saved playlist with
            // non-ASCII folder names round-trips correctly too.
            std::wstring wlabel = std::filesystem::path(ll_convert_string_to_wide(track.folderPath)).filename().wstring();
            std::string folder_label = ll_convert_wide_to_string(wlabel);
            track.folderGroupId = getOrCreateFolderGroupId(track.folderPath, folder_label);
        }

        mPlaylist.push_back(track);
    }
    ++mPlaylistRevision;
}

void LLFloaterMusicPlayer::saveEqSettings()
{
    LLSD root;
    root["enabled"] = mEqEnabled;
    root["preamp"] = mEqPreamp;
    // S24: volume persistence - bundled into the same file/call sites
    // as EQ settings rather than a new gSavedSettings key or a second
    // file, same "not tied to which avatar is logged in" reasoning as
    // EQ taste above.
    root["volume"] = mVolume;

    LLSD bands = LLSD::emptyArray();
    for (S32 i = 0; i < S24_MUSIC_PLAYER_EQ_BANDS; ++i)
    {
        bands.append(mEqBands[i]);
    }
    root["bands"] = bands;

    std::string path = musicPlayerEqPath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "Music player: could not save EQ settings to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}

void LLFloaterMusicPlayer::loadEqSettings()
{
    std::string path = musicPlayerEqPath();
    llifstream in(path.c_str());
    if (!in.is_open())
    {
        return;
    }

    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (!root.isMap())
    {
        return;
    }

    mEqEnabled = root["enabled"].asBoolean();
    mEqPreamp = std::clamp((F32)root["preamp"].asReal(), -kEqRange, kEqRange);

    // S24: volume - see saveEqSettings()'s comment. Only sets the value
    // here: this runs in postBuild(), before the plugin exists at all
    // (lazily created in ensureMediaPlugin()), which already reads the
    // current volume at creation time, so nothing else is needed for the
    // loaded volume to take effect on first playback.
    if (root.has("volume"))
    {
        mVolume = std::clamp((F32)root["volume"].asReal(), 0.f, 1.f);
    }

    const LLSD& bands = root["bands"];
    if (bands.isArray())
    {
        for (S32 i = 0; i < S24_MUSIC_PLAYER_EQ_BANDS && i < (S32)bands.size(); ++i)
        {
            mEqBands[i] = std::clamp((F32)bands[i].asReal(), -kEqRange, kEqRange);
        }
    }
}

// +--------------------------------------------------------------------------+
// | IDLE                                                                     |
// +--------------------------------------------------------------------------+

// static
void LLFloaterMusicPlayer::idle(void* user_data)
{
    LLFloaterMusicPlayer* self = (LLFloaterMusicPlayer*)user_data;
    if (!self->mMediaPlugin)
    {
        return;
    }

    // S24: pumps the plugin's own message queue - the SAME call
    // LLStreamingAudio_MediaPlugins::update() makes every frame
    // (llviewermedia_streamingaudio.cpp) for parcel audio's own identical
    // headless plugin usage.
    self->mMediaPlugin->idle();

    // [S24] the player's own output level, twenty times a second, for the level trace and meters
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    if (now - self->mLastLevelSample >= kLevelSampleSeconds)
    {
        self->mLastLevelSample = now;
        F32 left = 0.f, right = 0.f;
        self->mLevelsAvailable = false;
        if (self->isPlaying())
        {
            self->mLevelsAvailable = self->mMeter.peaks((U32)self->mMediaPlugin->getProcessID(), left, right);
        }
        self->mLevelLeft = left;
        self->mLevelRight = right;
        self->mLevelHistory.push_back((left + right) * 0.5f);
        if ((S32)self->mLevelHistory.size() > kLevelHistory)
        {
            self->mLevelHistory.erase(self->mLevelHistory.begin());
        }
    }

    if (self->mCurrentTrack >= 0 && !self->mIsPaused)
    {
        LLPluginClassMediaOwner::EMediaStatus status = self->mMediaPlugin->getStatus();
        bool is_terminal = (status == LLPluginClassMediaOwner::MEDIA_DONE ||
                             status == LLPluginClassMediaOwner::MEDIA_ERROR);

        // S24: getStatus() still reports the PREVIOUS track's terminal
        // status (DONE or ERROR) until the plugin's async reply to the
        // loadURI()/start() just issued by playTrack() catches up - only
        // clear the guard once status has actually moved to a genuine
        // in-progress state (LOADING/LOADED/PLAYING/PAUSED/NONE), never
        // merely "not equal to the exact terminal value we started from"
        // (a stale MEDIA_ERROR would otherwise look "fresh" against a
        // guard that was only checking for MEDIA_DONE, and re-trigger the
        // exact same chain-skip this guard exists to prevent).
        if (self->mAwaitingFreshStatus && !is_terminal)
        {
            self->mAwaitingFreshStatus = false;
        }

        if (!self->mAwaitingFreshStatus && is_terminal)
        {
            // S24: track finished naturally, or genuinely failed to load
            // (e.g. an unreadable file swept in via Add Folder) - either
            // way, advance rather than sit stuck on it. playTrack()
            // re-asserts the parcel-audio guard for the new track itself,
            // so nothing else to do here.
            self->autoAdvance(status == LLPluginClassMediaOwner::MEDIA_ERROR);
            return;
        }
    }
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn media player                                     |
// |                                                                          |
// | Same look as the statistics floater, the calculator and the clock: dark  |
// | glass, an accent colour, tiles and curves. From the top: the now-playing |
// | card with the level trace and the seek bar, the transport, the playlist  |
// | and the equalizer curve. Every size comes from the fonts' line heights;  |
// | the window scrolls when it is shorter than its content. DISP cycles the  |
// | colour scheme.                                                           |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kGlass(0.043f, 0.071f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.58f, 0.64f, 0.72f, 1.f);
    const LLColor4 kMute(0.38f, 0.43f, 0.50f, 1.f);
    const LLColor4 kGood(0.37f, 0.88f, 0.54f, 1.f);
    const LLColor4 kWarm(1.f, 0.78f, 0.34f, 1.f);

    constexpr S32 kPad = 10;
    constexpr S32 kGap = 8;
    constexpr S32 kSectionCount = 2;        // playlist, equalizer
    constexpr S32 kEqBands = S24_MUSIC_PLAYER_EQ_BANDS;
    constexpr F32 kEqRangeDb = 12.f;

    const char* const kBandLabels[kEqBands] = { "60", "170", "310", "600", "1K", "3K", "6K", "12K", "14K", "16K" };

    struct Preset
    {
        const char* name;
        F32 gains[kEqBands];
    };
    const Preset kPresets[] =
    {
        { "Flat",     { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
        { "Bass",     { 8, 7, 5, 2, 0, 0, 0, 0, 0, 0 } },
        { "Vocal",    { -3, -2, 0, 3, 5, 5, 3, 0, -2, -3 } },
        { "Rock",     { 5, 3, -2, -4, -1, 3, 6, 7, 7, 6 } },
        { "Treble",   { 0, 0, 0, 0, 0, 1, 3, 5, 7, 8 } },
        { "Loudness", { 6, 4, 0, -1, -2, -1, 0, 3, 5, 6 } },
    };
    constexpr S32 kPresetCount = (S32)(sizeof(kPresets) / sizeof(kPresets[0]));

    std::string clockText(F64 seconds)
    {
        const S32 s = (S32)std::max(0.0, seconds);
        return llformat("%d:%02d", s / 60, s % 60);
    }

    enum HitKind
    {
        HIT_THEME, HIT_COMPACT, HIT_SECTION, HIT_SEEK, HIT_KEY, HIT_VOLUME,
        HIT_ROW, HIT_GROUP, HIT_ADD_FILE, HIT_ADD_FOLDER, HIT_ADD_URL, HIT_URL_GO, HIT_REMOVE,
        HIT_EQ_ON, HIT_EQ_CURVE, HIT_PRESET, HIT_PREAMP
    };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        std::string id;
        S32 arg = 0;
    };

    enum DragKind { DRAG_NONE, DRAG_SEEK, DRAG_VOLUME, DRAG_PREAMP, DRAG_EQ };

    // a line of the playlist after grouping and filtering
    struct Row
    {
        bool header = false;
        S32 value = 0;            // track id, or the folder header's value, or 0 for a header that cannot be selected
        S32 index = -1;           // index into the playlist (tracks)
        S32 number = 0;           // position within the group
        S32 count = 0;            // tracks in the group (headers)
        std::string group;        // group key
        std::string title;
        std::string artist;
        bool collapsed = false;
    };
}

class KVMediaView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    void onMouseCaptureLost() override;

protected:
    friend class LLUICtrlFactory;
    KVMediaView(const Params& p) : LLView(p) {}

private:
    S32 drawNow(LLFloaterMusicPlayer& mp, S32 y, S32 width);
    S32 drawTransport(LLFloaterMusicPlayer& mp, S32 y, S32 width);
    S32 drawPlaylist(LLFloaterMusicPlayer& mp, S32 y, S32 width, bool open);
    S32 drawEqualizer(LLFloaterMusicPlayer& mp, S32 y, S32 width, bool open);
    void drawLevel(LLFloaterMusicPlayer& mp, const LLRect& r);
    void drawSectionHeader(const char* name, const std::string& note, S32 index, bool open, S32 y, S32 width);
    void drawButton(const LLRect& r, bool on, bool enabled, bool lit, bool hover);
    void drawChip(const LLRect& r, const std::string& label, bool on, bool enabled, bool hover);
    void rebuildRows(LLFloaterMusicPlayer& mp, const std::string& filter);
    void placeEditor(LLLineEditor* editor, const LLRect& area, const LLRect& clip);
    void setFromDrag(LLFloaterMusicPlayer& mp, S32 x, S32 y);
    const Hit* hitAt(S32 x, S32 y) const;
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    S32 eqBandAt(S32 x) const;
    F32 eqGainAt(S32 y) const;

    // per frame
    std::vector<Hit> mHits;
    TextList mText;
    TextList mListText;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBigH = 17;
    S32 mToolbarH = 25;
    S32 mViewH = 0;

    // the playlist rows, rebuilt only when the playlist, the filter or the folded groups change
    std::vector<Row> mRows;
    U32 mRowsRevision = 0;
    std::string mRowsFilter;
    bool mRowsDirty = true;
    std::set<std::string> mFolded;
    S32 mLastCurrent = -2;
    LLRect mListArea;
    S32 mListScroll = 0;
    S32 mListContentH = 0;
    bool mUrlOpen = false;

    // what each section (playlist, equalizer) takes from the window: right now, and when it was last open. Used to
    // grow or shrink the window by the right amount when a section is folded or compact mode is switched.
    S32 mCurTotalH[kSectionCount] = { 0, 0 };
    S32 mOpenTotalH[kSectionCount] = { 0, 0 };
    S32 mHeadH = 26;
    S32 sectionTotalH(S32 index, bool open) const;

    // a click, remembered so that two on the same row in quick succession count as a double click even where the host
    // only forwards plain mouse-down events (a popped-out window)
    HitKind mLastClickKind = HIT_ROW;
    S32 mLastClickArg = 0;
    F64 mLastClickTime = 0.0;

    // geometry the input handlers need
    LLRect mSeekRect;
    LLRect mVolumeRect;
    LLRect mCurveRect;
    LLRect mPreampRect;

    S32 mScroll = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    DragKind mDrag = DRAG_NONE;
    F32 mDragSeek = 0.f;
    S32 mDragBand = -1;
    S32 mHoverBand = -1;
    std::string mLitId;
    F64 mLitUntil = 0.0;

    // meters: smoothed level and a peak hold per channel
    F32 mVu[2] = { 0.f, 0.f };
    F32 mHold[2] = { 0.f, 0.f };
    F64 mHoldAt[2] = { 0.0, 0.0 };
    F64 mLastFrame = 0.0;
};

static LLDefaultChildRegistry::Register<KVMediaView> r("kv_media_view");

// [S24] the height a section takes when open (as last measured, else estimated from the line height) or folded
S32 KVMediaView::sectionTotalH(S32 index, bool open) const
{
    if (!open) { return mHeadH + kGap; }
    if (mOpenTotalH[index] > 0) { return mOpenTotalH[index]; }
    if (index == 0)
    {
        // header, filter, list, add row
        return mHeadH + 4 + 30 + std::max(150, mLh * 17) + 6 + (mLh + 16) + 2;
    }
    // header, on row, curve, presets, preamp
    return mHeadH + 4 + 22 + std::max(120, mLh * 10) + 6 + (mLh + 16) + 24 + kGap;
}

const Hit* KVMediaView::hitAt(S32 x, S32 y) const
{
    if (y > mViewH - mToolbarH && mDrag == DRAG_NONE)
    {
        // the toolbar sits over the scrolled content: only its own buttons count up there
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if ((it->kind == HIT_THEME || it->kind == HIT_COMPACT) && it->rect.pointInRect(x, y)) { return &*it; }
        }
        return nullptr;
    }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y)) { return &*it; }
    }
    return nullptr;
}

// [S24] a transport or mode button: tinted, lit under the pointer and for a moment after a press
void KVMediaView::drawButton(const LLRect& r, bool on, bool enabled, bool lit, bool hover)
{
    LLRect rr = r;
    if (lit) { rr.translate(0, -1); }
    const LLColor4 c = on ? mA : LLColor4(0.58f, 0.64f, 0.72f, 1.f);
    const F32 a_top = !enabled ? 0.06f : (lit ? 0.07f : (hover ? 0.32f : (on ? 0.26f : 0.18f)));
    if (hover && enabled) { fillChamfer(LLRect(rr.mLeft - 2, rr.mTop + 2, rr.mRight + 2, rr.mBottom - 2), 5, withAlpha(c, 0.10f), withAlpha(c, 0.10f)); }
    fillChamfer(rr, 4, withAlpha(c, a_top), withAlpha(c, a_top * 0.42f));
    outlineChamfer(rr, 4, withAlpha(c, !enabled ? 0.18f : (hover || on ? 0.85f : 0.38f)));
}

// [S24] a small labelled switch or action chip
void KVMediaView::drawChip(const LLRect& r, const std::string& label, bool on, bool enabled, bool hover)
{
    dx_rect_2d(r, on ? withAlpha(mA, 0.22f) : (hover && enabled ? LLColor4(1.f, 1.f, 1.f, 0.10f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
    dx_rect_2d(r, on ? withAlpha(mA, 0.7f) : LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2,
        !enabled ? kMute : (on ? kText : kDim), LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVMediaView::drawSectionHeader(const char* name, const std::string& note, S32 index, bool open, S32 y, S32 width)
{
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 h = std::max(26, bold->getLineHeight() + 10);
    const LLRect head(kPad, y, width - kPad, y - h);
    const S32 mid = y - h / 2;
    const LLColor4& c = index == 0 ? mA : mB;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(head.mLeft + 2, mid + 4, head.mLeft + 10, mid - 4), c, true);
    addText(mText, name, bold, head.mLeft + 18, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    const S32 nx = head.mLeft + 18 + bold->getWidth(name) + 12;
    if (!note.empty() && nx + sm->getWidth(note) < head.mRight - 24)
    {
        addText(mText, note, sm, nx, mid, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
    }
    addText(mText, open ? "-" : "+", bold, head.mRight - 6, mid, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
    Hit hit;
    hit.rect = head;
    hit.kind = HIT_SECTION;
    hit.arg = index;
    mHits.push_back(hit);
}

// [S24] shows a text field at area when that is fully inside clip (the window may be scrolled), else hides it
void KVMediaView::placeEditor(LLLineEditor* editor, const LLRect& area, const LLRect& clip)
{
    if (!editor) { return; }
    const bool fits = area.getWidth() > 20 && area.mBottom >= clip.mBottom && area.mTop <= clip.mTop;
    if (!fits)
    {
        if (editor->getVisible()) { editor->setVisible(false); }
        return;
    }
    // the view sits at its own offset inside the floater
    LLRect r = area;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(editor->getRect() == r)) { editor->setRect(r); }
    if (!editor->getVisible()) { editor->setVisible(true); }
}

// [S24] group and filter the playlist into display rows
void KVMediaView::rebuildRows(LLFloaterMusicPlayer& mp, const std::string& filter)
{
    mRows.clear();
    std::string needle = filter;
    LLStringUtil::toLower(needle);

    struct Group { std::string key, label; S32 value; std::vector<S32> tracks; };
    std::vector<Group> groups;
    std::map<std::string, size_t> where;
    const std::vector<LLFloaterMusicPlayer::Track>& list = mp.playlist();
    for (S32 i = 0; i < (S32)list.size(); ++i)
    {
        const LLFloaterMusicPlayer::Track& t = list[i];
        std::string key, label;
        S32 value = 0;
        if (t.folderGroupId >= 0) { key = "f" + std::to_string(t.folderGroupId); label = mp.folderLabel(t.folderGroupId); value = -(t.folderGroupId + 1); }
        else if (t.sourceLabel == "Stream") { key = "streams"; label = "Streams"; }
        else { key = "files"; label = "Files"; }
        auto it = where.find(key);
        if (it == where.end())
        {
            where[key] = groups.size();
            groups.push_back({ key, label, value, {} });
            it = where.find(key);
        }
        groups[it->second].tracks.push_back(i);
    }

    for (const Group& g : groups)
    {
        const bool folded = needle.empty() && mFolded.count(g.key) > 0;
        std::vector<Row> body;
        S32 n = 0;
        for (S32 i : g.tracks)
        {
            ++n;
            Row row;
            row.index = i;
            row.value = list[i].id;
            row.number = n;
            row.group = g.key;
            LLFloaterMusicPlayer::splitLabel(list[i].label, row.title, row.artist);
            if (!needle.empty())
            {
                std::string hay = row.title + " " + row.artist + " " + g.label;
                LLStringUtil::toLower(hay);
                if (hay.find(needle) == std::string::npos) { continue; }
            }
            body.push_back(row);
        }
        if (body.empty()) { continue; }
        Row head;
        head.header = true;
        head.value = g.value;
        head.group = g.key;
        head.title = g.label;
        head.count = (S32)g.tracks.size();
        head.collapsed = folded;
        mRows.push_back(head);
        if (!folded) { mRows.insert(mRows.end(), body.begin(), body.end()); }
    }
    mRowsDirty = false;
}

// +--------------------------------------------------------------------------+
// | NOW PLAYING                                                              |
// +--------------------------------------------------------------------------+

// [S24] the level trace: the last twenty seconds of loudness as the same smooth curve the statistics graphs use, with
// an average and a peak line and a marker at the live value, and two stereo meters with peak hold
void KVMediaView::drawLevel(LLFloaterMusicPlayer& mp, const LLRect& r)
{
    const S32 w = r.getWidth();
    const S32 h = r.getHeight();
    if (w < 60 || h < 20) { return; }
    const S32 meter_w = 26;
    const S32 gw = w - meter_w - 8;
    const LLRect g(r.mLeft, r.mTop, r.mLeft + gw, r.mBottom);
    const F32 pad = 4.f;
    auto Y = [&](F32 v) { return (F32)g.mBottom + pad + std::pow(std::clamp(v, 0.f, 1.f), 0.6f) * (F32)(h - 2 * pad); };

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    gDX.begin(LLRender::LINES);
    gDX.color4f(1.f, 1.f, 1.f, 0.06f);
    for (S32 i = 1; i < 4; ++i)
    {
        const F32 y = (F32)g.mBottom + h * i / 4.f;
        gDX.vertex2f((F32)g.mLeft, y); gDX.vertex2f((F32)g.mRight, y);
    }
    gDX.end();

    const std::vector<F32>& hist = mp.levelHistory();
    if (hist.size() >= 3)
    {
        const S32 n = (S32)hist.size();
        const F32 step = (F32)gw / (F32)LLFloaterMusicPlayer::kLevelHistory;
        std::vector<LLVector2> pts;
        pts.reserve(n);
        F64 sum = 0.0;
        F32 peak = 0.f;
        for (S32 k = 0; k < n; ++k)
        {
            pts.push_back(LLVector2((F32)g.mRight - (F32)(n - 1 - k) * step, Y(hist[k])));
            sum += hist[k];
            peak = std::max(peak, hist[k]);
        }
        const F32 avg = (F32)(sum / n);
        std::vector<LLVector2> dense;
        densify(pts, dense, 2);

        // wash under the curve
        gDX.begin(LLRender::TRIANGLE_STRIP);
        for (const LLVector2& p : dense)
        {
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.36f);
            gDX.vertex2f(p.mV[0], p.mV[1]);
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f);
            gDX.vertex2f(p.mV[0], (F32)g.mBottom);
        }
        gDX.end();

        // average (dashed) and peak lines
        gDX.begin(LLRender::LINES);
        const F32 ay = Y(avg);
        gDX.color4f(1.f, 1.f, 1.f, 0.30f);
        for (F32 x = (F32)g.mLeft; x < (F32)g.mRight - 4.f; x += 8.f) { gDX.vertex2f(x, ay); gDX.vertex2f(x + 4.f, ay); }
        const F32 py = Y(peak);
        gDX.color4f(mA.mV[0], mA.mV[1], mA.mV[2], 0.40f);
        gDX.vertex2f((F32)g.mLeft, py); gDX.vertex2f((F32)g.mRight, py);
        gDX.end();

        ribbon(dense, 2.6f, withAlpha(mB, 0.16f));
        ribbon(dense, 0.9f, mA);

        // marker at the live level
        const LLVector2& e = pts.back();
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4f(1.f, 1.f, 1.f, 0.9f);
        gDX.vertex2f((F32)g.mRight, e.mV[1]); gDX.vertex2f((F32)g.mRight - 7.f, e.mV[1] + 4.f); gDX.vertex2f((F32)g.mRight - 7.f, e.mV[1] - 4.f);
        gDX.end();
    }

    // stereo meters, smoothed, with a peak hold that falls after about a second
    F32 left = 0.f, right = 0.f;
    const bool available = mp.levels(left, right);
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    const F32 in[2] = { left, right };
    for (S32 c = 0; c < 2; ++c)
    {
        mVu[c] += (in[c] - mVu[c]) * (in[c] > mVu[c] ? 0.5f : 0.10f);
        if (in[c] >= mHold[c]) { mHold[c] = in[c]; mHoldAt[c] = now; }
        else if (now - mHoldAt[c] > 0.9) { mHold[c] = std::max(in[c], mHold[c] - 0.012f); }

        const S32 x0 = r.mRight - meter_w + c * (meter_w / 2);
        const S32 x1 = x0 + meter_w / 2 - 3;
        dx_rect_2d(LLRect(x0, r.mTop - 2, x1, r.mBottom + 2), LLColor4(1.f, 1.f, 1.f, 0.07f), true);
        const F32 level = std::pow(std::clamp(mVu[c], 0.f, 1.f), 0.6f);
        const F32 top = (F32)r.mBottom + 2.f + level * (F32)(h - 4);
        // bottom to the accent, to the second accent, to warm at the top
        const F32 mid = (F32)r.mBottom + 2.f + 0.7f * (F32)(h - 4);
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(mA.mV); gDX.vertex2f((F32)x0, (F32)r.mBottom + 2.f); gDX.vertex2f((F32)x1, (F32)r.mBottom + 2.f);
        const F32 m1 = std::min(top, mid);
        gDX.color4fv(mB.mV); gDX.vertex2f((F32)x0, m1); gDX.vertex2f((F32)x1, m1);
        if (top > mid)
        {
            gDX.color4fv(kWarm.mV); gDX.vertex2f((F32)x0, top); gDX.vertex2f((F32)x1, top);
        }
        gDX.end();
        const F32 hy = (F32)r.mBottom + 2.f + std::pow(std::clamp(mHold[c], 0.f, 1.f), 0.6f) * (F32)(h - 4);
        dx_rect_2d(LLRect(x0, (S32)hy + 1, x1, (S32)hy - 1), LLColor4(1.f, 1.f, 1.f, 0.95f), true);
    }

    if (mp.isPlaying() && !available)
    {
        addText(mText, "level meter unavailable", LLFontDX::getFontSansSerifSmall(), g.mLeft + gw / 2, (g.mTop + g.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
}

// [S24] the card: where the track comes from, its title and artist, the level trace, the seek bar and the times
S32 KVMediaView::drawNow(LLFloaterMusicPlayer& mp, S32 y, S32 width)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 lh = mLh;
    const S32 trace_h = std::max(56, lh * 5);
    const S32 now_h = 12 + (lh + 4) + (mBigH + 2) + (lh + 4) + 8 + trace_h + 8 + 14 + (lh + 4) + 8;

    const LLRect box(kPad, y, width - kPad, y - now_h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kvui::glassFill(kGlass), true);
    dx_rect_2d(box, withAlpha(mA, 0.30f), false);
    const S32 x0 = box.mLeft + 14;
    const S32 x1 = box.mRight - 14;
    const S32 inner = x1 - x0;
    S32 ty = box.mTop - 12;

    std::string title, artist, source;
    mp.nowPlaying(title, artist, source);
    const bool have = mp.currentTrack() >= 0;

    // source tag
    if (have && !source.empty())
    {
        std::string tag = fitText(sm, source, inner - 20);
        LLStringUtil::toUpper(tag);
        const S32 tw = sm->getWidth(tag) + 12;
        const LLRect r(x0, ty + 1, x0 + tw, ty - lh - 2);
        dx_rect_2d(r, withAlpha(source == "Stream" ? kGood : mA, 0.08f), true);
        dx_rect_2d(r, withAlpha(source == "Stream" ? kGood : mA, 0.5f), false);
        addText(mText, tag, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, source == "Stream" ? kGood : mA, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    ty -= lh + 4;

    addText(mText, have ? fitText(big, title, inner) : std::string("Nothing playing"), big, x0, ty, have ? kText : kDim);
    ty -= mBigH + 2;
    addText(mText, have ? fitText(sm, artist, inner) : std::string("Add a file, a folder or a stream URL to start"), sm, x0, ty, kDim);
    ty -= lh + 4 + 8;

    const LLRect trace(x0, ty, x1, ty - trace_h);
    drawLevel(mp, trace);
    ty -= trace_h + 8;

    // seek bar
    mSeekRect = LLRect(x0, ty, x1, ty - 14);
    const F64 len = mp.duration();
    const F64 pos = mp.position();
    F32 f = len > 0.0 ? (F32)std::clamp(pos / len, 0.0, 1.0) : (have ? 1.f : 0.f);
    if (mDrag == DRAG_SEEK) { f = mDragSeek; }
    {
        const S32 mid = (mSeekRect.mTop + mSeekRect.mBottom) / 2;
        dx_rect_2d(LLRect(x0, mid + 1, x1, mid - 2), LLColor4(1.f, 1.f, 1.f, 0.12f), true);
        const F32 fx = (F32)x0 + f * (F32)inner;
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(mA.mV); gDX.vertex2f((F32)x0, (F32)mid + 1.f); gDX.vertex2f((F32)x0, (F32)mid - 2.f);
        gDX.color4fv(mB.mV); gDX.vertex2f(fx, (F32)mid + 1.f); gDX.vertex2f(fx, (F32)mid - 2.f);
        gDX.end();
        if (have && len > 0.0)
        {
            fillCircle(fx, (F32)mid, 8.f, withAlpha(mA, 0.25f));
            fillCircle(fx, (F32)mid, 5.f, LLColor4(1.f, 1.f, 1.f, 1.f));
        }
        Hit hit;
        hit.rect = LLRect(x0 - 4, mSeekRect.mTop + 3, x1 + 4, mSeekRect.mBottom - 3);
        hit.kind = HIT_SEEK;
        mHits.push_back(hit);

        // the target time above the pointer while hovering or dragging
        if (have && len > 0.0 && (mDrag == DRAG_SEEK || over(hit.rect)))
        {
            const F32 hf = mDrag == DRAG_SEEK ? mDragSeek : std::clamp((F32)(mMouseX - x0) / (F32)std::max(1, inner), 0.f, 1.f);
            const std::string tip = clockText(hf * len);
            const S32 tw = sm->getWidth(tip) + 10;
            const S32 tx = std::clamp(x0 + (S32)(hf * inner), x0 + tw / 2, x1 - tw / 2);
            const LLRect tr(tx - tw / 2, mSeekRect.mTop + lh + 8, tx + tw / 2, mSeekRect.mTop + 4);
            dx_rect_2d(tr, kvtheme::themed(LLColor4(0.02f, 0.035f, 0.06f, 0.95f)), true);
            dx_rect_2d(tr, LLColor4(1.f, 1.f, 1.f, 0.22f), false);
            addText(mText, tip, sm, tx, (tr.mTop + tr.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
    }
    ty -= 14 + 2;
    addText(mText, clockText(mDrag == DRAG_SEEK ? mDragSeek * len : pos), sm, x0, ty, kDim);
    addText(mText, have ? (len > 0.0 ? clockText(len) : std::string("live")) : std::string("0:00"), sm, x1, ty, kDim, LLFontDX::RIGHT);

    return y - now_h - kGap;
}

// +--------------------------------------------------------------------------+
// | TRANSPORT                                                                |
// +--------------------------------------------------------------------------+

// [S24] shuffle, previous, play or pause, stop, next, repeat, and the volume
S32 KVMediaView::drawTransport(LLFloaterMusicPlayer& mp, S32 y, S32 width)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool have_tracks = !mp.playlist().empty();
    const S32 row_h = 38;
    const S32 gap = 8;
    const S32 buttons_w = 32 + 38 + 52 + 38 + 38 + 32 + 5 * gap;
    const S32 avail = width - 2 * kPad;
    const bool volume_below = avail - buttons_w < 150;

    struct B { const char* id; S32 w; S32 h; bool on; bool enabled; };
    const bool playing = mp.isPlaying();
    const B buttons[] =
    {
        { "shuffle", 32, 30, mp.shuffle(), true },
        { "prev",    38, 34, false, have_tracks },
        { "play",    52, 38, false, have_tracks },
        { "stop",    38, 34, false, mp.currentTrack() >= 0 },
        { "next",    38, 34, false, have_tracks },
        { "repeat",  32, 30, mp.repeatMode() > 0, true },
    };

    S32 x = kPad;
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    const S32 cy = y - row_h / 2;
    for (const B& b : buttons)
    {
        const LLRect r(x, cy + b.h / 2, x + b.w, cy - b.h / 2);
        const bool hover = over(r) && b.enabled;
        const bool lit = mLitId == b.id && now < mLitUntil;
        const bool is_play = std::string(b.id) == "play";
        if (is_play)
        {
            // the play button is the one filled in the accent colour
            LLRect rr = r;
            if (lit) { rr.translate(0, -1); }
            const LLColor4 top = b.enabled ? mix(mA, LLColor4(1.f, 1.f, 1.f, 1.f), 0.18f) : withAlpha(mA, 0.25f);
            fillChamfer(rr, 4, lit ? mix(top, LLColor4(0.f, 0.f, 0.f, 1.f), 0.3f) : top, lit ? mix(mA, LLColor4(0.f, 0.f, 0.f, 1.f), 0.45f) : mix(mA, LLColor4(0.f, 0.f, 0.f, 1.f), 0.2f));
            outlineChamfer(rr, 4, withAlpha(mix(mA, LLColor4(1.f, 1.f, 1.f, 1.f), 0.4f), hover ? 1.f : 0.8f));
        }
        else
        {
            drawButton(r, b.on, b.enabled, lit, hover);
        }

        // the icon, drawn so it does not depend on a font glyph
        const F32 ix = (F32)(r.mLeft + r.mRight) * 0.5f;
        const F32 iy = (F32)(r.mTop + r.mBottom) * 0.5f - (lit ? 1.f : 0.f);
        const LLColor4 ic = is_play ? LLColor4(0.016f, 0.078f, 0.110f, 1.f) : (b.enabled ? kText : kMute);
        const std::string id = b.id;
        if (id == "play" && !playing)
        {
            dx_triangle_2d((S32)(ix - 5), (S32)(iy + 8), (S32)(ix - 5), (S32)(iy - 8), (S32)(ix + 8), (S32)iy, ic, true);
        }
        else if (id == "play")
        {
            dx_rect_2d(LLRect((S32)ix - 7, (S32)iy + 8, (S32)ix - 2, (S32)iy - 8), ic, true);
            dx_rect_2d(LLRect((S32)ix + 2, (S32)iy + 8, (S32)ix + 7, (S32)iy - 8), ic, true);
        }
        else if (id == "stop")
        {
            dx_rect_2d(LLRect((S32)ix - 6, (S32)iy + 6, (S32)ix + 6, (S32)iy - 6), ic, true);
        }
        else if (id == "prev")
        {
            dx_rect_2d(LLRect((S32)ix - 7, (S32)iy + 7, (S32)ix - 5, (S32)iy - 7), ic, true);
            dx_triangle_2d((S32)ix + 7, (S32)iy + 7, (S32)ix + 7, (S32)iy - 7, (S32)ix - 4, (S32)iy, ic, true);
        }
        else if (id == "next")
        {
            dx_rect_2d(LLRect((S32)ix + 5, (S32)iy + 7, (S32)ix + 7, (S32)iy - 7), ic, true);
            dx_triangle_2d((S32)ix - 7, (S32)iy + 7, (S32)ix - 7, (S32)iy - 7, (S32)ix + 4, (S32)iy, ic, true);
        }
        else if (id == "shuffle")
        {
            const LLColor4 c = b.on ? mA : kDim;
            dx_line_2d((S32)ix - 7, (S32)iy + 4, (S32)ix - 2, (S32)iy + 4, c);
            dx_line_2d((S32)ix - 2, (S32)iy + 4, (S32)ix + 3, (S32)iy - 4, c);
            dx_line_2d((S32)ix + 3, (S32)iy - 4, (S32)ix + 6, (S32)iy - 4, c);
            dx_line_2d((S32)ix - 7, (S32)iy - 4, (S32)ix - 2, (S32)iy - 4, c);
            dx_line_2d((S32)ix - 2, (S32)iy - 4, (S32)ix + 3, (S32)iy + 4, c);
            dx_line_2d((S32)ix + 3, (S32)iy + 4, (S32)ix + 6, (S32)iy + 4, c);
            dx_triangle_2d((S32)ix + 8, (S32)iy + 4, (S32)ix + 5, (S32)iy + 7, (S32)ix + 5, (S32)iy + 1, c, true);
            dx_triangle_2d((S32)ix + 8, (S32)iy - 4, (S32)ix + 5, (S32)iy - 1, (S32)ix + 5, (S32)iy - 7, c, true);
        }
        else if (id == "repeat")
        {
            const LLColor4 c = b.on ? mA : kDim;
            dx_line_2d((S32)ix - 6, (S32)iy + 4, (S32)ix + 5, (S32)iy + 4, c);
            dx_line_2d((S32)ix + 6, (S32)iy + 4, (S32)ix + 6, (S32)iy - 1, c);
            dx_line_2d((S32)ix + 6, (S32)iy - 4, (S32)ix - 5, (S32)iy - 4, c);
            dx_line_2d((S32)ix - 6, (S32)iy - 4, (S32)ix - 6, (S32)iy + 1, c);
            dx_triangle_2d((S32)ix + 2, (S32)iy + 8, (S32)ix + 2, (S32)iy, (S32)ix + 8, (S32)iy + 4, c, true);
            dx_triangle_2d((S32)ix - 2, (S32)iy - 8, (S32)ix - 2, (S32)iy, (S32)ix - 8, (S32)iy - 4, c, true);
            if (mp.repeatMode() == 2)
            {
                addText(mText, "1", sm, (S32)ix, (S32)iy, mA, LLFontDX::HCENTER, LLFontDX::VCENTER);
            }
        }

        if (b.enabled)
        {
            Hit hit;
            hit.rect = r;
            hit.kind = HIT_KEY;
            hit.id = b.id;
            mHits.push_back(hit);
        }
        x += b.w + gap;
    }

    // volume: a speaker, a slider and the number
    {
        S32 vx = x + 6;
        S32 vy = cy;
        S32 vend = width - kPad;
        if (volume_below)
        {
            vx = kPad;
            vy = y - row_h - 12;
        }
        const S32 num_w = sm->getWidth("100") + 4;
        const S32 rail_l = vx + 22;
        const S32 rail_r = std::max(rail_l + 40, vend - num_w - 8);
        mVolumeRect = LLRect(rail_l - 4, vy + 8, rail_r + 4, vy - 8);
        // speaker
        dx_rect_2d(LLRect(vx + 2, vy + 3, vx + 6, vy - 3), kDim, true);
        dx_triangle_2d(vx + 6, vy + 3, vx + 6, vy - 3, vx + 12, vy + 7, kDim, true);
        dx_triangle_2d(vx + 6, vy + 3, vx + 6, vy - 3, vx + 12, vy - 7, kDim, true);
        const F32 vol = mp.volume();
        dx_rect_2d(LLRect(rail_l, vy + 1, rail_r, vy - 2), LLColor4(1.f, 1.f, 1.f, 0.14f), true);
        const F32 fx = (F32)rail_l + vol * (F32)(rail_r - rail_l);
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(mA.mV); gDX.vertex2f((F32)rail_l, (F32)vy + 1.f); gDX.vertex2f((F32)rail_l, (F32)vy - 2.f);
        gDX.color4fv(mB.mV); gDX.vertex2f(fx, (F32)vy + 1.f); gDX.vertex2f(fx, (F32)vy - 2.f);
        gDX.end();
        fillCircle(fx, (F32)vy, 7.f, withAlpha(mA, 0.22f));
        fillCircle(fx, (F32)vy, 5.f, LLColor4(1.f, 1.f, 1.f, 1.f));
        addText(mText, llformat("%d", (S32)std::lround(vol * 100.f)), sm, vend, vy, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
        Hit hit;
        hit.rect = mVolumeRect;
        hit.kind = HIT_VOLUME;
        mHits.push_back(hit);
    }

    return y - row_h - (volume_below ? 28 : 0) - kGap;
}

// +--------------------------------------------------------------------------+
// | PLAYLIST                                                                 |
// +--------------------------------------------------------------------------+

S32 KVMediaView::drawPlaylist(LLFloaterMusicPlayer& mp, S32 y, S32 width, bool open)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 lh = mLh;
    const S32 head_h = std::max(26, bold->getLineHeight() + 10);
    const S32 count = (S32)mp.playlist().size();
    drawSectionHeader("PLAYLIST", llformat("%d track%s", count, count == 1 ? "" : "s"), 0, open, y, width);
    y -= head_h;

    const LLRect clip(0, mViewH - mToolbarH, width, 0);
    if (!open)
    {
        placeEditor(mp.filterEditor(), LLRect(), clip);
        placeEditor(mp.urlEditor(), LLRect(), clip);
        mListArea = LLRect();
        return y - kGap;
    }

    const S32 x0 = kPad;
    const S32 x1 = width - kPad;
    y -= 4;

    // filter field (a real text field, positioned here)
    const LLRect filter_area(x0, y, x1, y - 24);
    placeEditor(mp.filterEditor(), filter_area, clip);
    y -= 24 + 6;

    // rows, rebuilt only when something changed
    const std::string filter = mp.filterEditor() ? mp.filterEditor()->getText() : std::string();
    if (mRowsDirty || mRowsRevision != mp.playlistRevision() || mRowsFilter != filter)
    {
        rebuildRows(mp, filter);
        mRowsRevision = mp.playlistRevision();
        mRowsFilter = filter;
    }

    const S32 list_h = std::max(150, lh * 17);
    const S32 header_h = lh + 10;
    const S32 row_h = lh + 8;
    mListArea = LLRect(x0, y, x1, y - list_h);
    dx_rect_2d(mListArea, kvui::glassFill(kGlass), true);
    dx_rect_2d(mListArea, withAlpha(mA, 0.22f), false);

    // content height and the playing row's position, to keep it in view when the track changes
    S32 content = 0;
    S32 cur_top = -1;
    for (const Row& row : mRows)
    {
        if (!row.header && row.index == mp.currentTrack()) { cur_top = content; }
        content += row.header ? header_h : row_h;
    }
    mListContentH = content;
    if (mLastCurrent != mp.currentTrack())
    {
        mLastCurrent = mp.currentTrack();
        if (cur_top >= 0)
        {
            if (cur_top < mListScroll) { mListScroll = cur_top; }
            else if (cur_top + row_h > mListScroll + list_h - 2) { mListScroll = cur_top + row_h - (list_h - 2); }
        }
    }
    mListScroll = std::clamp(mListScroll, 0, std::max(0, content - (list_h - 2)));

    {
        LLLocalClipRect list_clip(LLRect(mListArea.mLeft + 1, mListArea.mTop - 1, mListArea.mRight - 1, mListArea.mBottom + 1));
        if (mRows.empty())
        {
            addText(mListText, count ? "No track matches the filter" : "The playlist is empty", sm, (mListArea.mLeft + mListArea.mRight) / 2, mListArea.mTop - 18, kMute, LLFontDX::HCENTER);
        }
        const F64 now = (F64)LLTimer::getElapsedSeconds();
        S32 ry = mListArea.mTop - 1 + mListScroll;
        for (const Row& row : mRows)
        {
            const S32 h = row.header ? header_h : row_h;
            const LLRect r(mListArea.mLeft + 1, ry, mListArea.mRight - 1, ry - h);
            ry -= h;
            if (r.mTop < mListArea.mBottom || r.mBottom > mListArea.mTop) { continue; }

            const bool hover = over(r) && mListArea.pointInRect(mMouseX, mMouseY);
            const S32 mid = (r.mTop + r.mBottom) / 2;
            if (row.header)
            {
                dx_rect_2d(r, kvtheme::themed(LLColor4(0.04f, 0.082f, 0.133f, 1.f)), true);
                dx_line_2d(r.mLeft, r.mBottom, r.mRight, r.mBottom, LLColor4(1.f, 1.f, 1.f, 0.07f));
                if (row.value != 0 && mp.selectedValue() == row.value) { dx_rect_2d(r, withAlpha(mA, 0.14f), true); }
                addText(mListText, row.collapsed ? "+" : "-", sm, r.mLeft + 8, mid, mA, LLFontDX::LEFT, LLFontDX::VCENTER);
                addText(mListText, fitText(bold, row.title, r.getWidth() - 110), bold, r.mLeft + 22, mid, mA, LLFontDX::LEFT, LLFontDX::VCENTER);
                addText(mListText, llformat("%d track%s", row.count, row.count == 1 ? "" : "s"), sm, r.mRight - 8, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
                Hit hit;
                hit.rect = LLRect(r.mLeft, std::min(r.mTop, mListArea.mTop), r.mRight, std::max(r.mBottom, mListArea.mBottom));
                hit.kind = HIT_GROUP;
                hit.id = row.group;
                hit.arg = row.value;
                mHits.push_back(hit);
            }
            else
            {
                const bool is_cur = row.index == mp.currentTrack();
                const bool sel = mp.selectedValue() == row.value;
                if (sel) { dx_rect_2d(r, withAlpha(mA, 0.13f), true); }
                else if (hover) { dx_rect_2d(r, withAlpha(mA, 0.07f), true); }
                if (is_cur) { dx_rect_2d(LLRect(r.mLeft, r.mTop, r.mLeft + 2, r.mBottom), mA, true); }

                // the number, or three moving bars on the playing row
                if (is_cur)
                {
                    for (S32 b = 0; b < 3; ++b)
                    {
                        const F32 ph = mp.isPlaying() ? 0.5f + 0.5f * std::sin((F32)now * 6.f + (F32)b * 1.7f) : 0.4f;
                        const S32 bh = 3 + (S32)(ph * (F32)(lh - 4));
                        const S32 bx = r.mLeft + 12 + b * 5;
                        dx_rect_2d(LLRect(bx, r.mBottom + 4 + bh, bx + 3, r.mBottom + 4), mA, true);
                    }
                }
                else
                {
                    addText(mListText, llformat("%d", row.number), sm, r.mLeft + 26, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
                }

                const S32 art_w = row.artist.empty() ? 0 : std::min(r.getWidth() * 36 / 100, sm->getWidth(row.artist));
                const S32 tx = r.mLeft + 34;
                const S32 title_w = r.getWidth() - 34 - 10 - (art_w > 0 ? art_w + 10 : 0);
                addText(mListText, fitText(sm, row.title, title_w), sm, tx, mid, is_cur || sel || hover ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                if (art_w > 0)
                {
                    addText(mListText, fitText(sm, row.artist, art_w), sm, r.mRight - 10, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
                }
                Hit hit;
                hit.rect = LLRect(r.mLeft, std::min(r.mTop, mListArea.mTop), r.mRight, std::max(r.mBottom, mListArea.mBottom));
                hit.kind = HIT_ROW;
                hit.arg = row.value;
                mHits.push_back(hit);
            }
        }
        flushText(mListText);
    }
    y -= list_h + 6;

    // add and remove
    {
        const S32 h = lh + 10;
        S32 x = x0;
        auto chip = [&](const char* label, HitKind kind, bool on, bool enabled)
        {
            const S32 w = sm->getWidth(label) + 20;
            const LLRect r(x, y, x + w, y - h);
            drawChip(r, label, on, enabled, over(r));
            if (enabled)
            {
                Hit hit;
                hit.rect = r;
                hit.kind = kind;
                mHits.push_back(hit);
            }
            x += w + 6;
        };
        chip("Add File...", HIT_ADD_FILE, false, true);
        chip("Add Folder...", HIT_ADD_FOLDER, false, true);
        chip("Add URL", HIT_ADD_URL, mUrlOpen, true);
        const S32 rw = sm->getWidth("Remove") + 20;
        const LLRect rr(x1 - rw, y, x1, y - h);
        const bool can_remove = mp.selectedValue() != 0;
        drawChip(rr, "Remove", false, can_remove, over(rr));
        if (can_remove)
        {
            Hit hit;
            hit.rect = rr;
            hit.kind = HIT_REMOVE;
            mHits.push_back(hit);
        }
        y -= h + 6;
    }

    // the stream URL field, when asked for
    if (mUrlOpen)
    {
        const S32 go_w = sm->getWidth("Add") + 24;
        placeEditor(mp.urlEditor(), LLRect(x0, y, x1 - go_w - 6, y - 24), clip);
        const LLRect go(x1 - go_w, y - 1, x1, y - 23);
        drawChip(go, "Add", false, true, over(go));
        Hit hit;
        hit.rect = go;
        hit.kind = HIT_URL_GO;
        mHits.push_back(hit);
        y -= 24 + 6;
    }
    else
    {
        placeEditor(mp.urlEditor(), LLRect(), clip);
    }
    return y - 2;
}

// +--------------------------------------------------------------------------+
// | EQUALIZER                                                                |
// +--------------------------------------------------------------------------+

S32 KVMediaView::eqBandAt(S32 x) const
{
    const S32 pad = 18;
    const S32 span = std::max(1, mCurveRect.getWidth() - 2 * pad);
    return std::clamp((S32)std::lround((F32)(x - mCurveRect.mLeft - pad) / (F32)span * (F32)(kEqBands - 1)), 0, kEqBands - 1);
}

F32 KVMediaView::eqGainAt(S32 y) const
{
    const F32 half = (F32)mCurveRect.getHeight() * 0.5f - 16.f;
    const F32 mid = (F32)(mCurveRect.mTop + mCurveRect.mBottom) * 0.5f;
    const F32 g = ((F32)y - mid) / std::max(1.f, half) * kEqRangeDb;
    return std::clamp(std::round(g * 2.f) / 2.f, -kEqRangeDb, kEqRangeDb);
}

S32 KVMediaView::drawEqualizer(LLFloaterMusicPlayer& mp, S32 y, S32 width, bool open)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 lh = mLh;
    const S32 head_h = std::max(26, bold->getLineHeight() + 10);

    // the preset the bands currently match, for the header note
    std::string note = "custom";
    for (const Preset& p : kPresets)
    {
        bool same = true;
        for (S32 i = 0; i < kEqBands; ++i) { if (std::fabs(mp.eqBand(i) - p.gains[i]) > 0.01f) { same = false; break; } }
        if (same) { note = p.name; LLStringUtil::toLower(note); break; }
    }
    drawSectionHeader("EQUALIZER", note, 1, open, y, width);
    y -= head_h;
    if (!open)
    {
        mCurveRect = LLRect();
        mPreampRect = LLRect();
        return y - kGap;
    }

    const S32 x0 = kPad;
    const S32 x1 = width - kPad;
    y -= 4;

    // On switch and a read-out of the band being changed
    {
        const LLRect box(x0 + 2, y - 2, x0 + 16, y - 16);
        dx_rect_2d(box, mp.eqEnabled() ? withAlpha(mB, 0.25f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        dx_rect_2d(box, mp.eqEnabled() ? mB : LLColor4(1.f, 1.f, 1.f, 0.3f), false);
        if (mp.eqEnabled())
        {
            dx_line_2d(box.mLeft + 3, box.mTop - 7, box.mLeft + 6, box.mBottom + 3, mB);
            dx_line_2d(box.mLeft + 6, box.mBottom + 3, box.mRight - 3, box.mTop - 3, mB);
        }
        addText(mText, "On", sm, x0 + 24, y - 9, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        Hit hit;
        hit.rect = LLRect(x0, y, x0 + 24 + sm->getWidth("On") + 8, y - 18);
        hit.kind = HIT_EQ_ON;
        mHits.push_back(hit);

        const S32 band = mDragBand >= 0 ? mDragBand : mHoverBand;
        if (band >= 0)
        {
            const F32 g = mp.eqBand(band);
            addText(mText, llformat("%s Hz   %+.1f dB", kBandLabels[band], g), sm, x1, y - 9, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        }
        else
        {
            addText(mText, "drag the points", sm, x1, y - 9, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        }
    }
    y -= 22;

    // the curve
    const S32 curve_h = std::max(120, lh * 10);
    mCurveRect = LLRect(x0, y, x1, y - curve_h);
    {
        const LLRect& c = mCurveRect;
        dx_rect_2d(c, kvui::glassFill(kGlass), true);
        dx_rect_2d(c, withAlpha(mB, 0.22f), false);
        const S32 pad = 18;
        auto X = [&](S32 i) { return (F32)c.mLeft + (F32)pad + (F32)(c.getWidth() - 2 * pad) * (F32)i / (F32)(kEqBands - 1); };
        const F32 mid = (F32)(c.mTop + c.mBottom) * 0.5f;
        const F32 half = (F32)c.getHeight() * 0.5f - 16.f;
        auto Y = [&](F32 g) { return mid + std::clamp(g, -kEqRangeDb, kEqRangeDb) / kEqRangeDb * half; };

        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        gDX.begin(LLRender::LINES);
        gDX.color4f(1.f, 1.f, 1.f, 0.06f);
        for (F32 g : { -12.f, -6.f, 6.f, 12.f }) { gDX.vertex2f((F32)c.mLeft, Y(g)); gDX.vertex2f((F32)c.mRight, Y(g)); }
        gDX.end();
        gDX.begin(LLRender::LINES);
        gDX.color4f(1.f, 1.f, 1.f, 0.28f);
        for (F32 x = (F32)c.mLeft; x < (F32)c.mRight - 4.f; x += 10.f) { gDX.vertex2f(x, mid); gDX.vertex2f(x + 5.f, mid); }
        gDX.end();

        const bool on = mp.eqEnabled();
        std::vector<LLVector2> pts, dense;
        for (S32 i = 0; i < kEqBands; ++i) { pts.push_back(LLVector2(X(i), Y(on ? mp.eqBand(i) : 0.f))); }
        densify(pts, dense, 6);

        // wash between the curve and the zero line, then the curve with its halo
        gDX.begin(LLRender::TRIANGLE_STRIP);
        for (const LLVector2& p : dense)
        {
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], on ? 0.34f : 0.10f);
            gDX.vertex2f(p.mV[0], p.mV[1]);
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f);
            gDX.vertex2f(p.mV[0], mid);
        }
        gDX.end();
        const LLColor4 line = on ? mB : kMute;
        ribbon(dense, 2.8f, withAlpha(line, 0.22f));
        ribbon(dense, 0.9f, line);
        for (S32 i = 0; i < kEqBands; ++i)
        {
            const bool active = i == mDragBand || (mDragBand < 0 && i == mHoverBand);
            fillCircle(pts[i].mV[0], pts[i].mV[1], active ? 6.5f : 5.f, active ? LLColor4(1.f, 1.f, 1.f, 1.f) : kGlass);
            if (!active) { fillCircle(pts[i].mV[0], pts[i].mV[1], 3.2f, line); }
            addText(mText, kBandLabels[i], sm, (S32)X(i), c.mBottom + 3 + lh, kMute, LLFontDX::HCENTER);
        }
        addText(mText, "+12", sm, c.mLeft + 4, (S32)Y(12.f) - lh + 2, kMute);
        addText(mText, "-12", sm, c.mLeft + 4, (S32)Y(-12.f) + lh, kMute);

        Hit hit;
        hit.rect = c;
        hit.kind = HIT_EQ_CURVE;
        mHits.push_back(hit);
    }
    y -= curve_h + 6;

    // presets, wrapping onto a second line when the window is narrow
    {
        const S32 h = lh + 8;
        S32 x = x0;
        for (S32 i = 0; i < kPresetCount; ++i)
        {
            const S32 w = sm->getWidth(kPresets[i].name) + 18;
            if (x + w > x1 && x > x0) { x = x0; y -= h + 4; }
            const LLRect r(x, y, x + w, y - h);
            bool same = true;
            for (S32 b = 0; b < kEqBands; ++b) { if (std::fabs(mp.eqBand(b) - kPresets[i].gains[b]) > 0.01f) { same = false; break; } }
            drawChip(r, kPresets[i].name, same, true, over(r));
            Hit hit;
            hit.rect = r;
            hit.kind = HIT_PRESET;
            hit.arg = i;
            mHits.push_back(hit);
            x += w + 5;
        }
        y -= h + 8;
    }

    // preamp
    {
        const S32 label_w = sm->getWidth("Preamp") + 10;
        const S32 val_w = sm->getWidth("+12.0 dB") + 6;
        const S32 rail_l = x0 + label_w;
        const S32 rail_r = x1 - val_w;
        const S32 cy = y - 9;
        addText(mText, "Preamp", sm, x0, cy, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        mPreampRect = LLRect(rail_l - 4, cy + 8, rail_r + 4, cy - 8);
        dx_rect_2d(LLRect(rail_l, cy + 1, rail_r, cy - 2), LLColor4(1.f, 1.f, 1.f, 0.14f), true);
        const F32 f = (mp.eqPreamp() + kEqRangeDb) / (2.f * kEqRangeDb);
        const F32 fx = (F32)rail_l + f * (F32)(rail_r - rail_l);
        const F32 zx = (F32)rail_l + 0.5f * (F32)(rail_r - rail_l);
        dx_rect_2d(LLRect((S32)std::min(fx, zx), cy + 1, (S32)std::max(fx, zx), cy - 2), mB, true);
        fillCircle(fx, (F32)cy, 7.f, withAlpha(mB, 0.22f));
        fillCircle(fx, (F32)cy, 5.f, LLColor4(1.f, 1.f, 1.f, 1.f));
        addText(mText, llformat("%+.1f dB", mp.eqPreamp()), sm, x1, cy, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
        Hit hit;
        hit.rect = mPreampRect;
        hit.kind = HIT_PREAMP;
        mHits.push_back(hit);
        y -= 24;
    }
    return y - kGap;
}

// +--------------------------------------------------------------------------+
// | FRAME                                                                    |
// +--------------------------------------------------------------------------+

void KVMediaView::draw()
{
    LLFloaterMusicPlayer* mp = getParentByType<LLFloaterMusicPlayer>();
    if (!mp)
    {
        LLView::draw();
        return;
    }

    static LLCachedControl<S32> theme_pref(gSavedSettings, "KVMediaTheme", 0);
    static LLCachedControl<bool> compact_pref(gSavedSettings, "KVMediaCompact", false);
    static LLCachedControl<U32> closed_pref(gSavedSettings, "KVMediaClosedMask", 0U);
    const S32 theme = std::clamp((S32)theme_pref, 0, kThemeCount - 1);
    const bool compact = compact_pref;
    const U32 closed_mask = closed_pref;
    themeColors(theme, mA, mB);

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBigH = LLFontDX::getFontSansSerifBig()->getLineHeight();
    mToolbarH = mLh + 12;

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mViewH = H;
    mHits.clear();

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    // scrolling content under the toolbar
    S32 y = H - mToolbarH - kPad + mScroll;
    const S32 content_top = y;
    y = drawNow(*mp, y, W);
    y = drawTransport(*mp, y, W);
    if (!compact)
    {
        mHeadH = std::max(26, bold->getLineHeight() + 10);
        const S32 y_playlist = y;
        y = drawPlaylist(*mp, y, W, (closed_mask & 1u) == 0);
        mCurTotalH[0] = y_playlist - y;
        if ((closed_mask & 1u) == 0) { mOpenTotalH[0] = mCurTotalH[0]; }
        const S32 y_eq = y;
        y = drawEqualizer(*mp, y, W, (closed_mask & 2u) == 0);
        mCurTotalH[1] = y_eq - y;
        if ((closed_mask & 2u) == 0) { mOpenTotalH[1] = mCurTotalH[1]; }
    }
    else
    {
        // the fields belong to the playlist, which is not shown
        placeEditor(mp->filterEditor(), LLRect(), LLRect());
        placeEditor(mp->urlEditor(), LLRect(), LLRect());
        mListArea = LLRect();
        mCurveRect = LLRect();
        mPreampRect = LLRect();
    }
    const S32 content_h = content_top - y + kPad;
    const S32 view_h = H - mToolbarH;
    mScroll = std::clamp(mScroll, 0, std::max(0, content_h - view_h));
    {
        // the text of the content, clipped to the area below the toolbar
        LLLocalClipRect content_clip(LLRect(0, H - mToolbarH, W, 0));
        flushText(mText);
    }

    // toolbar on top
    {
        const LLRect bar(0, H, W, H - mToolbarH);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(bar, kvui::glassFill(kBar), true);
        dx_line_2d(0, H - mToolbarH, W, H - mToolbarH, withAlpha(mA, 0.35f));

        const std::string theme_label = std::string("DISP: ") + themeName(theme);
        const std::string compact_label = "Compact";
        const S32 tw = sm->getWidth(theme_label) + 16;
        const S32 cw = sm->getWidth(compact_label) + 16;
        const std::string title = "S24 Media Player";
        const S32 title_w = bold->getWidth(title) + 2 * kPad;
        if (title_w + tw + cw + 2 * kPad + 10 <= W)
        {
            addText(mText, title, bold, kPad, H - mToolbarH / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        }
        S32 x = W - kPad;
        auto button = [&](const std::string& label, S32 w, HitKind kind, bool on)
        {
            const LLRect r(x - w, H - 5, x, H - mToolbarH + 5);
            drawChip(r, label, on, true, over(r));
            Hit hit;
            hit.rect = r;
            hit.kind = kind;
            mHits.push_back(hit);
            x -= w + 5;
        };
        button(compact_label, cw, HIT_COMPACT, compact);
        button(theme_label, tw, HIT_THEME, false);
        flushText(mText);
    }

    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// [S24] updates the value being dragged from the pointer position
void KVMediaView::setFromDrag(LLFloaterMusicPlayer& mp, S32 x, S32 y)
{
    switch (mDrag)
    {
    case DRAG_SEEK:
        mDragSeek = std::clamp((F32)(x - mSeekRect.mLeft) / (F32)std::max(1, mSeekRect.getWidth()), 0.f, 1.f);
        break;
    case DRAG_VOLUME:
        mp.setVolume(std::clamp((F32)(x - mVolumeRect.mLeft - 4) / (F32)std::max(1, mVolumeRect.getWidth() - 8), 0.f, 1.f));
        break;
    case DRAG_PREAMP:
    {
        const F32 f = std::clamp((F32)(x - mPreampRect.mLeft - 4) / (F32)std::max(1, mPreampRect.getWidth() - 8), 0.f, 1.f);
        mp.setEqPreamp(std::round((f * 2.f - 1.f) * kEqRangeDb * 2.f) / 2.f);
        break;
    }
    case DRAG_EQ:
        if (mDragBand >= 0) { mp.setEqBand(mDragBand, eqGainAt(y)); }
        break;
    default:
        break;
    }
}

bool KVMediaView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLFloaterMusicPlayer* mp = getParentByType<LLFloaterMusicPlayer>();
    const Hit* h = hitAt(x, y);
    if (!mp || !h)
    {
        return LLView::handleMouseDown(x, y, mask);
    }

    switch (h->kind)
    {
    case HIT_THEME:
        gSavedSettings.setS32("KVMediaTheme", (gSavedSettings.getS32("KVMediaTheme") + 1) % kThemeCount);
        break;
    case HIT_COMPACT:
    {
        // compact hides both sections: the window shrinks by what they take and grows back when it is switched off
        const bool on = !gSavedSettings.getBOOL("KVMediaCompact");
        const U32 mask = gSavedSettings.getU32("KVMediaClosedMask");
        S32 total = 0;
        for (S32 i = 0; i < kSectionCount; ++i)
        {
            total += on ? mCurTotalH[i] : sectionTotalH(i, (mask & (1u << i)) == 0);
        }
        gSavedSettings.setBOOL("KVMediaCompact", on);
        mp->resizeBy(on ? -total : total);
        break;
    }
    case HIT_SECTION:
    {
        // folding a section shrinks the window by its body, unfolding grows it back
        const U32 mask = gSavedSettings.getU32("KVMediaClosedMask");
        const bool opening = (mask & (1u << h->arg)) != 0;
        const S32 delta = opening ? sectionTotalH(h->arg, true) - mCurTotalH[h->arg] : mCurTotalH[h->arg] - sectionTotalH(h->arg, false);
        gSavedSettings.setU32("KVMediaClosedMask", mask ^ (1u << h->arg));
        mp->resizeBy(opening ? delta : -delta);
        break;
    }
    case HIT_KEY:
    {
        mLitId = h->id;
        mLitUntil = (F64)LLTimer::getElapsedSeconds() + 0.12;
        if (h->id == "shuffle") { mp->toggleShuffle(); }
        else if (h->id == "repeat") { mp->cycleRepeat(); }
        else if (h->id == "prev") { mp->prev(); }
        else if (h->id == "next") { mp->next(); }
        else if (h->id == "stop") { mp->stop(); }
        else if (h->id == "play") { mp->togglePlayPause(); }
        break;
    }
    case HIT_SEEK:
        if (mp->currentTrack() >= 0 && mp->duration() > 0.0)
        {
            mDrag = DRAG_SEEK;
            setFromDrag(*mp, x, y);
            gFocusMgr.setMouseCapture(this);
        }
        break;
    case HIT_VOLUME:
        mDrag = DRAG_VOLUME;
        setFromDrag(*mp, x, y);
        gFocusMgr.setMouseCapture(this);
        break;
    case HIT_PREAMP:
        mDrag = DRAG_PREAMP;
        setFromDrag(*mp, x, y);
        gFocusMgr.setMouseCapture(this);
        break;
    case HIT_EQ_CURVE:
        mDrag = DRAG_EQ;
        mDragBand = eqBandAt(x);
        setFromDrag(*mp, x, y);
        gFocusMgr.setMouseCapture(this);
        break;
    case HIT_EQ_ON:
        mp->setEqEnabled(!mp->eqEnabled());
        break;
    case HIT_PRESET:
        mp->setEqBands(kPresets[h->arg].gains);
        break;
    case HIT_ROW:
    case HIT_GROUP:
    {
        // two clicks on the same row inside the system's double-click time play it. A docked window is also sent a
        // real double-click event, but a popped-out one only ever sees plain mouse-down events, so this is done here.
        const F64 now = (F64)LLTimer::getElapsedSeconds();
        const bool twice = mLastClickKind == h->kind && mLastClickArg == h->arg && now - mLastClickTime <= (F64)GetDoubleClickTime() / 1000.0;
        mLastClickKind = h->kind;
        mLastClickArg = h->arg;
        mLastClickTime = now;
        if (twice && (h->kind == HIT_ROW || h->arg != 0))
        {
            mLastClickTime = 0.0;
            if (h->kind == HIT_GROUP)
            {
                // the first click folded or unfolded it; playing leaves it as it was
                if (mFolded.count(h->id)) { mFolded.erase(h->id); } else { mFolded.insert(h->id); }
                mRowsDirty = true;
            }
            mp->playValue(h->arg);
            break;
        }
        mp->selectValue(h->arg);
        if (h->kind == HIT_GROUP)
        {
            if (mFolded.count(h->id)) { mFolded.erase(h->id); } else { mFolded.insert(h->id); }
            mRowsDirty = true;
        }
        break;
    }
    case HIT_ADD_FILE:
        mp->addFileDialog();
        break;
    case HIT_ADD_FOLDER:
        mp->addFolderDialog();
        break;
    case HIT_ADD_URL:
        mUrlOpen = !mUrlOpen;
        if (mUrlOpen && mp->urlEditor()) { mp->urlEditor()->setFocus(true); }
        break;
    case HIT_URL_GO:
        mp->addUrlFromEntry();
        break;
    case HIT_REMOVE:
        mp->removeSelected();
        break;
    }
    return true;
}

bool KVMediaView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    LLFloaterMusicPlayer* mp = getParentByType<LLFloaterMusicPlayer>();
    const Hit* h = hitAt(x, y);
    if (mp && h && h->kind == HIT_ROW)
    {
        mp->playValue(h->arg);
        return true;
    }
    if (mp && h && h->kind == HIT_GROUP && h->arg != 0)
    {
        // the first click folded or unfolded it; playing leaves it as it was
        if (mFolded.count(h->id)) { mFolded.erase(h->id); } else { mFolded.insert(h->id); }
        mRowsDirty = true;
        mp->playValue(h->arg);
        return true;
    }
    return handleMouseDown(x, y, mask);
}

bool KVMediaView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    LLFloaterMusicPlayer* mp = getParentByType<LLFloaterMusicPlayer>();
    if (mDrag != DRAG_NONE)
    {
        if (mp)
        {
            setFromDrag(*mp, x, y);
            // the seek is applied once, when the pointer is released
            if (mDrag == DRAG_SEEK) { mp->seekFraction(mDragSeek); }
        }
        mDrag = DRAG_NONE;
        mDragBand = -1;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

void KVMediaView::onMouseCaptureLost()
{
    mDrag = DRAG_NONE;
    mDragBand = -1;
}

bool KVMediaView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;

    LLFloaterMusicPlayer* mp = getParentByType<LLFloaterMusicPlayer>();
    if (mp && mDrag != DRAG_NONE)
    {
        setFromDrag(*mp, x, y);
        return true;
    }

    // the nearest equalizer band while over the curve
    mHoverBand = (mCurveRect.getWidth() > 0 && mCurveRect.pointInRect(x, y) && y <= mViewH - mToolbarH) ? eqBandAt(x) : -1;
    return true;
}

void KVMediaView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    mHoverBand = -1;
    LLView::onMouseLeave(x, y, mask);
}

// [S24] the wheel scrolls the playlist while the pointer is over it, otherwise the whole window
bool KVMediaView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mListArea.getWidth() > 0 && mListArea.pointInRect(x, y) && mListContentH > mListArea.getHeight())
    {
        mListScroll = std::max(0, mListScroll + clicks * 3 * (mLh + 8));
        return true;
    }
    mScroll = std::max(0, mScroll + clicks * 48);
    return true;
}

/**
 * @file llpanelnearbymedia.cpp
 * @brief Management interface for muting and controlling nearby media
 *
 * $LicenseInfo:firstyear=2005&license=viewerlgpl$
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

#include "llpanelnearbymedia.h"

#include "kvlang.h"
#include "llaudioengine.h"
#include "llbase64.h"
#include "llclipboard.h"
#include "llfloaterkvprefs.h"
#include "lltoggleablemenu.h"
#include "llviewercontrol.h"
#include "llvieweraudio.h"
#include "llviewermedia.h"
#include "llviewermediafocus.h"
#include "llviewermenu.h"
#include "llviewerparcelaskplay.h"
#include "llviewerparcelmedia.h"
#include "llviewerparcelmgr.h"
#include "llviewerwindow.h"

static const LLUUID PARCEL_MEDIA_LIST_ITEM_UUID = LLUUID("CAB5920F-E484-4233-8621-384CF373A321");
static const LLUUID PARCEL_AUDIO_LIST_ITEM_UUID = LLUUID("DF4B020D-8A24-4B95-AB5D-CA970D694822");

// +--------------------------------------------------------------------------+
// | Setup                                                                    |
// +--------------------------------------------------------------------------+

// [S24] XUI holds the shell and the localised names
LLPanelNearByMedia::LLPanelNearByMedia()
:   KVDropPanel(310)
{
    // This is just an initial value, mParcelAudioAutoStart does not affect ParcelMediaAutoPlayEnable
    mParcelAudioAutoStart = gSavedSettings.getS32("ParcelMediaAutoPlayEnable") != 0
                            && gSavedSettings.getBOOL("MediaTentativeAutoPlay");
    gSavedSettings.getControl("ParcelMediaAutoPlayEnable")->getSignal()->connect(boost::bind(&LLPanelNearByMedia::handleMediaAutoPlayChanged, this, _2));

    // Context menu handler.
    mCommitCallbackRegistrar.add("SelectedMediaCtrl.Action",
                                 [this](LLUICtrl* ctrl, const LLSD& data)
                                 {
                                     onMenuAction(data);
                                 });
    mEnableCallbackRegistrar.add("SelectedMediaCtrl.Visible",
                                 [this](LLUICtrl* ctrl, const LLSD& data)
                                 {
                                     return onMenuVisible(data);
                                 });

    buildFromFile("panel_nearby_media.xml");
}

// [S24] names from the shell, and the right click menu
bool LLPanelNearByMedia::postBuild()
{
    LLPanelPulldown::postBuild();

    mEmptyNameString = getString("empty_item_text");
    mParcelMediaName = getString("parcel_media_name");
    mParcelAudioName = getString("parcel_audio_name");

    mContextMenu = LLUICtrlFactory::getInstance()->createFromFile<LLToggleableMenu>(
        "menu_nearby_media.xml",
        gMenuHolder,
        LLViewerMenuHolderGL::child_registry_t::instance());

    return true;
}

// [LL]
void LLPanelNearByMedia::handleMediaAutoPlayChanged(const LLSD& newvalue)
{
    // update mParcelAudioAutoStartMode if "ParcelMediaAutoPlayEnable" changes
    S32 value = gSavedSettings.getS32("ParcelMediaAutoPlayEnable");
    mParcelAudioAutoStart = value != 0
                            && gSavedSettings.getBOOL("MediaTentativeAutoPlay");

    LLViewerParcelAskPlay *inst = LLViewerParcelAskPlay::getInstance();
    if (value == 2 && !inst->hasData())
    {
        // Init if nessesary
        inst->loadSettings();
    }
    inst->cancelNotification();
}

// [LL]
bool LLPanelNearByMedia::getParcelAudioAutoStart()
{
    return mParcelAudioAutoStart;
}

// +--------------------------------------------------------------------------+
// | What is around                                                           |
// +--------------------------------------------------------------------------+

// [S24] the parcel's own media and music, listed first
void LLPanelNearByMedia::addParcelItems()
{
    // Only show "special parcel items" if "All" or "Within" filter
    // (and if media is "enabled")
    if (mFilter != MEDIA_CLASS_ALL && mFilter != MEDIA_CLASS_WITHIN_PARCEL) { return; }

    LLViewerMedia* media_inst = LLViewerMedia::getInstance();
    if (gSavedSettings.getBOOL("AudioStreamingMedia") && media_inst->hasParcelMedia())
    {
        LLViewerMediaImpl* impl = LLViewerParcelMedia::getInstance()->getParcelMedia();
        std::string name, url;
        getNameAndUrlHelper(impl, name, url, "");
        const bool disabled = impl == nullptr || impl->isMediaDisabled();
        const bool showing = impl != nullptr && !LLViewerParcelMedia::getInstance()->getURL().empty();
        mItems.push_back({ PARCEL_MEDIA_LIST_ITEM_UUID, mParcelMediaName,
                           (name.empty() || name == url) ? url : name + " : " + url,
                           kvtr("parcel"), 3, -2, disabled, showing });
    }
    if (media_inst->hasParcelAudio() && gSavedSettings.getBOOL("AudioStreamingMusic"))
    {
        const bool playing = media_inst->isParcelAudioPlaying();
        mItems.push_back({ PARCEL_AUDIO_LIST_ITEM_UUID, mParcelAudioName, media_inst->getParcelAudioURL(),
                           kvtr("parcel"), 2, -1, !playing, playing });
    }
}

// [LL] the filter choice
bool LLPanelNearByMedia::shouldShow(LLViewerMediaImpl* impl) const
{
    switch (mFilter)
    {
        case MEDIA_CLASS_WITHIN_PARCEL:
            return impl->isInAgentParcel();
        case MEDIA_CLASS_OUTSIDE_PARCEL:
            return !impl->isInAgentParcel();
        case MEDIA_CLASS_ON_OTHERS:
            return impl->isAttachedToAnotherAvatar();
        default:
            return true;
    }
}

// [S24] rebuilt each frame the panel is open
void LLPanelNearByMedia::refresh()
{
    mItems.clear();
    addParcelItems();

    LLViewerMedia* media_inst = LLViewerMedia::getInstance();
    U32 disabled_count = 0;
    for (LLViewerMediaImpl* impl : media_inst->getPriorityList())
    {
        if (impl->isParcelMedia()) { continue; }
        if (impl->isMediaDisabled()) { disabled_count++; }
        if (impl->getProximity() < 0 || !shouldShow(impl)) { continue; }

        std::string name, url;
        getNameAndUrlHelper(impl, name, url, mEmptyNameString);
        const std::string where = impl->hasFocus() ? kvtr("in use")
            : impl->isAttachedToAnotherAvatar() ? kvtr("avatar")
            : !impl->isInAgentParcel() ? kvtr("outside")
            : kvtr("this parcel");
        const S32 rank = impl->hasMedia() ? 1 : impl->isMediaDisabled() ? 0 : -1;
        mItems.push_back({ impl->getMediaTextureID(), name, url, where, rank, impl->getProximity(),
                           impl->isMediaDisabled(), impl->hasMedia() });
    }
    std::stable_sort(mItems.begin(), mItems.end(),
                     [](const Item& a, const Item& b)
                     { return a.rank != b.rank ? a.rank > b.rank : a.proximity < b.proximity; });

    const bool streaming = gSavedSettings.getBOOL("AudioStreamingMusic") || gSavedSettings.getBOOL("AudioStreamingMedia");
    mCanStop = streaming && (media_inst->isAnyMediaShowing() ||
                             media_inst->isParcelMediaPlaying() ||
                             media_inst->isParcelAudioPlaying());
    mCanStart = streaming && (disabled_count > 0 ||
                              (media_inst->hasParcelMedia() && !media_inst->isParcelMediaPlaying()) ||
                              (media_inst->hasParcelAudio() && !media_inst->isParcelAudioPlaying()));

    // the selection follows the media in focus or under the pointer in world
    const LLUUID target = LLViewerMediaFocus::getInstance()->getControlsMediaID();
    if (target.notNull()) { mSelected = target; }
}

const LLPanelNearByMedia::Item* LLPanelNearByMedia::selected() const
{
    for (const Item& item : mItems)
    {
        if (item.id == mSelected) { return &item; }
    }
    return nullptr;
}

const LLPanelNearByMedia::Item* LLPanelNearByMedia::rowAt(S32 x, S32 y) const
{
    for (const auto& row : mRows)
    {
        if (!row.first.pointInRect(x, y)) { continue; }
        for (const Item& item : mItems)
        {
            if (item.id == row.second) { return &item; }
        }
    }
    return nullptr;
}

// [LL] which controls suit the selected item
LLPanelNearByMedia::Controls LLPanelNearByMedia::controls() const
{
    Controls c;
    LLViewerMedia* media_inst = LLViewerMedia::getInstance();
    if (mSelected == PARCEL_AUDIO_LIST_ITEM_UUID)
    {
        if (!media_inst->hasParcelAudio() || !gSavedSettings.getBOOL("AudioStreamingMusic")) { return c; }
        c.any = c.time_based = true;
        c.playing = media_inst->isParcelAudioPlaying();
        c.muted = gSavedSettings.getBOOL("MuteMusic");
        c.volume = gSavedSettings.getF32("AudioLevelMusic");
        return c;
    }

    const bool parcel = mSelected == PARCEL_MEDIA_LIST_ITEM_UUID;
    LLViewerMediaImpl* impl = implOf(mSelected);
    if (parcel)
    {
        if (!media_inst->hasParcelMedia() || !gSavedSettings.getBOOL("AudioStreamingMedia")) { return c; }
        c.any = true;
        if (!impl) { return c; }    // not started yet
    }
    else if (!impl || !gSavedSettings.getBOOL("AudioStreamingMedia"))
    {
        return c;
    }

    c.any = true;
    c.time_based = impl->isMediaTimeBased();
    c.playing = c.time_based ? impl->isMediaPlaying()
        : parcel ? media_inst->isParcelMediaPlaying()
        : !impl->isMediaDisabled();
    c.muted = impl->getVolume() == 0.f;
    c.volume = impl->getVolume();
    c.zoom = !parcel && !impl->isParcelMedia();
    c.zoomed = c.time_based ? LLViewerMediaFocus::getInstance()->isZoomed()
        : LLViewerMediaFocus::getInstance()->isZoomedOnMedia(impl->getMediaTextureID());
    return c;
}

// +--------------------------------------------------------------------------+
// | Drawing                                                                  |
// +--------------------------------------------------------------------------+

void LLPanelNearByMedia::drawContent()
{
    refresh();
    KVDropPanel::drawContent();
}

// [S24] a round start or stop button, the name and where it is
void LLPanelNearByMedia::mediaRow(const Item& item)
{
    const LLRect r = take(28, 2);
    mRows.emplace_back(r, item.id);
    if (mMore && item.id == mSelected) { fill(r, LLColor4(accent().mV[0], accent().mV[1], accent().mV[2], 0.17f)); }
    else if (hovering(r)) { fill(r, LLColor4(1.f, 1.f, 1.f, 0.08f)); }

    const LLUUID id = item.id;
    hit(r, [this, id]() { mSelected = id; }, item.url);

    const LLRect button(r.mLeft + 3, r.getCenterY() + 10, r.mLeft + 23, r.getCenterY() - 10);
    const bool on = !item.disabled;
    const F32 cx = (F32)button.getCenterX(), cy = (F32)button.getCenterY();
    circle(cx, cy, 10.f, on ? LLColor4(accent().mV[0], accent().mV[1], accent().mV[2], hovering(button) ? 0.55f : 0.35f)
                            : LLColor4(1.f, 1.f, 1.f, hovering(button) ? 0.25f : 0.12f));
    if (on)
    {
        fill(LLRect((S32)cx - 3, (S32)cy + 3, (S32)cx + 3, (S32)cy - 3), ink());        // stop
    }
    else
    {
        for (S32 column = 0; column < 7; ++column)                                      // play
        {
            const S32 half = 4 - (column + 1) / 2;
            fill(LLRect((S32)cx - 2 + column, (S32)cy + half + 1, (S32)cx - 1 + column, (S32)cy - half), ink());
        }
    }
    const bool disabled = item.disabled;
    hit(button, [this, id, disabled]() { setDisabled(id, !disabled); },
        on ? kvtr("Stop") : kvtr("Start"));

    const DXFont* small_font = DXFont::getFontSansSerifSmall();
    text(item.where, small_font, r.mRight - 4, r.getCenterY(), ink(0.45f), 70, DXFont::RIGHT);
    text(item.name, DXFont::getFontSansSerif(), r.mLeft + 30, r.getCenterY(), ink(item.showing ? 1.f : 0.50f),
         r.getWidth() - 30 - 78);
}

// [S24] transport, zoom and volume of the selected item
void LLPanelNearByMedia::selectedControls()
{
    if (!selected()) { return; }
    const Controls c = controls();
    if (!c.any) { return; }

    separator();
    std::vector<Pill> row;
    row.push_back({ c.time_based && c.playing ? kvtr("Pause") : kvtr("Play"), c.time_based || !c.playing, false,
                    [this, c]() { if (c.time_based && c.playing) { pauseSelected(); } else { playSelected(); } } });
    row.push_back({ kvtr("Stop"), c.time_based || c.playing, false, [this]() { setDisabled(mSelected, true); } });
    if (c.zoom)
    {
        row.push_back({ c.zoomed ? kvtr("Zoom out") : kvtr("Zoom"), true, c.zoomed,
                        [this, c]()
                        {
                            if (c.zoomed) { LLViewerMediaFocus::getInstance()->unZoom(); }
                            else { zoomSelected(); }
                        } });
    }
    row.push_back({ kvtr("Mute"), true, c.muted, [this]() { muteSelected(); } });
    pills(row);

    const LLRect r = take(24, 6);
    slider(LLRect(r.mLeft, r.mTop, r.mRight - 40, r.mBottom), c.volume, true,
           [this](F32 t) { volumeSelected(t); });
    text(llformat("%d%%", ll_round(c.volume * 100.f)), DXFont::getFontSansSerifSmall(), r.mRight, r.getCenterY(),
         ink(0.65f), 36, DXFont::RIGHT);
}

// [S24] header, start and stop all, the list and, with More, filters and controls
void LLPanelNearByMedia::layout()
{
    mRows.clear();
    header(kvtr("NEARBY MEDIA"));

    pills({ { kvtr("Stop all"), mCanStop, false, []() { LLViewerMedia::getInstance()->setAllMediaEnabled(false); } },
            { kvtr("Start all"), mCanStart, false, []() { LLViewerMedia::getInstance()->setAllMediaEnabled(true); } },
            { mMore ? kvtr("Less") : kvtr("More"), true, mMore, [this]() { mMore = !mMore; } } });

    if (mMore)
    {
        auto choice = [this](const std::string& label, MediaClass media_class)
        {
            return Pill{ label, true, mFilter == media_class, [this, media_class]() { mFilter = media_class; } };
        };
        pills({ choice(kvtr("All"), MEDIA_CLASS_ALL),
                choice(kvtr("This parcel"), MEDIA_CLASS_WITHIN_PARCEL),
                choice(kvtr("Outside"), MEDIA_CLASS_OUTSIDE_PARCEL),
                choice(kvtr("Avatars"), MEDIA_CLASS_ON_OTHERS) });
    }
    skip(6);

    // the list takes what the screen allows
    const S32 max_rows = llclamp((gViewerWindow->getWindowHeightScaled() - 320) / 30, 3, 12);
    const S32 first = scrollFirst((S32)mItems.size(), max_rows);
    for (S32 i = first; i < (S32)mItems.size() && i < first + max_rows; ++i)
    {
        mediaRow(mItems[i]);
    }
    if (mItems.empty()) { note(kvtr("No media nearby")); }

    if (mMore) { selectedControls(); }

    skip(4);
    pills({ { kvtr("Sound and media preferences"), true, false,
              [this]() { setVisible(false); LLFloaterKVPrefs::openGroup("audio"); } } });
}

// +--------------------------------------------------------------------------+
// | Mouse                                                                    |
// +--------------------------------------------------------------------------+

// [LL] while the pointer is here no in world media is hovered (EXT-5517)
bool LLPanelNearByMedia::handleHover(S32 x, S32 y, MASK mask)
{
    LLViewerMediaFocus::getInstance()->clearHover();
    return KVDropPanel::handleHover(x, y, mask);
}

// [LL] double click zooms to the media
bool LLPanelNearByMedia::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    if (const Item* item = rowAt(x, y))
    {
        mSelected = item->id;
        zoomSelected();
        return true;
    }
    return KVDropPanel::handleDoubleClick(x, y, mask);
}

// [LL] right click menu of an item, with More open
bool LLPanelNearByMedia::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    const Item* item = mMore ? rowAt(x, y) : nullptr;
    if (item && mContextMenu)
    {
        mSelected = item->id;
        mContextMenu->buildDrawLabels();
        mContextMenu->updateParent(LLMenuGL::sMenuContainer);
        LLMenuGL::showPopup(this, mContextMenu, x, y);
    }
    return true;
}

void LLPanelNearByMedia::onVisibilityChange(bool new_visibility)
{
    if (!new_visibility && mContextMenu && mContextMenu->getVisible())
    {
        gMenuHolder->hideMenus();
    }
    KVDropPanel::onVisibilityChange(new_visibility);
}

// +--------------------------------------------------------------------------+
// | Actions                                                                  |
// +--------------------------------------------------------------------------+

// [S24] the impl behind a list entry; parcel music has none
LLViewerMediaImpl* LLPanelNearByMedia::implOf(const LLUUID& id)
{
    if (id == PARCEL_AUDIO_LIST_ITEM_UUID) { return nullptr; }
    if (id == PARCEL_MEDIA_LIST_ITEM_UUID) { return LLViewerParcelMedia::getInstance()->getParcelMedia(); }
    return LLViewerMedia::getInstance()->getMediaImplFromTextureID(id);
}

// [LL]
void LLPanelNearByMedia::onClickEnableParcelMedia()
{
    if (!LLViewerMedia::getInstance()->isParcelMediaPlaying())
    {
        LLViewerParcelMedia::getInstance()->play(LLViewerParcelMgr::getInstance()->getAgentParcel());
    }
}

// [LL]
void LLPanelNearByMedia::onClickDisableParcelMedia()
{
    // This actually unloads the impl, as opposed to "stop"ping the media
    LLViewerParcelMedia::getInstance()->stop();
}

// [LL]
void LLPanelNearByMedia::onClickParcelMediaPause()
{
    LLViewerParcelMedia::getInstance()->pause();
}

// [LL]
void LLPanelNearByMedia::onClickParcelAudioPlay()
{
    // User *explicitly* started the internet stream, so keep the stream
    // playing and updated as they cross to other parcels etc.
    mParcelAudioAutoStart = true;
    if (!gAudiop)
    {
        LL_WARNS("AudioEngine") << "LLAudioEngine instance doesn't exist!" << LL_ENDL;
        return;
    }

    if (LLAudioEngine::AUDIO_PAUSED == gAudiop->isInternetStreamPlaying())
    {
        // 'false' means unpause
        gAudiop->pauseInternetStream(false);
    }
    else
    {
        LLViewerAudio::getInstance()->startInternetStreamWithAutoFade(LLViewerMedia::getInstance()->getParcelAudioURL());
    }
}

// [LL]
void LLPanelNearByMedia::onClickParcelAudioStop()
{
    // User *explicitly* stopped the internet stream, so don't
    // re-start audio when i.e. they move to another parcel, until
    // they explicitly start it again.
    mParcelAudioAutoStart = false;
    if (!gAudiop)
    {
        LL_WARNS("AudioEngine") << "LLAudioEngine instance doesn't exist!" << LL_ENDL;
        return;
    }

    LLViewerAudio::getInstance()->stopInternetStreamWithAutoFade();
}

// [LL]
void LLPanelNearByMedia::onClickParcelAudioPause()
{
    if (!gAudiop)
    {
        LL_WARNS("AudioEngine") << "LLAudioEngine instance doesn't exist!" << LL_ENDL;
        return;
    }

    // 'true' means pause
    gAudiop->pauseInternetStream(true);
}

// [LL] start or stop one entry
bool LLPanelNearByMedia::setDisabled(const LLUUID& row_id, bool disabled)
{
    if (row_id == PARCEL_AUDIO_LIST_ITEM_UUID)
    {
        if (disabled)
        {
            onClickParcelAudioStop();
        }
        else
        {
            onClickParcelAudioPlay();
        }
        return true;
    }
    if (row_id == PARCEL_MEDIA_LIST_ITEM_UUID)
    {
        if (disabled)
        {
            onClickDisableParcelMedia();
        }
        else
        {
            onClickEnableParcelMedia();
        }
        return true;
    }
    if (LLViewerMediaImpl* impl = LLViewerMedia::getInstance()->getMediaImplFromTextureID(row_id))
    {
        impl->setDisabled(disabled, true);
        return true;
    }
    return false;
}

// [LL] play, which also resumes paused time based media
void LLPanelNearByMedia::playSelected()
{
    // First enable it
    setDisabled(mSelected, false);

    if (LLViewerMediaImpl* impl = implOf(mSelected))
    {
        if (impl->isMediaTimeBased() && impl->isMediaPaused())
        {
            impl->play();
        }
        else if (impl->isParcelMedia())
        {
            LLViewerParcelMedia::getInstance()->play(LLViewerParcelMgr::getInstance()->getAgentParcel());
        }
    }
}

// [LL]
void LLPanelNearByMedia::pauseSelected()
{
    if (mSelected == PARCEL_AUDIO_LIST_ITEM_UUID)
    {
        onClickParcelAudioPause();
    }
    else if (mSelected == PARCEL_MEDIA_LIST_ITEM_UUID)
    {
        onClickParcelMediaPause();
    }
    else
    {
        LLViewerMediaImpl* impl = implOf(mSelected);
        if (impl && impl->isMediaTimeBased() && impl->isMediaPlaying())
        {
            impl->pause();
        }
    }
}

// [LL]
void LLPanelNearByMedia::muteSelected()
{
    if (mSelected == PARCEL_AUDIO_LIST_ITEM_UUID)
    {
        gSavedSettings.setBOOL("MuteMusic", !gSavedSettings.getBOOL("MuteMusic"));
    }
    else if (LLViewerMediaImpl* impl = implOf(mSelected))
    {
        impl->setMute(impl->getVolume() > 0.f);
    }
}

// [LL]
void LLPanelNearByMedia::volumeSelected(F32 volume)
{
    if (mSelected == PARCEL_AUDIO_LIST_ITEM_UUID)
    {
        gSavedSettings.setF32("AudioLevelMusic", volume);
    }
    else if (LLViewerMediaImpl* impl = implOf(mSelected))
    {
        impl->setVolume(volume);
    }
}

// [LL] parcel media has nothing to zoom to
void LLPanelNearByMedia::zoomSelected()
{
    if (mSelected == PARCEL_AUDIO_LIST_ITEM_UUID || mSelected == PARCEL_MEDIA_LIST_ITEM_UUID) { return; }

    LLViewerMediaFocus::getInstance()->focusZoomOnMedia(mSelected);
}

// [LL] copy the address, or the text of a data address
void LLPanelNearByMedia::onMenuAction(const LLSD& userdata)
{
    const std::string command_name = userdata.asString();
    const Item* item = selected();
    std::string url = item ? item->url : std::string();

    if ("copy_url" == command_name)
    {
        LLClipboard::instance().reset();

        if (!url.empty())
        {
            LLClipboard::instance().copyToClipboard(utf8str_to_wstring(url), 0, static_cast<S32>(url.size()));
        }
    }
    else if ("copy_data" == command_name)
    {
        LLClipboard::instance().reset();
        static const std::string encoding_specifier = "base64,";
        size_t pos = url.find(encoding_specifier);
        if (pos != std::string::npos)
        {
            pos += encoding_specifier.size();
            std::string res = LLBase64::decodeAsString(url.substr(pos));
            LLClipboard::instance().copyToClipboard(utf8str_to_wstring(res), 0, static_cast<S32>(res.size()));
        }
        else
        {
            url = LLURI::unescape(url);
            LLClipboard::instance().copyToClipboard(utf8str_to_wstring(url), 0, static_cast<S32>(url.size()));
        }
    }
}

// [LL]
bool LLPanelNearByMedia::onMenuVisible(const LLSD& userdata)
{
    if (userdata.asString() == "copy_data")
    {
        const Item* item = selected();
        // might be a a good idea to permit text/html only
        return item && item->url.rfind("data:", 0) == 0;
    }
    return false;
}

// static
// [LL] the name to show, falling back to the address
void LLPanelNearByMedia::getNameAndUrlHelper(LLViewerMediaImpl* impl, std::string& name, std::string& url, const std::string& defaultName)
{
    if (nullptr == impl) return;

    name = impl->getName();
    url = impl->getCurrentMediaURL();   // This is the URL the media impl actually has loaded
    if (url.empty())
    {
        url = impl->getMediaEntryURL(); // This is the current URL from the media data
    }
    if (url.empty())
    {
        url = impl->getHomeURL();       // This is the home URL from the media data
    }
    if (name.empty())
    {
        name = url;
    }
    if (name.empty())
    {
        name = defaultName;
    }
}

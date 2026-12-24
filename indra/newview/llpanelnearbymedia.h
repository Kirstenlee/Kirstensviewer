/**
 * @file llpanelnearbymedia.h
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

#ifndef LL_LLPANELNEARBYMEDIA_H
#define LL_LLPANELNEARBYMEDIA_H

#include "kvdropdown.h"
#include "lluuid.h"

class LLToggleableMenu;
class LLViewerMediaImpl;

// [S24] media playing around the avatar: start, stop and control it
class LLPanelNearByMedia : public KVDropPanel
{
public:
    LLPanelNearByMedia();

    bool postBuild() override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleRightMouseDown(S32 x, S32 y, MASK mask) override;
    void onVisibilityChange(bool new_visibility) override;

    // this is part of the nearby media *dialog* so we can track whether
    // the user *implicitly* wants audio on or off via their *explicit*
    // interaction with our buttons.
    bool getParcelAudioAutoStart();

    // callback for when the auto play media preference changes
    // to update mParcelAudioAutoStart
    void handleMediaAutoPlayChanged(const LLSD& newvalue);

private:
    // Media "class" enumeration, also the choices of the filter
    enum MediaClass {
        MEDIA_CLASS_ALL = 0,
        MEDIA_CLASS_FOCUSED = 1,
        MEDIA_CLASS_WITHIN_PARCEL = 2,
        MEDIA_CLASS_OUTSIDE_PARCEL = 3,
        MEDIA_CLASS_ON_OTHERS = 4
    };

    struct Item
    {
        LLUUID id;
        std::string name;
        std::string url;
        std::string where;
        S32 rank;           // parcel media, parcel audio, playing, off, idle
        S32 proximity;
        bool disabled;
        bool showing;
    };

    // what the selected item can be told to do
    struct Controls
    {
        bool any = false;           // an item that can be controlled
        bool time_based = false;
        bool playing = false;
        bool zoom = false;
        bool zoomed = false;
        bool muted = false;
        F32 volume = 0.f;
    };

    void drawContent() override;
    void layout() override;
    void mediaRow(const Item& item);
    void selectedControls();

    void refresh();
    void addParcelItems();
    bool shouldShow(LLViewerMediaImpl* impl) const;
    Controls controls() const;
    const Item* selected() const;
    const Item* rowAt(S32 x, S32 y) const;

    void onClickEnableParcelMedia();
    void onClickDisableParcelMedia();
    void onClickParcelMediaPause();
    void onClickParcelAudioPlay();
    void onClickParcelAudioStop();
    void onClickParcelAudioPause();

    bool setDisabled(const LLUUID& id, bool disabled);
    void playSelected();
    void pauseSelected();
    void muteSelected();
    void volumeSelected(F32 volume);
    void zoomSelected();

    void onMenuAction(const LLSD& userdata);
    bool onMenuVisible(const LLSD& userdata);

    static LLViewerMediaImpl* implOf(const LLUUID& id);
    static void getNameAndUrlHelper(LLViewerMediaImpl* impl, std::string& name, std::string& url, const std::string& defaultName);

    std::vector<Item> mItems;
    std::vector<std::pair<LLRect, LLUUID>> mRows;
    LLUUID mSelected;

    MediaClass mFilter = MEDIA_CLASS_ALL;
    bool mMore = false;
    bool mCanStart = false;
    bool mCanStop = false;
    bool mParcelAudioAutoStart = false;

    std::string mEmptyNameString;
    std::string mParcelMediaName;
    std::string mParcelAudioName;

    LLToggleableMenu* mContextMenu = nullptr;
};

#endif // LL_LLPANELNEARBYMEDIA_H

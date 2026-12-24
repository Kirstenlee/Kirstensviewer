/**
 * @file llpanelgenerictip.cpp
 * @brief Represents a generic panel for a notifytip notifications. As example:
 * "SystemMessageTip", "Cancelled", "UploadWebSnapshotDone".
 *
 * $LicenseInfo:firstyear=2010&license=viewerlgpl$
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
#include "kvpalette.h"

#include "llpanelgenerictip.h"

#include "kvlang.h"
#include "kvuidraw.h"
#include "llnotifications.h"
#include "llviewercontrol.h" // for gSavedSettings


LLPanelGenericTip::LLPanelGenericTip(
        const LLNotificationPtr& notification) :
        LLPanelTipToast(notification)
{
    buildFromFile( "panel_generic_tip.xml");

    getChild<LLUICtrl>("message")->setValue(notification->getMessage());


    S32 max_line_count =  gSavedSettings.getS32("TipToastMessageLineCount");
    snapToMessageHeight(getChild<LLTextBox> ("message"), max_line_count);

    // [S24] stream title: drawn, so a click anywhere dismisses it
    if (notification->getPayload().has("kv_now_playing"))
    {
        mNowPlaying = true;
        mTitle = notification->getPayload()["title"].asString();
        mArtist = notification->getPayload()["artist"].asString();
        if (mTitle.empty()) { mTitle = kvtr("Unknown"); }

        LLView* message = getChildView("message");
        message->setVisible(false);
        message->setRect(LLRect());
        reshape(getRect().getWidth(), mArtist.empty() ? 52 : 70);
    }

    // Check if notification should respond to mouse clicks
    if (notification->getPayload().has("respond_on_mousedown")
            && notification->getPayload()["respond_on_mousedown"])
    {
        setMouseDownCallback(boost::bind(&LLNotification::respond,
                notification, notification->getResponseTemplate()));
    }
}

// [S24] accent heading, the title, then the artist
void LLPanelGenericTip::draw()
{
    LLPanelTipToast::draw();
    if (!mNowPlaying) { return; }

    LLColor4 accent, second;
    kvui::themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kvui::kThemeCount - 1), accent, second);
    const F32 alpha = getDrawContext().mAlpha;
    const S32 left = 14;
    const S32 width = getRect().getWidth() - 2 * left;
    S32 top = getRect().getHeight() - 8;

    auto line = [&](const std::string& s, const DXFont* font, const LLColor4& color, S32 height)
    {
        font->renderUTF8(kvui::fitText(font, s, width), 0, left, top, kvui::withAlpha(color, color.mV[3] * alpha),
                         DXFont::LEFT, DXFont::TOP);
        top -= height;
    };
    line("\xE2\x99\xAA " + kvtr("NOW PLAYING"), DXFont::getFontSansSerifSmall(), accent, 18);
    line(mTitle, DXFont::getFontSansSerifBold(), kvpalette::tone(kvpalette::T_TEXT), 19);
    if (!mArtist.empty())
    {
        line(mArtist, DXFont::getFontSansSerifSmall(), kvpalette::tone(kvpalette::T_DIM), 16);
    }
}

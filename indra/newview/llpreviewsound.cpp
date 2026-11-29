/**
 * @file llpreviewsound.cpp
 * @brief LLPreviewSound class implementation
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

#include "llviewerprecompiledheaders.h"

#include "llaudioengine.h"
#include "llagent.h"          // gAgent
#include "llbutton.h"
#include "llinventory.h"
#include "lllineeditor.h"
#include "llpreviewsound.h"
#include "kvsoundpreview.h"
#include "llresmgr.h"
#include "llviewercontrol.h"
#include "llviewermessage.h"  // send_guid_sound_trigger
#include "lluictrlfactory.h"

extern LLAudioEngine* gAudiop;
extern LLAgent gAgent;

const F32 SOUND_GAIN = 1.0f;

LLPreviewSound::LLPreviewSound(const LLSD& key)
  : LLPreview( key )
{
}

// virtual
bool    LLPreviewSound::postBuild()
{
    const LLInventoryItem* item = getItem();
    if (item)
    {
        getChild<LLUICtrl>("desc")->setValue(item->getDescription());
        if (gAudiop)
        {
            gAudiop->preloadSound(item->getAssetUUID()); // preload the sound
        }
    }

    // the S24 window has no XUI buttons: its view draws and handles them
    if (LLButton* button = findChild<LLButton>("Sound play btn"))
    {
        button->setClickedCallback([this](LLUICtrl*, const LLSD&) { playSound(this); });
        button->setSoundFlags(LLView::SILENT);
    }
    if (LLButton* button = findChild<LLButton>("Sound audition btn"))
    {
        button->setClickedCallback([this](LLUICtrl*, const LLSD&) { auditionSound(this); });
        button->setSoundFlags(LLView::SILENT);
    }

    childSetCommitCallback("desc", LLPreview::onText, this);
    getChild<LLLineEditor>("desc")->setPrevalidate(&LLTextValidate::validateASCIIPrintableNoPipe);

    return LLPreview::postBuild();
}

// static
void LLPreviewSound::playSound( void *userdata )
{
    LLPreviewSound* self = (LLPreviewSound*) userdata;
    const LLInventoryItem *item = self->getItem();

    if(item && gAudiop)
    {
        send_sound_trigger(item->getAssetUUID(), SOUND_GAIN);
    }
}

// static
void LLPreviewSound::auditionSound( void *userdata )
{
    LLPreviewSound* self = (LLPreviewSound*) userdata;
    const LLInventoryItem *item = self->getItem();

    if(item && gAudiop)
    {
        gAudiop->triggerSound(item->getAssetUUID(), gAgent.getID(), SOUND_GAIN, LLAudioEngine::AUDIO_TYPE_SFX);
    }
}

// [S24] the buttons of the new window start the sound the same way the old ones did, and tell the view
void LLPreviewSound::playWorld()
{
    playSound(this);
    if (KVSoundView* view = findChild<KVSoundView>("sound_view")) { view->played(1); }
}

void LLPreviewSound::playLocal()
{
    auditionSound(this);
    if (KVSoundView* view = findChild<KVSoundView>("sound_view")) { view->played(0); }
}

// [S24] the window is as big as its view wants; a preview shown inside a tabbed host keeps the host's size
// [S24] a window coming to the front does not hand the keyboard back to the description box it had last
void LLPreviewSound::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLPreview::setFocus(b);
}

void LLPreviewSound::draw()
{
    if (KVSoundView* view = findChild<KVSoundView>("sound_view"))
    {
        // [S24] a minimised window keeps its bar: sizing it to the view would stretch the bar back out
        if (!getHost() && !isMinimized())
        {
            const S32 want_h = 22 + view->desiredHeight();
            const S32 want_w = view->desiredWidth();
            if (getRect().getHeight() != want_h || getRect().getWidth() != want_w)
            {
                const S32 old_height = getRect().getHeight();
                reshape(want_w, want_h);
                translate(0, old_height - getRect().getHeight());
            }
        }
    }
    fitBodyView(findChild<KVSoundView>("sound_view"));
    LLPreview::draw();
}

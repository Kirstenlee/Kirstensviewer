/**
 * @file llfloateravatarwelcomepack.cpp
 * @author Callum Prentice (callum@lindenlab.com)
 * @brief Floater container for the Avatar Welcome Pack we app
 *
 * $LicenseInfo:firstyear=2011&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2011, Linden Research, Inc.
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

#include "llfloateravatarwelcomepack.h"
#include "kvwelcomepack.h"
#include "llmediactrl.h"
#include "llviewercontrol.h"
#include "llweb.h"

LLFloaterAvatarWelcomePack::LLFloaterAvatarWelcomePack(const LLSD& key)
    :   LLFloater(key)
{
}

LLFloaterAvatarWelcomePack::~LLFloaterAvatarWelcomePack()
{
    if (mAvatarPicker)
    {
        mAvatarPicker->remObserver(this);
        mAvatarPicker->navigateStop();
        mAvatarPicker->clearCache();          //images are reloading each time already
        mAvatarPicker->unloadMediaSource();
    }
}

bool LLFloaterAvatarWelcomePack::postBuild()
{
    mAvatarPicker = findChild<LLMediaCtrl>("avatar_picker_contents");
    if (mAvatarPicker)
    {
        mAvatarPicker->clearCache();
        // S24 : the window shows its own "did not load" state, so no error page is asked for
        mAvatarPicker->addObserver(this);
        loadPage();
    }

    return true;
}

void LLFloaterAvatarWelcomePack::loadPage()
{
    if (!mAvatarPicker) { return; }
    if (KVWelcomeView* view = findChild<KVWelcomeView>("welcome_view")) { view->setState(KVWelcomeView::LOADING); }
    mAvatarPicker->setVisible(true);
    mLoadTimer.reset();
    std::string url = gSavedSettings.getString("AvatarWelcomePack");
    url = LLWeb::expandURLSubstitutions(url, LLSD());
    mAvatarPicker->navigateTo(url, std::string{HTTP_CONTENT_TEXT_HTML});
}

void LLFloaterAvatarWelcomePack::handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event)
{
    KVWelcomeView* view = findChild<KVWelcomeView>("welcome_view");
    if (!view) { return; }
    switch (event)
    {
    case MEDIA_EVENT_NAVIGATE_COMPLETE:
        if (view->state() == KVWelcomeView::LOADING) { view->setState(KVWelcomeView::READY); }
        break;
    case MEDIA_EVENT_NAVIGATE_ERROR_PAGE:
    case MEDIA_EVENT_PLUGIN_FAILED:
    case MEDIA_EVENT_PLUGIN_FAILED_LAUNCH:
        view->setState(KVWelcomeView::FAILED);
        break;
    default:
        break;
    }
}

void LLFloaterAvatarWelcomePack::draw()
{
    KVWelcomeView* view = findChild<KVWelcomeView>("welcome_view");
    // never leave the cover over a page that gave no word of finishing
    if (view && view->state() == KVWelcomeView::LOADING && mLoadTimer.getElapsedTimeF32() > 30.f) { view->setState(KVWelcomeView::READY); }
    LLFloater::draw();
    if (view) { view->drawOverlay(); }
}

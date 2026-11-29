/**
 * @file llfloaterdestinations.h
 * @author Leyla Farazha
 * @brief floater for the destinations guide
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

#include "llfloaterdestinations.h"
#include "kvdestinations.h"
#include "llclipboard.h"
#include "llfloaterpopout.h"
#include "llmediactrl.h"
#include "lluictrlfactory.h"
#include "llurl.h"
#include "llviewercontrol.h"
#include "llviewermedia.h"
#include "llweb.h"
#include "llpluginclassmedia.h"

namespace
{
    // The guide is a trusted page: it may only wander around secondlife.com and
    // lindenlab.com.  Anything else is handed to the external browser, so the
    // floater can never get stuck on a third-party page.
    bool isGuideHost(const std::string& url)
    {
        LLURI uri(url);
        std::string host = uri.hostName();
        LLStringUtil::toLower(host);
        auto ends_with = [&host](const std::string& tail)
        {
            return host == tail
                || (host.size() > tail.size() + 1
                    && host.compare(host.size() - tail.size() - 1, std::string::npos, "." + tail) == 0);
        };
        return ends_with("secondlife.com") || ends_with("lindenlab.com");
    }
}

LLFloaterDestinations::LLFloaterDestinations(const LLSD& key)
    :   LLFloater(key)
{
}

LLFloaterDestinations::~LLFloaterDestinations()
{
}

bool LLFloaterDestinations::postBuild()
{
    mBrowser = getChild<LLMediaCtrl>("destination_guide_contents");
    // [S24] cached: draw() and the mouse handlers use it every time
    if (KVDestinationsView* view = findChild<KVDestinationsView>("destinations_view")) { mView = view->getHandle(); }
    // [S24] the window shows its own "did not load" state, so no error page is asked for
    goHome();
    mFreshlyBuilt = true;

    mBrowser->addObserver(this);
    return true;
}

KVDestinationsView* LLFloaterDestinations::guideView() const
{
    return static_cast<KVDestinationsView*>(mView.get());
}

std::string LLFloaterDestinations::guideBase() const
{
    const std::string url = gSavedSettings.getString("DestinationGuideURL");
    const size_t at = url.find("/destinations/");
    return at == std::string::npos ? std::string() : url.substr(0, at + 14);
}

std::string LLFloaterDestinations::startUrl() const
{
    const std::string own = gSavedSettings.getString("KVDestinationStartPage");
    // a start page chosen for another guide (another grid) is not used
    if (!own.empty() && !guideBase().empty() && own.find(guideBase()) == 0) { return own; }
    return gSavedSettings.getString("DestinationGuideURL");
}

void LLFloaterDestinations::navigate(const std::string& url)
{
    mState = KVD_LOADING;
    mLoadTimer.reset();
    mBrowser->setVisible(true);
    mBrowser->navigateTo(url, std::string{HTTP_CONTENT_TEXT_HTML});
}

void LLFloaterDestinations::goHome()
{
    navigate(startUrl());

    // If cookie is there, will set it now. Otherwise will have to wait for login completion
    // which will also update destinations instance if it already exists.
    LLViewerMedia::getInstance()->getOpenIDCookie(mBrowser);
}

void LLFloaterDestinations::goPath(const std::string& path)
{
    const std::string base = guideBase();
    if (base.empty()) { return; }
    navigate(path.empty() ? base.substr(0, base.size() - 1) + "?ctx=viewer" : base + path + "?ctx=viewer");
}

void LLFloaterDestinations::back() { mBrowser->navigateBack(); }
void LLFloaterDestinations::forward() { mBrowser->navigateForward(); }
void LLFloaterDestinations::reload() { navigate(currentUrl()); }

std::string LLFloaterDestinations::currentUrl() const
{
    const std::string url = mBrowser ? mBrowser->getCurrentNavUrl() : std::string();
    return url.empty() ? startUrl() : url;
}

void LLFloaterDestinations::openOutside() { LLWeb::loadURLExternal(currentUrl()); }

void LLFloaterDestinations::copyLink()
{
    const LLWString wide = utf8str_to_wstring(currentUrl());
    LLClipboard::instance().copyToClipboard(wide, 0, static_cast<S32>(wide.size()));
}

bool LLFloaterDestinations::guidePath(std::string& path) const
{
    std::string url = currentUrl();
    const size_t query = url.find_first_of("?#");
    if (query != std::string::npos) { url.erase(query); }
    while (!url.empty() && url.back() == '/') { url.pop_back(); }
    const std::string base = guideBase();
    if (base.empty()) { return false; }
    if (url == base.substr(0, base.size() - 1)) { path.clear(); return true; }
    if (url.find(base) != 0) { return false; }
    path = url.substr(base.size());
    return true;
}

bool LLFloaterDestinations::canPin() const
{
    return !guideBase().empty() && currentUrl().find(guideBase()) == 0;
}

bool LLFloaterDestinations::isStartPage() const
{
    return currentUrl() == startUrl();
}

void LLFloaterDestinations::pinStartPage()
{
    if (canPin()) { gSavedSettings.setString("KVDestinationStartPage", currentUrl()); }
}

void LLFloaterDestinations::onOpen(const LLSD& key)
{
    if (KVDestinationsView* view = guideView()) { view->closeList(); }
    // The first open already loaded the guide in postBuild(); every later open
    // starts from the guide again, so a page the user wandered off to is not
    // left behind.
    if (mFreshlyBuilt)
    {
        mFreshlyBuilt = false;
        return;
    }
    goHome();
}

void LLFloaterDestinations::draw()
{
    // popping out hides the window here, which tells the web page it is not seen: tell it that it still is
    const bool popped = LLFloaterPopoutManager::isPoppedOut("destinations");
    if (popped != mWasPopped)
    {
        mWasPopped = popped;
        if (popped && mBrowser) { mBrowser->onVisibilityChange(true); }
    }
    // a page that gives no word of finishing is not left "loading"
    if (mState == KVD_LOADING && mLoadTimer.getElapsedTimeF32() > 30.f) { mState = KVD_READY; }
    LLFloater::draw();
    if (KVDestinationsView* view = guideView()) { view->drawOverlay(); }
}

bool LLFloaterDestinations::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (KVDestinationsView* view = guideView())
    {
        if (view->overlayMouseDown(x, y)) { return true; }
    }
    return LLFloater::handleMouseDown(x, y, mask);
}

bool LLFloaterDestinations::handleHover(S32 x, S32 y, MASK mask)
{
    if (KVDestinationsView* view = guideView()) { view->overlayHover(x, y); }
    return LLFloater::handleHover(x, y, mask);
}

void LLFloaterDestinations::handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event)
{
    if (event == MEDIA_EVENT_NAVIGATE_BEGIN)
    {
        const std::string url = self->getNavigateURI();
        // The guide's own error page, its configured home URL and pages with no host
        // (about:blank, data:) are never bounced to the external browser
        const bool internal = url.empty()
            || url == gSavedSettings.getString("DestinationGuideURL")
            || LLURI(url).hostName().empty();
        if (!internal && !isGuideHost(url))
        {
            // not part of the guide: open it outside and stay on the guide
            mBrowser->navigateStop();
            LLWeb::loadURLExternal(url);
            if (mBrowser->canNavigateBack())
            {
                mBrowser->navigateBack();
            }
            else
            {
                goHome();
            }
            return;
        }
        mState = KVD_LOADING;
        mLoadTimer.reset();
        mCanBack = self->getHistoryBackAvailable();
        mCanForward = self->getHistoryForwardAvailable();
    }
    else if (event == MEDIA_EVENT_NAVIGATE_COMPLETE)
    {
        if (mState == KVD_LOADING) { mState = KVD_READY; }
        mCanBack = self->getHistoryBackAvailable();
        mCanForward = self->getHistoryForwardAvailable();
    }
    else if (event == MEDIA_EVENT_NAVIGATE_ERROR_PAGE || event == MEDIA_EVENT_PLUGIN_FAILED || event == MEDIA_EVENT_PLUGIN_FAILED_LAUNCH)
    {
        mState = KVD_FAILED;
    }
}

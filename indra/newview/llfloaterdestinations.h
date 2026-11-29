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

#ifndef LL_FLOATER_DESTINATIONS_H
#define LL_FLOATER_DESTINATIONS_H

#include "llfloater.h"
#include "llviewermediaobserver.h"
#include "llframetimer.h"

class KVDestinationsView;
class LLMediaCtrl;

// [S24] what the page in the frame is doing
enum KVDestinationsState { KVD_LOADING, KVD_READY, KVD_FAILED };

class LLFloaterDestinations:
    public LLFloater,
    public LLViewerMediaObserver
{
    friend class LLFloaterReg;
public:
    // [S24] what the S24 frame (kvdestinations.cpp) asks of the window
    void goHome();
    void goPath(const std::string& path);   // a category of the guide, "" for all destinations
    void back();
    void forward();
    void reload();
    void openOutside();
    void copyLink();
    void pinStartPage();
    std::string currentUrl() const;
    bool canBack() const { return mCanBack; }
    bool canForward() const { return mCanForward; }
    bool canPin() const;
    bool isStartPage() const;
    bool hasShortcuts() const { return !guideBase().empty(); }
    bool guidePath(std::string& path) const; // the category showing, false when the page is not one of the guide's
    KVDestinationsState pageState() const { return mState; }

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;

private:
    LLFloaterDestinations(const LLSD& key);
    ~LLFloaterDestinations();
    bool postBuild() override;
    void onOpen(const LLSD& key) override;

    // inherited from LLViewerMediaObserver
    void handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event) override;

    std::string guideBase() const;          // ".../destinations/" of the configured guide, "" if it has no such part
    std::string startUrl() const;
    void navigate(const std::string& url);
    KVDestinationsView* guideView() const;

    LLMediaCtrl* mBrowser = nullptr;
    LLHandle<LLView> mView;                 // [S24] the frame view, found once in postBuild()
    bool mFreshlyBuilt = false;
    bool mCanBack = false;
    bool mCanForward = false;
    bool mWasPopped = false;
    KVDestinationsState mState = KVD_LOADING;
    LLFrameTimer mLoadTimer;
};

#endif

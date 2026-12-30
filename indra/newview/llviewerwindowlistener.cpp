/**
 * @file   llviewerwindowlistener.cpp
 * @author Nat Goodspeed
 * @date   2009-06-30
 * @brief  Implementation for llviewerwindowlistener.
 * 
 * $LicenseInfo:firstyear=2009&license=viewerlgpl$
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

// Precompiled header
#include "llviewerprecompiledheaders.h"
// associated header
#include "llviewerwindowlistener.h"
// STL headers
#include <map>
// std headers
// external library headers
// other Linden headers
#include "llviewerwindow.h"
#include "llappviewer.h"
#include "llmeshrepository.h"
#include "lltexturefetch.h"
#include "llviewerobjectlist.h"
#include "llviewertexturelist.h"
#include "llvoavatar.h"

// [LL] what is still loading, so a script knows when to take its picture. Under the name scripts use
class LLLoadingListener : public LLEventAPI
{
public:
    LLLoadingListener() : LLEventAPI("LLStats", "What the viewer is still loading")
    {
        add("getLoadingCounts",
            "Post on [\"reply\"]: [\"textures_loading\"] requests in flight, [\"textures_pending\"] textures in view\n"
            "below the detail they need, [\"avatars_loading\"] visible clouds, [\"meshes\"], [\"skins\"],\n"
            "[\"objects\"] and [\"frame\"]. The scene has loaded when the pending, avatar, mesh and skin\n"
            "counts stay at zero for a few seconds and the object count stops rising.",
            &LLLoadingListener::getLoadingCounts,
            llsd::map("reply", LLSD()));
    }

private:
    void getLoadingCounts(const LLSD& event) const
    {
        S32 meshes = 0;
        S32 skins = 0;
        if (gMeshRepo.mMeshMutex)
        {
            LLMutexLock lock(gMeshRepo.mMeshMutex);
            for (const auto& lod : gMeshRepo.mLoadingMeshes) { meshes += (S32)lod.size(); }
            skins = (S32)gMeshRepo.mLoadingSkins.size();
        }

        // counted by texture, not by request: a texture can want more before it has asked
        S32 pending = 0;
        for (const LLPointer<LLViewerFetchedTexture>& entry : gTextureList)
        {
            LLViewerFetchedTexture* image = entry.get();
            const S32 boost = image->getBoostLevel();
            const bool interface_art = boost == DXTextureBase::BOOST_ICON || boost == DXTextureBase::BOOST_THUMBNAIL
                || boost == DXTextureBase::BOOST_UI || boost == DXTextureBase::BOOST_PREVIEW
                || boost == DXTextureBase::BOOST_MAP || boost == DXTextureBase::BOOST_MAP_VISIBLE;
            if (interface_art || image->isMissingAsset() || image->getMaxVirtualSize() <= 0.f || image->getFTType() == FTT_MAP_TILE)
            {
                continue;
            }
            const S32 desired = image->getDesiredDiscardLevel();
            const S32 current = image->getDiscardLevel(); // -1 = no data yet
            if (desired <= MAX_DISCARD_LEVEL && (current < 0 || current > desired)) { ++pending; }
        }

        // only avatars in view: the loading state of the others is not updated
        S32 avatars = 0;
        for (LLCharacter* character : LLCharacter::sInstances)
        {
            LLVOAvatar* avatar = (LLVOAvatar*)character;
            if (!avatar->isDead() && !avatar->isUIAvatar() && !avatar->isControlAvatar() && avatar->isVisible() && !avatar->isFullyLoaded())
            {
                ++avatars;
            }
        }

        LLSD reply;
        reply["textures_loading"] = LLAppViewer::getTextureFetch()->getNumRequests();
        reply["textures_pending"] = pending;
        reply["avatars_loading"] = avatars;
        reply["meshes"] = meshes;
        reply["skins"] = skins;
        reply["objects"] = gObjectList.getNumObjects();
        reply["frame"] = (LLSD::Integer)gFrameCount;
        sendReply(reply, event);
    }
};

LLViewerWindowListener::LLViewerWindowListener(LLViewerWindow* llviewerwindow):
    LLEventAPI("LLViewerWindow",
               "LLViewerWindow listener to (e.g.) save a screenshot"),
    mViewerWindow(llviewerwindow),
    mLoading(std::make_unique<LLLoadingListener>())
{
    // add() every method we want to be able to invoke via this event API.
    LLSD saveSnapshotArgs;
    saveSnapshotArgs["filename"] = LLSD::String();
    saveSnapshotArgs["reply"] = LLSD::String();
    // The following are optional, so don't build them into required prototype.
//  saveSnapshotArgs["width"] = LLSD::Integer();
//  saveSnapshotArgs["height"] = LLSD::Integer();
//  saveSnapshotArgs["showui"] = LLSD::Boolean();
//  saveSnapshotArgs["showhud"] = LLSD::Boolean();
//  saveSnapshotArgs["rebuild"] = LLSD::Boolean();
//  saveSnapshotArgs["type"] = LLSD::String();
    add("saveSnapshot",
        "Save screenshot: [\"filename\"], [\"width\"], [\"height\"], [\"showui\"], [\"showhud\"], [\"rebuild\"]\n"
        "Post on [\"reply\"] an event containing [\"ok\"]",
        &LLViewerWindowListener::saveSnapshot,
        saveSnapshotArgs);
    add("requestReshape",
        "Resize the window: [\"w\"], [\"h\"]",
        &LLViewerWindowListener::requestReshape);
}

LLViewerWindowListener::~LLViewerWindowListener() = default;

void LLViewerWindowListener::saveSnapshot(const LLSD& event) const
{
    // Our add() call should ensure that the incoming LLSD does in fact
    // contain our required arguments. Deal with the optional ones.
    S32 width (mViewerWindow->getWindowWidthRaw());
    S32 height(mViewerWindow->getWindowHeightRaw());
    if (event.has("width"))
        width = event["width"].asInteger();
    if (event.has("height"))
        height = event["height"].asInteger();
    // showui defaults to true, requiring special treatment
    bool showui = true;
    if (event.has("showui"))
        showui = event["showui"].asBoolean();
    bool showhud = true;
    if (event.has("showhud"))
        showhud = event["showhud"].asBoolean();
    bool rebuild(event["rebuild"]); // defaults to false
    bool ok = mViewerWindow->saveSnapshot(event["filename"], width, height, showui, showhud, rebuild, true /*L$ Balance*/);
    sendReply(LLSDMap("ok", ok), event);
}

void LLViewerWindowListener::requestReshape(LLSD const & event_data) const
{
	if(event_data.has("w") && event_data.has("h"))
	{
		mViewerWindow->reshape(event_data["w"].asInteger(), event_data["h"].asInteger());
	}
}

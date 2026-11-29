/**
 * @file llnetmap.h
 * @brief A little map of the world with network information
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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

#ifndef LL_LLNETMAP_H
#define LL_LLNETMAP_H

#include "llmath.h"
#include "lluictrl.h"
#include "v3math.h"
#include "v3dmath.h"
#include "v4color.h"
#include "llpointer.h"
#include "llcoord.h"
#include "llrect.h"

#include <map>
#include <vector>

class LLColor4U;
class LLImageRaw;
class LLViewerTexture;
class LLFloaterMap;
class LLMenuGL;

class LLNetMap : public LLUICtrl
{
public:
    struct Params
    :   public LLInitParam::Block<Params, LLUICtrl::Params>
    {
        Optional<LLUIColor> bg_color;

        Params()
        :   bg_color("bg_color")
        {}
    };

protected:
    LLNetMap (const Params & p);
    friend class LLUICtrlFactory;
    friend class LLFloaterMap;

public:
    virtual ~LLNetMap();

    static const F32 MAP_SCALE_MIN;
    static const F32 MAP_SCALE_FAR;
    static const F32 MAP_SCALE_MEDIUM;
    static const F32 MAP_SCALE_CLOSE;
    static const F32 MAP_SCALE_VERY_CLOSE;
    static const F32 MAP_SCALE_MAX;

    /*virtual*/ void    draw();
    /*virtual*/ bool    handleScrollWheel(S32 x, S32 y, S32 clicks);
    /*virtual*/ bool    handleMouseDown(S32 x, S32 y, MASK mask);
    /*virtual*/ bool    handleMouseUp(S32 x, S32 y, MASK mask);
    /*virtual*/ bool    handleHover( S32 x, S32 y, MASK mask );
    /*virtual*/ bool    handleToolTip( S32 x, S32 y, MASK mask);
    /*virtual*/ void    reshape(S32 width, S32 height, bool called_from_parent = true);

    /*virtual*/ bool    postBuild();
    /*virtual*/ bool    handleRightMouseDown( S32 x, S32 y, MASK mask );
    /*virtual*/ bool    handleClick(S32 x, S32 y, MASK mask);
    /*virtual*/ bool    handleDoubleClick( S32 x, S32 y, MASK mask );
    /*virtual*/ void    onMouseLeave(S32 x, S32 y, MASK mask);

    void            setScale(F32 scale);
    // S24 : the floater turns on the buttons, the compass ring, the position line and the settings drawer; the People window's map has none
    void            setShowControls(bool on) { mShowControls = on; }
    F32             getScale() const { return mScale; }

    // S24 : the S24 People window sits the map beside its list: the dot under the pointer, the one the list has under its
    // pointer, and a click on a dot are shared with it
    typedef std::function<void(const LLUUID&)> agent_callback_t;
    const LLUUID&   getClosestAgentToCursor() const { return mClosestAgentToCursor; }
    void            setHoverAgent(const LLUUID& id) { mHoverAgent = id; }
    void            setAgentClickedCallback(agent_callback_t cb) { mAgentClicked = cb; }
    // the distance between two range rings, in metres, for a map that shows pixels_per_meter
    static F32      getRingStep(F32 pixels_per_meter);

    void            setToolTipMsg(const std::string& msg) { mToolTipMsg = msg; }
    void            setParcelNameMsg(const std::string& msg) { mParcelNameMsg = msg; }
    void            setParcelSalePriceMsg(const std::string& msg) { mParcelSalePriceMsg = msg; }
    void            setParcelSaleAreaMsg(const std::string& msg) { mParcelSaleAreaMsg = msg; }
    void            setParcelOwnerMsg(const std::string& msg) { mParcelOwnerMsg = msg; }
    void            setRegionNameMsg(const std::string& msg) { mRegionNameMsg = msg; }
    void            setToolTipHintMsg(const std::string& msg) { mToolTipHintMsg = msg; }
    void            setAltToolTipHintMsg(const std::string& msg) { mAltToolTipHintMsg = msg; }

    void            renderScaledPointGlobal( const LLVector3d& pos, const LLColor4U &color, F32 radius );

private:
    const LLVector3d& getObjectImageCenterGlobal()  { return mObjectImageCenterGlobal; }
    void            renderPoint(const LLVector3 &pos, const LLColor4U &color,
                                S32 diameter, S32 relative_height = 0);

    LLVector3       globalPosToView(const LLVector3d& global_pos);
    LLVector3d      viewPosToGlobal(S32 x,S32 y);

    void            drawTracking( const LLVector3d& pos_global,
                                  const LLColor4& color,
                                  bool draw_arrow = true);
    bool            isMouseOnPopupMenu();
    void            updateAboutLandPopupButton();
    bool            handleToolTipAgent(const LLUUID& avatar_id);
    static void     showAvatarInspector(const LLUUID& avatar_id);

    void            createObjectImage();

    F32             getScaleForName(std::string scale_name);
    static bool     outsideSlop(S32 x, S32 y, S32 start_x, S32 start_y, S32 slop);

private:
    bool            mUpdateNow;

    LLUIColor       mBackgroundColor;

    F32             mScale;                 // Size of a region in pixels
    F32             mPixelsPerMeter;        // world meters to map pixels
    F32             mObjectMapTPM;          // texels per meter on map
    F32             mObjectMapPixels;       // Width of object map in pixels
    F32             mDotRadius;             // Size of avatar markers

    bool            mPanning; // map is being dragged
    bool            mCentering = false; // map is being re-centered around the agent (S24 : was uninitialised)
    LLVector2       mCurPan;
    LLVector2       mStartPan; // pan offset at start of drag
    LLVector3d      mPopupWorldPos; // world position picked under mouse when context menu is opened
    LLCoordYUp       mMouseDown; // pointer position at start of drag

    LLVector3d      mObjectImageCenterGlobal;
    LLPointer<LLImageRaw> mObjectRawImagep;
    U8* mObjectRawData = nullptr; // S24 : raw data pointer, valid only while draw() holds the image lock for the object pass
    LLPointer<LLViewerTexture>  mObjectImagep;

    LLUUID          mClosestAgentToCursor;
    LLUUID          mHoverAgent;
    agent_callback_t mAgentClicked;
    LLUUID          mClosestAgentAtLastRightClick;

    // S24 : the avatars drawn on the map, rebuilt every frame in draw(); kept as members so their capacity is
    // reused instead of five vectors being allocated again each frame
    struct MapAvatar
    {
        LLUUID id;
        LLVector3d position;
        bool is_friend;
    };
    uuid_vec_t                  mAvatarIdsScratch;
    std::vector<LLVector3d>     mAvatarPositionsScratch;
    std::vector<MapAvatar>      mMapAvatars;

    std::string     mToolTipMsg;
    std::string     mParcelNameMsg;
    std::string     mParcelSalePriceMsg;
    std::string     mParcelSaleAreaMsg;
    std::string     mParcelOwnerMsg;
    std::string     mRegionNameMsg;
    std::string     mToolTipHintMsg;
    std::string     mAltToolTipHintMsg;

public:
    void            setSelected(uuid_vec_t uuids) { gmSelected=uuids; };

private:
    bool isZoomChecked(const LLSD& userdata);
    void setZoom(const LLSD& userdata);
    void handleStopTracking(const LLSD& userdata);
    void activateCenterMap(const LLSD& userdata);
    bool isMapOrientationChecked(const LLSD& userdata);
    void setMapOrientation(const LLSD& userdata);
    void popupShowAboutLand(const LLSD& userdata);

    LLHandle<LLView> mPopupMenuHandle;
    uuid_vec_t      gmSelected;

    // S24 : the tilted view, the radar sweep and the controls over the map
    struct Chip
    {
        LLRect rect;
        S32 id = 0;
    };
    void            drawChrome(F32 tilt_k, const LLColor4& accent, S32 nearby);
    void            drawSweep(F32 ctr_x, F32 ctr_y, F32 tilt_k, const LLColor4& accent);
    bool            handleChip(S32 x, S32 y);
    F32             mapTiltSquash() const;
    F32             mapRotation() const;
    F32             mapTiltLift() const;
    F64             mLastDrawTime = 0.0;
    // text is queued while the map is drawn (its matrices are the map's own) and rendered once they are restored
    void            queueText(const std::string& text, S32 offset, F32 x, F32 y, const LLColor4& color, S32 halign, S32 valign);
    struct QText
    {
        std::string text;
        S32 x = 0;
        S32 y = 0;
        LLColor4 color;
        S32 halign = 0;
        S32 valign = 0;
    };
    std::vector<QText> mQueuedText;
    void            chipAction(S32 id);

    bool            mShowControls = false;
    bool            mDrawerOpen = false;
    bool            mInside = false;
    S32             mMouseX = -1;
    S32             mMouseY = -1;
    F32             mChromeAlpha = 0.f;
    F32             mSweepAngle = 0.f;
    std::map<LLUUID, F32> mPulse;
    std::vector<Chip> mChips;
    F64             mLastDownTime = -10.0;
    S32             mLastDownX = 0;
    S32             mLastDownY = 0;
};


#endif

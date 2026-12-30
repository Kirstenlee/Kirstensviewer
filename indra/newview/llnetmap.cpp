/**
 * @file llnetmap.cpp
 * @author James Cook
 * @brief Display of surrounding regions, objects, and agents.
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2001-2010, Linden Research, Inc.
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

#include "llnetmap.h"
#include <functional>
#include <optional>
#include "kvuidraw.h"
#include "kvpalette.h"
#include "DXFont.h"
#include "lltimer.h"

// Library includes (should move below)
#include "indra_constants.h"
#include "llavatarnamecache.h"
#include "krlvname.h" // KRLV_TOUCHPOINT: @shownames / @shownearby minimap tooltip
#include "llmath.h"
#include "llfloaterreg.h"
#include "llfloaterpopout.h"
#include "llfocusmgr.h"
#include "lllocalcliprect.h"
#include "DXRender.h"
#include "llresmgr.h"
#include "llui.h"
#include "lltooltip.h"


// Viewer includes
#include "llagent.h"
#include "llagentcamera.h"
#include "llappviewer.h" // for gDisconnected
#include "llavataractions.h"
#include "llcallingcard.h" // LLAvatarTracker
#include "llfloaterland.h"
#include "llfloaterworldmap.h"
#include "llparcel.h"
#include "lltracker.h"
#include "llsurface.h"
#include "llurlmatch.h"
#include "llurlregistry.h"
#include "llviewercamera.h"
#include "llviewercontrol.h"
#include "llviewerparcelmgr.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewermenu.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llworld.h"
#include "llworldmapview.h"     // shared draw code

static LLDefaultChildRegistry::Register<LLNetMap> r1("net_map");

constexpr F32 LLNetMap::MAP_SCALE_MIN = 32;
constexpr F32 LLNetMap::MAP_SCALE_FAR = 32;
constexpr F32 LLNetMap::MAP_SCALE_MEDIUM = 128;
constexpr F32 LLNetMap::MAP_SCALE_CLOSE = 256;
constexpr F32 LLNetMap::MAP_SCALE_VERY_CLOSE = 1024;
constexpr F32 LLNetMap::MAP_SCALE_MAX = 4096;

constexpr F32 MAP_SCALE_ZOOM_FACTOR = 1.04f; // Zoom in factor per click of scroll wheel (4%)

namespace
{
    // S24 : the tilt of the map in degrees (0 is the flat map), and what it does to a distance up the screen and to the height of a pin
    F32 tiltRadians() { return llclamp(gSavedSettings.getF32("MiniMapTilt"), 0.f, 60.f) * DEG_TO_RAD; }
    F32 tiltSquash() { return cosf(tiltRadians()); }
    F32 tiltLift() { return sinf(tiltRadians()); }

    enum ChipId
    {
        C_TILT = 1, C_ZIN, C_ZOUT, C_ORIENT, C_DRAWER, C_DRAWERBG,
        C_TILT_FLAT = 20, C_TILT_LOW, C_TILT_ISO,
        C_PARCELS = 30, C_CONE, C_RINGS, C_NAMES, C_SWEEP, C_ROT, C_DISP
    };

    // the ground shadow of someone above or below you and the stem to where they are
    void drawPin(F32 x, F32 y, F32 lift, const LLColor4& color, F32 k)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        gDX.pushMatrix();
        gDX.translatef(x, y, 0.f);
        gDX.scalef(1.f, 0.5f * std::max(0.4f, k), 1.f);
        kvui::fillCircle(0.f, 0.f, 3.4f, LLColor4(0.f, 0.f, 0.f, 0.45f), 12);
        gDX.popMatrix();
        if (fabsf(lift) > 2.f)
        {
            dx_line_2d((S32)x, (S32)y, (S32)x, (S32)(y + lift), kvui::withAlpha(color, 0.55f));
        }
    }
}
constexpr F32 MIN_DOT_RADIUS = 3.5f;
constexpr F32 DOT_SCALE = 0.75f;
constexpr F32 MIN_PICK_SCALE = 2.f;
constexpr S32 MOUSE_DRAG_SLOP = 2;      // How far the mouse needs to move before we think it's a drag

constexpr F64 COARSEUPDATE_MAX_Z = 1020.0f;

LLNetMap::LLNetMap (const Params & p)
:   LLUICtrl (p),
    mBackgroundColor (p.bg_color()),
    mScale( MAP_SCALE_MEDIUM ),
    mPixelsPerMeter( MAP_SCALE_MEDIUM / REGION_WIDTH_METERS ),
    mObjectMapTPM(0.f),
    mObjectMapPixels(0.f),
    mCurPan(0.f, 0.f),
    mStartPan(0.f, 0.f),
    mPopupWorldPos(0.f, 0.f, 0.f),
    mMouseDown(0, 0),
    mPanning(false),
    mUpdateNow(false),
    mObjectImageCenterGlobal( gAgentCamera.getCameraPositionGlobal() ),
    mObjectRawImagep(),
    mObjectImagep(),
    mClosestAgentToCursor(),
    mClosestAgentAtLastRightClick(),
    mToolTipMsg()
{
    mScale = gSavedSettings.getF32("MiniMapScale");
    if (gAgent.isFirstLogin())
    {
        // *HACK: On first run, set this to false for new users, otherwise the
        // default is true to maintain consistent experience for existing
        // users.
        gSavedSettings.setBOOL("MiniMapRotate", false);
    }
    mPixelsPerMeter = mScale / REGION_WIDTH_METERS;
    mDotRadius = llmax(DOT_SCALE * mPixelsPerMeter, MIN_DOT_RADIUS);
}

LLNetMap::~LLNetMap()
{
    auto menu = static_cast<LLMenuGL*>(mPopupMenuHandle.get());
    if (menu)
    {
        menu->die();
        mPopupMenuHandle.markDead();
    }
}

bool LLNetMap::postBuild()
{
    LLUICtrl::CommitCallbackRegistry::ScopedRegistrar commitRegistrar;
    LLUICtrl::EnableCallbackRegistry::ScopedRegistrar enableRegistrar;

    enableRegistrar.add("Minimap.Zoom.Check", boost::bind(&LLNetMap::isZoomChecked, this, _2));
    commitRegistrar.add("Minimap.Zoom.Set", boost::bind(&LLNetMap::setZoom, this, _2));
    commitRegistrar.add("Minimap.Tracker", boost::bind(&LLNetMap::handleStopTracking, this, _2));
    commitRegistrar.add("Minimap.Center.Activate", boost::bind(&LLNetMap::activateCenterMap, this, _2));
    enableRegistrar.add("Minimap.MapOrientation.Check", boost::bind(&LLNetMap::isMapOrientationChecked, this, _2));
    commitRegistrar.add("Minimap.MapOrientation.Set", boost::bind(&LLNetMap::setMapOrientation, this, _2));
    commitRegistrar.add("Minimap.AboutLand", boost::bind(&LLNetMap::popupShowAboutLand, this, _2));

    LLMenuGL* menu = LLUICtrlFactory::getInstance()->createFromFile<LLMenuGL>("menu_mini_map.xml", gMenuHolder, LLViewerMenuHolderGL::child_registry_t::instance());
    mPopupMenuHandle = menu->getHandle();
    menu->setItemEnabled("Re-center map", false);
    return true;
}

// static
F32 LLNetMap::getRingStep(F32 pixels_per_meter)
{
    static const F32 steps[] = { 5.f, 10.f, 20.f, 25.f, 50.f, 100.f, 200.f, 250.f, 500.f, 1000.f, 2000.f };
    for (F32 s : steps) { if (s * pixels_per_meter >= 56.f) { return s; } }
    return steps[10];
}

void LLNetMap::setScale( F32 scale )
{
    scale = llclamp(scale, MAP_SCALE_MIN, MAP_SCALE_MAX);
    mCurPan *= scale / mScale;
    mScale = scale;

    if (mObjectImagep.notNull())
    {
        F32 width = (F32)(getRect().getWidth());
        F32 height = (F32)(getRect().getHeight());
        F32 diameter = sqrt(width * width + height * height);
        F32 region_widths = diameter / mScale;
        F32 meters = region_widths * LLWorld::getInstance()->getRegionWidthInMeters();
        F32 num_pixels = (F32)mObjectImagep->getWidth();
        mObjectMapTPM = num_pixels / meters;
        mObjectMapPixels = diameter;
    }

    mPixelsPerMeter = mScale / REGION_WIDTH_METERS;
    mDotRadius = llmax(DOT_SCALE * mPixelsPerMeter, MIN_DOT_RADIUS);

    gSavedSettings.setF32("MiniMapScale", mScale);

    mUpdateNow = true;
}


///////////////////////////////////////////////////////////////////////////////////

void LLNetMap::draw()
{
    if (!LLWorld::instanceExists())
    {
        return;
    }
    static LLFrameTimer map_timer;
    static LLUIColor map_avatar_color = LLUIColorTable::instance().getColor("MapAvatarColor", LLColor4::white);
    static LLUIColor map_avatar_friend_color = LLUIColorTable::instance().getColor("MapAvatarFriendColor", LLColor4::white);
    static LLUIColor map_track_color = LLUIColorTable::instance().getColor("MapTrackColor", LLColor4::white);
    //static LLUIColor map_track_disabled_color = LLUIColorTable::instance().getColor("MapTrackDisabledColor", LLColor4::white);
    static LLUIColor map_frustum_color = LLUIColorTable::instance().getColor("MapFrustumColor", LLColor4::white);
    static LLUIColor map_parcel_outline_color = LLUIColorTable::instance().getColor("MapParcelOutlineColor", LLColor4(LLColor3(LLColor4::yellow), 0.5f));

    // S24 : the map takes the colour scheme: tinted land, a dark ground, accent dots for friends and parcel lines
    static LLUICachedControl<bool> map_tinted("MiniMapTint", true);
    static LLUICachedControl<bool> map_rings("MiniMapRangeRings", true);
    // S24 : the cone, the sweep and the tilt belong to the Mini Map; the map in the People window is the plain map
    const bool map_cone = !mShowControls || gSavedSettings.getBOOL("MiniMapCone");
    const bool map_sweep = mShowControls && gSavedSettings.getBOOL("MiniMapSweep");
    const bool map_names = gSavedSettings.getBOOL("MiniMapNames");
    // each map keeps its own clock: one shared by two maps gave the second map to draw a frame time of nothing, so its sweep stood still
    const F64 draw_now = LLTimer::getElapsedSeconds();
    const F32 frame_dt = llclamp((F32)(draw_now - mLastDrawTime), 0.f, 0.1f);
    mLastDrawTime = draw_now;
    LLColor4 theme_accent;
    LLColor4 theme_other;
    kvui::themeColors(kvui::windowTheme(this), theme_accent, theme_other);
    const LLColor4 land_tint = kvui::mix(LLColor4(0.30f, 0.30f, 0.30f, 1.f), theme_accent, 0.55f);

    if (mObjectImagep.isNull())
    {
        createObjectImage();
    }

    static LLUICachedControl<bool> auto_center("MiniMapAutoCenter", true);
    bool auto_centering = auto_center && !mPanning;
    mCentering = mCentering && !mPanning;

    if (auto_centering || mCentering)
    {
        mCurPan = lerp(mCurPan, LLVector2(0.0f, 0.0f) , LLSmoothInterpolation::getInterpolant(0.1f));
    }
    bool centered = abs(mCurPan.mV[VX]) < 0.5f && abs(mCurPan.mV[VY]) < 0.5f;
    if (centered)
    {
        mCurPan.mV[0] = 0.0f;
        mCurPan.mV[1] = 0.0f;
        mCentering = false;
    }

    auto menu = static_cast<LLMenuGL*>(mPopupMenuHandle.get());
    if (menu)
    {
        bool can_recenter_map = !(centered || mCentering || auto_centering);
        menu->setItemEnabled("Re-center map", can_recenter_map);
    }
    updateAboutLandPopupButton();

    // Prepare a scissor region
    F32 rotation = 0;

    gDX.pushMatrix();
    gDX.pushUIMatrix();

    LLVector3 offset = gDX.getUITranslation();
    LLVector3 scale = gDX.getUIScale();

    gDX.loadIdentity();
    gDX.loadUIIdentity();

    gDX.scalef(scale.mV[0], scale.mV[1], scale.mV[2]);
    gDX.translatef(offset.mV[0], offset.mV[1], offset.mV[2]);

    {
        LLLocalClipRect clip(getLocalRect());
        {
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

            gDX.matrixMode(DXRender::MM_MODELVIEW);

            // Draw background rectangle
            LLColor4 background_color = map_tinted ? kvui::mix(LLColor4(0.f, 0.f, 0.f, 1.f), theme_accent, 0.07f) : mBackgroundColor.get();
            // [S24] a light theme: the empty map is a shade of its ground, not black
            if (kvpalette::light())
            {
                const LLColor4 ground = kvtheme::stillColor(kvtheme::R_GROUND);
                background_color = kvui::mix(LLColor4(ground.mV[0] * 0.86f, ground.mV[1] * 0.86f, ground.mV[2] * 0.86f, 1.f), theme_accent, 0.08f);
            }
            gDX.color4fv( background_color.mV );
            dx_rect_2d(0, getRect().getHeight(), getRect().getWidth(), 0);
        }

        // region 0,0 is in the middle
        S32 center_sw_left = getRect().getWidth() / 2 + llfloor(mCurPan.mV[VX]);
        S32 center_sw_bottom = getRect().getHeight() / 2 + llfloor(mCurPan.mV[VY]);

        gDX.pushMatrix();

        gDX.translatef( (F32) center_sw_left, (F32) center_sw_bottom, 0.f);

        // rotate subsequent draws to the map's turn: the agent's heading when the camera is up, and the isometric quarter turn
        rotation = mapRotation();
        if (rotation != 0.f)
        {
            gDX.rotatef( rotation * RAD_TO_DEG, 0.f, 0.f, 1.f);
        }
        // S24 : the tilt lays the map down: what is drawn from here on is squashed up the screen
        const F32 tilt_k = mapTiltSquash();
        const F32 tilt_lift = mapTiltLift();
        gDX.scalef(1.f, tilt_k, 1.f);

        // figure out where agent is
        const S32 region_width = ll_round(LLWorld::getInstance()->getRegionWidthInMeters());
        const F32 scale_pixels_per_meter = mScale / region_width;

        for (LLWorld::region_list_t::const_iterator iter = LLWorld::getInstance()->getRegionList().begin();
             iter != LLWorld::getInstance()->getRegionList().end(); ++iter)
        {
            LLViewerRegion* regionp = *iter;
            // Find x and y position relative to camera's center.
            LLVector3 origin_agent = regionp->getOriginAgent();
            LLVector3 rel_region_pos = origin_agent - gAgentCamera.getCameraPositionAgent();
            F32 relative_x = rel_region_pos.mV[0] * scale_pixels_per_meter;
            F32 relative_y = rel_region_pos.mV[1] * scale_pixels_per_meter;

            // background region rectangle
            F32 bottom =    relative_y;
            F32 left =      relative_x;
            F32 top =       bottom + mScale ;
            F32 right =     left + mScale ;

            const F32 land_shade = regionp == gAgent.getRegion() ? 1.f : 0.8f;
            if (map_tinted)
            {
                gDX.color4f(land_tint.mV[0] * land_shade, land_tint.mV[1] * land_shade, land_tint.mV[2] * land_shade, 1.f);
            }
            else
            {
                gDX.color4f(land_shade, land_shade, land_shade, 1.f);
            }

            if (!regionp->isAlive())
            {
                gDX.color4f(1.f, 0.5f, 0.5f, 1.f);
            }

            // Draw using texture.
            gDX.getTexUnit(0)->bind(regionp->getLand().getSTexture());
            gDX.begin(DXRender::TRIANGLES);
            {
                gDX.texCoord2f(0.f, 1.f);
                gDX.vertex2f(left, top);
                gDX.texCoord2f(0.f, 0.f);
                gDX.vertex2f(left, bottom);
                gDX.texCoord2f(1.f, 0.f);
                gDX.vertex2f(right, bottom);

                gDX.texCoord2f(0.f, 1.f);
                gDX.vertex2f(left, top);
                gDX.texCoord2f(1.f, 0.f);
                gDX.vertex2f(right, bottom);
                gDX.texCoord2f(1.f, 1.f);
                gDX.vertex2f(right, top);
            }
            gDX.end();

            gDX.flush();
        }

        // Redraw object layer periodically
        if (mUpdateNow || (map_timer.getElapsedTimeF32() > 0.5f))
        {
            mUpdateNow = false;

            // Locate the centre of the object layer, accounting for panning
            LLVector3 new_center = globalPosToView(gAgentCamera.getCameraPositionGlobal());
            new_center.mV[VX] -= mCurPan.mV[VX];
            new_center.mV[VY] -= mCurPan.mV[VY];
            new_center.mV[VZ] = 0.f;
            mObjectImageCenterGlobal = viewPosToGlobal(llfloor(new_center.mV[VX]), llfloor(new_center.mV[VY]));

            // Create the base texture.
            LLImageDataLock lock(mObjectRawImagep);
            U8 *default_texture = mObjectRawImagep->getData();
            memset( default_texture, 0, mObjectImagep->getWidth() * mObjectImagep->getHeight() * mObjectImagep->getComponents() );

            // Draw objects (renderPoint() uses this pointer and relies on the lock held here)
            mObjectRawData = default_texture;
            gObjectList.renderObjectsForMap(*this);
            mObjectRawData = nullptr;

            mObjectImagep->setSubImage(mObjectRawImagep, 0, 0, mObjectImagep->getWidth(), mObjectImagep->getHeight());

            map_timer.reset();
        }

        LLVector3 map_center_agent = gAgent.getPosAgentFromGlobal(mObjectImageCenterGlobal);
        LLVector3 camera_position = gAgentCamera.getCameraPositionAgent();
        map_center_agent -= camera_position;
        map_center_agent.mV[VX] *= scale_pixels_per_meter;
        map_center_agent.mV[VY] *= scale_pixels_per_meter;

        gDX.getTexUnit(0)->bind(mObjectImagep);
        F32 image_half_width = 0.5f*mObjectMapPixels;
        F32 image_half_height = 0.5f*mObjectMapPixels;

        gDX.begin(DXRender::TRIANGLES);
        {
            gDX.texCoord2f(0.f, 1.f);
            gDX.vertex2f(map_center_agent.mV[VX] - image_half_width, image_half_height + map_center_agent.mV[VY]);
            gDX.texCoord2f(0.f, 0.f);
            gDX.vertex2f(map_center_agent.mV[VX] - image_half_width, map_center_agent.mV[VY] - image_half_height);
            gDX.texCoord2f(1.f, 0.f);
            gDX.vertex2f(image_half_width + map_center_agent.mV[VX], map_center_agent.mV[VY] - image_half_height);

            gDX.texCoord2f(0.f, 1.f);
            gDX.vertex2f(map_center_agent.mV[VX] - image_half_width, image_half_height + map_center_agent.mV[VY]);
            gDX.texCoord2f(1.f, 0.f);
            gDX.vertex2f(image_half_width + map_center_agent.mV[VX], map_center_agent.mV[VY] - image_half_height);
            gDX.texCoord2f(1.f, 1.f);
            gDX.vertex2f(image_half_width + map_center_agent.mV[VX], image_half_height + map_center_agent.mV[VY]);
        }
        gDX.end();

        for (LLWorld::region_list_t::const_iterator iter = LLWorld::getInstance()->getRegionList().begin();
             iter != LLWorld::getInstance()->getRegionList().end(); ++iter)
        {
            LLViewerRegion* regionp = *iter;
            const LLColor4 parcel_outline = map_tinted ? LLColor4(theme_accent.mV[0], theme_accent.mV[1], theme_accent.mV[2], 0.6f) : map_parcel_outline_color.get();
            regionp->renderPropertyLinesOnMinimap(scale_pixels_per_meter, parcel_outline.mV);
        }

        gDX.popMatrix();

        // S24 : range rings around you, a step that keeps them far enough apart to read
        if (map_rings)
        {
            const F32 ring_step = getRingStep(mPixelsPerMeter);
            const F32 half_diagonal = 0.5f * sqrtf((F32)(getRect().getWidth() * getRect().getWidth() + getRect().getHeight() * getRect().getHeight()));
            const LLColor4 ring_color = map_tinted ? LLColor4(theme_accent.mV[0], theme_accent.mV[1], theme_accent.mV[2], 0.34f) : LLColor4(1.f, 1.f, 1.f, 0.25f);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            S32 ring_count = 0;
            for (F32 meters = ring_step; meters * mPixelsPerMeter < half_diagonal && ring_count < 8; meters += ring_step, ++ring_count)
            {
                const F32 radius = meters * mPixelsPerMeter;
                std::vector<LLVector2> points;
                const S32 segments = llclamp((S32)(radius * 1.2f), 24, 160);
                for (S32 i = 0; i <= segments; ++i)
                {
                    const F32 a = F_TWO_PI * (F32)i / (F32)segments;
                    points.push_back(LLVector2((F32)center_sw_left + cosf(a) * radius, (F32)center_sw_bottom + sinf(a) * radius * tilt_k));
                }
                kvui::ribbon(points, 0.5f, ring_color);
            }
        }

        // Mouse pointer in local coordinates
        S32 local_mouse_x;
        S32 local_mouse_y;
        //localMouse(&local_mouse_x, &local_mouse_y);
        LLUI::getInstance()->getMousePositionLocal(this, &local_mouse_x, &local_mouse_y);
        if (mInside) { local_mouse_x = mMouseX; local_mouse_y = mMouseY; }
        mClosestAgentToCursor.setNull();
        F32 closest_dist_squared = F32_MAX; // value will be overridden in the loop
        F32 min_pick_dist_squared = (mDotRadius * MIN_PICK_SCALE) * (mDotRadius * MIN_PICK_SCALE);

        LLVector3 pos_map;
        bool unknown_relative_z;

        LLWorld::getInstance()->getAvatars(&mAvatarIdsScratch, &mAvatarPositionsScratch, gAgentCamera.getCameraPositionGlobal());

        // S24 : one pass builds the list with each avatar's friend flag looked up once, and one stable partition puts
        // the non-friends first (so friend dots appear on top); the old code looked every friend up twice, sorted an
        // index vector and then copied the ids and positions into two more vectors
        mMapAvatars.clear();
        mMapAvatars.reserve(mAvatarIdsScratch.size());
        for (size_t i = 0; i < mAvatarIdsScratch.size(); i++)
        {
            mMapAvatars.push_back({ mAvatarIdsScratch[i], mAvatarPositionsScratch[i], LLAvatarActions::isFriend(mAvatarIdsScratch[i]) });
        }
        std::stable_partition(mMapAvatars.begin(), mMapAvatars.end(), [](const MapAvatar& avatar) { return !avatar.is_friend; });

        // S24 : the labels are drawn after the dots so no dot covers one
        struct Label { LLUUID id; F32 x; F32 y; F32 meters; };
        std::vector<Label> labels;
        const F32 sweep_arm = mSweepAngle;
        if (map_sweep) { mSweepAngle = fmodf(mSweepAngle + frame_dt * 1.4f, F_TWO_PI); }
        for (auto it = mPulse.begin(); it != mPulse.end();)
        {
            it->second -= frame_dt * 1.6f;
            if (it->second <= 0.f) { it = mPulse.erase(it); } else { ++it; }
        }

        // Draw avatars
        for (const MapAvatar& map_avatar : mMapAvatars)
        {
            const LLUUID& uuid = map_avatar.id;
            // Skip self, we'll draw it later
            if (uuid == gAgent.getID()) continue;

            pos_map = globalPosToView(map_avatar.position);

            LLColor4 color = map_avatar.is_friend ? map_avatar_friend_color : map_avatar_color;
            if (map_tinted) { color = map_avatar.is_friend ? theme_accent : LLColor4(0.92f, 0.94f, 0.98f, 1.f); }

            unknown_relative_z = map_avatar.position.mdV[VZ] >= COARSEUPDATE_MAX_Z &&
                    camera_position.mV[VZ] >= COARSEUPDATE_MAX_Z;

            // S24 : on the tilted map each one is a pin: a shadow on the ground, a stem as long as the height above or below
            // you, and the dot at the top
            const F32 ground_x = pos_map.mV[VX];
            const F32 ground_y = pos_map.mV[VY];
            F32 draw_z = pos_map.mV[VZ];
            bool draw_unknown_z = unknown_relative_z;
            if (tilt_lift > 0.05f)
            {
                const F32 rel_z = unknown_relative_z ? 0.f : pos_map.mV[VZ];
                const F32 lift_px = llclamp(rel_z * mPixelsPerMeter * tilt_lift, -60.f, 60.f);
                drawPin(ground_x, ground_y, lift_px, color, tilt_k);
                pos_map.mV[VY] += lift_px;
                draw_z = 0.f;
                draw_unknown_z = false;
            }

            LLWorldMapView::drawAvatar(
                pos_map.mV[VX], pos_map.mV[VY],
                color,
                draw_z, mDotRadius,
                draw_unknown_z);

            if (uuid.notNull() && uuid != gAgent.getID())
            {
                // the radar sweep makes a dot pulse as it passes
                if (map_sweep)
                {
                    const F32 rx = ground_x - (F32)center_sw_left;
                    const F32 ry = (ground_y - (F32)center_sw_bottom) / std::max(0.4f, tilt_k);
                    F32 an = atan2f(ry, rx);
                    if (an < 0.f) { an += F_TWO_PI; }
                    F32 diff = fabsf(an - sweep_arm);
                    if (diff > F_PI) { diff = F_TWO_PI - diff; }
                    if (diff < frame_dt * 1.4f + 0.06f) { mPulse[uuid] = 1.f; }
                }
                auto pulse = mPulse.find(uuid);
                if (pulse != mPulse.end())
                {
                    std::vector<LLVector2> ring;
                    const F32 radius = mDotRadius + 2.f + (1.f - pulse->second) * 9.f;
                    for (S32 i = 0; i <= 20; ++i)
                    {
                        const F32 a = F_TWO_PI * (F32)i / 20.f;
                        ring.push_back(LLVector2(pos_map.mV[VX] + cosf(a) * radius, pos_map.mV[VY] + sinf(a) * radius));
                    }
                    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                    kvui::ribbon(ring, 0.7f, kvui::withAlpha(theme_accent, pulse->second * 0.9f));
                }
                const F32 meters = (F32)(map_avatar.position - gAgent.getPositionGlobal()).length();
                labels.push_back({ uuid, pos_map.mV[VX], pos_map.mV[VY], meters });
            }

            if (uuid.notNull() && uuid == mHoverAgent)
            {
                // S24 : the one the list has under its pointer
                LLWorldMapView::drawTrackingDot(pos_map.mV[VX], pos_map.mV[VY], LLColor4::white, 0.f, mDotRadius * 1.8f);
            }

            if(uuid.notNull())
            {
                const bool selected = !gmSelected.empty()
                    && std::find(gmSelected.begin(), gmSelected.end(), uuid) != gmSelected.end();
                if(selected)
                {
                    if( (pos_map.mV[VX] < 0) ||
                        (pos_map.mV[VY] < 0) ||
                        (pos_map.mV[VX] >= getRect().getWidth()) ||
                        (pos_map.mV[VY] >= getRect().getHeight()) )
                    {
                        S32 x = ll_round( pos_map.mV[VX] );
                        S32 y = ll_round( pos_map.mV[VY] );
                        LLWorldMapView::drawTrackingCircle( getRect(), x, y, color, 1, 10);
                    } else
                    {
                        LLWorldMapView::drawTrackingDot(pos_map.mV[VX],pos_map.mV[VY],color,0.f);
                    }
                }
            }

            F32 dist_to_cursor_squared = dist_vec_squared(LLVector2(pos_map.mV[VX], pos_map.mV[VY]),
                                          LLVector2((F32)local_mouse_x, (F32)local_mouse_y));
            if(dist_to_cursor_squared < min_pick_dist_squared && dist_to_cursor_squared < closest_dist_squared)
            {
                closest_dist_squared = dist_to_cursor_squared;
                mClosestAgentToCursor = uuid;
            }
        }

        // Draw dot for autopilot target
        if (gAgent.getAutoPilot())
        {
            drawTracking( gAgent.getAutoPilotTargetGlobal(), map_track_color );
        }
        else
        {
            LLTracker::ETrackingStatus tracking_status = LLTracker::getTrackingStatus();
            if (  LLTracker::TRACKING_AVATAR == tracking_status )
            {
                drawTracking( LLAvatarTracker::instance().getGlobalPos(), map_track_color );
            }
            else if ( LLTracker::TRACKING_LANDMARK == tracking_status
                    || LLTracker::TRACKING_LOCATION == tracking_status )
            {
                drawTracking( LLTracker::getTrackedPositionGlobal(), map_track_color );
            }
        }

        // Draw dot for self avatar position
        LLVector3d pos_global = gAgent.getPositionGlobal();
        pos_map = globalPosToView(pos_global);
        S32 dot_width = ll_round(mDotRadius * 2.f);
        DXUIImagePtr you = LLWorldMapView::sAvatarYouLargeImage;
        if (you)
        {
            you->draw(ll_round(pos_map.mV[VX] - mDotRadius),
                      ll_round(pos_map.mV[VY] - mDotRadius),
                      dot_width,
                      dot_width);

            F32 dist_to_cursor_squared = dist_vec_squared(LLVector2(pos_map.mV[VX], pos_map.mV[VY]),
                                          LLVector2((F32)local_mouse_x, (F32)local_mouse_y));
            if(dist_to_cursor_squared < min_pick_dist_squared && dist_to_cursor_squared < closest_dist_squared)
            {
                mClosestAgentToCursor = gAgent.getID();
            }
        }

        // Draw frustum
        F32 meters_to_pixels = mScale/ LLWorld::getInstance()->getRegionWidthInMeters();

        F32 horiz_fov = LLViewerCamera::getInstance()->getView() * LLViewerCamera::getInstance()->getAspect();
        F32 far_clip_meters = LLViewerCamera::getInstance()->getFar();
        F32 far_clip_pixels = far_clip_meters * meters_to_pixels;

        F32 ctr_x = (F32)center_sw_left;
        F32 ctr_y = (F32)center_sw_bottom;

        const F32 steps_per_circle = 40.0f;
        const F32 steps_per_radian = steps_per_circle / F_TWO_PI;
        const F32 arc_start = -(horiz_fov / 2.0f) + F_PI_BY_TWO;
        const F32 arc_end = (horiz_fov / 2.0f) + F_PI_BY_TWO;
        const S32 steps = llmax(1, (S32)((horiz_fov * steps_per_radian) + 0.5f));

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

        if (!map_cone)
        {
            // S24 : the view cone is a setting
        }
        else
        {
            // the cone points where the camera looks, turned by however far the map itself is turned
            const F32 heading = atan2( LLViewerCamera::getInstance()->getAtAxis().mV[VX], LLViewerCamera::getInstance()->getAtAxis().mV[VY] );
            gDX.pushMatrix();
                gDX.translatef( ctr_x, ctr_y, 0 );
                gDX.scalef(1.f, tilt_k, 1.f);
                gDX.rotatef( (rotation - heading) * RAD_TO_DEG, 0.f, 0.f, 1.f);
                dx_washer_segment_2d(far_clip_pixels, 0, arc_start, arc_end, steps, map_frustum_color(), map_frustum_color());
            gDX.popMatrix();
        }

        if (map_sweep) { drawSweep(ctr_x, ctr_y, tilt_k, theme_accent); }

        // S24 : the names of the people near you, and of the one under the pointer
        if (map_names && mShowControls && !KRlv::isNearbyNameHidden())
        {
            DXFont* font = DXFont::getFontSansSerifSmall();
            for (const Label& label : labels)
            {
                const bool hovered = label.id == mClosestAgentToCursor;
                // the name of the one under the pointer only: a crowd of names at once is a smudge
                if (!hovered) { continue; }
                LLAvatarName av_name;
                if (KRlv::isNameCensored(label.id) || !LLAvatarNameCache::get(label.id, &av_name)) { continue; }
                const std::string name = kvui::fitText(font, av_name.getDisplayName(), 110);
                const S32 tw = font->getWidth(name);
                const S32 lx = (S32)label.x + 7;
                const S32 ly = (S32)label.y + 2;
                dx_rect_2d(LLRect(lx - 2, ly + font->getLineHeight(), lx + tw + 3, ly - 1), LLColor4(0.02f, 0.04f, 0.07f, hovered ? 0.85f : 0.6f), true);
                queueText(name, 0, (F32)lx, (F32)ly, hovered ? LLColor4::white : LLColor4(0.8f, 0.84f, 0.9f, 1.f), DXFont::LEFT, DXFont::BOTTOM);
            }
        }

        // S24 : the controls fade in while the pointer is over the map
        if (mShowControls)
        {
            const F32 target = (mInside || mDrawerOpen) ? 1.f : 0.f;
            mChromeAlpha += (target - mChromeAlpha) * llclamp(frame_dt * 10.f, 0.f, 1.f);
            drawChrome(tilt_k, theme_accent, (S32)labels.size());
        }
    }

    gDX.popMatrix();
    gDX.popUIMatrix();

    // S24 : the queued text, now that the matrices are the view's own again
    if (!mQueuedText.empty())
    {
        DXFont* text_font = DXFont::getFontSansSerifSmall();
        for (const QText& t : mQueuedText)
        {
            text_font->renderUTF8(t.text, 0, t.x, t.y, t.color, (DXFont::HAlign)t.halign, (DXFont::VAlign)t.valign);
        }
        mQueuedText.clear();
    }

    LLUICtrl::draw();
}

void LLNetMap::reshape(S32 width, S32 height, bool called_from_parent)
{
    LLUICtrl::reshape(width, height, called_from_parent);
    createObjectImage();
}

LLVector3 LLNetMap::globalPosToView(const LLVector3d& global_pos)
{
    LLVector3d camera_position = gAgentCamera.getCameraPositionGlobal();

    LLVector3d relative_pos_global = global_pos - camera_position;
    LLVector3 pos_local;
    pos_local.setVec(relative_pos_global);  // convert to floats from doubles

    pos_local.mV[VX] *= mPixelsPerMeter;
    pos_local.mV[VY] *= mPixelsPerMeter;
    // leave Z component in meters

    const F32 turn = mapRotation();
    if (turn != 0.f)
    {
        LLQuaternion rot(turn, LLVector3(0.f, 0.f, 1.f));
        pos_local.rotVec( rot );
    }

    // S24 : the tilt squashes the map up the screen (the height stays in metres for the caller)
    pos_local.mV[VY] *= mapTiltSquash();

    pos_local.mV[VX] += getRect().getWidth() / 2 + mCurPan.mV[VX];
    pos_local.mV[VY] += getRect().getHeight() / 2 + mCurPan.mV[VY];

    return pos_local;
}

void LLNetMap::drawTracking(const LLVector3d& pos_global, const LLColor4& color,
                            bool draw_arrow )
{
    LLVector3 pos_local = globalPosToView(pos_global);
    if( (pos_local.mV[VX] < 0) ||
        (pos_local.mV[VY] < 0) ||
        (pos_local.mV[VX] >= getRect().getWidth()) ||
        (pos_local.mV[VY] >= getRect().getHeight()) )
    {
        if (draw_arrow)
        {
            S32 x = ll_round( pos_local.mV[VX] );
            S32 y = ll_round( pos_local.mV[VY] );
            LLWorldMapView::drawTrackingCircle( getRect(), x, y, color, 1, 10 );
            LLWorldMapView::drawTrackingArrow( getRect(), x, y, color );
        }
    }
    else
    {
        LLWorldMapView::drawTrackingDot(pos_local.mV[VX],
                                        pos_local.mV[VY],
                                        color,
                                        pos_local.mV[VZ]);
    }
}

bool LLNetMap::isMouseOnPopupMenu()
{
    auto menu = static_cast<LLMenuGL*>(mPopupMenuHandle.get());
    if (!menu || !menu->isOpen())
    {
        return false;
    }

    S32 popup_x;
    S32 popup_y;
    LLUI::getInstance()->getMousePositionLocal(menu, &popup_x, &popup_y);
    // *NOTE: Tolerance is larger than it needs to be because the context menu is offset from the mouse when the menu is opened from certain
    // directions. This may be a quirk of LLMenuGL::showPopup. -Cosmic,2022-03-22
    constexpr S32 tolerance = 10;
    // Test tolerance from all four corners, as the popup menu can appear from a different direction if there's not enough space.
    // Assume the size of the popup menu is much larger than the provided tolerance.
    // In practice, this is a [tolerance]px margin around the popup menu.
    for (S32 sign_x = -1; sign_x <= 1; sign_x += 2)
    {
        for (S32 sign_y = -1; sign_y <= 1; sign_y += 2)
        {
            if (menu->pointInView(popup_x + (sign_x * tolerance), popup_y + (sign_y * tolerance)))
            {
                return true;
            }
        }
    }
    return false;
}

void LLNetMap::updateAboutLandPopupButton()
{
    auto menu = static_cast<LLMenuGL*>(mPopupMenuHandle.get());
    if (!menu || !menu->isOpen())
    {
        return;
    }

    LLViewerRegion *region = LLWorld::getInstance()->getRegionFromPosGlobal(mPopupWorldPos);
    if (!region)
    {
        menu->setItemEnabled("About Land", false);
    }
    else
    {
        // Check if the mouse is in the bounds of the popup. If so, it's safe to assume no other hover function will be called, so the hover
        // parcel can be used to check if location-sensitive tooltip options are available.
        if (isMouseOnPopupMenu())
        {
            LLViewerParcelMgr::getInstance()->setHoverParcel(mPopupWorldPos);
            LLParcel *hover_parcel = LLViewerParcelMgr::getInstance()->getHoverParcel();
            bool      valid_parcel = false;
            if (hover_parcel)
            {
                valid_parcel = hover_parcel->getOwnerID().notNull();
            }
            menu->setItemEnabled("About Land", valid_parcel);
        }
    }
}

LLVector3d LLNetMap::viewPosToGlobal( S32 x, S32 y )
{
    x -= ll_round(getRect().getWidth() / 2 + mCurPan.mV[VX]);
    y -= ll_round(getRect().getHeight() / 2 + mCurPan.mV[VY]);

    LLVector3 pos_local( (F32)x, (F32)y / mapTiltSquash(), 0 );

    const F32 radians = -mapRotation();
    if (radians != 0.f)
    {
        LLQuaternion rot(radians, LLVector3(0.f, 0.f, 1.f));
        pos_local.rotVec( rot );
    }

    pos_local *= ( LLWorld::getInstance()->getRegionWidthInMeters() / mScale );

    LLVector3d pos_global;
    pos_global.setVec( pos_local );
    pos_global += gAgentCamera.getCameraPositionGlobal();

    return pos_global;
}

bool LLNetMap::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    // note that clicks are reversed from what you'd think: i.e. > 0  means zoom out, < 0 means zoom in
    F32 new_scale = mScale * (F32)pow(MAP_SCALE_ZOOM_FACTOR, -clicks);
    F32 old_scale = mScale;

    setScale(new_scale);

    static LLUICachedControl<bool> auto_center("MiniMapAutoCenter", true);
    if (!auto_center)
    {
        // Adjust pan to center the zoom on the mouse pointer
        LLVector2 zoom_offset;
        zoom_offset.mV[VX] = (F32)(x - getRect().getWidth() / 2);
        zoom_offset.mV[VY] = (F32)(y - getRect().getHeight() / 2);
        mCurPan -= zoom_offset * mScale / old_scale - zoom_offset;
    }

    return true;
}

bool LLNetMap::handleToolTip(S32 x, S32 y, MASK mask)
{
    if (gDisconnected)
    {
        return false;
    }

    // S24 : not over the buttons or the drawer
    for (const Chip& chip : mChips)
    {
        if (mChromeAlpha > 0.35f && chip.rect.pointInRect(x, y)) { return false; }
    }

    // If the cursor is near an avatar on the minimap, a mini-inspector will be
    // shown for the avatar, instead of the normal map tooltip.
    if (handleToolTipAgent(mClosestAgentToCursor))
    {
        return true;
    }

    // The popup menu uses the hover parcel when it is open and the mouse is on
    // top of it, with some additional tolerance. Returning early here prevents
    // fighting over that hover parcel when getting tooltip info in the
    // tolerance region.
    if (isMouseOnPopupMenu())
    {
        return false;
    }

    LLRect sticky_rect;
    S32 SLOP = 4;
    localPointToScreen(x - SLOP, y - SLOP, &(sticky_rect.mLeft), &(sticky_rect.mBottom));
    sticky_rect.mRight = sticky_rect.mLeft + 2 * SLOP;
    sticky_rect.mTop   = sticky_rect.mBottom + 2 * SLOP;

    std::string parcel_name_msg;
    std::string parcel_sale_price_msg;
    std::string parcel_sale_area_msg;
    std::string parcel_owner_msg;
    std::string region_name_msg;

    LLVector3d      posGlobal = viewPosToGlobal(x, y);
    LLViewerRegion *region    = LLWorld::getInstance()->getRegionFromPosGlobal(posGlobal);
    if (region)
    {
        std::string region_name = region->getName();
        if (!region_name.empty())
        {
            region_name_msg = mRegionNameMsg;
            LLStringUtil::format(region_name_msg, {{"[REGION_NAME]", region_name}});
        }

        // Only show parcel information in the tooltip if property lines are visible. Otherwise, the parcel the tooltip is referring to is
        // ambiguous.
        if (gSavedSettings.getBOOL("MiniMapShowPropertyLines"))
        {
            LLViewerParcelMgr::getInstance()->setHoverParcel(posGlobal);
            LLParcel *hover_parcel = LLViewerParcelMgr::getInstance()->getHoverParcel();
            if (hover_parcel)
            {
                std::string parcel_name = hover_parcel->getName();
                if (!parcel_name.empty())
                {
                    parcel_name_msg = mParcelNameMsg;
                    LLStringUtil::format(parcel_name_msg, {{"[PARCEL_NAME]", parcel_name}});
                }

                const LLUUID      parcel_owner          = hover_parcel->getOwnerID();
                std::string       parcel_owner_name_url = LLSLURL("agent", parcel_owner, "inspect").getSLURLString();
                static LLUrlMatch parcel_owner_name_url_match;
                LLUrlRegistry::getInstance()->findUrl(parcel_owner_name_url, parcel_owner_name_url_match);
                if (!parcel_owner_name_url_match.empty())
                {
                    parcel_owner_msg              = mParcelOwnerMsg;
                    std::string parcel_owner_name = parcel_owner_name_url_match.getLabel();
                    LLStringUtil::format(parcel_owner_msg, {{"[PARCEL_OWNER]", parcel_owner_name}});
                }

                if (hover_parcel->getForSale())
                {
                    const LLUUID auth_buyer_id = hover_parcel->getAuthorizedBuyerID();
                    const LLUUID agent_id      = gAgent.getID();
                    bool         show_for_sale = auth_buyer_id.isNull() || auth_buyer_id == agent_id || parcel_owner == agent_id;
                    if (show_for_sale)
                    {
                        S32 price        = hover_parcel->getSalePrice();
                        S32 area         = hover_parcel->getArea();
                        F32 cost_per_sqm = 0.0f;
                        if (area > 0)
                        {
                            cost_per_sqm = F32(price) / area;
                        }
                        std::string formatted_price          = LLResMgr::getInstance()->getMonetaryString(price);
                        std::string formatted_cost_per_meter = llformat("%.1f", cost_per_sqm);
                        parcel_sale_price_msg                = mParcelSalePriceMsg;
                        LLStringUtil::format(parcel_sale_price_msg,
                                             {{"[PRICE]", formatted_price}, {"[PRICE_PER_SQM]", formatted_cost_per_meter}});
                        std::string formatted_area = llformat("%d", area);
                        parcel_sale_area_msg       = mParcelSaleAreaMsg;
                        LLStringUtil::format(parcel_sale_area_msg, {{"[AREA]", formatted_area}});
                    }
                }
            }
        }
    }

    std::string tool_tip_hint_msg;
    if (gSavedSettings.getBOOL("DoubleClickTeleport"))
    {
        tool_tip_hint_msg = mAltToolTipHintMsg;
    }
    else if (gSavedSettings.getBOOL("DoubleClickShowWorldMap"))
    {
        tool_tip_hint_msg = mToolTipHintMsg;
    }

    LLStringUtil::format_map_t args;
    args["[PARCEL_NAME_MSG]"]       = parcel_name_msg.empty() ? "" : parcel_name_msg + '\n';
    args["[PARCEL_SALE_PRICE_MSG]"] = parcel_sale_price_msg.empty() ? "" : parcel_sale_price_msg + '\n';
    args["[PARCEL_SALE_AREA_MSG]"]  = parcel_sale_area_msg.empty() ? "" : parcel_sale_area_msg + '\n';
    args["[PARCEL_OWNER_MSG]"]      = parcel_owner_msg.empty() ? "" : parcel_owner_msg + '\n';
    args["[REGION_NAME_MSG]"]       = region_name_msg.empty() ? "" : region_name_msg + '\n';
    // S24 : the translated floater_map.xml files still use [REGION]
    args["[REGION]"]                = (region && !region->getName().empty()) ? region->getName() + '\n' : "";
    args["[TOOL_TIP_HINT_MSG]"]     = tool_tip_hint_msg.empty() ? "" : tool_tip_hint_msg + '\n';

    std::string msg                 = mToolTipMsg;
    LLStringUtil::format(msg, args);
    if (msg.back() == '\n')
    {
        msg.resize(msg.size() - 1);
    }
    LLToolTipMgr::instance().show(LLToolTip::Params().message(msg).sticky_rect(sticky_rect));

    return true;
}

bool LLNetMap::handleToolTipAgent(const LLUUID& avatar_id)
{
    LLAvatarName av_name;
    if (avatar_id.isNull() || !LLAvatarNameCache::get(avatar_id, &av_name))
    {
        return false;
    }

    // KRLV_TOUCHPOINT: @shownames / @shownearby - see
    // krlv/README.md's Name Tags and Hovertext section.
    if (KRlv::isNameCensored(avatar_id) || KRlv::isNearbyNameHidden())
    {
        return true;
    }

    // only show tooltip if same inspector not already open
    LLFloater* existing_inspector = LLFloaterReg::findInstance("inspect_avatar");
    if (!existing_inspector
        || !existing_inspector->getVisible()
        || existing_inspector->getKey()["avatar_id"].asUUID() != avatar_id)
    {
        LLInspector::Params p;
        p.fillFrom(LLUICtrlFactory::instance().getDefaultParams<LLInspector>());
        p.message(av_name.getCompleteName());
        p.image.name("Inspector_I");
        p.click_callback(boost::bind(showAvatarInspector, avatar_id));
        p.visible_time_near(6.f);
        p.visible_time_far(3.f);
        p.delay_time(0.35f);
        p.wrap(false);

        LLToolTipMgr::instance().show(p);
    }
    return true;
}

// static
void LLNetMap::showAvatarInspector(const LLUUID& avatar_id)
{
    LLSD params;
    params["avatar_id"] = avatar_id;

    if (LLToolTipMgr::instance().toolTipVisible())
    {
        LLRect rect = LLToolTipMgr::instance().getToolTipRect();
        params["pos"]["x"] = rect.mLeft;
        params["pos"]["y"] = rect.mTop;
    }

    LLFloaterReg::showInstance("inspect_avatar", params);
}

void LLNetMap::renderScaledPointGlobal( const LLVector3d& pos, const LLColor4U &color, F32 radius_meters )
{
    LLVector3 local_pos;
    local_pos.setVec( pos - mObjectImageCenterGlobal );

    S32 diameter_pixels = ll_round(2 * radius_meters * mObjectMapTPM);
    renderPoint( local_pos, color, diameter_pixels );
}


void LLNetMap::renderPoint(const LLVector3 &pos_local, const LLColor4U &color,
                           S32 diameter, S32 relative_height)
{
    if (diameter <= 0)
    {
        return;
    }

    const S32 image_width = (S32)mObjectImagep->getWidth();
    const S32 image_height = (S32)mObjectImagep->getHeight();

    S32 x_offset = ll_round(pos_local.mV[VX] * mObjectMapTPM + image_width / 2);
    S32 y_offset = ll_round(pos_local.mV[VY] * mObjectMapTPM + image_height / 2);

    if ((x_offset < 0) || (x_offset >= image_width))
    {
        return;
    }
    if ((y_offset < 0) || (y_offset >= image_height))
    {
        return;
    }

    // S24 : normally called from draw()'s object pass, which already holds the exclusive image lock
    std::optional<LLImageDataLock> own_lock;
    U8 *datap = mObjectRawData;
    if (!datap)
    {
        own_lock.emplace(mObjectRawImagep);
        datap = mObjectRawImagep->getData();
    }

    S32 neg_radius = diameter / 2;
    S32 pos_radius = diameter - neg_radius;
    S32 x, y;

    if (relative_height > 0)
    {
        // ...point above agent
        S32 px, py;

        // vertical line
        px = x_offset;
        for (y = -neg_radius; y < pos_radius; y++)
        {
            py = y_offset + y;
            if ((py < 0) || (py >= image_height))
            {
                continue;
            }
            S32 offset = px + py * image_width;
            ((U32*)datap)[offset] = color.asRGBA();
        }

        // top line
        py = y_offset + pos_radius - 1;
        for (x = -neg_radius; x < pos_radius; x++)
        {
            px = x_offset + x;
            if ((px < 0) || (px >= image_width))
            {
                continue;
            }
            S32 offset = px + py * image_width;
            ((U32*)datap)[offset] = color.asRGBA();
        }
    }
    else
    {
        // ...point level with agent
        for (x = -neg_radius; x < pos_radius; x++)
        {
            S32 p_x = x_offset + x;
            if ((p_x < 0) || (p_x >= image_width))
            {
                continue;
            }

            for (y = -neg_radius; y < pos_radius; y++)
            {
                S32 p_y = y_offset + y;
                if ((p_y < 0) || (p_y >= image_height))
                {
                    continue;
                }
                S32 offset = p_x + p_y * image_width;
                ((U32*)datap)[offset] = color.asRGBA();
            }
        }
    }
}

void LLNetMap::createObjectImage()
{
    // S24 : don't create textures while shutting down; LLFloaterView::restoreAll() in
    // disconnectViewer() un-minimizes floaters, which drives this via reshape()
    if (LLApp::isExiting())
    {
        return;
    }

    // Find the size of the side of a square that surrounds the circle that surrounds getRect().
    // ... which is, the diagonal of the rect.
    F32 width = (F32)getRect().getWidth();
    F32 height = (F32)getRect().getHeight();
    S32 square_size = ll_round( sqrt(width*width + height*height) );

    // Find the least power of two >= the minimum size.
    const S32 MIN_SIZE = 64;
    const S32 MAX_SIZE = 256;
    S32 img_size = MIN_SIZE;
    while( (img_size*2 < square_size ) && (img_size < MAX_SIZE) )
    {
        img_size <<= 1;
    }

    if( mObjectImagep.isNull() ||
        (mObjectImagep->getWidth() != img_size) ||
        (mObjectImagep->getHeight() != img_size) )
    {
        mObjectRawImagep = new LLImageRaw(img_size, img_size, 4);
        U8* data = mObjectRawImagep->getData();
        memset( data, 0, img_size * img_size * 4 );
        mObjectImagep = LLViewerTextureManager::getLocalTexture( mObjectRawImagep.get(), false);
    }
    setScale(mScale);
    mUpdateNow = true;
}

bool LLNetMap::handleMouseDown(S32 x, S32 y, MASK mask)
{
    // S24 : the buttons and the settings drawer take a click that is on them
    if (mShowControls && handleChip(x, y)) { return true; }

    // S24 : a popped-out window forwards plain presses only, so a second press close to the first is the double click
    const F64 now = LLTimer::getElapsedSeconds();
    const bool twice = now - mLastDownTime <= (F64)GetDoubleClickTime() / 1000.0 && abs(x - mLastDownX) < 4 && abs(y - mLastDownY) < 4;
    mLastDownTime = twice ? -10.0 : now;
    mLastDownX = x;
    mLastDownY = y;
    if (twice) { return handleDoubleClick(x, y, mask); }

    // Start panning
    gFocusMgr.setMouseCapture(this);

    mStartPan     = mCurPan;
    mMouseDown.mX = x;
    mMouseDown.mY = y;
    return true;
}

bool LLNetMap::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (abs(mMouseDown.mX - x) < 3 && abs(mMouseDown.mY - y) < 3)
    {
        handleClick(x, y, mask);
    }

    if (hasMouseCapture())
    {
        if (mPanning)
        {
            // restore mouse cursor
            S32 local_x, local_y;
            local_x          = mMouseDown.mX + llfloor(mCurPan.mV[VX] - mStartPan.mV[VX]);
            local_y          = mMouseDown.mY + llfloor(mCurPan.mV[VY] - mStartPan.mV[VY]);
            LLRect clip_rect = getRect();
            clip_rect.stretch(-8);
            clip_rect.clipPointToRect(mMouseDown.mX, mMouseDown.mY, local_x, local_y);
            if (!LLFloaterPopoutManager::isViewPoppedOut(this))
            {
                LLUI::getInstance()->setMousePositionLocal(this, local_x, local_y);
            }

            // finish the pan
            mPanning = false;

            mMouseDown.set(0, 0);
        }
        gViewerWindow->showCursor();
        gFocusMgr.setMouseCapture(NULL);
        return true;
    }

    return false;
}

bool LLNetMap::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    auto menu = static_cast<LLMenuGL*>(mPopupMenuHandle.get());
    if (menu)
    {
        mPopupWorldPos = viewPosToGlobal(x, y);
        menu->buildDrawLabels();
        menu->updateParent(LLMenuGL::sMenuContainer);
        menu->setItemEnabled("Stop Tracking", LLTracker::isTracking(0));
        LLMenuGL::showPopup(this, menu, x, y);
    }
    return true;
}

bool LLNetMap::handleClick(S32 x, S32 y, MASK mask)
{
    // S24 : a click on a dot tells whoever listens (the People window picks that person in its list)
    if (mClosestAgentToCursor.notNull() && mAgentClicked) { mAgentClicked(mClosestAgentToCursor); }
    return true;
}

bool LLNetMap::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    // S24 : a second quick click on a button or the drawer is another click on it, not a double click on the map
    if (mShowControls && handleChip(x, y)) { return true; }

    LLVector3d pos_global = viewPosToGlobal(x, y);

    bool double_click_teleport = gSavedSettings.getBOOL("DoubleClickTeleport");
    bool double_click_show_world_map = gSavedSettings.getBOOL("DoubleClickShowWorldMap");

    if (double_click_teleport || double_click_show_world_map)
    {
        // If we're not tracking a beacon already, double-click will set one
        if (!LLTracker::isTracking(NULL))
        {
            LLFloaterWorldMap* world_map = LLFloaterWorldMap::getInstance();
            if (world_map)
            {
                world_map->trackLocation(pos_global);
            }
        }
    }

    if (double_click_teleport)
    {
        // If DoubleClickTeleport is on, double clicking the minimap will teleport there
        gAgent.teleportViaLocationLookAt(pos_global);
    }
    else if (double_click_show_world_map)
    {
        LLFloaterReg::showInstance("world_map");
    }
    return true;
}

void LLNetMap::queueText(const std::string& text, S32 offset, F32 x, F32 y, const LLColor4& color, S32 halign, S32 valign)
{
    QText t;
    t.text = text;
    t.x = (S32)x;
    t.y = (S32)y;
    t.color = color;
    t.halign = halign;
    t.valign = valign;
    mQueuedText.push_back(std::move(t));
}

// the turn of the map: the agent's heading when the camera is up, plus the isometric quarter turn, reached at the true isometric tilt
F32 LLNetMap::mapRotation() const
{
    static LLUICachedControl<bool> rotate_map("MiniMapRotate", true);
    F32 turn = 0.f;
    if (rotate_map)
    {
        turn = atan2f(LLViewerCamera::getInstance()->getAtAxis().mV[VX], LLViewerCamera::getInstance()->getAtAxis().mV[VY]);
    }
    if (mShowControls)
    {
        turn += 0.7853982f * llmin(1.f, tiltRadians() / 0.9553166f);
    }
    return turn;
}

F32 LLNetMap::mapTiltSquash() const { return mShowControls ? tiltSquash() : 1.f; }
F32 LLNetMap::mapTiltLift() const { return mShowControls ? tiltLift() : 0.f; }

void LLNetMap::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLUICtrl::onMouseLeave(x, y, mask);
}

// the sweep: a wedge that fades behind an arm turning round you; the squash keeps it on the tilted ground
void LLNetMap::drawSweep(F32 ctr_x, F32 ctr_y, F32 tilt_k, const LLColor4& accent)
{
    const F32 radius = 0.5f * (F32)std::max(getRect().getWidth(), getRect().getHeight()) * 1.15f;
    const S32 steps = 28;
    const F32 span = 1.1f;
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    gDX.pushMatrix();
    gDX.translatef(ctr_x, ctr_y, 0.f);
    gDX.scalef(1.f, tilt_k, 1.f);
    gDX.begin(DXRender::TRIANGLES);
    for (S32 i = 0; i < steps; ++i)
    {
        const F32 a0 = mSweepAngle - span * (F32)i / (F32)steps;
        const F32 a1 = mSweepAngle - span * (F32)(i + 1) / (F32)steps;
        const F32 f = 1.f - (F32)i / (F32)steps;
        gDX.color4f(accent.mV[0], accent.mV[1], accent.mV[2], 0.26f * f * f);
        gDX.vertex2f(0.f, 0.f);
        gDX.vertex2f(cosf(a0) * radius, sinf(a0) * radius);
        gDX.vertex2f(cosf(a1) * radius, sinf(a1) * radius);
    }
    gDX.end();
    kvui::ribbon({ LLVector2(0.f, 0.f), LLVector2(cosf(mSweepAngle) * radius, sinf(mSweepAngle) * radius) }, 0.8f, kvui::withAlpha(accent, 0.85f));
    gDX.popMatrix();
}

// the compass ring, the position line, the buttons that fade in over the map and the drawer of settings
void LLNetMap::drawChrome(F32 tilt_k, const LLColor4& accent, S32 nearby)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const S32 W = getRect().getWidth();
    const S32 H = getRect().getHeight();
    const F32 fade = mChromeAlpha;
    mChips.clear();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

    // the compass ring turns with the map and sits on an ellipse that follows the tilt
    {
        const F32 rot = mapRotation();
        const F32 c = cosf(rot);
        const F32 s = sinf(rot);
        const F32 rx = (F32)W / 2.f - 9.f;
        const F32 ry = ((F32)H / 2.f - 9.f) * std::max(0.7f, tilt_k);
        struct Dir { const char* label; F32 x; F32 y; };
        const Dir dirs[4] = { { "N", 0.f, 1.f }, { "E", 1.f, 0.f }, { "S", 0.f, -1.f }, { "W", -1.f, 0.f } };
        for (const Dir& d : dirs)
        {
            const F32 u = d.x * c - d.y * s;
            const F32 v = d.x * s + d.y * c;
            const bool north = d.label[0] == 'N';
            queueText(d.label, 0, (F32)W / 2.f + u * rx, (F32)H / 2.f + v * ry, north ? accent : (kvpalette::light() ? kvpalette::tone(kvpalette::T_TEXT) : LLColor4(0.85f, 0.89f, 0.95f, 0.7f)), DXFont::HCENTER, DXFont::VCENTER);
        }
    }

    // the position line, along the bottom
    if (fade > 0.02f)
    {
        std::string left;
        if (LLViewerRegion* region = gAgent.getRegion())
        {
            const LLVector3 pos = gAgent.getPositionAgent();
            left = llformat("%s  %d, %d", region->getName().c_str(), (S32)pos.mV[VX], (S32)pos.mV[VY]);
        }
        const std::string right = llformat("%d nearby", nearby);
        const S32 y = lh / 2 + 5;
        if (kvpalette::light())     // dark words need a pale strip over the land
        {
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(0, y + lh / 2 + 3, W, y - lh / 2 - 3), kvtheme::themed(LLColor4(0.02f, 0.04f, 0.07f, 0.8f * fade)), true);
        }
        queueText(kvui::fitText(sm, left, W - sm->getWidth(right) - 24), 0, 8.f, (F32)y, kvpalette::light() ? kvui::withAlpha(kvpalette::tone(kvpalette::T_TEXT), fade) : LLColor4(0.92f, 0.94f, 0.98f, fade * 0.9f), DXFont::LEFT, DXFont::VCENTER);
        queueText(right, 0, (F32)W - 8.f, (F32)y, kvpalette::light() ? kvui::withAlpha(kvpalette::tone(kvpalette::T_DIM), fade) : LLColor4(0.7f, 0.76f, 0.84f, fade * 0.9f), DXFont::RIGHT, DXFont::VCENTER);
    }
    if (fade < 0.02f) { return; }

    // the buttons, in a column at the top right
    const S32 cs = lh + 10;
    S32 top = H - 6;
    auto chip = [&](S32 id, const char* label, bool on)
    {
        const LLRect r(W - 6 - cs, top, W - 6, top - cs);
        top -= cs + 3;
        const bool hover = mInside && r.pointInRect(mMouseX, mMouseY);
        if (!kvui::plate(r, accent, true, hover, false, on, false, false, fade))
        {
            dx_rect_2d(r, kvtheme::themed(LLColor4(0.02f, 0.04f, 0.07f, 0.8f * fade)), true);
            dx_rect_2d(r, kvui::withAlpha(on || hover ? accent : LLColor4(1.f, 1.f, 1.f, 1.f), (on || hover ? 0.9f : 0.2f) * fade), false);
            if (on) { dx_rect_2d(r, kvui::withAlpha(accent, 0.18f * fade), true); }
        }
        const LLColor4 col = kvui::withAlpha(on || hover ? kvpalette::tone(kvpalette::T_TEXT) : kvpalette::tone(kvpalette::T_DIM), fade);
        const S32 cx = (r.mLeft + r.mRight) / 2;
        const S32 cy = (r.mTop + r.mBottom) / 2;
        if (id == C_ZIN || id == C_ZOUT)
        {
            dx_line_2d(cx - 4, cy, cx + 4, cy, col);
            if (id == C_ZIN) { dx_line_2d(cx, cy - 4, cx, cy + 4, col); }
        }
        else if (id == C_DRAWER)
        {
            for (S32 i = -1; i <= 1; ++i) { kvui::fillCircle((F32)(cx + i * 5), (F32)cy, 1.6f, col, 8); }
        }
        else
        {
            queueText(label, 0, (F32)cx, (F32)cy, col, DXFont::HCENTER, DXFont::VCENTER);
        }
        Chip hit;
        hit.rect = r;
        hit.id = id;
        mChips.push_back(hit);
    };
    static LLUICachedControl<bool> rotate_pref("MiniMapRotate", true);
    chip(C_TILT, "3D", gSavedSettings.getF32("MiniMapTilt") > 1.f);
    chip(C_ZIN, "+", false);
    chip(C_ZOUT, "-", false);
    chip(C_ORIENT, rotate_pref ? "C" : "N", false);
    chip(C_DRAWER, "", mDrawerOpen);

    // the drawer of settings
    if (mDrawerOpen)
    {
        const S32 rh = lh + 9;
        const S32 left = 8;
        const S32 right = W - cs - 14;
        const S32 inner = right - left - 16;
        S32 y = H - 8;
        const S32 rows = 8;
        const LLRect card(left, y, right, y - (rows * rh + 14));
        const kvtheme::Themed glass(0.039f, 0.067f, 0.110f, 1.f);
        kvui::fillChamfer(card, 6, kvui::withAlpha(kvui::mix(glass, accent, 0.10f), 0.94f), kvui::withAlpha(kvui::mix(glass, accent, 0.04f), 0.94f));
        kvui::outlineChamfer(card, 6, kvui::withAlpha(accent, 0.35f));
        Chip bg;
        bg.rect = card;
        bg.id = C_DRAWERBG;
        mChips.insert(mChips.begin(), bg);
        y -= 7;

        // flat, low or iso
        {
            const F32 tilt = gSavedSettings.getF32("MiniMapTilt");
            const char* labels[3] = { "Flat", "Low", "Iso" };
            const S32 ids[3] = { C_TILT_FLAT, C_TILT_LOW, C_TILT_ISO };
            const F32 vals[3] = { 0.f, 28.f, 54.7356f };
            const S32 cw = (inner - 8) / 3;
            for (S32 i = 0; i < 3; ++i)
            {
                const LLRect r(left + 8 + i * (cw + 4), y, left + 8 + i * (cw + 4) + cw, y - (rh - 3));
                const bool on = fabsf(tilt - vals[i]) < 6.f && (i != 1 || (tilt > 10.f && tilt < 40.f));
                const bool hover = mInside && r.pointInRect(mMouseX, mMouseY);
                if (!kvui::plate(r, accent, true, hover, false, on, false))
                {
                    dx_rect_2d(r, on ? kvui::withAlpha(accent, 0.30f) : (hover ? kvui::withAlpha(accent, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
                    dx_rect_2d(r, on || hover ? kvui::withAlpha(accent, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
                }
                queueText(labels[i], 0, (F32)(r.mLeft + r.mRight) / 2.f, (F32)(r.mTop + r.mBottom) / 2.f, on || hover ? kvpalette::tone(kvpalette::T_TEXT) : kvpalette::tone(kvpalette::T_DIM), DXFont::HCENTER, DXFont::VCENTER);
                Chip hit;
                hit.rect = r;
                hit.id = ids[i];
                mChips.push_back(hit);
            }
            y -= rh;
        }
        struct Row { S32 id; const char* label; const char* key; };
        const Row list[6] = {
            { C_PARCELS, "Parcel lines", "MiniMapShowPropertyLines" },
            { C_CONE, "View cone", "MiniMapCone" },
            { C_RINGS, "Range rings", "MiniMapRangeRings" },
            { C_NAMES, "Name on hover", "MiniMapNames" },
            { C_SWEEP, "Radar sweep", "MiniMapSweep" },
            { C_ROT, "Camera up", "MiniMapRotate" } };
        for (const Row& row : list)
        {
            const bool on = gSavedSettings.getBOOL(row.key);
            const LLRect r(left + 8, y, right - 8, y - rh);
            queueText(row.label, 0, (F32)r.mLeft + 2.f, (F32)(r.mTop + r.mBottom) / 2.f, kvpalette::tone(kvpalette::T_TEXT), DXFont::LEFT, DXFont::VCENTER);
            kvui::drawSwitch(r.mRight - 2, (r.mTop + r.mBottom) / 2, on, glass, accent);
            Chip hit;
            hit.rect = r;
            hit.id = row.id;
            mChips.push_back(hit);
            y -= rh;
        }
        // the colour scheme, the same chip every S24 window has
        {
            const S32 theme = kvui::windowTheme(this);
            const std::string label = std::string("DISP: ") + kvui::themeName(theme);
            const S32 tw = sm->getWidth(label) + 16;
            const LLRect r(right - 8 - tw, y, right - 8, y - (rh - 3));
            const bool hover = mInside && r.pointInRect(mMouseX, mMouseY);
            if (!kvui::plate(r, accent, true, hover, false, false, false))
            {
                dx_rect_2d(r, hover ? kvui::withAlpha(accent, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
                dx_rect_2d(r, hover ? kvui::withAlpha(accent, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
            }
            queueText(label, 0, (F32)(r.mLeft + r.mRight) / 2.f, (F32)(r.mTop + r.mBottom) / 2.f, hover ? kvpalette::tone(kvpalette::T_TEXT) : kvpalette::tone(kvpalette::T_DIM), DXFont::HCENTER, DXFont::VCENTER);
            Chip hit;
            hit.rect = r;
            hit.id = C_DISP;
            mChips.push_back(hit);
        }
    }
}

bool LLNetMap::handleChip(S32 x, S32 y)
{
    if (mChromeAlpha < 0.35f) { return false; }
    for (auto it = mChips.rbegin(); it != mChips.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        chipAction(it->id);
        return true;
    }
    return false;
}

void LLNetMap::chipAction(S32 id)
{
    auto flip = [](const char* key) { gSavedSettings.setBOOL(key, !gSavedSettings.getBOOL(key)); };
    switch (id)
    {
    case C_TILT: gSavedSettings.setF32("MiniMapTilt", gSavedSettings.getF32("MiniMapTilt") > 1.f ? 0.f : 54.7356f); break;
    case C_ZIN: setScale(mScale * 1.25f); break;
    case C_ZOUT: setScale(mScale / 1.25f); break;
    case C_ORIENT: flip("MiniMapRotate"); break;
    case C_DRAWER: mDrawerOpen = !mDrawerOpen; break;
    case C_TILT_FLAT: gSavedSettings.setF32("MiniMapTilt", 0.f); break;
    case C_TILT_LOW: gSavedSettings.setF32("MiniMapTilt", 28.f); break;
    case C_TILT_ISO: gSavedSettings.setF32("MiniMapTilt", 54.7356f); break;
    case C_PARCELS: flip("MiniMapShowPropertyLines"); break;
    case C_CONE: flip("MiniMapCone"); break;
    case C_RINGS: flip("MiniMapRangeRings"); break;
    case C_NAMES: flip("MiniMapNames"); break;
    case C_SWEEP: flip("MiniMapSweep"); break;
    case C_ROT: flip("MiniMapRotate"); break;
    case C_DISP: kvui::nextWindowTheme(this); break;
    default: break;
    }
}

F32 LLNetMap::getScaleForName(std::string scale_name)
{
    if (scale_name == "very close")
    {
        return LLNetMap::MAP_SCALE_VERY_CLOSE;
    }
    else if (scale_name == "close")
    {
        return LLNetMap::MAP_SCALE_CLOSE;
    }
    else if (scale_name == "medium")
    {
        return LLNetMap::MAP_SCALE_MEDIUM;
    }
    else if (scale_name == "far")
    {
        return LLNetMap::MAP_SCALE_FAR;
    }
    return 0.0f;
}

// static
bool LLNetMap::outsideSlop( S32 x, S32 y, S32 start_x, S32 start_y, S32 slop )
{
    S32 dx = x - start_x;
    S32 dy = y - start_y;

    return (dx <= -slop || slop <= dx || dy <= -slop || slop <= dy);
}

bool LLNetMap::handleHover( S32 x, S32 y, MASK mask )
{
    mInside = true;
    mMouseX = x;
    mMouseY = y;
    if (hasMouseCapture())
    {
        if (mPanning || outsideSlop(x, y, mMouseDown.mX, mMouseDown.mY, MOUSE_DRAG_SLOP))
        {
            // [S24] popped out: pan by the pointer's travel from the press, cursor left alone
            if (LLFloaterPopoutManager::isViewPoppedOut(this))
            {
                mPanning = true;
                mCurPan = mStartPan + LLVector2(static_cast<F32>(x - mMouseDown.mX), static_cast<F32>(y - mMouseDown.mY));
            }
            else
            {
                if (!mPanning)
                {
                    // Just started panning. Hide cursor.
                    mPanning = true;
                    gViewerWindow->hideCursor();
                }

                LLVector2 delta(static_cast<F32>(gViewerWindow->getCurrentMouseDX()),
                                static_cast<F32>(gViewerWindow->getCurrentMouseDY()));

                // Set pan to value at start of drag + offset
                mCurPan += delta;

                gViewerWindow->moveCursorToCenter();
            }
        }
    }

    if (mask & MASK_SHIFT)
    {
        // If shift is held, change the cursor to hint that the map can be
        // dragged. However, holding shift is not required to drag the map.
        gViewerWindow->setCursor( UI_CURSOR_TOOLPAN );
    }
    else
    {
        gViewerWindow->setCursor( UI_CURSOR_CROSS );
    }

    return true;
}

bool LLNetMap::isZoomChecked(const LLSD &userdata)
{
    std::string level = userdata.asString();
    F32         scale = getScaleForName(level);
    return scale == mScale;
}

void LLNetMap::setZoom(const LLSD &userdata)
{
    std::string level = userdata.asString();
    F32         scale = getScaleForName(level);
    if (scale != 0.0f)
    {
        setScale(scale);
    }
}

void LLNetMap::handleStopTracking (const LLSD& userdata)
{
    auto menu = static_cast<LLMenuGL*>(mPopupMenuHandle.get());
    if (menu)
    {
        menu->setItemEnabled ("Stop Tracking", false);
        LLTracker::stopTracking (LLTracker::isTracking(NULL));
    }
}

void LLNetMap::activateCenterMap(const LLSD &userdata) { mCentering = true; }

bool LLNetMap::isMapOrientationChecked(const LLSD &userdata)
{
    const std::string command_name = userdata.asString();
    const bool        rotate_map   = gSavedSettings.getBOOL("MiniMapRotate");
    if (command_name == "north_at_top")
    {
        return !rotate_map;
    }

    if (command_name == "camera_at_top")
    {
        return rotate_map;
    }

    return false;
}

void LLNetMap::setMapOrientation(const LLSD &userdata)
{
    const std::string command_name = userdata.asString();
    if (command_name == "north_at_top")
    {
        gSavedSettings.setBOOL("MiniMapRotate", false);
    }
    else if (command_name == "camera_at_top")
    {
        gSavedSettings.setBOOL("MiniMapRotate", true);
    }
}

void LLNetMap::popupShowAboutLand(const LLSD &userdata)
{
    // Update parcel selection. It's important to deselect land first so the "About Land" floater doesn't refresh with the old selection.
    LLViewerParcelMgr::getInstance()->deselectLand();
    LLParcelSelectionHandle selection = LLViewerParcelMgr::getInstance()->selectParcelAt(mPopupWorldPos);
    gMenuHolder->setParcelSelection(selection);

    LLFloaterReg::showInstance("about_land", LLSD(), false);
}

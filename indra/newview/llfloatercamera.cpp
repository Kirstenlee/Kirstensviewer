/**
 * @file llfloatercamera.cpp
 * @brief Container for camera control buttons (zoom, pan, orbit)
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

#include "llviewerprecompiledheaders.h"
#include "kvpalette.h"

#include "llfloatercamera.h"

#include "kvcamera.h"

// Library includes
#include "llfloaterreg.h"

// Viewer includes
#include "llagent.h"
#include "llagentcamera.h"
#include "llpresetsmanager.h"
#include "lljoystickbutton.h"
#include "llviewercontrol.h"
#include "llviewercamera.h"
#include "lltoolmgr.h"
#include "lltoolfocus.h"
#include "llslider.h"
#include "llfirstuse.h"
#include "llhints.h"
#include "lltabcontainer.h"
#include "llviewercamera.h"
#include "llvoavatarself.h"

bool LLFloaterCamera::sFreeCamera = false;
bool LLFloaterCamera::sAppearanceEditing = false;

void activate_camera_tool()
{
    LLToolMgr::getInstance()->setTransientTool(LLToolCamera::getInstance());
};

class LLCameraInfoPanel : public LLPanel
{
public:
    typedef std::function<LLVector3()> get_vector_t;

    LLCameraInfoPanel(
        const LLView* parent,
        const char* title,
        const LLCoordFrame& camera,
        const get_vector_t get_focus
    )
    : LLPanel([&]() -> LLPanel::Params
        {
            LLPanel::Params params;
            params.rect = LLRect(parent->getLocalRect());
            return params;
        }())
    , mTitle(title)
    , mCamera(camera)
    , mGetFocus(get_focus)
    , mFont(DXFont::getFontSansSerifBig())
    {
    }

    virtual void draw() override
    {
        LLPanel::draw();

        static const U32 HPADDING = 10;
        static const U32 VPADDING = 5;
        LLVector3 focus = mGetFocus();
        LLVector3 sight = focus - mCamera.mOrigin;
        std::pair<const char*, const LLVector3&> const data[] =
        {
            { "Origin:", mCamera.mOrigin },
            { "X Axis:", mCamera.mXAxis },
            { "Y Axis:", mCamera.mYAxis },
            { "Z Axis:", mCamera.mZAxis },
            { "Focus:", focus },
            { "Sight:", sight }
        };
        S32 width = getRect().getWidth();
        S32 height = getRect().getHeight();
        S32 row_count = 1 + sizeof(data) / sizeof(*data);
        S32 row_height = (height - VPADDING * 2) / row_count;
        S32 top = height - VPADDING - row_height / 2;
        mFont->renderUTF8(mTitle, 0, HPADDING, top, kvpalette::veil(1.f), DXFont::LEFT, DXFont::VCENTER);
        for (const auto& row : data)
        {
            top -= row_height;
            mFont->renderUTF8(row.first, 0, HPADDING, top, kvpalette::veil(1.f), DXFont::LEFT, DXFont::VCENTER);
            const LLVector3& vector = row.second;
            for (S32 i = 0; i < 3; ++i)
            {
                std::string text = llformat("%.6f", vector[i]);
                S32 right = width / 4 * (i + 2) - HPADDING;
                mFont->renderUTF8(text, 0, right, top, kvpalette::veil(1.f), DXFont::RIGHT, DXFont::VCENTER);
            }
        }
    }

private:
    const char* mTitle;
    const LLCoordFrame& mCamera;
    const get_vector_t mGetFocus;
    const DXFont* mFont;
};

//
// Member functions
//

// static
bool LLFloaterCamera::inFreeCameraMode()
{
    LLFloaterCamera* floater_camera = LLFloaterCamera::findInstance();
    if (floater_camera && floater_camera->mCurrMode == CAMERA_CTRL_MODE_FREE_CAMERA && gAgentCamera.getCameraMode() != CAMERA_MODE_MOUSELOOK)
    {
        return true;
    }
    return false;
}

// static
void LLFloaterCamera::resetCameraMode()
{
    LLFloaterCamera* floater_camera = LLFloaterCamera::findInstance();
    if (!floater_camera) return;
    floater_camera->switchMode(CAMERA_CTRL_MODE_PAN);
}

// static
bool LLFloaterCamera::isCameraRecorderPlaying()
{
    LLFloaterCamera* floater_camera = LLFloaterCamera::findInstance();
    if (floater_camera && floater_camera->mRecorderState == RECORDER_PLAYING)
    {
        return true;
    }
    return false;
}

// static - Update camera recorder independent of UI visibility
void LLFloaterCamera::updateCameraRecorder(F32 dt)
{
    LLFloaterCamera* floater_camera = LLFloaterCamera::findInstance();
    if (floater_camera)
    {
        floater_camera->updateRecorder(dt);
    }
}

// static
void LLFloaterCamera::onAvatarEditingAppearance(bool editing)
{
    sAppearanceEditing = editing;
    LLFloaterCamera* floater_camera = LLFloaterCamera::findInstance();
    if (!floater_camera) return;
    floater_camera->handleAvatarEditingAppearance(editing);
}

// static
void LLFloaterCamera::onDebugCameraToggled()
{
    if (LLFloaterCamera* instance = LLFloaterCamera::findInstance())
    {
        instance->showDebugInfo(LLView::sDebugCamera);
    }

    if (LLView::sDebugCamera)
    {
        LLFloaterReg::showInstanceOrBringToFront("camera");
    }
}

// S24: the height of the floater without the debug panels: the title bar and the view in its compact or opened layout
S32 LLFloaterCamera::getContentHeight() const
{
    return 22 + (mView ? mView->desiredHeight() : 140);
}

void LLFloaterCamera::showDebugInfo(bool show)
{
    // Initially LLPanel contains 1 child "view_border"
    if (show && mViewerCameraInfo->getChildCount() < 2)
    {
        mViewerCameraInfo->addChild(new LLCameraInfoPanel(mViewerCameraInfo, "Viewer Camera", *LLViewerCamera::getInstance(),
            []() { return LLViewerCamera::getInstance()->getPointOfInterest(); }));
        mAgentCameraInfo->addChild(new LLCameraInfoPanel(mAgentCameraInfo, "Agent Camera", gAgent.getFrameAgent(),
            []() { return gAgent.getPosAgentFromGlobal(gAgentCamera.calcFocusPositionTargetGlobal()); }));
    }

    // S24: the accordion panel makes getContentHeight() vary by
    // selection, so these two panels are positioned fresh from it every
    // call rather than cached - the old tab-container design could cache
    // a one-time offset precisely because ITS content height never
    // changed on its own. reshape()+translate() below counters
    // LLView::reshape()'s bottom-anchored growth, same idiom as
    // updateAccordionPanel() - see that function's comment.
    constexpr S32 DEBUG_PANEL_MARGIN = 5;
    constexpr S32 DEBUG_PANEL_HEIGHT = 150;
    const S32 content_height = getContentHeight();
    const S32 old_height = getRect().getHeight();

    const S32 width = mView ? mView->desiredWidth() : getRect().getWidth();
    if (show)
    {
        const S32 new_height = content_height + DEBUG_PANEL_MARGIN + (DEBUG_PANEL_HEIGHT * 2) + DEBUG_PANEL_MARGIN;
        reshape(width, new_height);
        translate(0, old_height - getRect().getHeight());

        S32 top = new_height - content_height - DEBUG_PANEL_MARGIN;
        mViewerCameraInfo->setRect(LLRect(0, top, getRect().getWidth(), top - DEBUG_PANEL_HEIGHT));
        top -= DEBUG_PANEL_HEIGHT;
        mAgentCameraInfo->setRect(LLRect(0, top, getRect().getWidth(), top - DEBUG_PANEL_HEIGHT));
    }
    else
    {
        reshape(width, content_height);
        translate(0, old_height - getRect().getHeight());
    }

    mAgentCameraInfo->setVisible(show);
    mViewerCameraInfo->setVisible(show);
}

void LLFloaterCamera::handleAvatarEditingAppearance(bool editing)
{
}

void LLFloaterCamera::update()
{
    ECameraControlMode mode = determineMode();
    if (mode != mCurrMode)
    {
        setMode(mode);
    }
}

void LLFloaterCamera::draw()
{
    // Note: updateRecorder is now called from main loop via updateCameraRecorder()
    // to ensure playback continues even when UI is hidden
    // a minimised window keeps its bar: sizing it to the view would stretch the bar back out
    if (mView && !isMinimized())
    {
        // S24: opening the tabs or closing them, or a rect the old floater saved, changes the size the view wants
        const S32 want_h = getContentHeight() + (LLView::sDebugCamera ? 310 : 0);
        if (getRect().getHeight() != want_h || getRect().getWidth() != mView->desiredWidth())
        {
            showDebugInfo(LLView::sDebugCamera);
        }
    }
    LLFloater::draw();
}



void LLFloaterCamera::toPrevMode()
{
    switchMode(mPrevMode);
}

// static
void LLFloaterCamera::onLeavingMouseLook()
{
    LLFloaterCamera* floater_camera = LLFloaterCamera::findInstance();
    if (floater_camera)
    {
        if(floater_camera->inFreeCameraMode())
        {
            activate_camera_tool();
        }
    }
}

LLFloaterCamera* LLFloaterCamera::findInstance()
{
    return LLFloaterReg::findTypedInstance<LLFloaterCamera>("camera");
}

void LLFloaterCamera::onOpen(const LLSD& key)
{
    LLFirstUse::viewPopup();

    // Returns to previous mode, see EXT-2727(View tool should remember state).
    // In case floater was just hidden and it isn't reset the mode
    // just update state to current one. Else go to previous.
    if (mClosed)
        toPrevMode();
    mClosed = false;

    populatePresetCombo();

    showDebugInfo(LLView::sDebugCamera);
}

void LLFloaterCamera::onClose(bool app_quitting)
{
    //We don't care of camera mode if app is quitting
    if (app_quitting)
        return;
    // It is necessary to reset mCurrMode to CAMERA_CTRL_MODE_PAN so
    // to avoid seeing an empty floater when reopening the control.
    if (mCurrMode == CAMERA_CTRL_MODE_FREE_CAMERA)
        mCurrMode = CAMERA_CTRL_MODE_PAN;
    // When mCurrMode is in CAMERA_CTRL_MODE_PAN
    // switchMode won't modify mPrevMode, so force it here.
    // It is needed to correctly return to previous mode on open, see EXT-2727.
    if (mCurrMode == CAMERA_CTRL_MODE_PAN)
        mPrevMode = CAMERA_CTRL_MODE_PAN;

    switchMode(CAMERA_CTRL_MODE_PAN);
    mClosed = true;

    gAgent.setMovementLocked(false);
}

LLFloaterCamera::LLFloaterCamera(const LLSD& val)
:   LLFloater(val),
    mClosed(false),
    mCurrMode(CAMERA_CTRL_MODE_PAN),
    mPrevMode(CAMERA_CTRL_MODE_PAN),
    mRecorderState(RECORDER_STOPPED),
    mRecordStartTime(0.0f),
    mPlaybackStartTime(0.0f),
    mPlaybackCurrentTime(0.0f),
    mPlaybackIndex(0)
{
    LLHints::getInstance()->registerHintTarget("view_popup", getHandle());
}

// virtual
bool LLFloaterCamera::postBuild()
{
    updateTransparency(TT_ACTIVE); // force using active floater transparency (STORM-730)

    mAgentCameraInfo = getChild<LLPanel>("agent_camera_info");
    mViewerCameraInfo = getChild<LLPanel>("viewer_camera_info");
    mView = getChild<KVCameraView>("camera_view");
    LLPresetsManager::getInstance()->setPresetListChangeCameraCallback(boost::bind(&LLFloaterCamera::populatePresetCombo, this));

    // Ensure playback speed defaults to 1.0x (normal speed)
    if (gSavedSettings.getF32("CameraRecorderPlaybackSpeed") != 1.0f)
    {
        gSavedSettings.setF32("CameraRecorderPlaybackSpeed", 1.0f);
    }

    update();

    // ensure that appearance mode is handled while building. See EXT-7796.
    handleAvatarEditingAppearance(sAppearanceEditing);

    return LLFloater::postBuild();
}

F32 LLFloaterCamera::getCurrentTransparency()
{

    static LLCachedControl<F32> camera_opacity(gSavedSettings, "CameraOpacity");
    static LLCachedControl<F32> active_floater_transparency(gSavedSettings, "ActiveFloaterTransparency");
    return llmin(camera_opacity(), active_floater_transparency());

}

ECameraControlMode LLFloaterCamera::determineMode()
{
    if (sAppearanceEditing)
    {
        // this is the only enabled camera mode while editing agent appearance.
        return CAMERA_CTRL_MODE_PAN;
    }

    LLTool* curr_tool = LLToolMgr::getInstance()->getCurrentTool();
    if (curr_tool == LLToolCamera::getInstance())
    {
        return CAMERA_CTRL_MODE_FREE_CAMERA;
    }

    if (gAgentCamera.getCameraMode() == CAMERA_MODE_MOUSELOOK)
    {
        return CAMERA_CTRL_MODE_PRESETS;
    }

    return CAMERA_CTRL_MODE_PAN;
}


void clear_camera_tool()
{
    LLToolMgr* tool_mgr = LLToolMgr::getInstance();
    if (tool_mgr->usingTransientTool() &&
        tool_mgr->getCurrentTool() == LLToolCamera::getInstance())
    {
        tool_mgr->clearTransientTool();
    }
}


void LLFloaterCamera::setMode(ECameraControlMode mode)
{
    if (mode != mCurrMode)
    {
        mPrevMode = mCurrMode;
        mCurrMode = mode;
    }
}

void LLFloaterCamera::switchMode(ECameraControlMode mode)
{
    switch (mode)
    {
    case CAMERA_CTRL_MODE_PRESETS:
    case CAMERA_CTRL_MODE_PAN:
        sFreeCamera = false;
        setMode(mode); // depends onto sFreeCamera
        clear_camera_tool();
        break;

    case CAMERA_CTRL_MODE_FREE_CAMERA:
        sFreeCamera = true;
        setMode(mode);
        activate_camera_tool();
        break;

    default:
        //normally we won't occur here
        llassert_always(false);
    }
}

// static
void LLFloaterCamera::onClickCameraItem(const LLSD& param)
{
    std::string name = param.asString();

    if ("mouselook_view" == name)
    {
        gAgentCamera.changeCameraToMouselook();
    }
    else if ("object_view" == name)
    {
        LLFloaterCamera* camera_floater = LLFloaterCamera::findInstance();
        if (camera_floater)
        {
            camera_floater->switchMode(CAMERA_CTRL_MODE_FREE_CAMERA);
        }
    }
    else
    {
        LLFloaterCamera* camera_floater = LLFloaterCamera::findInstance();
        if (camera_floater)
            camera_floater->switchMode(CAMERA_CTRL_MODE_PAN);
        switchToPreset(name);
    }
}

// static
void LLFloaterCamera::switchToPreset(const std::string& name)
{
    sFreeCamera = false;
    clear_camera_tool();
    if (PRESETS_REAR_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_REAR_VIEW);
    }
    else if (PRESETS_SIDE_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_GROUP_VIEW);
    }
    else if (PRESETS_FRONT_VIEW == name)
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_FRONT_VIEW);
    }
    else
    {
        gAgentCamera.switchCameraPreset(CAMERA_PRESET_CUSTOM);
    }

    if (gSavedSettings.getString("PresetCameraActive") != name)
    {
        LLPresetsManager::getInstance()->loadPreset(PRESETS_CAMERA, name);
    }

    if (isAgentAvatarValid() && gAgentAvatarp->getParent())
    {
        LLQuaternion sit_rot(gSavedSettings.getLLSD("AvatarSitRotation"));
        if (sit_rot != LLQuaternion())
        {
            gAgent.rotate(~gAgent.getFrameAgent().getQuaternion());
            gAgent.rotate(sit_rot);
        }
        else
        {
            gAgentCamera.rotateToInitSitRot();
        }
    }
    gAgentCamera.resetCameraZoomFraction();

    LLFloaterCamera* camera_floater = LLFloaterCamera::findInstance();
    if (camera_floater)
    {
        camera_floater->switchMode(CAMERA_CTRL_MODE_PRESETS);
    }
}

// the saved presets changed: the view loads the list itself the next time it draws
void LLFloaterCamera::populatePresetCombo()
{
    if (gSavedSettings.getString("PresetCameraActive").empty())
    {
        gSavedSettings.setU32("CameraPresetType", CAMERA_PRESET_CUSTOM);
    }
    if (mView)
    {
        mView->presetsChanged();
    }
}

//
// Camera Recorder Implementation
//

void LLFloaterCamera::onCameraRecord()
{
    if (mRecorderState == RECORDER_RECORDING)
    {
        return;
    }

    mCameraKeyframes.clear();
    mRecorderState = RECORDER_RECORDING;
    mRecordStartTime = LLTimer::getElapsedSeconds();

    gAgentCamera.unlockView();
    gAgentCamera.setFocusOnAvatar(false, false);

}

void LLFloaterCamera::onCameraStop()
{
    if (mRecorderState == RECORDER_STOPPED)
    {
        return;
    }

    mRecorderState = RECORDER_STOPPED;
    mPlaybackCurrentTime = 0.0f;
    gAgentCamera.setFocusOnAvatar(true, true);
}

void LLFloaterCamera::onCameraClear()
{
    mCameraKeyframes.clear();
    mRecorderState = RECORDER_STOPPED;
    mRecordStartTime = 0.0f;
    mPlaybackStartTime = 0.0f;
    mPlaybackCurrentTime = 0.0f;
}

void LLFloaterCamera::onCameraPlay()
{
    if (mCameraKeyframes.empty())
    {
        return;
    }

    if (mRecorderState == RECORDER_PLAYING)
    {
        return;
    }

    mRecorderState = RECORDER_PLAYING;
    mPlaybackStartTime = LLTimer::getElapsedSeconds();
    mPlaybackCurrentTime = 0.0f;
    mPlaybackIndex = 0;

    // Unlock camera from avatar tracking
    gAgentCamera.unlockView();
    gAgentCamera.setFocusOnAvatar(false, false);
    // Don't lock movement - avatar can walk independently (keyboard or double-click)

}

void LLFloaterCamera::onCameraPause()
{
    if (mRecorderState == RECORDER_PLAYING)
    {
        mRecorderState = RECORDER_PAUSED;
        }
}

void LLFloaterCamera::updateRecorder(F32 dt)
{
    F32 current_time = LLTimer::getElapsedSeconds();
    F32 interval = gSavedSettings.getF32("CameraRecorderInterval");
    F32 max_duration = gSavedSettings.getF32("CameraRecorderMaxDuration");

    if (mRecorderState == RECORDER_RECORDING)
    {
        F32 elapsed = current_time - mRecordStartTime;

        if (elapsed >= max_duration)
        {
            onCameraStop();
            return;
        }

        // Fixed 60fps capture for consistent smooth playback
        if (mCameraKeyframes.empty() || (elapsed - mCameraKeyframes.back().timestamp) >= interval)
        {
            CameraKeyframe keyframe;
            keyframe.timestamp = elapsed;
            keyframe.position = LLViewerCamera::getInstance()->getOrigin();
            keyframe.rotation = LLViewerCamera::getInstance()->getQuaternion();
            keyframe.fov = LLViewerCamera::getInstance()->getView();

            mCameraKeyframes.push_back(keyframe);
        }
    }
    else if (mRecorderState == RECORDER_PLAYING)
    {
        if (mCameraKeyframes.empty())
        {
            onCameraStop();
            return;
        }

        F32 playback_speed = gSavedSettings.getF32("CameraRecorderPlaybackSpeed");
        F32 elapsed = (current_time - mPlaybackStartTime) * playback_speed;
        mPlaybackCurrentTime = elapsed;

        F32 total_duration = mCameraKeyframes.back().timestamp;

        if (elapsed >= total_duration)
        {
            bool loop = gSavedSettings.getBOOL("CameraRecorderLoop");
            if (loop)
            {
                mPlaybackStartTime = current_time;
                mPlaybackCurrentTime = 0.0f;
                mPlaybackIndex = 0;
                elapsed = 0.0f;
            }
            else
            {
                onCameraStop();
                return;
            }
        }

        // Optimized search - start from last known index instead of linear search
        while (mPlaybackIndex < mCameraKeyframes.size() - 1 && 
               mCameraKeyframes[mPlaybackIndex + 1].timestamp < elapsed)
        {
            mPlaybackIndex++;
        }

        if (mPlaybackIndex < mCameraKeyframes.size() - 1)
        {
            const CameraKeyframe& k1 = mCameraKeyframes[mPlaybackIndex];
            const CameraKeyframe& k2 = mCameraKeyframes[mPlaybackIndex + 1];

            F32 t = (elapsed - k1.timestamp) / (k2.timestamp - k1.timestamp);
            t = llclamp(t, 0.0f, 1.0f); // Prevent overshooting

            bool smooth = gSavedSettings.getBOOL("CameraRecorderSmoothInterpolation");
            if (smooth)
            {
                t = smoothstep(t);
            }

            LLVector3 pos = interpolatePosition(k1, k2, t);
            LLQuaternion rot = interpolateRotation(k1, k2, t);
            F32 fov = lerp(k1.fov, k2.fov, t);

            // Directly set viewer camera, bypassing agent camera system
            LLViewerCamera* camera = LLViewerCamera::getInstance();
            camera->setOrigin(pos);
            camera->setView(fov);

            LLMatrix3 rotation_matrix(rot);
            LLVector3 at = LLVector3::x_axis * rotation_matrix;
            LLVector3 left = LLVector3::y_axis * rotation_matrix;
            LLVector3 up = LLVector3::z_axis * rotation_matrix;
            camera->setAxes(at, left, up);
        }
    }

}

LLVector3 LLFloaterCamera::interpolatePosition(const CameraKeyframe& k1, const CameraKeyframe& k2, F32 t)
{
    return lerp(k1.position, k2.position, t);
}

LLQuaternion LLFloaterCamera::interpolateRotation(const CameraKeyframe& k1, const CameraKeyframe& k2, F32 t)
{
    return slerp(t, k1.rotation, k2.rotation);
}

F32 LLFloaterCamera::smoothstep(F32 t)
{
    return t * t * (3.0f - 2.0f * t);
}


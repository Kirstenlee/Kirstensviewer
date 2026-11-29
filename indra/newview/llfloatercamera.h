/**
 * @file llfloatercamera.h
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

#ifndef LLFLOATERCAMERA_H
#define LLFLOATERCAMERA_H

#include "llfloater.h"
#include "lliconctrl.h"
#include "lltextbox.h"
#include "llflatlistview.h"

class LLFloaterReg;
class KVCameraView;

enum ECameraControlMode
{
    CAMERA_CTRL_MODE_PAN,
    CAMERA_CTRL_MODE_FREE_CAMERA,
    CAMERA_CTRL_MODE_PRESETS
};

class LLFloaterCamera : public LLFloater
{
    friend class LLFloaterReg;
    friend class KVCameraView;

public:
    /* whether in free camera mode */
    static bool inFreeCameraMode();
    /* callback for camera items selection changing */
    static void onClickCameraItem(const LLSD& param);

    static void onLeavingMouseLook();

    /** resets current camera mode to orbit mode */
    static void resetCameraMode();

    /** Called when Avatar is entered/exited editing appearance mode */
    static void onAvatarEditingAppearance(bool editing);

    /** Called when opening and when "Advanced | Debug Camera" menu item is toggled */
    static void onDebugCameraToggled();

    /** Check if camera recorder is playing back - prevents agent camera updates */
    static bool isCameraRecorderPlaying();

    /** Static update for camera recorder - called from main loop, independent of UI visibility */
    static void updateCameraRecorder(F32 dt);

    /* determines actual mode and updates ui */
    void update();

    /*switch to one of the camera presets (front, rear, side)*/
    static void switchToPreset(const std::string& name);

    virtual void onOpen(const LLSD& key);
    virtual void onClose(bool app_quitting);
    virtual void draw();

    void populatePresetCombo();

private:

    LLFloaterCamera(const LLSD& val);
    ~LLFloaterCamera() {};

    /* return instance if it exists - created by LLFloaterReg */
    static LLFloaterCamera* findInstance();

    /*virtual*/ bool postBuild();

    F32 getCurrentTransparency();

    ECameraControlMode determineMode();

    /* resets to the previous mode */
    void toPrevMode();

    /* sets a new mode and performs related actions */
    void switchMode(ECameraControlMode mode);

    /* sets a new mode preserving previous one and updates ui*/
    void setMode(ECameraControlMode mode);

    void handleAvatarEditingAppearance(bool editing);

    void showDebugInfo(bool show);

    // set to true when free camera mode is selected in modes list
    // remains true until preset camera mode is chosen, or pan button is clicked, or escape pressed
    static bool sFreeCamera;
    static bool sAppearanceEditing;
    bool mClosed;
    ECameraControlMode mPrevMode;
    ECameraControlMode mCurrMode;

    LLPanel* mViewerCameraInfo { nullptr };
    LLPanel* mAgentCameraInfo { nullptr };

    // S24: the whole body is one custom-drawn view (kvcamera.cpp). The floater is as wide as the view wants and as tall as the
    // view's compact or opened layout, plus the two debug panels when they are on; draw() keeps it so.
    KVCameraView* mView { nullptr };
    S32 getContentHeight() const;

    // Camera Recorder
    struct CameraKeyframe
    {
        F32 timestamp;
        LLVector3 position;
        LLQuaternion rotation;
        F32 fov;
    };

    enum ERecorderState
    {
        RECORDER_STOPPED,
        RECORDER_RECORDING,
        RECORDER_PLAYING,
        RECORDER_PAUSED
    };

    std::vector<CameraKeyframe> mCameraKeyframes;
    ERecorderState mRecorderState;
    F32 mRecordStartTime;
    F32 mPlaybackStartTime;
    F32 mPlaybackCurrentTime;
    size_t mPlaybackIndex;

    void onCameraRecord();
    void onCameraStop();
    void onCameraClear();
    void onCameraPlay();
    void onCameraPause();
    void updateRecorder(F32 dt);
    LLVector3 interpolatePosition(const CameraKeyframe& k1, const CameraKeyframe& k2, F32 t);
    LLQuaternion interpolateRotation(const CameraKeyframe& k1, const CameraKeyframe& k2, F32 t);
    F32 smoothstep(F32 t);
};

#endif

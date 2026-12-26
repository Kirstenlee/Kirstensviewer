/**
 * @file llviewercamera.cpp
 * @brief LLViewerCamera class implementation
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

#define LLVIEWERCAMERA_CPP
#include "llviewercamera.h"

 // Viewer includes
#include "llagent.h"
#include "llagentcamera.h"
#include "llmatrix4a.h"
#include "llviewercontrol.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"
#include "llvovolume.h"
#include "llworld.h"
#include "lltoolmgr.h"
#include "llviewerjoystick.h"

// Linden library includes
#include "lldrawable.h"
#include "llface.h"
#include "llquaternion.h"
#include "llwindow.h"           // getPixelAspectRatio()
#include "lltracerecording.h"
#include "llenvironment.h"

#include "krlvcamera.h" // KRLV_TOUCHPOINT: @camzoommax/min, @setcam_fovmin/max gates, see krlv/README.md

// System includes
#include <iomanip> // for setprecision

LLTrace::CountStatHandle<> LLViewerCamera::sVelocityStat("camera_velocity");
LLTrace::CountStatHandle<> LLViewerCamera::sAngularVelocityStat("camera_angular_velocity");

LLViewerCamera::eCameraID LLViewerCamera::sCurCameraID = LLViewerCamera::CAMERA_WORLD;

// +-------------------------------------------------------------------------+
// | CAMERA FRAME                                                            |
// +-------------------------------------------------------------------------+

LLViewerCamera::LLViewerCamera() : LLCamera()
{
	calcProjection(getFar());
	mCameraFOVDefault = DEFAULT_FIELD_OF_VIEW;
	mPrevCameraFOVDefault = DEFAULT_FIELD_OF_VIEW;
	mCosHalfCameraFOV = cosf(mCameraFOVDefault * 0.5f);
	mPixelMeterRatio = 0.f;
	mScreenPixelArea = 0;
	mAverageSpeed = 0.f;
	mAverageAngularSpeed = 0.f;
	// Auto-adjust smoothing - initialize to 0 to trigger auto-detection
	mStereoSmoothFocalDistance = 0.0f;
	mStereoSmoothStrength = 1.0f;

	LLPointer<LLControlVariable> cntrl_ptr = gSavedSettings.getControl("CameraAngle");
	if (cntrl_ptr.notNull())
	{
		cntrl_ptr->getCommitSignal()->connect([](LLControlVariable* control, const LLSD& value, const LLSD& previous)
			{
				LLViewerCamera::getInstance()->setDefaultFOV((F32)value.asReal());
			});
	}
}

bool LLViewerCamera::updateCameraLocation(const LLVector3& center, const LLVector3& up_direction, const LLVector3& point_of_interest)
{
	// do not update if avatar didn't move
	if (!LLViewerJoystick::getInstance()->getCameraNeedsUpdate())
	{
		return true;
	}

	LLVector3 last_position = getOrigin();
	LLVector3 last_axis = getAtAxis();

	mLastPointOfInterest = point_of_interest;

	LLViewerRegion* regp = LLWorld::instance().getRegionFromPosAgent(getOrigin());
	if (!regp)
	{
		regp = gAgent.getRegion();
	}

	F32 water_height = regp ? regp->getWaterHeight() : 0.f;

	LLVector3 origin = center;

	// Move origin[VZ] far enough (up or down) from the water surface
	static const F32 MIN_DIST_TO_WATER = 0.2f;
	F32& zpos = origin.mV[VZ];
	if (zpos < water_height + MIN_DIST_TO_WATER)
	{
		if (zpos >= water_height)
		{
			zpos = water_height + MIN_DIST_TO_WATER;
		}
		else if (zpos > water_height - MIN_DIST_TO_WATER)
		{
			zpos = water_height - MIN_DIST_TO_WATER;
		}
	}

	LLVector3 at(point_of_interest - origin);
	at.normalize();
	if (at.isNull() || !at.isFinite())
		return false;

	LLVector3 left(up_direction % at);
	left.normalize();
	if (left.isNull() || !left.isFinite())
		return false;

	LLVector3 up = at % left;
	up.normalize();
	if (up.isNull() || !up.isFinite())
		return false;

	setOrigin(origin);
	setAxes(at, left, up);

	mVelocityDir = origin - last_position;
	F32 dpos = mVelocityDir.normVec();
	LLQuaternion rotation;
	rotation.shortestArc(last_axis, getAtAxis());

	F32 drot, x, y, z;
	rotation.getAngleAxis(&drot, &x, &y, &z);

	add(sVelocityStat, dpos);
	add(sAngularVelocityStat, drot);

	mAverageSpeed = (F32)LLTrace::get_frame_recording().getPeriodMeanPerSec(sVelocityStat, 50);
	mAverageAngularSpeed = (F32)LLTrace::get_frame_recording().getPeriodMeanPerSec(sAngularVelocityStat);
	mCosHalfCameraFOV = cosf(0.5f * getView() * llmax(1.0f, getAspect()));

	// update pixel meter ratio using default fov, not modified one
	mPixelMeterRatio = (F32)(getViewHeightInPixels() / (2.f * tanf(mCameraFOVDefault * 0.5f)));
	// update screen pixel area
	mScreenPixelArea = (S32)((F32)getViewHeightInPixels() * ((F32)getViewHeightInPixels() * getAspect()));

	return true;
}

const LLMatrix4& LLViewerCamera::getProjection() const
{
	calcProjection(getFar());
	return mProjectionMatrix;
}

const LLMatrix4& LLViewerCamera::getModelview() const
{
	LLMatrix4 cfr(OGL_TO_CFR_ROTATION);
	getMatrixToLocal(mModelviewMatrix);
	mModelviewMatrix *= cfr;
	return mModelviewMatrix;
}

// +-------------------------------------------------------------------------+
// | PROJECTION                                                              |
// +-------------------------------------------------------------------------+

void LLViewerCamera::calcProjection(const F32 far_distance) const
{
	F32 fov_y = getView();
	F32 z_far = far_distance;
	F32 z_near = getNear();
	F32 aspect = getAspect();

	F32 f = 1 / tan(fov_y * 0.5f);

	mProjectionMatrix.setZero();
	mProjectionMatrix.mMatrix[0][0] = f / aspect;
	mProjectionMatrix.mMatrix[1][1] = f;
	mProjectionMatrix.mMatrix[2][2] = (z_far + z_near) / (z_near - z_far);
	mProjectionMatrix.mMatrix[3][2] = (2 * z_far * z_near) / (z_near - z_far);
	mProjectionMatrix.mMatrix[2][3] = -1;
}

// Sets up opengl state for 3D drawing.  If for selection, also
// sets up a pick matrix.  x and y are ignored if for_selection is false.
// The picking region is centered on x,y and has the specified width and
// height.

//static
void LLViewerCamera::updateFrustumPlanes(LLCamera& camera, bool ortho, bool zflip, bool no_hacks)
{
	glm::ivec4 viewport = glm::make_vec4((S32*)gDXViewport);
	glm::mat4 model = get_current_modelview();
	glm::mat4 proj = get_current_projection();

	// S24 : glm::unProject() inverts proj * model on every call, and this function unprojects eight corners of
	// the same matrix, a dozen or more times a frame. The inverse is taken once and the rest of unProjectNO()
	// (glm/ext/matrix_projection.inl) is repeated here exactly.
	static_assert(!(GLM_CONFIG_CLIP_CONTROL & GLM_CLIP_CONTROL_ZO_BIT), "unproject below is the [-1,1] depth convention");
	const glm::mat4 inverse_proj_model = glm::inverse(proj * model);
	auto unproject = [&inverse_proj_model, &viewport](const glm::vec3& win) -> glm::vec3
	{
		glm::vec4 tmp(win, 1.f);
		tmp.x = (tmp.x - (float)viewport[0]) / (float)viewport[2];
		tmp.y = (tmp.y - (float)viewport[1]) / (float)viewport[3];
		tmp = tmp * 2.f - 1.f;

		glm::vec4 obj = inverse_proj_model * tmp;
		obj /= obj.w;
		return glm::vec3(obj);
	};

	LLVector3 frust[8];

	glm::vec3 obj = {};
	if (no_hacks)
	{
		obj = unproject(glm::vec3(viewport[0], viewport[1], 0));
		frust[0].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1], 0));
		frust[1].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1] + viewport[3], 0));
		frust[2].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0], viewport[1] + viewport[3], 0));
		frust[3].setVec(glm::value_ptr(obj));

		obj = unproject(glm::vec3(viewport[0], viewport[1], 1));
		frust[4].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1], 1));
		frust[5].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1] + viewport[3], 1));
		frust[6].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0], viewport[1] + viewport[3], 1));
		frust[7].setVec(glm::value_ptr(obj));
	}
	else if (zflip)
	{
		obj = unproject(glm::vec3(viewport[0], viewport[1] + viewport[3], 0));
		frust[0].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1] + viewport[3], 0));
		frust[1].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1], 0));
		frust[2].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0], viewport[1], 0));
		frust[3].setVec(glm::value_ptr(obj));

		obj = unproject(glm::vec3(viewport[0], viewport[1] + viewport[3], 1));
		frust[4].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1] + viewport[3], 1));
		frust[5].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1], 1));
		frust[6].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0], viewport[1], 1));
		frust[7].setVec(glm::value_ptr(obj));

		for (U32 i = 0; i < 4; i++)
		{
			frust[i + 4] = frust[i + 4] - frust[i];
			frust[i + 4].normVec();
			frust[i + 4] = frust[i] + frust[i + 4] * camera.getFar();
		}
	}
	else
	{
		obj = unproject(glm::vec3(viewport[0], viewport[1], 0));
		frust[0].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1], 0));
		frust[1].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0] + viewport[2], viewport[1] + viewport[3], 0));
		frust[2].setVec(glm::value_ptr(obj));
		obj = unproject(glm::vec3(viewport[0], viewport[1] + viewport[3], 0));
		frust[3].setVec(glm::value_ptr(obj));

		if (ortho)
		{
			LLVector3 far_shift = camera.getAtAxis() * camera.getFar() * 2.f;
			for (U32 i = 0; i < 4; i++)
			{
				frust[i + 4] = frust[i] + far_shift;
			}
		}
		else
		{
			for (U32 i = 0; i < 4; i++)
			{
				LLVector3 vec = frust[i] - camera.getOrigin();
				vec.normVec();
				frust[i + 4] = camera.getOrigin() + vec * camera.getFar();
			}
		}
	}

	camera.calcAgentFrustumPlanes(frust);
}

void LLViewerCamera::setPerspective(bool for_selection,
	S32 x, S32 y_from_bot, S32 width, S32 height,
	bool limit_select_distance,
	F32 z_near, F32 z_far)
{
	// Calculate common values at the start
	F32 fov_y = getView(); // Vertical FOV in RADS for the frustum projection
	F32 aspect = getAspect(); // returns float mAspect width / height
	F32 fov_y_projection = getView() * RAD_TO_DEG; // For the normal projection

	bool z_default_far = (z_far <= 0); // Logic to avoid negative numbers
	if (z_default_far) z_far = getFar(); // In Meters
	if (z_near <= 0) z_near = getNear(); // In Meters

	static LLCachedControl <F32> FOV_multiplier(gSavedSettings, ("StereoFOVmultiplier"));
	static LLCachedControl <F32> z_near_offset(gSavedSettings, ("StereoZnear"));
	bool stereo_enabled = gSavedSettings.getBOOL("StereoMode");

	// Per-eye stereo offset/smoothing (StereoFocalDistance/Strength/AutoAdjust/EyeSeparation) belongs
	// entirely to rotateToEye(), which owns mStereoSmoothFocalDistance/mStereoSmoothStrength - do not
	// recompute or overwrite them here.
	const float rads = fov_y * FOV_multiplier;
	const float wd2 = (z_near + z_near_offset) * tan(rads);

	// Symmetric frustum for both eyes; rotateToEye()'s camera translation alone provides stereo
	// separation (parallel-axis method). Avoids the toe-in/asymmetric-frustum artifacts (keystoning,
	// compound parallax) of the previous approach.

	// Define symmetric frustum (identical for both eyes except viewing position)
	float left = -(aspect * wd2);
	float right = (aspect * wd2);
	float top = wd2;
	float bottom = -wd2;

	// Load camera view matrix
	gDX.matrixMode(DXRender::MM_PROJECTION);
	gDX.loadIdentity();

	glm::mat4 proj_mat = glm::identity<glm::mat4>();

	if (for_selection)
	{
		// make a tiny little viewport
		// anything drawn into this viewport will be "selected"

		glm::ivec4 viewport(gViewerWindow->getWorldViewRectRaw().mLeft,
			gViewerWindow->getWorldViewRectRaw().mBottom,
			gViewerWindow->getWorldViewRectRaw().getWidth(),
			gViewerWindow->getWorldViewRectRaw().getHeight());

		proj_mat = glm::pickMatrix(glm::vec2(x + width / 2.f, y_from_bot + height / 2.f), glm::vec2((F32)width, (F32)height), viewport);

		if (limit_select_distance)
		{
			// ...select distance from control
			z_far = gSavedSettings.getF32("MaxSelectDistance");
		}
		else
		{
			z_far = gAgentCamera.mDrawDistance;
		}
	}
	else
	{
		// Only override the far clip if it's not passed in explicitly.
		if (z_default_far)
		{
			z_far = MAX_FAR_CLIP;
		}
		gDXViewport[0] = x;
		gDXViewport[1] = y_from_bot;
		gDXViewport[2] = width;
		gDXViewport[3] = height;
	}

	calcProjection(z_far); // Update the projection matrix cache
	// If stereo is OFF → symmetric frustum
	if (!stereo_enabled)
	{
		// Symmetric frustum derived from FOV + aspect
		float t = z_near * tanf(fov_y * 0.5f);
		float b = -t;
		float r = t * aspect;
		float l = -r;

		// Must multiply the pick matrix (glm::pickMatrix above) by the frustum, not replace it, or the
		// narrow pick region around the cursor is destroyed and selection uses the full-screen frustum.
		if (for_selection)
		{
			proj_mat = proj_mat * glm::frustum(l, r, b, t, z_near, z_far);
		}
		else
		{
			proj_mat = glm::frustum(l, r, b, t, z_near, z_far);
		}
	}
	else
	{
		// Stereo enabled → use asymmetric frustum. Same multiply-not-replace reasoning as above applies.
		if (for_selection)
		{
			proj_mat = proj_mat * glm::frustum(left, right, bottom, top, z_near, z_far);
		}
		else
		{
			proj_mat = glm::frustum(left, right, bottom, top, z_near, z_far);
		}
	}

	// [S24] after the frustum, so it is not overwritten
	if (!for_selection && (mCaptureJitterX != 0.f || mCaptureJitterY != 0.f))
	{
		proj_mat = glm::translate(glm::vec3(mCaptureJitterX, mCaptureJitterY, 0.f)) * proj_mat;
	}

	// Load into GL

	gDX.loadMatrix(glm::value_ptr(proj_mat));

	set_current_projection(proj_mat);

	gDX.matrixMode(DXRender::MM_MODELVIEW);

	glm::mat4 modelview(glm::make_mat4((F32*)OGL_TO_CFR_ROTATION));

	F32 dx_matrix[16];

	getDirectXTransform(dx_matrix);

	modelview *= glm::make_mat4(dx_matrix);

	// Per-eye camera position offset is handled by rotateToEye() in llviewerdisplay.cpp, not here -
	// avoids duplicate offsets compounding.

	gDX.loadMatrix(glm::value_ptr(modelview));

	if (for_selection && (width > 1 || height > 1))
	{
		// NB: as of this writing, i believe the code below is broken (doesn't take into account the world view, assumes entire window)
		// however, it is also unused (the GL matricies are used for selection, (see LLCamera::sphereInFrustum())) and so i'm not
		// comfortable hacking on it.
		calculateFrustumPlanesFromWindow((F32)(x - width / 2) / (F32)gViewerWindow->getWindowWidthScaled() - 0.5f,
			(F32)(y_from_bot - height / 2) / (F32)gViewerWindow->getWindowHeightScaled() - 0.5f,
			(F32)(x + width / 2) / (F32)gViewerWindow->getWindowWidthScaled() - 0.5f,
			(F32)(y_from_bot + height / 2) / (F32)gViewerWindow->getWindowHeightScaled() - 0.5f);
	}

	// if not picking, cache various GL matrices
	if (!for_selection)
	{
		// Save GL matrices for access elsewhere in code, especially project_world_to_screen
		set_current_modelview(modelview);
	}

	updateFrustumPlanes(*this);
}

// +-------------------------------------------------------------------------+
// | SCREEN AND WORLD                                                        |
// +-------------------------------------------------------------------------+

// Uses the last GL matrices set in set_perspective to project a point from
// screen coordinates to the agent's region.
void LLViewerCamera::projectScreenToPosAgent(const S32 screen_x, const S32 screen_y, LLVector3* pos_agent) const
{
	glm::vec3 agent_coord = glm::unProject(glm::vec3(screen_x, screen_y, 0.f), get_current_modelview(), get_current_projection(), glm::make_vec4(gDXViewport));
	pos_agent->setVec((F32)agent_coord.x, (F32)agent_coord.y, (F32)agent_coord.z);
}

// Uses the last GL matrices set in set_perspective to project a point from
// the agent's region space to screen coordinates.  Returns true if point in within
// the current window.
bool LLViewerCamera::projectPosAgentToScreen(const LLVector3& pos_agent, LLCoordYUp& out_point, const bool clamp) const
{
	bool in_front = true;

	LLVector3 dir_to_point = pos_agent - getOrigin();
	dir_to_point /= dir_to_point.magVec();

	if (dir_to_point * getAtAxis() < 0.f)
	{
		if (clamp)
		{
			return false;
		}
		else
		{
			in_front = false;
		}
	}

	LLRect world_view_rect = gViewerWindow->getWorldViewRectRaw();
	glm::ivec4 viewport(world_view_rect.mLeft, world_view_rect.mBottom, world_view_rect.getWidth(), world_view_rect.getHeight());
	glm::vec3 win_coord = glm::project(glm::vec3(pos_agent), get_current_modelview(), get_current_projection(), viewport);

	{
		// convert screen coordinates to virtual UI coordinates
		win_coord.x /= gViewerWindow->getDisplayScale().mV[VX];
		win_coord.y /= gViewerWindow->getDisplayScale().mV[VY];

		// should now have the x,y coords of grab_point in screen space
		LLRect world_rect = gViewerWindow->getWorldViewRectScaled();

		// convert to pixel coordinates
		S32 int_x = lltrunc(win_coord.x);
		S32 int_y = lltrunc(win_coord.y);

		bool valid = true;

		if (clamp)
		{
			if (int_x < world_rect.mLeft)
			{
				out_point.mX = world_rect.mLeft;
				valid = false;
			}
			else if (int_x > world_rect.mRight)
			{
				out_point.mX = world_rect.mRight;
				valid = false;
			}
			else
			{
				out_point.mX = int_x;
			}

			if (int_y < world_rect.mBottom)
			{
				out_point.mY = world_rect.mBottom;
				valid = false;
			}
			else if (int_y > world_rect.mTop)
			{
				out_point.mY = world_rect.mTop;
				valid = false;
			}
			else
			{
				out_point.mY = int_y;
			}
			return valid;
		}
		else
		{
			out_point.mX = int_x;
			out_point.mY = int_y;

			if (int_x < world_rect.mLeft)
			{
				valid = false;
			}
			else if (int_x > world_rect.mRight)
			{
				valid = false;
			}
			if (int_y < world_rect.mBottom)
			{
				valid = false;
			}
			else if (int_y > world_rect.mTop)
			{
				valid = false;
			}

			return in_front && valid;
		}
	}
}

// Uses the last GL matrices set in set_perspective to project a point from
// the agent's region space to the nearest edge in screen coordinates.
// Returns true if projection succeeds.
bool LLViewerCamera::projectPosAgentToScreenEdge(const LLVector3& pos_agent,
	LLCoordYUp& out_point) const
{
	LLVector3 dir_to_point = pos_agent - getOrigin();
	dir_to_point /= dir_to_point.magVec();

	bool in_front = true;
	if (dir_to_point * getAtAxis() < 0.f)
	{
		in_front = false;
	}

	LLRect world_view_rect = gViewerWindow->getWorldViewRectRaw();

	glm::ivec4 viewport(world_view_rect.mLeft, world_view_rect.mBottom, world_view_rect.getWidth(), world_view_rect.getHeight());
	glm::vec3 win_coord = glm::project(glm::vec3(pos_agent), get_current_modelview(), get_current_projection(), viewport);

	{
		win_coord.x /= gViewerWindow->getDisplayScale().mV[VX];
		win_coord.y /= gViewerWindow->getDisplayScale().mV[VY];
		// should now have the x,y coords of grab_point in screen space
		const LLRect& world_rect = gViewerWindow->getWorldViewRectScaled();

		// ...sanity check
		S32 int_x = lltrunc(win_coord.x);
		S32 int_y = lltrunc(win_coord.y);

		// find the center
		F32 center_x = (F32)world_rect.getCenterX();
		F32 center_y = (F32)world_rect.getCenterY();

		if (win_coord.x == center_x && win_coord.y == center_y)
		{
			// can't project to edge from exact center
			return false;
		}

		// find the line from center to local
		F32 line_x = win_coord.x - center_x;
		F32 line_y = win_coord.y - center_y;

		int_x = lltrunc(center_x);
		int_y = lltrunc(center_y);

		if (0.f == line_x)
		{
			// the slope of the line is undefined
			if (line_y > 0.f)
			{
				int_y = world_rect.mTop;
			}
			else
			{
				int_y = world_rect.mBottom;
			}
		}
		else if (0 == world_rect.getWidth())
		{
			// the diagonal slope of the view is undefined
			if (win_coord.y < world_rect.mBottom)
			{
				int_y = world_rect.mBottom;
			}
			else if (win_coord.y > world_rect.mTop)
			{
				int_y = world_rect.mTop;
			}
		}
		else
		{
			F32 line_slope = (F32)(line_y / line_x);
			F32 rect_slope = ((F32)world_rect.getHeight()) / ((F32)world_rect.getWidth());

			if (fabs(line_slope) > rect_slope)
			{
				if (line_y < 0.f)
				{
					// bottom
					int_y = world_rect.mBottom;
				}
				else
				{
					// top
					int_y = world_rect.mTop;
				}
				int_x = lltrunc(((F32)int_y - center_y) / line_slope + center_x);
			}
			else if (fabs(line_slope) < rect_slope)
			{
				if (line_x < 0.f)
				{
					// left
					int_x = world_rect.mLeft;
				}
				else
				{
					// right
					int_x = world_rect.mRight;
				}
				int_y = lltrunc(((F32)int_x - center_x) * line_slope + center_y);
			}
			else
			{
				// exactly parallel ==> push to the corners
				if (line_x > 0.f)
				{
					int_x = world_rect.mRight;
				}
				else
				{
					int_x = world_rect.mLeft;
				}
				if (line_y > 0.0f)
				{
					int_y = world_rect.mTop;
				}
				else
				{
					int_y = world_rect.mBottom;
				}
			}
		}
		if (!in_front)
		{
			int_x = world_rect.mLeft + world_rect.mRight - int_x;
			int_y = world_rect.mBottom + world_rect.mTop - int_y;
		}

		out_point.mX = int_x + world_rect.mLeft;
		out_point.mY = int_y + world_rect.mBottom;
		return true;
	}
	return false;
}

void LLViewerCamera::getPixelVectors(const LLVector3& pos_agent, LLVector3& up, LLVector3& right)
{
	LLVector3 to_vec = pos_agent - getOrigin();

	F32 at_dist = to_vec * getAtAxis();

	F32 height_meters = at_dist * (F32)tan(getView() / 2.f);
	F32 height_pixels = getViewHeightInPixels() / 2.f;

	F32 pixel_aspect = gViewerWindow->getWindow()->getPixelAspectRatio();

	F32 meters_per_pixel = height_meters / height_pixels;
	up = getUpAxis() * meters_per_pixel * gViewerWindow->getDisplayScale().mV[VY];
	right = -1.f * pixel_aspect * meters_per_pixel * getLeftAxis() * gViewerWindow->getDisplayScale().mV[VX];
}

LLVector3 LLViewerCamera::roundToPixel(const LLVector3& pos_agent)
{
	F32 dist = (pos_agent - getOrigin()).magVec();
	// Convert to screen space and back, preserving the depth.
	LLCoordYUp screen_point;
	if (!projectPosAgentToScreen(pos_agent, screen_point, false))
	{
		// Off the screen, just return the original position.
		return pos_agent;
	}

	LLVector3 ray_dir;

	projectScreenToPosAgent(screen_point.mX, screen_point.mY, &ray_dir);
	ray_dir -= getOrigin();
	ray_dir.normVec();

	LLVector3 pos_agent_rounded = getOrigin() + ray_dir * dist;

	return pos_agent_rounded;
}

bool LLViewerCamera::cameraUnderWater() const
{
	LLViewerRegion* regionp = LLWorld::instance().getRegionFromPosAgent(getOrigin());

	if (gPipeline.mMirrorProbes.isMirrorPass())
	{
		// TODO: figure out how to handle this case
		return false;
	}

	if (!regionp)
	{
		regionp = gAgent.getRegion();
	}

	if (!regionp)
	{
		return false;
	}

	return getOrigin().mV[VZ] < regionp->getWaterHeight();
}

bool LLViewerCamera::areVertsVisible(LLViewerObject* volumep, bool all_verts)
{
	S32 i, num_faces;
	LLDrawable* drawablep = volumep->mDrawable;

	if (!drawablep)
	{
		return false;
	}

	LLVolume* volume = volumep->getVolume();
	if (!volume)
	{
		return false;
	}

	LLVOVolume* vo_volume = (LLVOVolume*)volumep;

	vo_volume->updateRelativeXform();
	LLMatrix4 mat = vo_volume->getRelativeXform();

	LLMatrix4 render_mat(vo_volume->getRenderRotation(), LLVector4(vo_volume->getRenderPosition()));

	LLMatrix4a render_mata;
	render_mata.loadu(render_mat);
	LLMatrix4a mata;
	mata.loadu(mat);

	num_faces = volume->getNumVolumeFaces();
	for (i = 0; i < num_faces; i++)
	{
		const LLVolumeFace& face = volume->getVolumeFace(i);

		for (S32 v = 0; v < face.mNumVertices; v++)
		{
			const LLVector4a& src_vec = face.mPositions[v];
			LLVector4a vec;
			mata.affineTransform(src_vec, vec);

			if (drawablep->isActive())
			{
				LLVector4a t = vec;
				render_mata.affineTransform(t, vec);
			}

			bool in_frustum = pointInFrustum(LLVector3(vec.getF32ptr())) > 0;

			if ((!in_frustum && all_verts) ||
				(in_frustum && !all_verts))
			{
				return !all_verts;
			}
		}
	}
	return all_verts;
}

extern bool gCubeSnapshot;

// +-------------------------------------------------------------------------+
// | STEREO                                                                  |
// +-------------------------------------------------------------------------+

void LLViewerCamera::updateStereoValues()
{
	// get the current camera position to calculate the offsets
	mCameraTempPosition = this->getOrigin();
	// get the last point of iterest to calculate the focal point
	mStereoLastPOI = mLastPointOfInterest;
}

void LLViewerCamera::rotateToEye(S32 eye_sign)
{
	// eye_sign = +1 for left eye (moves left), -1 for right eye (moves right).

	// Fetch settings once
	const F32 eye_separation = gSavedSettings.getF32("StereoEyeSeparation");
	// Reads StereoAutoAdjust - the real, persisted, UI-exposed "Auto-Adjust Stereo" setting.
	// "StereoAutoFocalDistance" does not exist in settings.xml.
	static LLCachedControl<bool> auto_focal_distance(gSavedSettings, "StereoAutoAdjust", true);
	static LLCachedControl<F32> min_focal_distance(gSavedSettings, "StereoMinFocalDistance", 4.0f);
	static LLCachedControl<F32> focal_distance_smooth(gSavedSettings, "StereoFocalDistanceSmooth", 0.15f);

	F32 focal_distance;

	if (auto_focal_distance)
	{
		// Calculate distance to POI
		F32 poi_distance = (mStereoLastPOI - mCameraTempPosition).magVec();

		// Clamp to safe range (min 4m, max = draw distance)
		F32 max_focal_distance = llmin(gAgentCamera.mDrawDistance, 256.0f);
		// Option B: Allow negative if min_focal_distance is negative (experimental window violation)
		if (min_focal_distance >= 0.0f) {
			poi_distance = llclamp(poi_distance, (F32)min_focal_distance, max_focal_distance);
		}
		else {
			// Experimental: allow negative down to -2m for window violation (convergence behind camera)
			poi_distance = llclamp(poi_distance, -2.0f, max_focal_distance);
		}

		// Smooth transition to avoid jarring changes
		if (mStereoSmoothFocalDistance == 0.0f)
		{
			// Initialize on first use
			mStereoSmoothFocalDistance = poi_distance;
		}
		else
		{
			// Smooth interpolation (higher value = slower transition)
			F32 smooth_factor = llclamp((F32)focal_distance_smooth, 0.01f, 0.95f);
			mStereoSmoothFocalDistance = lerp(poi_distance, mStereoSmoothFocalDistance, smooth_factor);
		}

		focal_distance = mStereoSmoothFocalDistance;
	}
	else
	{
		// Use manual focal distance from settings
		focal_distance = gSavedSettings.getF32("StereoFocalDistance");
		// Option B: Only enforce minimum clamp if non-negative
		if (min_focal_distance >= 0.0f) {
			focal_distance = llmax(focal_distance, (F32)min_focal_distance);
		}
		// else allow negative values for experimental window violation (convergence behind camera)
		mStereoSmoothFocalDistance = focal_distance; // Reset smooth value
	}

	// Apply stereo strength multiplier to eye separation
	const F32 stereo_strength = gSavedSettings.getF32("StereoStrength");

	// Precompute signed half‑separation with strength applied
	const F32 half_sep = (eye_separation * stereo_strength * 0.5f) * static_cast<F32>(eye_sign);

	// New camera position
	LLVector3 new_pos = mCameraTempPosition + half_sep * getLeftAxis();

	// New point of interest
	LLVector3 dir = mStereoLastPOI - mCameraTempPosition;
	dir.normVec();
	LLVector3 new_poi = mCameraTempPosition + dir * focal_distance;

	// Apply camera transform
	updateCameraLocation(new_pos, getUpAxis(), new_poi);
}

// [S24] As rotateToEye(), without smoothing or side effects on the camera's state.
void LLViewerCamera::placeSnapshotEye(const LLCoordFrame& mono, const LLVector3& point_of_interest, S32 side)
{
	static LLCachedControl<bool> auto_focal_distance(gSavedSettings, "StereoAutoAdjust", true);
	static LLCachedControl<F32> manual_focal_distance(gSavedSettings, "StereoFocalDistance", 6.0f);
	static LLCachedControl<F32> min_focal_distance(gSavedSettings, "StereoMinFocalDistance", 4.0f);
	static LLCachedControl<F32> eye_separation(gSavedSettings, "StereoEyeSeparation", 0.065f);
	static LLCachedControl<F32> stereo_strength(gSavedSettings, "StereoStrength", 1.0f);

	LLVector3 direction = point_of_interest - mono.getOrigin();
	const F32 distance = direction.normVec();

	F32 focal_distance = manual_focal_distance;
	if (auto_focal_distance)
	{
		const F32 max_distance = llmin(gAgentCamera.mDrawDistance, 256.0f);
		focal_distance = llclamp(distance, min_focal_distance >= 0.f ? (F32)min_focal_distance : -2.0f, max_distance);
	}
	else if (min_focal_distance >= 0.f)
	{
		focal_distance = llmax(focal_distance, (F32)min_focal_distance);
	}

	const F32 half_separation = 0.5f * eye_separation * stereo_strength * (F32)side;
	lookAt(mono.getOrigin() + half_separation * mono.getLeftAxis(), mono.getOrigin() + direction * focal_distance, mono.getUpAxis());
}

// +-------------------------------------------------------------------------+
// | FIELD OF VIEW                                                           |
// +-------------------------------------------------------------------------+

// changes local camera and broadcasts change
/* virtual */ void LLViewerCamera::setView(F32 vertical_fov_rads)
{
	llassert(!gCubeSnapshot);

	F32 old_fov = LLViewerCamera::getInstance()->getView();

	// cap the FoV
	vertical_fov_rads = llclamp(vertical_fov_rads, getMinView(), getMaxView());

	if (vertical_fov_rads == old_fov) return;

	// send the new value to the simulator
	LLMessageSystem* msg = gMessageSystem;
	msg->newMessageFast(_PREHASH_AgentFOV);
	msg->nextBlockFast(_PREHASH_AgentData);
	msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
	msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
	msg->addU32Fast(_PREHASH_CircuitCode, gMessageSystem->mOurCircuitCode);

	msg->nextBlockFast(_PREHASH_FOVBlock);
	msg->addU32Fast(_PREHASH_GenCounter, 0);
	msg->addF32Fast(_PREHASH_VerticalAngle, vertical_fov_rads);

	gAgent.sendReliableMessage();

	// sync the camera with the new value
	LLCamera::setView(vertical_fov_rads); // call base implementation
}

void LLViewerCamera::setViewNoBroadcast(F32 vertical_fov_rads)
{
	LLCamera::setView(vertical_fov_rads);
}

void LLViewerCamera::setDefaultFOV(F32 vertical_fov_rads)
{
	vertical_fov_rads = llclamp(vertical_fov_rads, getMinView(), getMaxView());

	// KRLV_TOUCHPOINT: @camzoommax/@camzoommin (multiplier-based) and
	// @setcam_fovmin/@setcam_fovmax (direct FOV) - applied as two
	// independent clamps; sequential clamping naturally yields the
	// intersection if both families are active simultaneously. See
	// krlv/README.md.
	F32 krlvFloor, krlvCeil;
	if (KRlv::getFovBoundsFromZoomMultiplier(krlvFloor, krlvCeil))
	{
		vertical_fov_rads = llclamp(vertical_fov_rads, krlvFloor, krlvCeil);
	}
	if (KRlv::getFovBoundsDirect(krlvFloor, krlvCeil))
	{
		vertical_fov_rads = llclamp(vertical_fov_rads, krlvFloor, krlvCeil);
	}

	setView(vertical_fov_rads);
	mCameraFOVDefault = vertical_fov_rads;
	mCosHalfCameraFOV = cosf(mCameraFOVDefault * 0.5f);
}

bool LLViewerCamera::isDefaultFOVChanged()
{
	if (mPrevCameraFOVDefault != mCameraFOVDefault)
	{
		mPrevCameraFOVDefault = mCameraFOVDefault;
		return !gSavedSettings.getBOOL("IgnoreFOVZoomForLODs");
	}
	return false;
}
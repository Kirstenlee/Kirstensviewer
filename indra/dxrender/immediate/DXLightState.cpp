/**
* @file DXLightState.cpp
* @brief light state implementation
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

#include "linden_common.h"

#include "DXRender.h"
#include "glm/gtc/type_ptr.hpp"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// DXLightState: one of the eight lights. A change bumps gDX.mLightHash.

// +-------------------------------------------------------------------------+
// | LIGHT STATE                                                             |
// +-------------------------------------------------------------------------+

// [LL] Light defaults; DXRender numbers the slots afterwards.
DXLightState::DXLightState(S32 index)
	: mIndex(index),
mConstantAtten(1.f),
	mLinearAtten(0.f),
	mQuadraticAtten(0.f),
	mSpotExponent(0.f),
	mSpotCutoff(180.f)
{
mSunIsPrimary = true;

	mAmbient.set(0, 0, 0, 1);
	mPosition.set(0, 0, 1, 0);
	mSpotDirection.set(0, 0, -1);
}

// [S24] Unused: a light is switched off by giving it a black diffuse.
void DXLightState::enable()
{
}

// [S24] Unused, as above.
void DXLightState::disable()
{
}

// [LL] Setters bump the light hash so bound shaders upload again.
void DXLightState::setDiffuse(const LLColor4& diffuse)
{
	if (mDiffuse != diffuse)
	{
		++gDX.mLightHash;
		mDiffuse = diffuse;
	}
}

// [S24] Moon diffuse.
void DXLightState::setDiffuseB(const LLColor4& diffuse)
{
	if (mDiffuseB != diffuse)
	{
		++gDX.mLightHash;
		mDiffuseB = diffuse;
	}
}

// [S24] Sun or moon leads.
void DXLightState::setSunPrimary(bool v)
{
	if (mSunIsPrimary != v)
	{
		++gDX.mLightHash;
		mSunIsPrimary = v;
	}
}

// [LL] Deferred light size.
void DXLightState::setSize(F32 v)
{
	if (mSize != v)
	{
		++gDX.mLightHash;
		mSize = v;
	}
}

// [LL] Deferred light falloff.
void DXLightState::setFalloff(F32 v)
{
	if (mFalloff != v)
	{
		++gDX.mLightHash;
		mFalloff = v;
	}
}

// [LL] Ambient colour.
void DXLightState::setAmbient(const LLColor4& ambient)
{
	if (mAmbient != ambient)
	{
		++gDX.mLightHash;
		mAmbient = ambient;
	}
}

// [LL] Specular, also carrying two attenuation terms.
void DXLightState::setSpecular(const LLColor4& specular)
{
	if (mSpecular != specular)
	{
		++gDX.mLightHash;
		mSpecular = specular;
	}
}

// [LL] Stored in eye space, so always treated as changed.
void DXLightState::setPosition(const LLVector4& position)
{
	++gDX.mLightHash;
	mPosition = position;
	glm::vec4 pos(position);
	pos = gDX.getModelviewMatrix() * pos;
	mPosition.set(glm::value_ptr(pos));
}

// [LL] Constant attenuation.
void DXLightState::setConstantAttenuation(const F32& atten)
{
	if (mConstantAtten != atten)
	{
		mConstantAtten = atten;
		++gDX.mLightHash;
	}
}

// [LL] Linear attenuation.
void DXLightState::setLinearAttenuation(const F32& atten)
{
	if (mLinearAtten != atten)
	{
		++gDX.mLightHash;
		mLinearAtten = atten;
	}
}

// [LL] Quadratic attenuation.
void DXLightState::setQuadraticAttenuation(const F32& atten)
{
	if (mQuadraticAtten != atten)
	{
		++gDX.mLightHash;
		mQuadraticAtten = atten;
	}
}

// [LL] Spot exponent.
void DXLightState::setSpotExponent(const F32& exponent)
{
	if (mSpotExponent != exponent)
	{
		++gDX.mLightHash;
		mSpotExponent = exponent;
	}
}

// [LL] Spot cutoff.
void DXLightState::setSpotCutoff(const F32& cutoff)
{
	if (mSpotCutoff != cutoff)
	{
		++gDX.mLightHash;
		mSpotCutoff = cutoff;
	}
}

// [LL] Stored in eye space, so always treated as changed.
void DXLightState::setSpotDirection(const LLVector3& direction)
{
	++gDX.mLightHash;

	glm::vec3 dir(direction);
	const glm::mat3 mat(gDX.getModelviewMatrix());
	dir = mat * dir;

	mSpotDirection.set(glm::value_ptr(dir));
}

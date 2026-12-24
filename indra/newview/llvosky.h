/**
 * @file llvosky.h
 * @brief LLVOSky class header file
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

#ifndef LL_LLVOSKY_H
#define LL_LLVOSKY_H

#include "stdtypes.h"
#include "v3color.h"
#include "v4coloru.h"
#include "llquaternion.h"
#include "llviewertexture.h"
#include "llviewerobject.h"
#include "llframetimer.h"
#include "v3colorutil.h"
#include "llsettingssky.h"
#include "lllegacyatmospherics.h"
#include "DXVertexBuffer.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llvosky: the sky object - sun and moon quads, sky settings textures and the
// legacy reflection cube map.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// LLSkyTex is one face of that cube, LLHeavenBody the sun or moon.

// [LL] sun and moon distance and size.
const F32 HEAVENLY_BODY_DIST    = HORIZON_DIST - 20.f;
const F32 HEAVENLY_BODY_FACTOR  = 0.1f;

// [LL] cube face format.
const S32 SKYTEX_COMPONENTS = 4;
const S32 SKYTEX_RESOLUTION = 64;

class LLFace;

// [LL] one cube face: colour and direction caches and the image made from them.
class LLSkyTex
{
    friend class LLVOSky;
private:
    LLPointer<LLImageRaw> mImageRaw;    // [S24] one image: mSkyData already stages the next update
    LLColor4        *mSkyData;
    LLVector3       *mSkyDirs;          // Cache of sky direction vectors

protected:
    LLSkyTex();
    void init();

    ~LLSkyTex();

    void create();

    void setDir(const LLVector3 &dir, const S32 i, const S32 j)
    {
        S32 offset = i * SKYTEX_RESOLUTION + j;
        mSkyDirs[offset] = dir;
    }

    const LLVector3 &getDir(const S32 i, const S32 j) const
    {
        S32 offset = i * SKYTEX_RESOLUTION + j;
        return mSkyDirs[offset];
    }

    void setPixel(const LLColor4 &col, const S32 i, const S32 j)
    {
        S32 offset = i * SKYTEX_RESOLUTION + j;
        mSkyData[offset] = col;
    }

    LLImageRaw* getImageRaw()           { return mImageRaw; }
};

// [LL] state of the sun or moon.
class LLHeavenBody
{
protected:
    LLVector3       mDirection;             // direction of the local heavenly body
    LLQuaternion    mRotation;

    F32             mDiskRadius;
    bool            mDraw;                  // false - do not draw.

public:
    LLHeavenBody(const F32 rad);
    ~LLHeavenBody() {}

    const LLQuaternion& getRotation() const;
    void                setRotation(const LLQuaternion& rot);

    const LLVector3& getDirection() const;
    void setDirection(const LLVector3 &direction);

    F32 getDiskRadius() const;

    void setDraw(const bool draw);
    bool getDraw() const;
};

class DXCubeMap;

class LLVOSky : public LLStaticViewerObject
{
public:
    enum
    {
        FACE_SUN, // was 6
        FACE_MOON, // was 7
        FACE_COUNT
    };

    // [S24] vertex format of the sun and moon quads.
    enum
    {
        VERTEX_DATA_MASK = DXVertexBuffer::MAP_VERTEX |
                            DXVertexBuffer::MAP_TEXCOORD0
    };

    // +---------------------------------------------------------------------+
    // | LIFETIME                                                            |
    // +---------------------------------------------------------------------+

    LLVOSky(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp);

    void init();
    void initCubeMap();

    void cleanupGL();

    // +---------------------------------------------------------------------+
    // | ATMOSPHERICS AND UPDATES                                            |
    // +---------------------------------------------------------------------+

    void cacheEnvironment(LLSettingsSky::ptr_t psky, AtmosphericsVars& atmosphericsVars);

    /*virtual*/ void idleUpdate(LLAgent &agent, const F64 &time);
    void updateSky();

    // +---------------------------------------------------------------------+
    // | DRAWABLE                                                            |
    // +---------------------------------------------------------------------+

    /*virtual*/ void updateTextures();
    /*virtual*/ LLDrawable* createDrawable(LLPipeline *pipeline);
    /*virtual*/ bool        updateGeometry(LLDrawable* drawable);

    // +---------------------------------------------------------------------+
    // | SUN AND MOON                                                        |
    // +---------------------------------------------------------------------+

    const LLHeavenBody& getSun() const                      { return mSun;  }
    const LLHeavenBody& getMoon() const                     { return mMoon; }

    // directions provided should already be in CFR coord sys (+x at, +z up, +y right)
    void setSunAndMoonDirectionsCFR(const LLVector3 &sun_dir, const LLVector3 &moon_dir);

    void updateHeavenlyBodyGeometry(F32 scale, const S32 side, LLHeavenBody& hb);

    // +---------------------------------------------------------------------+
    // | FOG, CUBE MAP AND TEXTURES                                          |
    // +---------------------------------------------------------------------+

    void updateFog();

    LLColor4 getSkyFogColor() const                        { return m_legacyAtmospherics.getFogColor(); }

    DXCubeMap *getCubeMap() const                       { return mCubeMap; }

    LLViewerTexture*    getBloomTex() const             { return mBloomTexturep[0]; }
    LLViewerTexture*    getCloudNoiseTex() const        { return mCloudNoiseTexturep[0]; }

    LLViewerTexture*    getRainbowTex() const           { return mRainbowMap; }
    LLViewerTexture*    getHaloTex() const          { return mHaloMap;  }

    LLViewerTexture*    getBloomTexNext() const         { return mBloomTexturep[1]; }
    LLViewerTexture*    getCloudNoiseTexNext() const    { return mCloudNoiseTexturep[1]; }

    // +---------------------------------------------------------------------+
    // | SKY SETTINGS                                                        |
    // +---------------------------------------------------------------------+

    void setSunTextures(const LLUUID& sun_texture, const LLUUID& sun_texture_next);
    void setMoonTextures(const LLUUID& moon_texture, const LLUUID& moon_texture_next);
    void setCloudNoiseTextures(const LLUUID& cloud_noise_texture, const LLUUID& cloud_noise_texture_next);
    void setBloomTextures(const LLUUID& bloom_texture, const LLUUID& bloom_texture_next);

    void setSunScale(F32 sun_scale);
    void setMoonScale(F32 moon_scale);

    void forceSkyUpdate(void);

public:
    LLFace  *mFace[FACE_COUNT];
    LLVector3   mBumpSunDir;


protected:
    ~LLVOSky();

    void updateDirections(LLSettingsSky::ptr_t psky);

    void initSkyTextureDirs(const S32 side, const S32 tile);
    void createSkyTexture(const LLSettingsSky::ptr_t &psky, AtmosphericsVars& vars, const S32 side, const S32 tile);

    LLPointer<LLViewerFetchedTexture> mSunTexturep[2];
    LLPointer<LLViewerFetchedTexture> mMoonTexturep[2];
    LLPointer<LLViewerFetchedTexture> mCloudNoiseTexturep[2];
    LLPointer<LLViewerFetchedTexture> mBloomTexturep[2];
    LLPointer<LLViewerFetchedTexture> mRainbowMap;
    LLPointer<LLViewerFetchedTexture> mHaloMap;

    F32 mSunScale  = 1.0f;
    F32 mMoonScale = 1.0f;

    LLSkyTex            mShinyTex[6];
    LLHeavenBody        mSun;
    LLHeavenBody        mMoon;
    bool                mInitialized;
    bool                mForceUpdate;
    S32                 mCubeMapUpdateStage;        // state of cubemap update: -1 idle; 0-5 per-face updates; 6 finalizing

    LLPointer<DXCubeMap> mCubeMap;                  // Cube map for the environment

    LLTimer             mForceUpdateThrottle;

    AtmosphericsVars    m_atmosphericsVars;
    AtmosphericsVars    m_lastAtmosphericsVars;
    LLAtmospherics      m_legacyAtmospherics;
};

#endif

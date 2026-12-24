/**
 * @file llvosky.cpp
 * @brief LLVOSky class implementation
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

#include "llvosky.h"

#include "llfeaturemanager.h"
#include "llviewercontrol.h"
#include "llframetimer.h"

#include "llagent.h"
#include "lldrawable.h"
#include "llface.h"
#include "DXCubeMap.h"
#include "dxdrawpoolwater.h"
#include "llsky.h"
#include "llviewercamera.h"
#include "llviewertexturelist.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llworld.h"
#include "dxpipeline.h"
#include "dxdrawpoolwlsky.h"
#include "v3colorutil.h"

#include "llsettingssky.h"
#include "llenvironment.h"

#include "lltrace.h"
#include "llfasttimer.h"

#undef min
#undef max

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llvosky: the sky object - sun and moon quads, sky settings textures and the
// legacy reflection cube map.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// Sections: CONSTANTS, SKY TEXTURE, HEAVENLY BODY, LIFETIME, ATMOSPHERICS,
//           CUBE MAP, UPDATES, GEOMETRY, SKY SETTINGS, SUN AND MOON DIRECTIONS

// +-------------------------------------------------------------------------+
// | CONSTANTS                                                               |
// +-------------------------------------------------------------------------+

namespace
{
    const S32 NUM_TILES_X = 8;
    const S32 NUM_TILES_Y = 4;
    const S32 NUM_TILES = NUM_TILES_X * NUM_TILES_Y;
    const S32 NUM_CUBEMAP_FACES = 6; // See SKYTEX_RESOLUTION for face dimensions

    // [LL] heavenly body disc radii.
    const F32 SUN_DISK_RADIUS   = 0.5f;
    const F32 MOON_DISK_RADIUS  = SUN_DISK_RADIUS * 0.9f;

    // [LL] quad corner texture coordinates.
    const LLVector2 TEX00 = LLVector2(0.f, 0.f);
    const LLVector2 TEX01 = LLVector2(0.f, 1.f);
    const LLVector2 TEX10 = LLVector2(1.f, 0.f);
    const LLVector2 TEX11 = LLVector2(1.f, 1.f);

    F32Seconds UPDATE_EXPRY(0.25f);

    const F32 UPDATE_MIN_DELTA_THRESHOLD = 0.0005f;
}

// [LL] tile size of one cube face.
const S32 SKYTEX_TILE_RES_X = SKYTEX_RESOLUTION / NUM_TILES_X;
const S32 SKYTEX_TILE_RES_Y = SKYTEX_RESOLUTION / NUM_TILES_Y;

// +-------------------------------------------------------------------------+
// | SKY TEXTURE - CPU side of one cube face                                 |
// +-------------------------------------------------------------------------+

// [LL] buffers are made by init().
LLSkyTex::LLSkyTex() :
    mSkyData(NULL),
    mSkyDirs(NULL)
{
}

// [S24] colour and direction caches, plus a single image for the face.
void LLSkyTex::init()
{
    try
    {
        mSkyData = new LLColor4[(U32)(SKYTEX_RESOLUTION * SKYTEX_RESOLUTION)];
        mSkyDirs = new LLVector3[(U32)(SKYTEX_RESOLUTION * SKYTEX_RESOLUTION)];
    }
    catch (std::bad_alloc&)
    {
        LLError::LLUserWarningMsg::showOutOfMemory();
        LL_ERRS() << "Failed to allocate memory for sky texture data" << LL_ENDL;
    }

    mImageRaw = new LLImageRaw((U16)SKYTEX_RESOLUTION, (U16)SKYTEX_RESOLUTION, (S8)SKYTEX_COMPONENTS);
}

// [LL] frees the caches.
LLSkyTex::~LLSkyTex()
{
    delete[] mSkyData;
    mSkyData = NULL;

    delete[] mSkyDirs;
    mSkyDirs = NULL;
}

// [S24] packs the staged colours into the image, under the exclusive lock.
void LLSkyTex::create()
{
    LLImageDataLock lock(mImageRaw);
    U8* data = mImageRaw->getData();
    for (S32 i = 0; i < SKYTEX_RESOLUTION; ++i)
    {
        for (S32 j = 0; j < SKYTEX_RESOLUTION; ++j)
        {
            const S32 basic_offset = i * SKYTEX_RESOLUTION + j;
            U32* pix = (U32*)(data + basic_offset * SKYTEX_COMPONENTS);
            LLColor4U temp = LLColor4U(mSkyData[basic_offset]);
            *pix = temp.asRGBA();
        }
    }
}

// +-------------------------------------------------------------------------+
// | HEAVENLY BODY - sun and moon state                                      |
// +-------------------------------------------------------------------------+

// [LL] not drawn until updateGeometry() says so.
LLHeavenBody::LLHeavenBody(const F32 rad)
: mDirection(LLVector3(0,0,0)),
  mDiskRadius(rad),
  mDraw(false)
{
}

// [LL] rotation, from the current sky.
const LLQuaternion& LLHeavenBody::getRotation() const
{
    return mRotation;
}

// [LL]
void LLHeavenBody::setRotation(const LLQuaternion& rot)
{
    mRotation = rot;
}

// [LL] direction, from the current sky.
const LLVector3& LLHeavenBody::getDirection() const
{
    return mDirection;
}

// [LL]
void LLHeavenBody::setDirection(const LLVector3 &direction)
{
    mDirection = direction;
}

// [LL] disc size before the sky's scale.
F32 LLHeavenBody::getDiskRadius() const
{
    return mDiskRadius;
}

// [LL] whether the body is above the horizon.
void LLHeavenBody::setDraw(const bool draw)
{
    mDraw = draw;
}

// [LL]
bool LLHeavenBody::getDraw() const
{
    return mDraw;
}

// +-------------------------------------------------------------------------+
// | LIFETIME - construction and first build                                 |
// +-------------------------------------------------------------------------+

// [LL] allocates the six face textures.
LLVOSky::LLVOSky(const LLUUID &id, const LLPCode pcode, LLViewerRegion *regionp)
:   LLStaticViewerObject(id, pcode, regionp, true),
    mSun(SUN_DISK_RADIUS), mMoon(MOON_DISK_RADIUS),
    mForceUpdate(false),
    mCubeMapUpdateStage(-1),
    mBumpSunDir(0.f, 0.f, 1.f)
{
    mInitialized = false;
    mbCanSelect = false;

    for (S32 i = 0; i < NUM_CUBEMAP_FACES; i++)
    {
        mShinyTex[i].init();
    }
    for (S32 i=0; i<FACE_COUNT; i++)
    {
        mFace[i] = NULL;
    }
}

// [LL]
LLVOSky::~LLVOSky()
{
}

// [LL] one full cube build, so the first frame has valid lighting.
void LLVOSky::init()
{
    llassert(!mInitialized);

    // Update sky at least once to get correct initial sun/moon directions and lighting calcs performed
    LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();
    psky->update();

    updateDirections(psky);

    cacheEnvironment(psky,m_atmosphericsVars);

    // Initialize the cached normalized direction vectors
    for (S32 side = 0; side < NUM_CUBEMAP_FACES; ++side)
    {
        for (S32 tile = 0; tile < NUM_TILES; ++tile)
        {
            initSkyTextureDirs(side, tile);
            createSkyTexture(psky, m_atmosphericsVars, side, tile);
        }
        mShinyTex[side].create();
    }

    initCubeMap();

    mInitialized = true;

    mRainbowMap = LLViewerTextureManager::getFetchedTexture(psky->getRainbowTextureId(), FTT_DEFAULT, true, DXTextureBase::BOOST_UI);
    mHaloMap    = LLViewerTextureManager::getFetchedTexture(psky->getHaloTextureId(),  FTT_DEFAULT, true, DXTextureBase::BOOST_UI);
}

// [LL] releases the cube map.
void LLVOSky::cleanupGL()
{
    if (getCubeMap())
    {
        getCubeMap()->destroy();
    }
}

// +-------------------------------------------------------------------------+
// | ATMOSPHERICS - sky values and legacy fog colour                         |
// +-------------------------------------------------------------------------+

// [LL] copies the sky values the cube map is computed from.
void LLVOSky::cacheEnvironment(LLSettingsSky::ptr_t psky,AtmosphericsVars& atmosphericsVars)
{
    // NOTE: Also see: LLAtmospherics::updateFog()
    // invariants across whole sky tex process...
    atmosphericsVars.blue_density = psky->getBlueDensity();
    atmosphericsVars.blue_horizon = psky->getBlueHorizon();
    atmosphericsVars.haze_density = psky->getHazeDensity();
    atmosphericsVars.haze_horizon = psky->getHazeHorizon();
    atmosphericsVars.density_multiplier = psky->getDensityMultiplier();
    atmosphericsVars.distance_multiplier = psky->getDistanceMultiplier();
    atmosphericsVars.max_y = psky->getMaxY();
    atmosphericsVars.sun_norm = LLEnvironment::instance().getClampedSunNorm();
    atmosphericsVars.sunlight = psky->getIsSunUp() ? psky->getSunlightColor() : psky->getMoonlightColor();
    atmosphericsVars.ambient = psky->getAmbientColor();
    atmosphericsVars.glow = psky->getGlow();
    atmosphericsVars.cloud_shadow = psky->getCloudShadow();
    atmosphericsVars.dome_radius = psky->getDomeRadius();
    atmosphericsVars.dome_offset = psky->getDomeOffset();
    atmosphericsVars.total_density = psky->getTotalDensity();
    atmosphericsVars.light_atten = (atmosphericsVars.blue_density * 1.0f + smear(atmosphericsVars.haze_density * 0.25f)) * atmosphericsVars.density_multiplier * atmosphericsVars.max_y;
    atmosphericsVars.light_transmittance = psky->getLightTransmittanceFast(atmosphericsVars.total_density, atmosphericsVars.density_multiplier, atmosphericsVars.max_y);
    atmosphericsVars.gamma = psky->getGamma();
}

// [LL] legacy fog colour; only refreshed along with the cube map.
void LLVOSky::updateFog()
{
    LLEnvironment& environment = LLEnvironment::instance();
    if (environment.getCurrentSky() != nullptr)
    {
        LLVector3 light_dir = LLVector3(environment.getClampedLightNorm());
        m_legacyAtmospherics.updateFog(light_dir);
    }
}

// +-------------------------------------------------------------------------+
// | CUBE MAP - legacy environment reflections                               |
// +-------------------------------------------------------------------------+

// [LL] uploads the six face images.
void LLVOSky::initCubeMap()
{
    std::vector<LLPointer<LLImageRaw> > images;
    for (S32 side = 0; side < NUM_CUBEMAP_FACES; side++)
    {
        images.push_back(mShinyTex[side].getImageRaw());
    }

    if (!mCubeMap && gSavedSettings.getBOOL("RenderWater") && DXCubeMap::sUseCubeMaps)
    {
        mCubeMap = new DXCubeMap();
    }

    if (mCubeMap)
    {
        mCubeMap->init(images);
    }

    gDX.getTexUnit(0)->disable();
}

// [LL] caches the view direction of each texel in a tile.
void LLVOSky::initSkyTextureDirs(const S32 side, const S32 tile)
{
    S32 tile_x = tile % NUM_TILES_X;
    S32 tile_y = tile / NUM_TILES_X;

    S32 tile_x_pos = tile_x * SKYTEX_TILE_RES_X;
    S32 tile_y_pos = tile_y * SKYTEX_TILE_RES_Y;

    F32 coeff[3] = {0, 0, 0};
    const S32 curr_coef = side >> 1; // 0/1 = Z axis, 2/3 = Y, 4/5 = X
    const S32 side_dir = (((side & 1) << 1) - 1);  // even = -1, odd = 1
    const S32 x_coef = (curr_coef + 1) % 3;
    const S32 y_coef = (x_coef + 1) % 3;

    coeff[curr_coef] = (F32)side_dir;

    F32 inv_res = 1.f/SKYTEX_RESOLUTION;
    S32 x, y;
    for (y = tile_y_pos; y < (tile_y_pos + SKYTEX_TILE_RES_Y); ++y)
    {
        for (x = tile_x_pos; x < (tile_x_pos + SKYTEX_TILE_RES_X); ++x)
        {
            coeff[x_coef] = F32((x<<1) + 1) * inv_res - 1.f;
            coeff[y_coef] = F32((y<<1) + 1) * inv_res - 1.f;
            LLVector3 dir(coeff[0], coeff[1], coeff[2]);
            dir.normalize();
            mShinyTex[side].setDir(dir, x, y);
        }
    }
}

// [LL] computes the sky colour of each texel in a tile.
void LLVOSky::createSkyTexture(const LLSettingsSky::ptr_t &psky, AtmosphericsVars& vars, const S32 side, const S32 tile)
{
    S32 tile_x = tile % NUM_TILES_X;
    S32 tile_y = tile / NUM_TILES_X;

    S32 tile_x_pos = tile_x * SKYTEX_TILE_RES_X;
    S32 tile_y_pos = tile_y * SKYTEX_TILE_RES_Y;

    S32 x, y;
    for (y = tile_y_pos; y < (tile_y_pos + SKYTEX_TILE_RES_Y); ++y)
    {
        for (x = tile_x_pos; x < (tile_x_pos + SKYTEX_TILE_RES_X); ++x)
        {
            mShinyTex[side].setPixel(m_legacyAtmospherics.calcSkyColorInDir(psky, vars, mShinyTex[side].getDir(x, y), true, false), x, y);
        }
    }
}

// +-------------------------------------------------------------------------+
// | UPDATES - per frame                                                     |
// +-------------------------------------------------------------------------+

// [LL] nothing to do; updateSky() is driven by LLSky.
void LLVOSky::idleUpdate(LLAgent &agent, const F64 &time)
{
}

// [LL] restarts the cube map update.
void LLVOSky::forceSkyUpdate()
{
    mForceUpdate = true;
    m_lastAtmosphericsVars = {};
    mCubeMapUpdateStage = -1;
}

// [LL] one cube face per frame, only while the legacy cube map is in use.
// [S24] the sky render type is tested by the caller, LLSky::updateSky.
void LLVOSky::updateSky()
{
    if (mDead)
    {
        return;
    }

    if (gDXDeviceInfo.mIsDisabled)
    {
        return;
    }

    LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();

    updateDirections(psky);

    // This cubemap is only ever sampled by the shader's legacy fallback branch, so its update
    // machinery must run whenever that branch might be taken (DXPipeline::shouldUseLegacyEnvMap(),
    // pipeline.h) - not just when the master probe-capture toggle is on.
    if (!mCubeMap || !DXPipeline::shouldUseLegacyEnvMap())
    {
        // Restart from idle when re-enabled, so a partial cube is never published.
        mCubeMapUpdateStage = -1;
        return;
    }

    if (mCubeMapUpdateStage < 0)
    {
        cacheEnvironment(psky, m_atmosphericsVars);

        bool same_atmospherics = approximatelyEqual(m_lastAtmosphericsVars, m_atmosphericsVars, UPDATE_MIN_DELTA_THRESHOLD);

        const bool need_update = mForceUpdate || !same_atmospherics;

        if (need_update && (mForceUpdateThrottle.hasExpired() || mForceUpdate))
        {
            // start updating cube map sides
            updateFog();
            mCubeMapUpdateStage = 0;
            mForceUpdate = false;
        }
    }
    else if (mCubeMapUpdateStage == NUM_CUBEMAP_FACES)
    {
        // update the sky texture
        for (S32 i = 0; i < NUM_CUBEMAP_FACES; ++i)
        {
            mShinyTex[i].create();
        }

        // update the environment map
        initCubeMap();

        m_lastAtmosphericsVars = m_atmosphericsVars;

        mForceUpdate = false;

        mForceUpdateThrottle.setTimerExpirySec(UPDATE_EXPRY);

    }
    // run 0 to 5 faces, each face in own frame
    else if (mCubeMapUpdateStage < NUM_CUBEMAP_FACES)
    {
        S32 side = mCubeMapUpdateStage;
        // CPU hungry part, createSkyTexture() is math heavy
        // Prior to EEP it was mostly per tile, but since EPP it is per face.
        // This still can be optimized further
        // (i.e. potentially can be made per tile again, can be moved to thread
        // instead of executing per face, or may be can be moved to shaders)
        for (S32 tile = 0; tile < NUM_TILES; tile++)
        {
            createSkyTexture(psky, m_atmosphericsVars, side, tile);
        }
        mCubeMapUpdateStage++;
    }
}

// [LL] keeps the sky textures at full resolution.
void LLVOSky::updateTextures()
{
    if (mSunTexturep[0])
    {
        mSunTexturep[0]->addTextureStats( (F32)MAX_IMAGE_AREA );
    }

    if (mSunTexturep[1])
    {
        mSunTexturep[1]->addTextureStats( (F32)MAX_IMAGE_AREA );
    }

    if (mMoonTexturep[0])
    {
        mMoonTexturep[0]->addTextureStats( (F32)MAX_IMAGE_AREA );
    }

    if (mMoonTexturep[1])
    {
        mMoonTexturep[1]->addTextureStats( (F32)MAX_IMAGE_AREA );
    }

    if (mBloomTexturep[0])
    {
        mBloomTexturep[0]->addTextureStats( (F32)MAX_IMAGE_AREA );
    }

    if (mBloomTexturep[1])
    {
        mBloomTexturep[1]->addTextureStats( (F32)MAX_IMAGE_AREA );
    }
}

// +-------------------------------------------------------------------------+
// | GEOMETRY - drawable and the sun and moon quads                          |
// +-------------------------------------------------------------------------+

// [S24] sun and moon faces only, with no pool: DXDrawPoolWLSky draws them itself.
LLDrawable *LLVOSky::createDrawable(LLPipeline *pipeline)
{
    DXPipeline::allocDrawable(*pipeline, this);
    mDrawable->setLit(false);

    mDrawable->setRenderType(LLPipeline::RENDER_TYPE_SKY);

    mFace[FACE_SUN]   = mDrawable->addFace((LLFacePool*)nullptr, nullptr);
    mFace[FACE_MOON]  = mDrawable->addFace((LLFacePool*)nullptr, nullptr);

    mFace[FACE_SUN]->setMediaAllowed(false);
    mFace[FACE_MOON]->setMediaAllowed(false);

    return mDrawable;
}

// [LL] called on every sky render.
bool LLVOSky::updateGeometry(LLDrawable *drawable)
{
    updateHeavenlyBodyGeometry(mSunScale, FACE_SUN, mSun);
    updateHeavenlyBodyGeometry(mMoonScale, FACE_MOON, mMoon);

    mSun.setDraw(LLEnvironment::getInstance()->getIsSunUp());
    mMoon.setDraw(LLEnvironment::getInstance()->getIsMoonUp());

    return true;
}

// [LL] camera-relative quad; [S24] failed-allocation exit.
void LLVOSky::updateHeavenlyBodyGeometry(F32 scale, const S32 f, LLHeavenBody& hb)
{
    LLStrider<LLVector3> verticesp;
    LLStrider<LLVector3> normalsp;
    LLStrider<LLVector2> texCoordsp;
    LLStrider<U16> indicesp;
    S32 index_offset;
    LLFace *facep;


    LLQuaternion rot    = hb.getRotation();
    LLVector3 to_dir    = LLVector3::x_axis * rot;

    LLVector3 hb_right = to_dir % LLVector3::z_axis;
    LLVector3 hb_up    = hb_right % to_dir;

    // at zenith so math below fails spectacularly
    if ((to_dir * LLVector3::z_axis) > 0.99f)
    {
        hb_right  = LLVector3::y_axis_neg * rot;
        hb_up     = LLVector3::z_axis     * rot;
    }

    LLVector3 draw_pos = to_dir * HEAVENLY_BODY_DIST;

    hb_right.normalize();
    hb_up.normalize();

    const F32 enlargm_factor = ( 1 - to_dir.mV[2] );
    F32 horiz_enlargement = 1 + enlargm_factor * 0.3f;
    F32 vert_enlargement = 1 + enlargm_factor * 0.2f;

    const LLVector3 scaled_right = horiz_enlargement * scale * HEAVENLY_BODY_DIST * HEAVENLY_BODY_FACTOR * hb.getDiskRadius() * hb_right;
    const LLVector3 scaled_up    = vert_enlargement  * scale * HEAVENLY_BODY_DIST * HEAVENLY_BODY_FACTOR * hb.getDiskRadius() * hb_up;

    LLVector3 v_clipped[4];

    v_clipped[0] = draw_pos - scaled_right + scaled_up;
    v_clipped[1] = draw_pos - scaled_right - scaled_up;
    v_clipped[2] = draw_pos + scaled_right + scaled_up;
    v_clipped[3] = draw_pos + scaled_right - scaled_up;

    facep = mFace[f];

    if (!facep->getVertexBuffer())
    {
        facep->setSize(4, 6);
        LLPointer<DXVertexBuffer> buff = new DXVertexBuffer(LLVOSky::VERTEX_DATA_MASK);
        if (!buff->allocateBuffer(facep->getGeomCount(), facep->getIndicesCount()))
        {
            // [S24] A failed buffer has no valid mapped memory. Leave the face without one;
            // the next sky render tries again, so warn once.
            LL_WARNS_ONCE() << "Failed to allocate Vertex Buffer for vosky to "
                << facep->getGeomCount() << " vertices and "
                << facep->getIndicesCount() << " indices" << LL_ENDL;
            return;
        }
        facep->setGeomIndex(0);
        facep->setIndicesIndex(0);
        facep->setVertexBuffer(buff);
    }

    llassert(facep->getVertexBuffer()->getNumIndices() == 6);

    index_offset = facep->getGeometry(verticesp,normalsp,texCoordsp, indicesp);

    for (S32 vtx = 0; vtx < 4; ++vtx)
    {
        *(verticesp++)  = v_clipped[vtx];
    }

    *(texCoordsp++) = TEX01;
    *(texCoordsp++) = TEX00;
    *(texCoordsp++) = TEX11;
    *(texCoordsp++) = TEX10;

    *indicesp++ = index_offset + 0;
    *indicesp++ = index_offset + 2;
    *indicesp++ = index_offset + 1;

    *indicesp++ = index_offset + 1;
    *indicesp++ = index_offset + 2;
    *indicesp++ = index_offset + 3;

    facep->getVertexBuffer()->unmapBuffer();
}

// +-------------------------------------------------------------------------+
// | SKY SETTINGS - values pushed from the sky in use                        |
// +-------------------------------------------------------------------------+

// [LL]
void LLVOSky::setSunScale(F32 sun_scale)
{
    mSunScale  = sun_scale;
}

// [LL]
void LLVOSky::setMoonScale(F32 moon_scale)
{
    mMoonScale = moon_scale;
}

// [LL] a null id means no sun disc; [S24] the face takes no media.
void LLVOSky::setSunTextures(const LLUUID& sun_texture, const LLUUID& sun_texture_next)
{
    // We test the UUIDs here because we explicitly do not want the default image returned by getFetchedTexture in that case...
    mSunTexturep[0] = sun_texture.isNull() ? nullptr : LLViewerTextureManager::getFetchedTexture(sun_texture, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);
    mSunTexturep[1] = sun_texture_next.isNull() ? nullptr : LLViewerTextureManager::getFetchedTexture(sun_texture_next, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);

    bool can_use_wl = DXPipeline::canUseWindLightShaders(gPipeline);

    if (mFace[FACE_SUN])
    {
        if (mSunTexturep[0])
        {
            mSunTexturep[0]->setAddressMode(DXTexUnit::TAM_CLAMP);
        }

        mFace[FACE_SUN]->setTexture(DXRender::DIFFUSE_MAP, mSunTexturep[0]);

        if (can_use_wl)
        {
            if (mSunTexturep[1])
            {
                mSunTexturep[1]->setAddressMode(DXTexUnit::TAM_CLAMP);
            }
            mFace[FACE_SUN]->setTexture(DXRender::ALTERNATE_DIFFUSE_MAP, mSunTexturep[1]);
        }
    }
}

// [LL] [S24] the next texture is cleared too.
void LLVOSky::setMoonTextures(const LLUUID& moon_texture, const LLUUID& moon_texture_next)
{
    bool can_use_wl = DXPipeline::canUseWindLightShaders(gPipeline);

    mMoonTexturep[0] = moon_texture.isNull()      ? nullptr : LLViewerTextureManager::getFetchedTexture(moon_texture, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);
    mMoonTexturep[1] = moon_texture_next.isNull() ? nullptr : LLViewerTextureManager::getFetchedTexture(moon_texture_next, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);

    if (mFace[FACE_MOON])
    {
        if (mMoonTexturep[0])
        {
            mMoonTexturep[0]->setAddressMode(DXTexUnit::TAM_CLAMP);
        }
        mFace[FACE_MOON]->setTexture(DXRender::DIFFUSE_MAP, mMoonTexturep[0]);

        if (can_use_wl)
        {
            if (mMoonTexturep[1])
            {
                mMoonTexturep[1]->setAddressMode(DXTexUnit::TAM_CLAMP);
            }
            // [S24] Set even when null, as the sun does, so an old "next" texture is not kept.
            mFace[FACE_MOON]->setTexture(DXRender::ALTERNATE_DIFFUSE_MAP, mMoonTexturep[1]);
        }
    }
}

// [LL] tiled noise.
void LLVOSky::setCloudNoiseTextures(const LLUUID& cloud_noise_texture, const LLUUID& cloud_noise_texture_next)
{
    mCloudNoiseTexturep[0] = cloud_noise_texture.isNull() ? nullptr : LLViewerTextureManager::getFetchedTexture(cloud_noise_texture, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);
    mCloudNoiseTexturep[1] = cloud_noise_texture_next.isNull() ? nullptr : LLViewerTextureManager::getFetchedTexture(cloud_noise_texture_next, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);

    if (mCloudNoiseTexturep[0])
    {
        mCloudNoiseTexturep[0]->setAddressMode(DXTexUnit::TAM_WRAP);
    }

    if (mCloudNoiseTexturep[1])
    {
        mCloudNoiseTexturep[1]->setAddressMode(DXTexUnit::TAM_WRAP);
    }
}

// [LL] also used as the star texture; [S24] default id without a current sky.
void LLVOSky::setBloomTextures(const LLUUID& bloom_texture, const LLUUID& bloom_texture_next)
{
    LLUUID bloom_tex = bloom_texture.isNull() ? LLSettingsSky::GetDefaultBloomTextureId() : bloom_texture;
    LLUUID bloom_tex_next = bloom_texture_next.isNull() ? bloom_tex : bloom_texture_next;

    mBloomTexturep[0] = LLViewerTextureManager::getFetchedTexture(bloom_tex, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);
    mBloomTexturep[1] = LLViewerTextureManager::getFetchedTexture(bloom_tex_next, FTT_DEFAULT, true, DXTextureBase::BOOST_UI);

    if (mBloomTexturep[0])
    {
        mBloomTexturep[0]->setAddressMode(DXTexUnit::TAM_CLAMP);
    }

    if (mBloomTexturep[1])
    {
        mBloomTexturep[1]->setAddressMode(DXTexUnit::TAM_CLAMP);
    }
}

// +-------------------------------------------------------------------------+
// | SUN AND MOON DIRECTIONS                                                 |
// +-------------------------------------------------------------------------+

// [LL] body directions and rotations come from the given sky.
void LLVOSky::updateDirections(LLSettingsSky::ptr_t psky)
{
    mSun.setDirection(psky->getSunDirection());
    mMoon.setDirection(psky->getMoonDirection());
    mSun.setRotation(psky->getSunRotation());
    mMoon.setRotation(psky->getMoonRotation());
}

// [LL] the sun argument sets the bump light direction; positions come from the current sky.
void LLVOSky::setSunAndMoonDirectionsCFR(const LLVector3 &sun_dir_cfr, const LLVector3 &moon_dir_cfr)
{
    // Push the sun "South" as it approaches directly overhead so that we can always see bump mapping
    // on the upward facing faces of cubes.
    // Same as dot product with the up direction + clamp.
    F32 sunDot = llmax(0.f, sun_dir_cfr.mV[2]);
    sunDot *= sunDot;

    // Create normalized vector that has the sunDir pushed south about an hour and change.
    LLVector3 adjustedDir = (sun_dir_cfr + LLVector3(0.f, -0.70711f, 0.70711f)) * 0.5f;

    // Blend between normal sun dir and adjusted sun dir based on how close we are
    // to having the sun overhead.
    mBumpSunDir = adjustedDir * sunDot + sun_dir_cfr * (1.0f - sunDot);
    mBumpSunDir.normalize();

    LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();
    updateDirections(psky);
}


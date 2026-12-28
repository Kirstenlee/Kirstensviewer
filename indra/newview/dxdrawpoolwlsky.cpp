/**
 * @file dxdrawpoolwlsky.cpp
 * @brief LLDrawPoolWLSky class implementation plus its DX11-native
 * windlight sky dome/clouds/stars/sun/moon render path.
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *
 * Portions of this file derive from lldrawpoolwlsky.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2007&license=viewerlgpl$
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

#include "dxdrawpoolwlsky.h"

#include "llface.h"
#include "DXRender.h"
#include "llenvironment.h"
#include "DXShaderProgram.h"
#include "llviewershadermgr.h"
#include "llviewercamera.h"
#include "dxpipeline.h"
#include "llsky.h"
#include "llvowlsky.h"
#include "llsettingsvo.h"
#include "llviewercontrol.h"
#include "llmatrix4a.h"

extern bool gCubeSnapshot;
extern bool gEquirectCapture;
extern LLPointer<DXImage> gEXRImage;

LLDrawPoolWLSky::LLDrawPoolWLSky(void) :
    LLDrawPool(POOL_WL_SKY)
{
}

LLDrawPoolWLSky::~LLDrawPoolWLSky()
{
}

LLViewerTexture *LLDrawPoolWLSky::getDebugTexture()
{
    return NULL;
}

void LLDrawPoolWLSky::beginDeferredPass(S32 pass)
{
    DXDrawPoolWLSky::beginDeferredPass(*this, pass);
}

void LLDrawPoolWLSky::endDeferredPass(S32 pass)
{
    DXDrawPoolWLSky::endDeferredPass(*this, pass);
}

void LLDrawPoolWLSky::renderDeferred(S32 pass)
{
    DXDrawPoolWLSky::renderDeferred(*this, pass);
}

LLViewerTexture* LLDrawPoolWLSky::getTexture()
{
    return NULL;
}

void LLDrawPoolWLSky::resetDrawOrders()
{
}

//static
void LLDrawPoolWLSky::cleanupGL()
{
}

namespace
{
    LLStaticHashedString sCamPosLocal("camPosLocal");
    LLStaticHashedString sCustomAlpha("custom_alpha");
    // Nebula/shooting-star daylight gate uses real sun elevation
    // (LLSettingsSky::getSunDirection().mV[2], 0 at horizon) rather than the
    // Star Brightness curve (custom_alpha), which a bright moon can push low
    // enough to hide them while the sun is still below the horizon. Point
    // stars still use custom_alpha - see starsF.hlsl.
    LLStaticHashedString sSunElevation("sun_elevation");

    // KVTweaks-exposed night-sky controls - see starsF.hlsl for consumption
    // and settings.xml for the RenderStar*/RenderNebula*/RenderShootingStar*
    // keys these read.
    LLStaticHashedString sStarGlow("star_glow");
    LLStaticHashedString sStarDensity("star_density");
    LLStaticHashedString sStarDustIntensity("star_dust_intensity");
    LLStaticHashedString sNebulaEnabled("nebula_enabled");
    LLStaticHashedString sNebulaIntensity("nebula_intensity");
    // 0=Default, 1=Real Constellations (llvowlsky.cpp placement only),
    // 2=Starry Night (starsF.hlsl blue/gold+swirl).
    LLStaticHashedString sSkyStyle("sky_style");

    // Extra cloud decks reuse cloudsV/F.hlsl unchanged, just with overridden
    // CLOUD_SCALE/CLOUD_POS_DENSITY1/2 and this tint/alpha pair - see
    // renderSkyCloudsDeferred().
    LLStaticHashedString sCloudLayerTint("cloud_layer_tint");
    LLStaticHashedString sCloudLayerAlphaMult("cloud_layer_alpha_mult");

    // Galactic band basis, view-space - see renderGalacticBandDeferred()'s comment. Rotated from
    // fixed world-space constants every frame (cheap - 3 vectors) since "inv_modelview" isn't
    // among the reserved uniforms DXRenderMatrix.cpp actually auto-syncs (only inv_proj is), so the
    // shader can't recover world space from view space on its own.
    LLStaticHashedString sGalacticNormalView("galactic_normal_view");
    LLStaticHashedString sBandUView("band_u_view");
    LLStaticHashedString sBandVView("band_v_view");

    DXShaderProgram* cloud_shader = nullptr;
    DXShaderProgram* sky_shader   = nullptr;
    DXShaderProgram* sun_shader   = nullptr;
    DXShaderProgram* moon_shader  = nullptr;

    float sStarTime = 0.f;

    bool use_hdri_sky()
    {
        static LLCachedControl<F32> hdri_split(gSavedSettings, "RenderHDRISplitScreen", 1.f);
        static LLCachedControl<bool> irradiance_only(gSavedSettings, "RenderHDRIIrradianceOnly", false);

        return gCubeSnapshot && (!irradiance_only || !gPipeline.mSphereProbes.isRadiancePass()) ? gEXRImage.notNull() :
            gEXRImage.notNull() ? hdri_split > 0.f :
            false;
    }

    // layer_height_skew is a non-uniform Y-scale applied to the dome for the
    // extra cloud-layer draws only (default 1.0 = unchanged; sky haze/base
    // cloud layer callers are unaffected). NOT true altitude - the dome
    // recenters on the camera every frame (see translatef() below) - this is
    // a pure visual skew to make layers read as different heights.
    void renderDome(const LLVector3& camPosLocal, F32 camHeightLocal, DXShaderProgram* shader, F32 layer_height_skew = 1.0f)
    {
        llassert_always(nullptr != shader);

        gDX.matrixMode(DXRender::MM_MODELVIEW);
        gDX.pushMatrix();

        if (DXPipeline::sReflectionRender && camPosLocal.mV[2] > 256.f)
        {
            gDX.translatef(camPosLocal.mV[0], camPosLocal.mV[1], 256.f - camPosLocal.mV[2] * 0.5f);
        }
        else
        {
            gDX.translatef(camPosLocal.mV[0], camPosLocal.mV[1], camPosLocal.mV[2]);
        }

        // the windlight sky dome works most conveniently in a coordinate
        // system where Y is up, so permute our basis vectors accordingly.
        gDX.rotatef(120.f, 1.f / F_SQRT3, 1.f / F_SQRT3, 1.f / F_SQRT3);

        gDX.scalef(0.333f, 0.333f, 0.333f);

        if (layer_height_skew != 1.0f)
        {
            gDX.scalef(1.0f, layer_height_skew, 1.0f);
        }

        gDX.translatef(0.f, -camHeightLocal, 0.f);

        shader->uniform3f(sCamPosLocal, 0.f, camHeightLocal, 0.f);

        gSky.mVOWLSkyp->drawDome();

        gDX.matrixMode(DXRender::MM_MODELVIEW);
        gDX.popMatrix();
    }

    void renderSkyHazeDeferred(const LLVector3& camPosLocal, F32 camHeightLocal)
    {
        if (!gSky.mVOSkyp)
        {
            return;
        }

        LLVector3 const& origin = LLViewerCamera::getInstance()->getOrigin();

        if (DXPipeline::canUseWindLightShaders(gPipeline) && DXPipeline::hasRenderType(gPipeline, LLPipeline::RENDER_TYPE_SKY))
        {
            if (use_hdri_sky())
            {
                sky_shader = &gEnvironmentMapProgram;
                sky_shader->bind();
                S32 idx = sky_shader->enableTexture(DXShaderLibrary::ENVIRONMENT_MAP);
                if (idx > -1)
                {
                    gDX.getTexUnit(idx)->bind(gEXRImage);
                }

                static LLCachedControl<F32> hdri_exposure(gSavedSettings, "RenderHDRIExposure", 0.0f);
                static LLCachedControl<F32> hdri_rotation(gSavedSettings, "RenderHDRIRotation", 0.f);
                static LLCachedControl<F32> hdri_split(gSavedSettings, "RenderHDRISplitScreen", 1.f);
                static LLStaticHashedString hdri_split_screen("hdri_split_screen");

                LLMatrix3 rot;
                rot.setRot(0.f, hdri_rotation * DEG_TO_RAD, 0.f);

                sky_shader->uniform1f(DXShaderLibrary::SKY_HDR_SCALE, powf(2.f, hdri_exposure));
                sky_shader->uniformMatrix3fv(DXShaderLibrary::DEFERRED_ENV_MAT, 1, false, (F32*)rot.mMatrix);
                sky_shader->uniform1f(hdri_split_screen, gCubeSnapshot ? 1.f : hdri_split);
            }
            else
            {
                sky_shader->bind();
            }

            DXPipelineDepthTestSkyBoxState sky(true, true);

            sky_shader->uniform1i(DXShaderLibrary::CUBE_SNAPSHOT, gCubeSnapshot ? 1 : 0);

            LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();

            LLViewerTexture* rainbow_tex = gSky.mVOSkyp->getRainbowTex();
            LLViewerTexture* halo_tex = gSky.mVOSkyp->getHaloTex();

            sky_shader->bindTexture(DXShaderLibrary::RAINBOW_MAP, rainbow_tex);
            sky_shader->bindTexture(DXShaderLibrary::HALO_MAP, halo_tex);

            F32 moisture_level = (float)psky->getSkyMoistureLevel();
            F32 droplet_radius = (float)psky->getSkyDropletRadius();
            F32 ice_level = (float)psky->getSkyIceLevel();

            if (!psky->getIsSunUp() && !psky->getIsMoonUp())
            {
                moisture_level = 0.0f;
                ice_level = 0.0f;
            }

            sky_shader->uniform1f(DXShaderLibrary::MOISTURE_LEVEL, moisture_level);
            sky_shader->uniform1f(DXShaderLibrary::DROPLET_RADIUS, droplet_radius);
            sky_shader->uniform1f(DXShaderLibrary::ICE_LEVEL, ice_level);

            sky_shader->uniform1f(DXShaderLibrary::SUN_MOON_GLOW_FACTOR, psky->getSunMoonGlowFactor());

            sky_shader->uniform1i(DXShaderLibrary::SUN_UP_FACTOR, psky->getIsSunUp() ? 1 : 0);

            renderDome(origin, camHeightLocal, sky_shader);

            sky_shader->unbind();
        }
    }

    // Procedural galactic-dust band. Deliberately NOT drawn on the shared sky-dome mesh
    // (haze/clouds/stars all use it via renderDome()) - that mesh's buildStripsBuffer() only
    // spans a small local angle near its own zenith and relies on a perspective illusion (camera
    // pinned just inside a huge-radius dome) to APPEAR to cover the whole sky; haze/clouds get
    // away with that because their color comes from a smooth texture/gradient with no real
    // large-scale geometric meaning, but this band's large-scale dot-product shape needs true
    // angular correctness - on the dome mesh it came out skimming the horizon instead of arching
    // overhead, and got mutilated on the mesh's below-horizon "skirt" (see git history for both).
    // Instead this is a full-screen pass: reconstruct each pixel's real camera-ray direction via
    // inv_proj (same idea stars/constellations already get right by using true unit-sphere
    // positions instead of the dome mesh). inv_proj gives a VIEW-space ray, and "inv_modelview"
    // isn't among the reserved uniforms DXRenderMatrix.cpp actually auto-syncs (only inv_proj is) - so
    // the band's fixed world-space basis is rotated into view-space here, once a frame, and the
    // shader dots the view-space ray against that directly instead. depth-tests against the
    // already-rendered scene (far-plane-pinned output, see galacticBandV.hlsl) so it never paints
    // over terrain/water/objects - no dome geometry, so no skirt to fight either.
    void renderGalacticBandDeferred()
    {
        if (!gSky.mVOSkyp || use_hdri_sky())
        {
            return;
        }

        static LLCachedControl<F32> dust_intensity(gSavedSettings, "RenderStarDustIntensity", 1.0f);
        if (dust_intensity < 0.01f)
        {
            return;
        }

        F32 sun_elevation = LLEnvironment::instance().getCurrentSky()->getSunDirection().mV[2];
        if (DXPipeline::sReflectionRender)
        {
            sun_elevation = -1.0f;
        }
        if (sun_elevation >= 0.15f) // matches the fade's own upper bound - see galacticBandF.hlsl
        {
            return;
        }

        // Fixed world-space band orientation - arbitrary but fixed, matching how the (retired)
        // dome-mesh version and the star field's own constellation placement both pick a fixed
        // world direction rather than anything tied to the camera.
        LLVector3 galactic_normal(1.0f, 0.4f, 0.12f);
        galactic_normal.normVec();
        LLVector3 band_u = galactic_normal % LLVector3(0.f, 0.f, 1.f);
        band_u.normVec();
        LLVector3 band_v = galactic_normal % band_u;

        LLMatrix4a modelview;
        modelview.loadu(gDXModelView);

        LLVector4a gn_v, bu_v, bv_v;
        modelview.rotate(LLVector4a(galactic_normal.mV[0], galactic_normal.mV[1], galactic_normal.mV[2]), gn_v);
        modelview.rotate(LLVector4a(band_u.mV[0], band_u.mV[1], band_u.mV[2]), bu_v);
        modelview.rotate(LLVector4a(band_v.mV[0], band_v.mV[1], band_v.mV[2]), bv_v);

        // Deliberately NOT DXPipelineBlendSkyBoxState here (unlike every other sky element) - its
        // DXSquashToFarClip pins the PROJECTION MATRIX to the far plane, which this pass's
        // vertex shader has no use for (it outputs SV_Position.z=0.0 itself, no dome-mesh MVP
        // involved) and which would corrupt the "inv_proj" this pass's pixel shader relies on for
        // camera-ray reconstruction (auto-synced from whatever the CURRENT projection matrix is
        // at bind time - squashed would silently reconstruct the wrong rays).
        DXStateEnable blend(DX_BLEND);
        DXStateDisable cull(DX_CULL_FACE);
        DXDepthTest depth(true, false, DX_LEQUAL);
        gDX.setSceneBlendType(DXRender::BT_ADD_WITH_ALPHA);

        gDeferredGalacticBandProgram.bind();
        gDeferredGalacticBandProgram.uniform1f(sStarDustIntensity, dust_intensity);
        gDeferredGalacticBandProgram.uniform1f(sSunElevation, sun_elevation);
        gDeferredGalacticBandProgram.uniform1f(DXShaderLibrary::WATER_TIME, (F32)LLFrameTimer::getElapsedSeconds() * 0.5f);
        gDeferredGalacticBandProgram.uniform3fv(sGalacticNormalView, 1, gn_v.getF32ptr());
        gDeferredGalacticBandProgram.uniform3fv(sBandUView, 1, bu_v.getF32ptr());
        gDeferredGalacticBandProgram.uniform3fv(sBandVView, 1, bv_v.getF32ptr());

        gSky.mVOWLSkyp->drawGalacticBandQuad();

        gDeferredGalacticBandProgram.unbind();
    }

    void renderStarsDeferred(const LLVector3& camPosLocal)
    {
        if (!gSky.mVOSkyp || use_hdri_sky())
        {
            return;
        }

        DXPipelineBlendSkyBoxState gls_sky(true, false);
        gDX.setSceneBlendType(DXRender::BT_ADD_WITH_ALPHA);

        constexpr F32 STAR_BRIGHTNESS_SCALE = 500.0f;
        F32 star_alpha = LLEnvironment::instance().getCurrentSky()->getStarBrightness() / STAR_BRIGHTNESS_SCALE;

        // Sun elevation for the nebula's daylight gate (starsF.hlsl's
        // sun_elevation_factor) - see sSunElevation's comment above.
        F32 sun_elevation = LLEnvironment::instance().getCurrentSky()->getSunDirection().mV[2];

        if (DXPipeline::sReflectionRender)
        {
            star_alpha = 1.0f;
            sun_elevation = -1.0f; // always show for reflection-probe captures
        }

        // Only skip the whole draw (point stars AND nebula share this call)
        // if NEITHER would be visible - point stars via star_alpha, nebula
        // via sun elevation (0.15 matches starsF.hlsl's own upper fade
        // threshold, beyond which sun_elevation_factor is exactly 0).
        if (star_alpha < 0.001f && sun_elevation >= 0.15f)
        {
            LL_DEBUGS("SKY") << "star_brightness below threshold and sun is up." << LL_ENDL;
            return;
        }

        gDeferredStarProgram.bind();

        LLViewerTexture* star_tex_current = gSky.mVOSkyp->getBloomTex();
        LLViewerTexture* star_tex_next = gSky.mVOSkyp->getBloomTexNext();

        F32 blend_factor = (F32)LLEnvironment::instance().getCurrentSky()->getBlendFactor();

        if (star_tex_current && (!star_tex_next || (star_tex_current == star_tex_next)))
        {
            gDX.getTexUnit(0)->bind(star_tex_current);
            gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);
            blend_factor = 0.0f;
        }
        else if (star_tex_next && !star_tex_current)
        {
            gDX.getTexUnit(0)->bind(star_tex_next);
            gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);
            blend_factor = 0.0f;
        }
        else if (star_tex_next != star_tex_current)
        {
            gDX.getTexUnit(0)->bind(star_tex_current);
            gDX.getTexUnit(1)->bind(star_tex_next);
        }

        gDX.pushMatrix();
        gDX.translatef(camPosLocal.mV[0], camPosLocal.mV[1], camPosLocal.mV[2]);

        gDX.rotatef(gFrameTimeSeconds * 0.01f, 0.f, 0.f, 1.f);

        S32 viewport_width_int = gDXViewport[2];
        S32 viewport_height_int = gDXViewport[3];
        F32 viewport_width = (F32)viewport_width_int;
        F32 viewport_height = (F32)viewport_height_int;

        F32 aspect_ratio = viewport_width / llmax(viewport_height, 1.0f);

        F32 aspect_scale = 1.0f;
        if (aspect_ratio > 1.0f)
        {
            aspect_scale = 1.0f / sqrtf(aspect_ratio);
        }

        gDX.scalef(aspect_scale, aspect_scale, aspect_scale);

        gDeferredStarProgram.uniform1f(DXShaderLibrary::BLEND_FACTOR, blend_factor);
        gDeferredStarProgram.uniform1f(sCustomAlpha, star_alpha);
        gDeferredStarProgram.uniform1f(sSunElevation, sun_elevation);

        sStarTime = (F32)LLFrameTimer::getElapsedSeconds() * 0.5f;
        gDeferredStarProgram.uniform1f(DXShaderLibrary::WATER_TIME, sStarTime);

        gDeferredStarProgram.uniform1f(sStarGlow, gSavedSettings.getF32("RenderStarGlow"));
        gDeferredStarProgram.uniform1f(sStarDensity, gSavedSettings.getF32("RenderStarDensity"));
        gDeferredStarProgram.uniform1f(sNebulaEnabled, gSavedSettings.getBOOL("RenderNebulaEnabled") ? 1.0f : 0.0f);
        gDeferredStarProgram.uniform1f(sNebulaIntensity, gSavedSettings.getF32("RenderNebulaIntensity"));
        gDeferredStarProgram.uniform1f(sSkyStyle, (F32)gSavedSettings.getS32("RenderSkyStyle"));

        gSky.mVOWLSkyp->drawStars();

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);

        gDeferredStarProgram.unbind();

        // Optional constellation connector lines (RenderConstellationLines) - gDeferredSkyLineProgram,
        // not gUIProgram: this immediate-mode line geometry sits at the star dome's distance, which
        // uiV.hlsl's plain transform (no far-clip pin) would silently clip away whenever the dome
        // radius exceeds RenderFarClip - see skyLineV.hlsl's comment. Drawn inside the same pushed/
        // translated/rotated matrix as the stars above so it tracks the star field's slow drift.
        if (gSavedSettings.getS32("RenderSkyStyle") == 1 && gSavedSettings.getBOOL("RenderConstellationLines"))
        {
            gDeferredSkyLineProgram.bind();
            gSky.mVOWLSkyp->drawConstellationLines();
            gDeferredSkyLineProgram.unbind();
        }

        gDX.popMatrix();
    }

    void renderShootingStarsDeferred(const LLVector3& camPosLocal)
    {
        // Small dedicated program + dynamic buffer - see
        // LLVOWLSky::drawShootingStars()/updateShootingStarGeometry(). Gated
        // the same way as the main star field (skip during HDRI sky / no
        // VOSky).
        if (!gSky.mVOSkyp || use_hdri_sky())
        {
            return;
        }

        // Spawn/age/expire is driven from here, NOT LLVOWLSky::idleUpdate() -
        // that override is dead code (LLVOWLSky::isActive() hardcodes false,
        // so the engine's active-object idle dispatch never calls it).
        // updateShootingStars() itself checks
        // RenderShootingStars/RenderShootingStarFrequency internally.
        //
        // Kept unconditional even though the draw below is gated on
        // daylight (see star_alpha) so the spawn timer/pool keeps ticking
        // through daylight hours rather than accumulating one huge dt and
        // bursting streaks when night falls again.
        static LLFrameTimer shooting_star_timer;
        F32 dt = shooting_star_timer.getElapsedTimeF32();
        shooting_star_timer.reset();
        gSky.mVOWLSkyp->updateShootingStars(dt);

        // Daylight gate mirrors renderStarsDeferred()'s star_alpha/
        // sun_elevation logic (draw-only; the update above stays
        // unconditional) - see sSunElevation's comment.
        F32 sun_elevation = LLEnvironment::instance().getCurrentSky()->getSunDirection().mV[2];

        if (DXPipeline::sReflectionRender)
        {
            sun_elevation = -1.0f; // always show for reflection-probe captures
        }

        if (sun_elevation >= 0.15f) // matches starsShootingF.hlsl's own upper fade threshold
        {
            return;
        }

        DXPipelineBlendSkyBoxState gls_sky(true, false);
        gDX.setSceneBlendType(DXRender::BT_ADD_WITH_ALPHA);

        gDeferredStarShootingProgram.bind();

        gDX.pushMatrix();
        gDX.translatef(camPosLocal.mV[0], camPosLocal.mV[1], camPosLocal.mV[2]);

        gDeferredStarShootingProgram.uniform1f(sSunElevation, sun_elevation);

        gSky.mVOWLSkyp->drawShootingStars();

        gDeferredStarShootingProgram.unbind();
        gDX.popMatrix();
    }

    void renderSkyCloudsDeferred(const LLVector3& camPosLocal, F32 camHeightLocal, DXShaderProgram* cloudshader)
    {
        // renderDome() (the actual geometry draw) is shared between sky
        // haze and clouds - only the bound shader/texture differs.
        if (use_hdri_sky())
        {
            return;
        }

        if (DXPipeline::canUseWindLightShaders(gPipeline) && DXPipeline::hasRenderType(gPipeline, LLPipeline::RENDER_TYPE_CLOUDS) && gSky.mVOSkyp && gSky.mVOSkyp->getCloudNoiseTex())
        {
            LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();

            DXPipelineBlendSkyBoxState pipeline_state(true, true);

            // DXPipelineBlendSkyBoxState only toggles blending ON; it doesn't
            // select the blend function (DXRender::blendFunc() only
            // re-applies when the factors change from the cached value).
            // Clouds draw right after the star/shooting-star passes, which
            // set BT_ADD_WITH_ALPHA - must set BT_ALPHA explicitly here or
            // clouds inherit additive blend, which corrupts the data2
            // G-buffer "is a star" flag under opaque clouds.
            gDX.setSceneBlendType(DXRender::BT_ALPHA);

            cloudshader->bind();

            LLPointer<LLViewerTexture> cloud_noise = gSky.mVOSkyp->getCloudNoiseTex();
            LLPointer<LLViewerTexture> cloud_noise_next = gSky.mVOSkyp->getCloudNoiseTexNext();

            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);

            F32 cloud_variance = psky ? (F32)psky->getCloudVariance() : 0.0f;
            F32 blend_factor = psky ? (F32)psky->getBlendFactor() : 0.0f;

            if (psky->getCloudScrollRate().isExactlyZero())
            {
                blend_factor = 0.f;
            }

            if (cloud_noise || cloud_noise_next)
            {
                if (cloud_noise && (!cloud_noise_next || (cloud_noise == cloud_noise_next)))
                {
                    cloudshader->bindTexture(DXShaderLibrary::CLOUD_NOISE_MAP, cloud_noise, DXTexUnit::TT_TEXTURE);
                    blend_factor = 0;
                }
                else if (cloud_noise_next && !cloud_noise)
                {
                    cloudshader->bindTexture(DXShaderLibrary::CLOUD_NOISE_MAP, cloud_noise_next, DXTexUnit::TT_TEXTURE);
                    blend_factor = 0;
                }
                else if (cloud_noise_next != cloud_noise)
                {
                    cloudshader->bindTexture(DXShaderLibrary::CLOUD_NOISE_MAP, cloud_noise, DXTexUnit::TT_TEXTURE);
                    cloudshader->bindTexture(DXShaderLibrary::CLOUD_NOISE_MAP_NEXT, cloud_noise_next, DXTexUnit::TT_TEXTURE);
                }
            }

            cloudshader->uniform1f(DXShaderLibrary::BLEND_FACTOR, blend_factor);
            cloudshader->uniform1f(DXShaderLibrary::CLOUD_VARIANCE, cloud_variance);
            cloudshader->uniform1f(DXShaderLibrary::SUN_MOON_GLOW_FACTOR, psky->getSunMoonGlowFactor());

            // 2.5D cloud layers: a cheaper alternative to true raymarched
            // volumetrics. Extra "layers" are the same dome+shader redrawn
            // with overridden CLOUD_SCALE (see cloudsV.hlsl's uv/=cloud_scale)
            // and CLOUD_POS_DENSITY1.xy (independently-scaled wind scroll on
            // top of the static EEP base position). NOT true camera-motion
            // parallax - the WL dome recenters on the camera every frame, so
            // the depth cue comes from differential scroll speed, cell size,
            // and the tint/alpha uniforms below, not from geometry.
            cloudshader->uniform3f(sCloudLayerTint, 1.f, 1.f, 1.f);
            cloudshader->uniform1f(sCloudLayerAlphaMult, 1.f);
            renderDome(camPosLocal, camHeightLocal, cloudshader);

            if (gSavedSettings.getBOOL("RenderCloudLayers"))
            {
                F32 layer_opacity = gSavedSettings.getF32("RenderCloudLayerOpacity");
                LLColor3 base_pd1 = psky->getCloudPosDensity1();
                LLColor3 base_pd2 = psky->getCloudPosDensity2();
                F32 base_scale = psky->getCloudScale();

                // Cell-size/scroll ratios are user-tunable (were hardcoded
                // 0.55/1.7 and 1.6/0.6). Height skew is a single 0..1
                // strength mapped to renderDome()'s layer_height_skew - see
                // that function's comment for why this is a skew, not true
                // altitude.
                F32 cirrus_scale_ratio = gSavedSettings.getF32("RenderCloudCirrusScale");
                F32 cumulus_scale_ratio = gSavedSettings.getF32("RenderCloudCumulusScale");
                F32 cirrus_scroll_mult = gSavedSettings.getF32("RenderCloudCirrusScrollMult");
                F32 cumulus_scroll_mult = gSavedSettings.getF32("RenderCloudCumulusScrollMult");
                LLVector2 cirrus_scroll = LLEnvironment::instance().getCloudScrollDelta(cirrus_scroll_mult);
                LLVector2 cumulus_scroll = LLEnvironment::instance().getCloudScrollDelta(cumulus_scroll_mult);
                cirrus_scroll.mV[0] = -cirrus_scroll.mV[0]; // match applySpecial()'s X-flip
                cumulus_scroll.mV[0] = -cumulus_scroll.mV[0];
                F32 height_skew = gSavedSettings.getF32("RenderCloudLayerHeightSkew");
                F32 cirrus_skew = 1.0f + height_skew * 0.6f;
                F32 cumulus_skew = 1.0f - height_skew * 0.4f;

                // Layer 1: high wispy cirrus - smaller cells (finer noise
                // repeat), faster independent scroll, thin and cool-tinted.
                {
                    LLColor3 pd1(base_pd1.mV[0] + cirrus_scroll.mV[0],
                                 base_pd1.mV[1] + cirrus_scroll.mV[1],
                                 base_pd1.mV[2]);
                    LLColor3 pd2(base_pd2.mV[0], base_pd2.mV[1], base_pd2.mV[2] * 0.5f);

                    cloudshader->uniform1f(DXShaderLibrary::CLOUD_SCALE, base_scale * cirrus_scale_ratio);
                    cloudshader->uniform3f(DXShaderLibrary::CLOUD_POS_DENSITY1, pd1.mV[0], pd1.mV[1], pd1.mV[2]);
                    cloudshader->uniform3f(DXShaderLibrary::CLOUD_POS_DENSITY2, pd2.mV[0], pd2.mV[1], pd2.mV[2]);
                    cloudshader->uniform3f(sCloudLayerTint, 0.97f, 0.98f, 1.05f);
                    cloudshader->uniform1f(sCloudLayerAlphaMult, layer_opacity * 0.4f);
                    renderDome(camPosLocal, camHeightLocal, cloudshader, cirrus_skew);
                }

                // Layer 2: big cumulus - bigger cells, slower independent
                // scroll, denser and slightly warm-tinted (closer/lower).
                {
                    LLColor3 pd1(base_pd1.mV[0] + cumulus_scroll.mV[0],
                                 base_pd1.mV[1] + cumulus_scroll.mV[1],
                                 base_pd1.mV[2]);
                    LLColor3 pd2(base_pd2.mV[0], base_pd2.mV[1], base_pd2.mV[2] * 1.15f);

                    cloudshader->uniform1f(DXShaderLibrary::CLOUD_SCALE, base_scale * cumulus_scale_ratio);
                    cloudshader->uniform3f(DXShaderLibrary::CLOUD_POS_DENSITY1, pd1.mV[0], pd1.mV[1], pd1.mV[2]);
                    cloudshader->uniform3f(DXShaderLibrary::CLOUD_POS_DENSITY2, pd2.mV[0], pd2.mV[1], pd2.mV[2]);
                    cloudshader->uniform3f(sCloudLayerTint, 1.04f, 1.01f, 0.96f);
                    cloudshader->uniform1f(sCloudLayerAlphaMult, layer_opacity * 0.75f);
                    renderDome(camPosLocal, camHeightLocal, cloudshader, cumulus_skew);
                }
            }

            cloudshader->unbind();

            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);
        }
    }

    void renderHeavenlyBodies()
    {
        if (!gSky.mVOSkyp || use_hdri_sky()) return;

        DXPipelineBlendSkyBoxState gls_skybox(true, true); // SL-14113 we need moon to write to depth to clip stars behind

        LLVector3 const& origin = LLViewerCamera::getInstance()->getOrigin();
        gDX.pushMatrix();
        gDX.translatef(origin.mV[0], origin.mV[1], origin.mV[2]);

        LLFace* face = gSky.mVOSkyp->mFace[LLVOSky::FACE_SUN];

        F32 blend_factor = (F32)LLEnvironment::instance().getCurrentSky()->getBlendFactor();
        bool can_use_vertex_shaders = DXPipeline::shadersLoaded(gPipeline);
        bool can_use_windlight_shaders = DXPipeline::canUseWindLightShaders(gPipeline);

        if (gSky.mVOSkyp->getSun().getDraw() && face && face->getGeomCount())
        {
            LLPointer<LLViewerTexture> tex_a = face->getTexture(DXRender::DIFFUSE_MAP);
            LLPointer<LLViewerTexture> tex_b = face->getTexture(DXRender::ALTERNATE_DIFFUSE_MAP);

            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);

            if (tex_a || tex_b)
            {
                if (can_use_vertex_shaders && can_use_windlight_shaders)
                {
                    sun_shader->bind();

                    if (tex_a && (!tex_b || (tex_a == tex_b)))
                    {
                        sun_shader->bindTexture(DXShaderLibrary::DIFFUSE_MAP, tex_a, DXTexUnit::TT_TEXTURE);
                        blend_factor = 0;
                    }
                    else if (tex_b && !tex_a)
                    {
                        sun_shader->bindTexture(DXShaderLibrary::DIFFUSE_MAP, tex_b, DXTexUnit::TT_TEXTURE);
                        blend_factor = 0;
                    }
                    else if (tex_b != tex_a)
                    {
                        sun_shader->bindTexture(DXShaderLibrary::DIFFUSE_MAP, tex_a, DXTexUnit::TT_TEXTURE);
                        sun_shader->bindTexture(DXShaderLibrary::ALTERNATE_DIFFUSE_MAP, tex_b, DXTexUnit::TT_TEXTURE);
                    }


                    sun_shader->uniform1f(DXShaderLibrary::BLEND_FACTOR, blend_factor);

                    face->renderIndexed();

                    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                    gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);

                    sun_shader->unbind();
                }
            }
        }

        face = gSky.mVOSkyp->mFace[LLVOSky::FACE_MOON];

        if (gSky.mVOSkyp->getMoon().getDraw() && face && face->getTexture(DXRender::DIFFUSE_MAP) && face->getGeomCount() && moon_shader)
        {
            LLViewerTexture* tex_a = face->getTexture(DXRender::DIFFUSE_MAP);
            LLViewerTexture* tex_b = face->getTexture(DXRender::ALTERNATE_DIFFUSE_MAP);


            if (can_use_vertex_shaders && can_use_windlight_shaders && (tex_a || tex_b))
            {
                moon_shader->bind();

                if (tex_a && (!tex_b || (tex_a == tex_b)))
                {
                    moon_shader->bindTexture(DXShaderLibrary::DIFFUSE_MAP, tex_a, DXTexUnit::TT_TEXTURE);
                }
                else if (tex_b && !tex_a)
                {
                    moon_shader->bindTexture(DXShaderLibrary::DIFFUSE_MAP, tex_b, DXTexUnit::TT_TEXTURE);
                }
                else if (tex_b != tex_a)
                {
                    moon_shader->bindTexture(DXShaderLibrary::DIFFUSE_MAP, tex_a, DXTexUnit::TT_TEXTURE);
                }

                LLSettingsSky::ptr_t psky = LLEnvironment::instance().getCurrentSky();

                F32 moon_brightness = (float)psky->getMoonBrightness();

                moon_shader->uniform1f(DXShaderLibrary::MOON_BRIGHTNESS, moon_brightness);
                moon_shader->uniform3fv(DXShaderLibrary::DEFERRED_MOON_DIR, 1, psky->getMoonDirection().mV);

                face->renderIndexed();

                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                gDX.getTexUnit(1)->unbind(DXTexUnit::TT_TEXTURE);

                moon_shader->unbind();
            }
        }

        gDX.popMatrix();
    }
}

// static
void DXDrawPoolWLSky::beginDeferredPass(LLDrawPoolWLSky& pool, S32 pass)
{
    (void)pool;
    (void)pass;

    sky_shader = &gDeferredWLSkyProgram;
    cloud_shader = &gDeferredWLCloudProgram;
    sun_shader = &gDeferredWLSunProgram;
    moon_shader = &gDeferredWLMoonProgram;
}

// static
void DXDrawPoolWLSky::endDeferredPass(LLDrawPoolWLSky& pool, S32 pass)
{
    (void)pool;
    (void)pass;

    sky_shader = nullptr;
    cloud_shader = nullptr;
    sun_shader = nullptr;
    moon_shader = nullptr;

    // clear the depth buffer so haze shaders can use unwritten depth as a mask
    gPipeline.mRT->deferredScreen.clear(false, true);
}

// static
void DXDrawPoolWLSky::renderDeferred(LLDrawPoolWLSky& pool, S32 pass)
{
    (void)pool;
    (void)pass;

    LL_RECORD_BLOCK_TIME(FTM_RENDER_WL_SKY);
    if (!DXPipeline::hasRenderType(gPipeline, LLPipeline::RENDER_TYPE_SKY) || gSky.mVOSkyp.isNull())
    {
        return;
    }

    // TODO: remove gSky.mVOSkyp and fold sun/moon into LLVOWLSky
    gSky.mVOSkyp->updateGeometry(gSky.mVOSkyp->mDrawable);

    const F32 camHeightLocal = LLEnvironment::instance().getCamHeight();

    LLVector3 const& origin = LLViewerCamera::getInstance()->getOrigin();

    if (DXPipeline::canUseWindLightShaders(gPipeline))
    {
        renderSkyHazeDeferred(origin, camHeightLocal);
        renderHeavenlyBodies();

        // S24 : gEquirectCapture added alongside the pre-existing
        // isRadiancePass() exception below - a full 360 capture wants real
        // stars/clouds just like a normal frame, not the reduced detail
        // reflection/sphere probes intentionally use.
        if (!gCubeSnapshot || gEquirectCapture)
        {
            renderGalacticBandDeferred();
            renderStarsDeferred(origin);
            renderShootingStarsDeferred(origin);
        }

        if (!gCubeSnapshot || gPipeline.mSphereProbes.isRadiancePass() || gEquirectCapture)
        {
            renderSkyCloudsDeferred(origin, camHeightLocal, cloud_shader);
        }
    }
}

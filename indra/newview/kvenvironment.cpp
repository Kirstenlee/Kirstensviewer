/**
 * @file kvenvironment.cpp
 * @brief S24 Environment: one window for the library, sky and water editing and personal lighting
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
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
 */

// +--------------------------------------------------------------------------+
// | LEGEND                                                                   |
// |   SLIDERS   the table of drawn sliders and what each one changes         |
// |   FLOATER   the window shell                                             |
// |   LIBRARY   gathering and choosing what to edit                          |
// |   EDITING   the working copy, preview, personal lighting, save           |
// |   LAND      apply to the parcel or region                                |
// |   DAY       the day cycle timeline                                       |
// |   DRAW      layout and painting                                          |
// |   INPUT     mouse                                                        |
// +--------------------------------------------------------------------------+

#include "llviewerprecompiledheaders.h"

#include "kvenvironment.h"

#include "DXDraw2D.h"
#include "DXFont.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "krlvhandler.h" // KRLV_TOUCHPOINT: @setenv
#include "llagent.h"
#include "llcolorswatch.h"
#include "lldir.h"
#include "lldiriterator.h"
#include "llenvironment.h"
#include "llfiltereditor.h"
#include "llfloaterpopout.h"
#include "llfile.h"
#include "llfocusmgr.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llnotificationsutil.h"
#include "llsettingspicker.h"
#include "llsettingsvo.h"
#include "lltexturectrl.h"
#include "lluri.h"
#include "llviewercontrol.h"
#include "llviewerinventory.h"
#include "llviewermenufile.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llparcel.h"
#include "llvirtualtrackball.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVEnvironmentView> r("kv_environment_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4 kKindColor[3] = { LLColor4(0.353f, 0.82f, 1.f, 1.f), LLColor4(0.298f, 0.553f, 1.f, 1.f), LLColor4(1.f, 0.706f, 0.329f, 1.f) };
    const char* const kKindWord[3] = { KVTR_NOOP("sky"), KVTR_NOOP("water"), KVTR_NOOP("day") };
    const char* const kKindDir[3] = { "skies", "water", "days" };

    // our own pushes to the personal layer, so that anyone else's can be told apart
    constexpr S32 kEnvVersion = -7;

    constexpr S32 kFullWidth = 860;
    constexpr S32 kFullHeight = 660;
    constexpr S32 kQuickWidth = 360;
    constexpr S32 kMinWidth = 800;       // room for the timeline buttons

    constexpr S32 kTracks = 5;
    constexpr S32 kMaxFrames = 56;                  // the engine's limit per track
    constexpr F32 kPlaySeconds = 20.f;              // one cycle of the timeline preview
    const char* const kTrackName[kTracks] = { KVTR_NOOP("Water"), KVTR_NOOP("Ground"), KVTR_NOOP("Sky 2"), KVTR_NOOP("Sky 3"), KVTR_NOOP("Sky 4") };

    const char* const kControlName[KVEnvironmentView::C_COUNT] =
    {
        "ambient_light", "sun_color", "blue_horizon", "blue_density", "cloud_color", "water_fog_color",
        "cloud_map", "sun_image", "moon_image", "water_normal_map",
        "sun_rotation", "moon_rotation", "env_search"
    };

    // the colour controls hold a third or a half of the stored range
    constexpr F32 kSunScale = 3.f;
    constexpr F32 kBlueScale = 2.f;

    bool locked() { return gKRlv.isRestricted("setenv"); }

    bool autoAdjust()
    {
        static LLCachedControl<bool> adjust(gSavedSettings, "RenderSkyAutoAdjustLegacy", false);
        return adjust;
    }

    std::string filesDir()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "environments");
    }

    // a native file, or an old Windlight one told apart by what is in it
    LLSettingsBase::ptr_t loadFile(const std::string& path)
    {
        llstat info;
        if (LLFile::stat(path, &info) != 0 || info.st_size > 4 * 1024 * 1024) { return LLSettingsBase::ptr_t(); }
        if (LLSettingsBase::ptr_t native = LLSettingsVOBase::importFile(path)) { return native; }

        LLSD legacy;
        llifstream file(path.c_str(), std::ios::in);
        if (!file.is_open() || LLSDSerialize::fromXML(legacy, file) == LLSDParser::PARSE_FAILURE) { return LLSettingsBase::ptr_t(); }
        LLSD messages;
        if (legacy.isArray()) { return LLEnvironment::createDayCycleFromLegacyPreset(path, messages); }
        if (legacy.has("waterFogColor")) { return LLEnvironment::createWaterFromLegacyPreset(path, messages); }
        if (legacy.has("blue_horizon")) { return LLEnvironment::createSkyFromLegacyPreset(path, messages); }
        return LLSettingsBase::ptr_t();
    }

    LLQuaternion skyRotation(F32 azimuth_deg, F32 elevation_deg)
    {
        F32 azimuth = azimuth_deg * DEG_TO_RAD;
        F32 elevation = elevation_deg * DEG_TO_RAD;
        if (is_approx_zero(elevation)) { elevation = F_APPROXIMATELY_ZERO; }
        LLQuaternion quat, turn;
        quat.setAngleAxis(-elevation, 0, 1, 0);
        turn.setAngleAxis(F_TWO_PI - azimuth, 0, 0, 1);
        quat *= turn;
        return quat;
    }

    void angles(const LLQuaternion& quat, F32& azimuth, F32& elevation)
    {
        LLVirtualTrackball::getAzimuthAndElevationDeg(quat, azimuth, elevation);
    }

// +--------------------------------------------------------------------------+
// | SLIDERS                                                                  |
// +--------------------------------------------------------------------------+

    enum Slider
    {
        SUN_EL, SUN_AZ, MOON_EL, MOON_AZ, GAMMA, PROBE, HAZE_HORIZON, HAZE_DENSITY, MOISTURE, DROPLET, ICE, DENSITY_MULT,
        DISTANCE_MULT, MAX_ALT, COVERAGE, CLOUD_SCALE, VARIANCE, SCROLL_X, SCROLL_Y, DENSITY_X, DENSITY_Y, DENSITY_D,
        DETAIL_X, DETAIL_Y, DETAIL_D, SUN_SCALE, MOON_SCALE, MOON_BRIGHT, STARS, GLOW_SIZE, GLOW_FOCUS,
        FOG_DENSITY, UNDERWATER, LARGE_X, LARGE_Y, SMALL_X, SMALL_Y, NORMAL_X, NORMAL_Y, NORMAL_Z,
        FRESNEL_SCALE, FRESNEL_OFFSET, REFRACT_ABOVE, REFRACT_BELOW, BLUR, SLIDER_COUNT
    };

    struct SliderDef
    {
        const char* label;
        F32 lo;
        F32 hi;
        F32 curve;      // above 1 gives the low end more of the track
        S32 places;
        bool water;
    };

    const SliderDef kSlider[SLIDER_COUNT] =
    {
        { KVTR_NOOP("Sun height"), -90.f, 90.f, 1.f, 1, false },
        { KVTR_NOOP("Sun direction"), 0.f, 359.9f, 1.f, 1, false },
        { KVTR_NOOP("Moon height"), -90.f, 90.f, 1.f, 1, false },
        { KVTR_NOOP("Moon direction"), 0.f, 359.9f, 1.f, 1, false },
        { KVTR_NOOP("Brightness"), 0.f, 20.f, 2.f, 2, false },
        { KVTR_NOOP("HDR ambiance"), 0.f, 10.f, 2.f, 2, false },
        { KVTR_NOOP("Haze horizon"), 0.f, 5.f, 1.f, 2, false },
        { KVTR_NOOP("Haze density"), 0.f, 5.f, 1.f, 2, false },
        { KVTR_NOOP("Moisture"), 0.f, 1.f, 1.f, 3, false },
        { KVTR_NOOP("Droplet radius"), 5.f, 1000.f, 2.f, 0, false },
        { KVTR_NOOP("Ice level"), 0.f, 1.f, 1.f, 3, false },
        { KVTR_NOOP("Density multiplier"), 0.0001f, 2.f, 2.f, 4, false },
        { KVTR_NOOP("Distance multiplier"), 0.05f, 1000.f, 3.f, 2, false },
        { KVTR_NOOP("Max altitude"), 0.f, 10000.f, 2.f, 0, false },
        { KVTR_NOOP("Coverage"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Scale"), 0.01f, 3.f, 1.f, 2, false },
        { KVTR_NOOP("Variance"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Scroll X"), -30.f, 30.f, 1.f, 2, false },
        { KVTR_NOOP("Scroll Y"), -30.f, 30.f, 1.f, 2, false },
        { KVTR_NOOP("Density X"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Density Y"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Density depth"), 0.f, 3.f, 1.f, 2, false },
        { KVTR_NOOP("Detail X"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Detail Y"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Detail depth"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Sun size"), 0.25f, 20.f, 2.f, 2, false },
        { KVTR_NOOP("Moon size"), 0.25f, 20.f, 2.f, 2, false },
        { KVTR_NOOP("Moon brightness"), 0.f, 1.f, 1.f, 2, false },
        { KVTR_NOOP("Stars"), 0.f, 500.f, 1.f, 0, false },
        { KVTR_NOOP("Glow size"), 0.f, 1.99f, 1.f, 2, false },
        { KVTR_NOOP("Glow focus"), -2.f, 2.f, 1.f, 2, false },
        { KVTR_NOOP("Fog density"), 0.001f, 100.f, 3.f, 2, true },
        { KVTR_NOOP("Underwater modifier"), 0.f, 20.f, 2.f, 2, true },
        { KVTR_NOOP("Large waves X"), -20.f, 20.f, 1.f, 2, true },
        { KVTR_NOOP("Large waves Y"), -20.f, 20.f, 1.f, 2, true },
        { KVTR_NOOP("Small waves X"), -20.f, 20.f, 1.f, 2, true },
        { KVTR_NOOP("Small waves Y"), -20.f, 20.f, 1.f, 2, true },
        { KVTR_NOOP("Wavelet scale X"), 0.f, 10.f, 1.f, 2, true },
        { KVTR_NOOP("Wavelet scale Y"), 0.f, 10.f, 1.f, 2, true },
        { KVTR_NOOP("Wavelet scale Z"), 0.f, 10.f, 1.f, 2, true },
        { KVTR_NOOP("Fresnel scale"), 0.f, 1.f, 1.f, 2, true },
        { KVTR_NOOP("Fresnel offset"), 0.f, 1.f, 1.f, 2, true },
        { KVTR_NOOP("Refraction above"), 0.f, 3.f, 1.f, 2, true },
        { KVTR_NOOP("Refraction below"), 0.f, 3.f, 1.f, 2, true },
        { KVTR_NOOP("Blur"), 0.f, 0.5f, 1.f, 3, true },
    };

    F32 readSky(S32 s, const LLSettingsSky::ptr_t& sky)
    {
        F32 az = 0.f, el = 0.f;
        switch (s)
        {
        case SUN_EL: angles(sky->getSunRotation(), az, el); return el;
        case SUN_AZ: angles(sky->getSunRotation(), az, el); return az;
        case MOON_EL: angles(sky->getMoonRotation(), az, el); return el;
        case MOON_AZ: angles(sky->getMoonRotation(), az, el); return az;
        case GAMMA: return sky->getGamma();
        case PROBE: return LLSettingsSky::sTonemapEverywhere ? sky->getStoredReflectionProbeAmbiance() : sky->getReflectionProbeAmbiance(autoAdjust()); // [S24] edit the real value
        case HAZE_HORIZON: return sky->getHazeHorizon();
        case HAZE_DENSITY: return sky->getHazeDensity();
        case MOISTURE: return sky->getSkyMoistureLevel();
        case DROPLET: return sky->getSkyDropletRadius();
        case ICE: return sky->getSkyIceLevel();
        case DENSITY_MULT: return sky->getDensityMultiplier() / 0.001f;
        case DISTANCE_MULT: return sky->getDistanceMultiplier();
        case MAX_ALT: return sky->getMaxY();
        case COVERAGE: return sky->getCloudShadow();
        case CLOUD_SCALE: return sky->getCloudScale();
        case VARIANCE: return sky->getCloudVariance();
        case SCROLL_X: return sky->getCloudScrollRate().mV[0];
        case SCROLL_Y: return sky->getCloudScrollRate().mV[1];
        case DENSITY_X: return sky->getCloudPosDensity1().mV[0];
        case DENSITY_Y: return sky->getCloudPosDensity1().mV[1];
        case DENSITY_D: return sky->getCloudPosDensity1().mV[2];
        case DETAIL_X: return sky->getCloudPosDensity2().mV[0];
        case DETAIL_Y: return sky->getCloudPosDensity2().mV[1];
        case DETAIL_D: return sky->getCloudPosDensity2().mV[2];
        case SUN_SCALE: return sky->getSunScale();
        case MOON_SCALE: return sky->getMoonScale();
        case MOON_BRIGHT: return sky->getMoonBrightness();
        case STARS: return sky->getStarBrightness();
        case GLOW_SIZE: return 2.f - sky->getGlow().mV[0] / 20.f;
        case GLOW_FOCUS: return sky->getGlow().mV[2] / -5.f;
        default: return 0.f;
        }
    }

    void writeSky(S32 s, const LLSettingsSky::ptr_t& sky, F32 v)
    {
        F32 az = 0.f, el = 0.f;
        switch (s)
        {
        case SUN_EL: angles(sky->getSunRotation(), az, el); sky->setSunRotation(skyRotation(az, v)); break;
        case SUN_AZ: angles(sky->getSunRotation(), az, el); sky->setSunRotation(skyRotation(v, el)); break;
        case MOON_EL: angles(sky->getMoonRotation(), az, el); sky->setMoonRotation(skyRotation(az, v)); break;
        case MOON_AZ: angles(sky->getMoonRotation(), az, el); sky->setMoonRotation(skyRotation(v, el)); break;
        case GAMMA: sky->setGamma(v); break;
        case PROBE: sky->setReflectionProbeAmbiance(v); break;
        case HAZE_HORIZON: sky->setHazeHorizon(v); break;
        case HAZE_DENSITY: sky->setHazeDensity(v); break;
        case MOISTURE: sky->setSkyMoistureLevel(v); break;
        case DROPLET: sky->setSkyDropletRadius(v); break;
        case ICE: sky->setSkyIceLevel(v); break;
        case DENSITY_MULT: sky->setDensityMultiplier(v * 0.001f); break;
        case DISTANCE_MULT: sky->setDistanceMultiplier(v); break;
        case MAX_ALT: sky->setMaxY(v); break;
        case COVERAGE: sky->setCloudShadow(v); break;
        case CLOUD_SCALE: sky->setCloudScale(v); break;
        case VARIANCE: sky->setCloudVariance(v); break;
        case SCROLL_X: case SCROLL_Y:
        {
            LLVector2 scroll = sky->getCloudScrollRate();
            scroll.mV[s - SCROLL_X] = v;
            sky->setCloudScrollRate(scroll);
            break;
        }
        case DENSITY_X: case DENSITY_Y: case DENSITY_D:
        {
            LLColor3 density = sky->getCloudPosDensity1();
            density.mV[s - DENSITY_X] = v;
            sky->setCloudPosDensity1(density);
            break;
        }
        case DETAIL_X: case DETAIL_Y: case DETAIL_D:
        {
            LLColor3 detail = sky->getCloudPosDensity2();
            detail.mV[s - DETAIL_X] = v;
            sky->setCloudPosDensity2(detail);
            break;
        }
        case SUN_SCALE: sky->setSunScale(v); break;
        case MOON_SCALE: sky->setMoonScale(v); break;
        case MOON_BRIGHT: sky->setMoonBrightness(v); break;
        case STARS: sky->setStarBrightness(v); break;
        case GLOW_SIZE: { LLColor3 glow = sky->getGlow(); glow.mV[0] = (2.f - v) * 20.f; sky->setGlow(glow); break; }
        case GLOW_FOCUS: { LLColor3 glow = sky->getGlow(); glow.mV[2] = v * -5.f; sky->setGlow(glow); break; }
        default: break;
        }
        sky->update();
    }

    // wave directions are shown with north and east positive, stored the other way round
    F32 readWater(S32 s, const LLSettingsWater::ptr_t& water)
    {
        switch (s)
        {
        case FOG_DENSITY: return water->getWaterFogDensity();
        case UNDERWATER: return water->getFogMod();
        case LARGE_X: case LARGE_Y: return -water->getWave1Dir().mV[s - LARGE_X];
        case SMALL_X: case SMALL_Y: return -water->getWave2Dir().mV[s - SMALL_X];
        case NORMAL_X: case NORMAL_Y: case NORMAL_Z: return water->getNormalScale().mV[s - NORMAL_X];
        case FRESNEL_SCALE: return water->getFresnelScale();
        case FRESNEL_OFFSET: return water->getFresnelOffset();
        case REFRACT_ABOVE: return water->getScaleAbove();
        case REFRACT_BELOW: return water->getScaleBelow();
        case BLUR: return water->getBlurMultiplier();
        default: return 0.f;
        }
    }

    void writeWater(S32 s, const LLSettingsWater::ptr_t& water, F32 v)
    {
        switch (s)
        {
        case FOG_DENSITY: water->setWaterFogDensity(v); break;
        case UNDERWATER: water->setFogMod(v); break;
        case LARGE_X: case LARGE_Y: { LLVector2 dir = water->getWave1Dir(); dir.mV[s - LARGE_X] = -v; water->setWave1Dir(dir); break; }
        case SMALL_X: case SMALL_Y: { LLVector2 dir = water->getWave2Dir(); dir.mV[s - SMALL_X] = -v; water->setWave2Dir(dir); break; }
        case NORMAL_X: case NORMAL_Y: case NORMAL_Z:
        {
            LLVector3 scale = water->getNormalScale();
            scale.mV[s - NORMAL_X] = v;
            water->setNormalScale(scale);
            break;
        }
        case FRESNEL_SCALE: water->setFresnelScale(v); break;
        case FRESNEL_OFFSET: water->setFresnelOffset(v); break;
        case REFRACT_ABOVE: water->setScaleAbove(v); break;
        case REFRACT_BELOW: water->setScaleBelow(v); break;
        case BLUR: water->setBlurMultiplier(v); break;
        default: break;
        }
        water->update();
    }
}

// +--------------------------------------------------------------------------+
// | FLOATER                                                                  |
// +--------------------------------------------------------------------------+

// [S24] shell only; the view does the work
KVFloaterEnvironment::KVFloaterEnvironment(const LLSD& key) : LLFloater(key) {}

// [S24] hand the view its real controls once
bool KVFloaterEnvironment::postBuild()
{
    mView = getChild<KVEnvironmentView>("environment_view");
    mView->bindControls(this);
    return true;
}

// [S24] an inventory item may be named in the key
void KVFloaterEnvironment::onOpen(const LLSD& key)
{
    mView->opened();
    if (key.has("inventory_id")) { mView->openItem(key["inventory_id"].asUUID()); }
}

// [S24] for the About Land and Region/Estate day cycle buttons
void KVFloaterEnvironment::editLand(bool region, S32 parcel_id, const LLSettingsDay::ptr_t& day, const std::string& name)
{
    mView->editLand(region, parcel_id, day, name);
}

// [S24] give back the preview layer
void KVFloaterEnvironment::onClose(bool app_quitting)
{
    mView->closed();
}

// [S24] ask before unsaved library edits are thrown away
void KVFloaterEnvironment::onClickCloseBtn(bool app_quitting)
{
    if (app_quitting || mView->confirmClose()) { LLFloater::onClickCloseBtn(app_quitting); }
}

// [S24] listen for inventory and personal environment changes
KVEnvironmentView::KVEnvironmentView(const Params& p) : LLView(p)
{
    gInventory.addObserver(this);
    mEnvConnection = LLEnvironment::instance().setEnvironmentChanged([this](LLEnvironment::EnvSelection_t env, S32 version)
    {
        // someone else set or cleared personal lighting: follow it
        if (env == LLEnvironment::ENV_LOCAL && version != kEnvVersion && mCurrent.source == S_NOW)
        {
            mTouched = mTouchedSky = mTouchedWater = false;
            mDirty = false;
            mNextCapture = 0.0;
        }
    });
}

KVEnvironmentView::~KVEnvironmentView()
{
    gInventory.removeObserver(this);
}

// [S24] cache the controls; never looked up per frame
void KVEnvironmentView::bindControls(LLFloater* floater)
{
    for (S32 i = 0; i < C_COUNT; ++i)
    {
        mCtrl[i] = floater->findChild<LLView>(kControlName[i]);
        LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(mCtrl[i]);
        if (ctrl && i != C_SEARCH)
        {
            ctrl->setCommitCallback([this, i](LLUICtrl*, const LLSD&) { controlChanged((Control)i); });
        }
    }
    if (LLTextureCtrl* map = dynamic_cast<LLTextureCtrl*>(mCtrl[C_CLOUD_MAP]))
    {
        map->setDefaultImageAssetID(LLSettingsSky::GetDefaultCloudNoiseTextureId());
        map->setAllowNoTexture(true);
    }
    if (LLTextureCtrl* sun = dynamic_cast<LLTextureCtrl*>(mCtrl[C_SUN_IMAGE]))
    {
        sun->setDefaultImageAssetID(LLSettingsSky::GetBlankSunTextureId());
        sun->setBlankImageAssetID(LLSettingsSky::GetBlankSunTextureId());
        sun->setAllowNoTexture(true);
    }
    if (LLTextureCtrl* moon = dynamic_cast<LLTextureCtrl*>(mCtrl[C_MOON_IMAGE]))
    {
        moon->setDefaultImageAssetID(LLSettingsSky::GetDefaultMoonTextureId());
        moon->setBlankImageAssetID(LLSettingsSky::GetDefaultMoonTextureId());
        moon->setAllowNoTexture(true);
    }
    if (LLTextureCtrl* normal = dynamic_cast<LLTextureCtrl*>(mCtrl[C_NORMAL_MAP]))
    {
        normal->setDefaultImageAssetID(LLSettingsWater::GetDefaultWaterNormalAssetId());
        normal->setBlankImageAssetID(BLANK_OBJECT_NORMAL);
    }
}

// [S24] already open: what is being worked on stays
void KVEnvironmentView::opened()
{
    if (mOpen) { return; }
    mOpen = true;
    LLEnvironment::instance().saveBeaconsState();
    mTrackCopy.clear();
    mGather = true;
    gatherFiles();
    mNote.clear();
    mCurrent = Entry();
    mCurrent.name = kvtr("What you see now");
    mTouched = mTouchedSky = mTouchedWater = false;
    mDirty = false;
    mDay.reset();
    // the saved size may be from the other mode
    if (LLFloater* floater = getParentByType<LLFloater>())
    {
        const S32 min_w = mQuick ? kQuickWidth : kMinWidth;
        floater->setResizeLimits(min_w, 620);
        const S32 w = floater->getRect().getWidth(), h = floater->getRect().getHeight();
        if (w < min_w || h < kFullHeight) { floater->reshape(mQuick ? kQuickWidth : llmax(w, kFullWidth), llmax(h, kFullHeight)); }
    }
    captureNow();
}

void KVEnvironmentView::closed()
{
    compare(false);
    endPreview();
    mExpecting.setNull();
    mDrag = -1;
    if (mOpen)
    {
        mOpen = false;
        LLEnvironment::instance().revertBeaconsState();
    }
}

// [S24] choose an inventory item, as if it had been clicked in the list
void KVEnvironmentView::openItem(const LLUUID& item_id)
{
    if (mQuick) { setQuick(false); }
    mSourceFilter = mKindFilter = 0;
    gather();
    for (S32 i = 0; i < (S32)mEntries.size(); ++i)
    {
        if (mEntries[i].source == S_INVENTORY && mEntries[i].item == item_id)
        {
            mReveal = true;
            request(i);
            return;
        }
    }
    mNote = kvtr("That item could not be loaded.");
}

// [S24] take the land's day cycle, asking first if it would lose edits
void KVEnvironmentView::editLand(bool region, S32 parcel_id, const LLSettingsDay::ptr_t& day, const std::string& name)
{
    LLViewerRegion* here = gAgent.getRegion();
    if (!here) { return; }
    if (mQuick) { setQuick(false); }
    const LLUUID region_id = here->getRegionID();
    const LLSettingsDay::ptr_t source = day ? day : LLSettingsVODay::buildDefaultDayCycle();
    const std::string title = name.empty() ? kvtr(region ? "Region day cycle" : "Parcel day cycle") : name;
    LLHandle<LLView> handle = getHandle();
    auto take = [handle, region, parcel_id, region_id, source, title]()
    {
        KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
        if (!self) { return; }
        self->mLandRegion = region;
        self->mLandParcel = parcel_id;
        self->mLandRegionId = region_id;
        self->mLandDay = source;
        self->mCurrent = Entry();
        self->mCurrent.name = title;
        self->loadLand();
    };
    if (!mDirty || !rootSettings()) { take(); return; }
    LLSD args = LLSDMap("TYPE", rootSettings()->getSettingsType())("NAME", mCurrent.name);
    LLNotificationsUtil::add("SettingsConfirmLoss", args, LLSD(), [take](const LLSD& n, const LLSD& response)
    {
        if (LLNotificationsUtil::getSelectedOption(n, response) == 0) { take(); }
    });
}

// [S24] a fresh working copy of the land's day, also for Revert
void KVEnvironmentView::loadLand()
{
    if (!mLandDay) { return; }
    compare(false);
    endPreview();
    const std::string name = mCurrent.name;
    mCurrent = Entry();
    mCurrent.source = S_LAND;
    mCurrent.kind = K_DAY;
    mCurrent.name = name;
    mDirty = false;
    mTouched = mTouchedSky = mTouchedWater = false;
    mNote.clear();
    mExpecting.setNull();
    mSky.reset();
    mWater.reset();
    mDay.reset();
    mTrackCopy.clear();
    mPlaying = false;
    mTrack = 1;
    mFrame = -1.f;
    mTab = 0;
    mStale = true;
    const bool nosave = mLandDay->getFlag(LLSettingsBase::FLAG_NOSAVE);
    mRights.mod = !nosave && !mLandDay->getFlag(LLSettingsBase::FLAG_NOMOD);
    mRights.copy = !nosave && !mLandDay->getFlag(LLSettingsBase::FLAG_NOCOPY);
    mRights.trans = !nosave && !mLandDay->getFlag(LLSettingsBase::FLAG_NOTRANS);
    loaded(mLandDay, LLUUID::null);
}

bool KVEnvironmentView::confirmClose()
{
    if (!mDirty || mCurrent.source == S_NOW || !editSettings()) { return true; }
    LLHandle<LLView> handle = getHandle();
    LLSD args = LLSDMap("TYPE", rootSettings()->getSettingsType())("NAME", mCurrent.name);
    LLNotificationsUtil::add("SettingsConfirmLoss", args, LLSD(), [handle](const LLSD& n, const LLSD& response)
    {
        KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
        if (self && LLNotificationsUtil::getSelectedOption(n, response) == 0)
        {
            self->mDirty = false;
            if (LLFloater* floater = self->getParentByType<LLFloater>()) { floater->closeFloater(); }
        }
    });
    return false;
}

// +--------------------------------------------------------------------------+
// | LIBRARY                                                                  |
// +--------------------------------------------------------------------------+

// [S24] inventory changed: rebuild the list on the next draw
void KVEnvironmentView::changed(U32 mask)
{
    mGather = true;
}

// [S24] what is on screen, then inventory settings, then the shipped presets
void KVEnvironmentView::gather()
{
    mGather = false;
    mEntries.clear();
    Entry now;
    now.name = kvtr("What you see now");
    mEntries.push_back(now);
    const LLUUID library = gInventory.getLibraryRootFolderID();

    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    LLIsType is_settings(LLAssetType::AT_SETTINGS);
    gInventory.collectDescendentsIf(LLUUID::null, cats, items, LLInventoryModel::EXCLUDE_TRASH, is_settings);
    std::vector<Entry> found;
    for (const auto& item : items)
    {
        const LLSettingsType::type_e type = LLSettingsType::fromInventoryFlags(item->getFlags());
        Entry e;
        e.source = S_INVENTORY;
        e.kind = type == LLSettingsType::ST_WATER ? K_WATER : (type == LLSettingsType::ST_DAYCYCLE ? K_DAY : K_SKY);
        e.name = item->getName();
        e.item = item->getUUID();
        e.library = gInventory.isObjectDescendentOf(e.item, library);
        e.mine = item->getCreatorUUID() == gAgent.getID();
        found.push_back(e);
    }
    const std::string base = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "windlight");
    std::vector<Entry> presets;
    for (S32 kind = 0; kind < 3; ++kind)
    {
        std::string dir = base;
        gDirUtilp->append(dir, kKindDir[kind]);
        LLDirIterator files(dir, "*.xml");
        std::string file;
        while (files.next(file))
        {
            Entry e;
            e.source = S_PRESET;
            e.kind = (Kind)kind;
            e.path = dir;
            gDirUtilp->append(e.path, file);
            e.name = LLURI::unescape(file.substr(0, file.size() - 4));
            presets.push_back(e);
        }
    }
    auto by_name = [](const Entry& a, const Entry& b) { return LLStringUtil::compareDict(a.name, b.name) < 0; };
    std::stable_sort(found.begin(), found.end(), by_name);
    std::stable_sort(presets.begin(), presets.end(), by_name);
    mEntries.insert(mEntries.end(), found.begin(), found.end());
    mEntries.insert(mEntries.end(), presets.begin(), presets.end());
    mEntries.insert(mEntries.end(), mFiles.begin(), mFiles.end());
}

// [S24] what has been imported; read once per opening and after a change, not on every inventory update
void KVEnvironmentView::gatherFiles()
{
    mFiles.clear();
    const std::string dir = filesDir();
    LLDirIterator files(dir, "*");
    std::string file;
    while (files.next(file))
    {
        std::string path = dir;
        gDirUtilp->append(path, file);
        const LLSettingsBase::ptr_t settings = loadFile(path);
        if (!settings) { continue; }
        const std::string type = settings->getSettingsType();
        Entry e;
        e.source = S_FILE;
        e.kind = type == "water" ? K_WATER : (type == "daycycle" ? K_DAY : K_SKY);
        e.path = path;
        e.name = LLURI::unescape(file.substr(0, file.rfind('.')));
        mFiles.push_back(e);
    }
    std::stable_sort(mFiles.begin(), mFiles.end(), [](const Entry& a, const Entry& b) { return LLStringUtil::compareDict(a.name, b.name) < 0; });
    mGather = true;
}

// [S24] keep a native copy among our files, then open it; an old day needs its sky files, so convert where it lies
void KVEnvironmentView::importFrom(const std::string& filename)
{
    const LLSettingsBase::ptr_t settings = loadFile(filename);
    if (!settings) { mNote = kvtr("That file is not an environment, or it is damaged."); return; }
    const std::string dir = filesDir();
    LLFile::mkdir(dir);
    const std::string base = gDirUtilp->getBaseFileName(filename, true);
    std::string target;
    for (S32 i = 1; i < 1000; ++i)
    {
        target = dir;
        gDirUtilp->append(target, base + (i > 1 ? llformat(" %d", i) : std::string()) + ".llsd");
        if (!LLFile::isfile(target)) { break; }
    }
    // what cannot be read back is no use keeping
    if (!LLSettingsVOBase::exportFile(settings, target) || !loadFile(target))
    {
        LLFile::remove(target);
        mNote = kvtr("That file could not be converted.");
        return;
    }
    gatherFiles();
    gather();
    mSourceFilter = S_FILE;
    mKindFilter = 0;
    for (S32 i = 0; i < (S32)mEntries.size(); ++i)
    {
        if (mEntries[i].source == S_FILE && mEntries[i].path == target) { request(i); return; }
    }
}

// [S24] an item goes to the trash; an imported copy is deleted, its original is not touched
void KVEnvironmentView::removeFile()
{
    LLHandle<LLView> handle = getHandle();
    if (mCurrent.source == S_INVENTORY && !mCurrent.library)
    {
        const LLUUID item = mCurrent.item;
        const LLSD question = LLSDMap("MESSAGE", kvtrf("Move [NAME] to the trash?", { { "[NAME]", mCurrent.name } }));
        LLNotificationsUtil::add("GenericAlertYesCancel", question, LLSD(), [handle, item](const LLSD& n, const LLSD& response)
        {
            KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
            if (!self || LLNotificationsUtil::getSelectedOption(n, response) != 0) { return; }
            gInventory.removeItem(item);
            self->mDirty = false;
            self->gather();
            self->select(0);
        });
        return;
    }
    if (mCurrent.source != S_FILE) { return; }
    const std::string path = mCurrent.path;
    const LLSD args = LLSDMap("MESSAGE", kvtrf("Remove [NAME] from your files?", { { "[NAME]", mCurrent.name } }));
    LLNotificationsUtil::add("GenericAlertYesCancel", args, LLSD(), [handle, path](const LLSD& n, const LLSD& response)
    {
        KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
        if (!self || LLNotificationsUtil::getSelectedOption(n, response) != 0) { return; }
        LLFile::remove(path);
        self->gatherFiles();
        self->gather();
        self->mDirty = false;
        self->select(0);
    });
}

// [S24] give an inventory item a new name
void KVEnvironmentView::rename()
{
    if (mCurrent.source != S_INVENTORY || mCurrent.library || !mRights.mod) { return; }
    LLHandle<LLView> handle = getHandle();
    const LLUUID item = mCurrent.item;
    LLNotificationsUtil::add("SaveSettingAs", LLSDMap("DESC", mCurrent.name), LLSD(), [handle, item](const LLSD& n, const LLSD& response)
    {
        if (LLNotificationsUtil::getSelectedOption(n, response) != 0) { return; }
        std::string name = response["message"].asString();
        LLInventoryObject::correctInventoryName(name);
        if (name.empty()) { return; }
        update_inventory_item(item, LLSDMap("name", name), nullptr);
        if (KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get()))
        {
            if (self->mCurrent.item != item) { return; }
            self->mCurrent.name = name;
            if (LLSettingsBase::ptr_t settings = self->rootSettings())
            {
                const bool dirty = self->mDirty;
                settings->setName(name);
                self->mDirty = dirty;
            }
        }
    });
}

// [S24] a file leaves our control: only your own creations, the shipped presets and files you brought in
bool KVEnvironmentView::canExport() const
{
    const LLSettingsBase::ptr_t settings = rootSettings();
    if (!settings) { return false; }
    if (mCurrent.source == S_PRESET || mCurrent.source == S_FILE || mCurrent.source == S_NEW) { return true; }
    if (mCurrent.source == S_INVENTORY) { return mCurrent.mine && mRights.mod && mRights.copy && mRights.trans; }

    const LLInventoryItem* item = LLFloaterSettingsPicker::findItem(settings->getAssetId(), false, true);
    return item && item->getCreatorUUID() == gAgent.getID()
        && item->getPermissions().allowOperationBy(PERM_MODIFY, gAgent.getID())
        && item->getPermissions().allowOperationBy(PERM_COPY, gAgent.getID())
        && item->getPermissions().allowOperationBy(PERM_TRANSFER, gAgent.getID());
}

void KVEnvironmentView::exportSettings()
{
    if (!canExport()) { return; }
    const LLSettingsBase::ptr_t copy = rootSettings()->buildDerivedClone();
    const std::string name = mCurrent.source == S_NOW ? std::string("environment") : mCurrent.name;
    LLHandle<LLView> handle = getHandle();
    LLFilePickerReplyThread::startPicker(
        [handle, copy](const std::vector<std::string>& files, LLFilePicker::ELoadFilter, LLFilePicker::ESaveFilter)
    {
        if (files.empty()) { return; }
        std::string path = files[0];
        if (gDirUtilp->getExtension(path).empty()) { path += ".llsd"; }
        const bool done = LLSettingsVOBase::exportFile(copy, path);
        if (KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get()))
        {
            self->mNote = done ? kvtr("Exported.") : kvtr("The file could not be written.");
        }
    }, LLFilePicker::FFSAVE_ALL, LLDir::getScrubbedFileName(name) + ".llsd");
}

// [S24] choose a library row, asking first if it would lose edits
void KVEnvironmentView::request(S32 entry)
{
    if (entry < 0 || entry >= (S32)mEntries.size()) { return; }
    if (!mDirty || !editSettings()) { select(entry); return; }
    LLHandle<LLView> handle = getHandle();
    LLSD args = LLSDMap("TYPE", rootSettings()->getSettingsType())("NAME", mCurrent.name);
    const Entry wanted = mEntries[entry];
    LLNotificationsUtil::add("SettingsConfirmLoss", args, LLSD(), [handle, wanted](const LLSD& n, const LLSD& response)
    {
        KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
        if (!self || LLNotificationsUtil::getSelectedOption(n, response) != 0) { return; }
        for (S32 i = 0; i < (S32)self->mEntries.size(); ++i)
        {
            const Entry& e = self->mEntries[i];
            if (e.source == wanted.source && e.item == wanted.item && e.path == wanted.path) { self->select(i); return; }
        }
    });
}

// [S24] a blank sky, water or day, asking first if it would lose edits
void KVEnvironmentView::requestNew(Kind kind)
{
    if (!mDirty || !rootSettings()) { startNew(kind); return; }
    LLHandle<LLView> handle = getHandle();
    LLSD args = LLSDMap("TYPE", rootSettings()->getSettingsType())("NAME", mCurrent.name);
    LLNotificationsUtil::add("SettingsConfirmLoss", args, LLSD(), [handle, kind](const LLSD& n, const LLSD& response)
    {
        KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
        if (self && LLNotificationsUtil::getSelectedOption(n, response) == 0) { self->startNew(kind); }
    });
}

// [S24] starts from the default values, so it is wholly the user's own
void KVEnvironmentView::startNew(Kind kind)
{
    if (mQuick) { return; }
    compare(false);
    endPreview();
    mCurrent = Entry();
    mCurrent.source = S_NEW;
    mTrackCopy.clear();
    mCurrent.kind = kind;
    mCurrent.name = kind == K_SKY ? kvtr("New sky") : (kind == K_WATER ? kvtr("New water") : kvtr("New day cycle"));
    mDirty = false;
    mTouched = mTouchedSky = mTouchedWater = false;
    mNote.clear();
    mExpecting.setNull();
    mSky.reset();
    mWater.reset();
    mDay.reset();
    mPlaying = false;
    mTrack = 1;
    mFrame = -1.f;
    mRights = Rights();
    mRights.mod = mRights.copy = mRights.trans = true;
    mTab = 0;
    mStale = true;
    LLSettingsBase::ptr_t settings;
    if (kind == K_SKY) { settings = LLSettingsVOSky::buildDefaultSky(); }
    else if (kind == K_WATER) { settings = LLSettingsVOWater::buildDefaultWater(); }
    else { settings = LLSettingsVODay::buildDefaultDayCycle(); }
    if (settings) { loaded(settings, LLUUID::null); }
}

// [S24] load an entry into the working copy and preview it
void KVEnvironmentView::select(S32 entry)
{
    const Entry e = mEntries[entry];
    compare(false);
    endPreview();
    mCurrent = e;
    mTrackCopy.clear();
    mDirty = false;
    mTouched = mTouchedSky = mTouchedWater = false;
    mNote.clear();
    mExpecting.setNull();
    mSky.reset();
    mWater.reset();
    mDay.reset();
    mPlaying = false;
    mTrack = 1;
    mFrame = -1.f;
    mRights = Rights();
    mStale = true;
    mTab = 0;

    if (e.source == S_NOW)
    {
        captureNow();
    }
    else if (e.source == S_PRESET)
    {
        LLSD messages;
        LLSettingsBase::ptr_t settings;
        if (e.kind == K_SKY) { settings = LLEnvironment::createSkyFromLegacyPreset(e.path, messages); }
        else if (e.kind == K_WATER) { settings = LLEnvironment::createWaterFromLegacyPreset(e.path, messages); }
        else { settings = LLEnvironment::createDayCycleFromLegacyPreset(e.path, messages); }
        if (!settings) { mNote = kvtr("That preset could not be read."); return; }
        mRights.mod = mRights.copy = mRights.trans = true;
        loaded(settings, LLUUID::null);
    }
    else if (e.source == S_FILE)
    {
        const LLSettingsBase::ptr_t settings = loadFile(e.path);
        if (!settings) { mNote = kvtr("That file is not an environment, or it is damaged."); return; }
        mRights.mod = mRights.copy = mRights.trans = true;
        loaded(settings, LLUUID::null);
    }
    else if (LLViewerInventoryItem* item = gInventory.getItem(e.item))
    {
        mExpecting = e.item;
        LLHandle<LLView> handle = getHandle();
        LLSettingsVOBase::getSettingsAsset(item->getAssetUUID(),
            [handle, id = e.item](LLUUID, LLSettingsBase::ptr_t settings, S32 status, LLExtStat)
        {
            KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
            if (!self || self->mExpecting != id) { return; }
            self->mExpecting.setNull();
            if (!settings || status) { self->mNote = kvtr("That item could not be loaded."); return; }
            self->loaded(settings, id);
        });
    }
}

// [S24] an asset or preset has arrived: take a copy of it and show it
void KVEnvironmentView::loaded(const LLSettingsBase::ptr_t& source, const LLUUID& item_id)
{
    LLSettingsBase::ptr_t settings = source->buildDerivedClone();
    if (!settings) { mNote = kvtr("That item could not be loaded."); return; }
    if (const LLViewerInventoryItem* item = gInventory.getItem(item_id))
    {
        const LLPermissions& perms = item->getPermissions();
        const bool library = gInventory.isObjectDescendentOf(item_id, gInventory.getLibraryRootFolderID());
        const bool nosave = source->getFlag(LLSettingsBase::FLAG_NOSAVE);
        mRights.mod = !nosave && !library && perms.allowModifyBy(gAgent.getID(), gAgent.getGroupID());
        mRights.copy = !nosave && perms.allowCopyBy(gAgent.getID(), gAgent.getGroupID());
        mRights.trans = !nosave && perms.allowOperationBy(PERM_TRANSFER, gAgent.getID());
        settings->setName(item->getName());
    }
    else
    {
        settings->setName(mCurrent.name);
    }
    // an edited copy keeps the restrictions of what it came from
    if (!mRights.mod) { settings->setFlag(LLSettingsBase::FLAG_NOMOD); }
    if (!mRights.copy) { settings->setFlag(LLSettingsBase::FLAG_NOCOPY); }
    if (!mRights.trans) { settings->setFlag(LLSettingsBase::FLAG_NOTRANS); }
    mStale = true;
    if (mCurrent.kind != K_DAY)
    {
        mSky = mCurrent.kind == K_SKY ? std::static_pointer_cast<LLSettingsSky>(settings) : LLSettingsSky::ptr_t();
        mWater = mCurrent.kind == K_WATER ? std::static_pointer_cast<LLSettingsWater>(settings) : LLSettingsWater::ptr_t();
        preview(settings);
        return;
    }
    // every frame has to be its own editable object
    mDay = std::static_pointer_cast<LLSettingsDay>(settings)->buildDeepCloneAndUncompress();
    if (!mDay) { mNote = kvtr("That item could not be loaded."); return; }
    mDay->setName(settings->getName());
    mDay->setFlag(settings->getFlags());
    if (mDay->isTrackEmpty(LLSettingsDay::TRACK_WATER)) { mDay->setWaterAtKeyframe(LLSettingsVOWater::buildDefaultWater(), 0.5f); }
    if (mDay->isTrackEmpty(LLSettingsDay::TRACK_GROUND_LEVEL)) { mDay->setSkyAtKeyframe(LLSettingsVOSky::buildDefaultSky(), 0.5f, LLSettingsDay::TRACK_GROUND_LEVEL); }
    selectFrame(LLSettingsDay::TRACK_GROUND_LEVEL, mDay->getCycleTrack(LLSettingsDay::TRACK_GROUND_LEVEL).begin()->first);
}

// +--------------------------------------------------------------------------+
// | EDITING                                                                  |
// +--------------------------------------------------------------------------+

// [S24] follow what is on screen until a control is touched; nothing is changed by looking
void KVEnvironmentView::captureNow()
{
    LLEnvironment& env = LLEnvironment::instance();
    LLSettingsSky::ptr_t sky = env.getCurrentSky();
    LLSettingsWater::ptr_t water = env.getCurrentWater();
    if (!sky || !water) { return; }
    if (!mTouchedSky) { mSky = sky->buildClone(); }
    if (!mTouchedWater) { mWater = water->buildClone(); }
    mStale = true;
    mNextCapture = LLTimer::getTotalSeconds() + 1.0;
}

// [S24] a value changed: a first change to "now" makes that half personal lighting, the other stays live
void KVEnvironmentView::touched(bool water)
{
    mDirty = true;
    // a library item edited after Apply goes back to previewing
    if (mCurrent.source != S_NOW && !mPreviewing)
    {
        if (isDay()) { showDay(); }
        else { preview(editSettings()); }
    }
    bool& taken = water ? mTouchedWater : mTouchedSky;
    if (mCurrent.source != S_NOW || taken) { return; }
    if (!mTouched)
    {
        LLEnvironment& env = LLEnvironment::instance();
        mHadLocal = env.hasEnvironment(LLEnvironment::ENV_LOCAL);
        mOrigDay = mHadLocal ? env.getEnvironmentDay(LLEnvironment::ENV_LOCAL) : LLSettingsDay::ptr_t();
        LLSettingsSky::ptr_t sky = env.getCurrentSky();
        LLSettingsWater::ptr_t current = env.getCurrentWater();
        mOrigSky = sky ? sky->buildClone() : LLSettingsSky::ptr_t();
        mOrigWater = current ? current->buildClone() : LLSettingsWater::ptr_t();
        mTouched = true;
    }
    taken = true;
    pushLocal();
}

// [S24] show a library item without keeping it
void KVEnvironmentView::preview(const LLSettingsBase::ptr_t& settings)
{
    // KRLV_TOUCHPOINT: @setenv=n
    if (locked()) { return; }
    LLEnvironment& env = LLEnvironment::instance();
    env.setEnvironment(LLEnvironment::ENV_EDIT, settings, kEnvVersion);
    env.setSelectedEnvironment(LLEnvironment::ENV_EDIT, LLEnvironment::TRANSITION_INSTANT);
    mPreviewing = true;
}

void KVEnvironmentView::endPreview()
{
    mPlaying = false;
    mEnvSky = mEnvWater = nullptr;
    if (!mPreviewing) { return; }
    mPreviewing = false;
    LLEnvironment& env = LLEnvironment::instance();
    env.clearEnvironment(LLEnvironment::ENV_EDIT);
    env.setSelectedEnvironment(LLEnvironment::ENV_LOCAL, LLEnvironment::TRANSITION_INSTANT);
}

// [S24] the halves taken over become the personal layer; later edits change them in place
void KVEnvironmentView::pushLocal()
{
    // KRLV_TOUCHPOINT: @setenv=n
    if (locked()) { return; }
    LLEnvironment& env = LLEnvironment::instance();
    if (mTouchedSky && mSky) { env.setEnvironment(LLEnvironment::ENV_LOCAL, mSky, kEnvVersion); }
    if (mTouchedWater && mWater) { env.setEnvironment(LLEnvironment::ENV_LOCAL, mWater, kEnvVersion); }
    env.setSelectedEnvironment(LLEnvironment::ENV_LOCAL, LLEnvironment::TRANSITION_INSTANT);
    env.updateEnvironment(LLEnvironment::TRANSITION_INSTANT);
}

// [S24] keep the previewed item as personal lighting
void KVEnvironmentView::applyToMe()
{
    // KRLV_TOUCHPOINT: @setenv=n
    LLSettingsBase::ptr_t settings = rootSettings();
    if (locked() || mCurrent.source == S_NOW || !settings) { return; }
    LLEnvironment& env = LLEnvironment::instance();
    endPreview();
    env.setEnvironment(LLEnvironment::ENV_LOCAL, settings->buildDerivedClone(), kEnvVersion);
    env.setSelectedEnvironment(LLEnvironment::ENV_LOCAL);
    env.updateEnvironment();
    mNote = kvtrf("[NAME] is now your lighting.", { { "[NAME]", mCurrent.name } });
}

// [S24] back to how it was before the edits
void KVEnvironmentView::revert()
{
    if (mCurrent.source == S_LAND)
    {
        loadLand();
        return;
    }
    if (mCurrent.source == S_NEW)
    {
        startNew(mCurrent.kind);
        return;
    }
    if (mCurrent.source != S_NOW)
    {
        mDirty = false;
        for (S32 i = 0; i < (S32)mEntries.size(); ++i)
        {
            const Entry& e = mEntries[i];
            if (e.source == mCurrent.source && e.item == mCurrent.item && e.path == mCurrent.path) { select(i); return; }
        }
        return;
    }
    if (!mTouched || locked()) { return; }
    LLEnvironment& env = LLEnvironment::instance();
    const bool sky = mTouchedSky, water = mTouchedWater;
    mTouched = mTouchedSky = mTouchedWater = false;
    mDirty = false;
    if (!mHadLocal)
    {
        env.setSharedEnvironment();
    }
    else
    {
        if (mOrigDay) { env.setEnvironment(LLEnvironment::ENV_LOCAL, mOrigDay, kEnvVersion); }
        else
        {
            if (sky && mOrigSky) { env.setEnvironment(LLEnvironment::ENV_LOCAL, mOrigSky, kEnvVersion); }
            if (water && mOrigWater) { env.setEnvironment(LLEnvironment::ENV_LOCAL, mOrigWater, kEnvVersion); }
        }
        env.updateEnvironment(LLEnvironment::TRANSITION_INSTANT);
    }
    captureNow();
}

bool KVEnvironmentView::isDay() const
{
    return mCurrent.source != S_NOW && mCurrent.kind == K_DAY;
}

// [S24] a day cycle is edited through the track under the cursor
KVEnvironmentView::Kind KVEnvironmentView::editKind() const
{
    if (mCurrent.source == S_NOW) { return (Kind)mNowKind; }
    if (mCurrent.kind == K_DAY) { return mTrack == 0 ? K_WATER : K_SKY; }
    return mCurrent.kind;
}

LLSettingsBase::ptr_t KVEnvironmentView::rootSettings() const
{
    if (isDay()) { return mDay; }
    return editSettings();
}

// [S24] between frames of a day there is nothing to change
bool KVEnvironmentView::editable() const
{
    if (locked()) { return false; }
    if (mCurrent.source != S_NOW && !mRights.mod) { return false; }
    return !isDay() || (mFrame >= 0.f && !mPlaying);
}

LLSettingsBase::ptr_t KVEnvironmentView::editSettings() const
{
    if (editKind() == K_WATER) { return mWater; }
    return mSky;
}

// [S24] overwrite the item it came from
bool KVEnvironmentView::canSave() const
{
    return mCurrent.source == S_INVENTORY && mRights.mod && rootSettings() != nullptr;
}

// [S24] a new item only from work that is wholly yours to copy
bool KVEnvironmentView::canSaveAs() const
{
    LLSettingsBase::ptr_t settings = rootSettings();
    if (!settings) { return false; }
    if (mCurrent.source != S_NOW) { return mRights.mod && mRights.copy && mRights.trans; }

    if (settings->getFlag(LLSettingsBase::FLAG_NOSAVE) || settings->getFlag(LLSettingsBase::FLAG_NOCOPY)
        || settings->getFlag(LLSettingsBase::FLAG_NOTRANS)) { return false; }
    // your own land, or an item you hold with full permissions
    if (LLEnvironment::instance().canAgentUpdateParcelEnvironment()) { return true; }
    const LLInventoryItem* item = LLFloaterSettingsPicker::findItem(settings->getAssetId(), false, true);
    return item && item->getPermissions().allowOperationBy(PERM_MODIFY, gAgent.getID())
        && item->getPermissions().allowOperationBy(PERM_COPY, gAgent.getID())
        && item->getPermissions().allowOperationBy(PERM_TRANSFER, gAgent.getID());
}

void KVEnvironmentView::save()
{
    if (!canSave()) { return; }
    LLSettingsVOBase::updateInventoryItem(rootSettings(), mCurrent.item);
    mDirty = false;
    mNote = kvtrf("Saved [NAME].", { { "[NAME]", mCurrent.name } });
}

// [S24] ask for a name, then create the inventory item
void KVEnvironmentView::saveAs()
{
    if (!canSaveAs()) { return; }
    LLSettingsBase::ptr_t copy = rootSettings()->buildDerivedClone();
    LLHandle<LLView> handle = getHandle();
    LLSD args = LLSDMap("DESC", mCurrent.source == S_NOW ? kvtr("My lighting") : mCurrent.name);
    LLNotificationsUtil::add("SaveSettingAs", args, LLSD(), [handle, copy](const LLSD& n, const LLSD& response)
    {
        if (LLNotificationsUtil::getSelectedOption(n, response) != 0) { return; }
        std::string name = response["message"].asString();
        LLInventoryObject::correctInventoryName(name);
        if (name.empty()) { name = "Unnamed"; }
        copy->setName(name);
        LLSettingsVOBase::createInventoryItem(copy, gInventory.findCategoryUUIDForType(LLFolderType::FT_SETTINGS), name,
            [handle, name](LLUUID, LLUUID inventory_id, LLUUID, LLSD)
        {
            if (KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get()))
            {
                self->mNote = inventory_id.isNull() ? kvtr("The item could not be saved.") : kvtrf("Saved [NAME].", { { "[NAME]", name } });
                if (inventory_id.notNull()) { self->mDirty = false; }
            }
        });
    });
}

// [S24] hold to see the shared environment
void KVEnvironmentView::compare(bool on)
{
    if (on == mComparing) { return; }
    LLEnvironment& env = LLEnvironment::instance();
    if (on)
    {
        if (locked()) { return; }
        mCompareFrom = env.getSelectedEnvironment();
        env.setSelectedEnvironment(LLEnvironment::ENV_PARCEL, LLEnvironment::TRANSITION_INSTANT);
    }
    else
    {
        env.setSelectedEnvironment((LLEnvironment::EnvSelection_t)mCompareFrom, LLEnvironment::TRANSITION_INSTANT);
    }
    mComparing = on;
}

// [S24] the small personal lighting panel, or the whole editor
void KVEnvironmentView::setQuick(bool quick)
{
    LLFloater* floater = getParentByType<LLFloater>();
    if (!floater || quick == mQuick) { return; }
    mQuick = quick;
    mStale = true;
    const LLRect old = floater->getRect();
    const S32 width = quick ? kQuickWidth : kFullWidth;
    floater->setResizeLimits(quick ? kQuickWidth : kMinWidth, 620);
    floater->reshape(width, llmax(old.getHeight(), kFullHeight));
    // popped out, its own desktop window follows the size; there is no screen position to keep
    if (LLFloaterPopoutManager::isPoppedOut("kv_environment")) { return; }
    LLRect moved = floater->getRect();
    moved.setLeftTopAndSize(old.mLeft, old.mTop, moved.getWidth(), moved.getHeight());
    floater->setRect(moved);
    gFloaterView->adjustToFitScreen(floater, false);
}

// [S24] a swatch, picker or trackball changed
void KVEnvironmentView::controlChanged(Control c)
{
    LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(mCtrl[c]);
    if (!ctrl || !editable()) { return; }
    const bool water = c == C_FOG_COLOR || c == C_NORMAL_MAP;
    if (water ? !mWater : !mSky) { return; }
    auto colour = [&]() { return LLColor3(static_cast<LLColorSwatchCtrl*>(ctrl)->get()); };
    auto image = [&]() { return static_cast<LLTextureCtrl*>(ctrl)->getImageAssetID(); };
    switch (c)
    {
    case C_AMBIENT: mSky->setAmbientColor(colour() * kSunScale); break;
    case C_SUNLIGHT: mSky->setSunlightColor(colour() * kSunScale); break;
    case C_BLUE_HORIZON: mSky->setBlueHorizon(colour() * kBlueScale); break;
    case C_BLUE_DENSITY: mSky->setBlueDensity(colour() * kBlueScale); break;
    case C_CLOUD_COLOR: mSky->setCloudColor(colour()); break;
    case C_FOG_COLOR: mWater->setWaterFogColor(colour()); break;
    case C_CLOUD_MAP: mSky->setCloudNoiseTextureId(image()); break;
    case C_SUN_IMAGE: mSky->setSunTextureId(image()); break;
    case C_MOON_IMAGE: mSky->setMoonTextureId(image()); break;
    case C_NORMAL_MAP: mWater->setNormalMapID(image()); break;
    case C_SUN_BALL: mSky->setSunRotation(static_cast<LLVirtualTrackball*>(mCtrl[c])->getRotation()); break;
    case C_MOON_BALL: mSky->setMoonRotation(static_cast<LLVirtualTrackball*>(mCtrl[c])->getRotation()); break;
    default: return;
    }
    if (water) { mWater->update(); } else { mSky->update(); }
    touched(water);
}

// [S24] put the working values into the real controls
void KVEnvironmentView::refreshControls()
{
    mStale = false;
    auto swatch = [this](Control c, const auto& v)
    {
        if (LLColorSwatchCtrl* s = dynamic_cast<LLColorSwatchCtrl*>(mCtrl[c])) { s->set(LLColor4(LLColor3(v), 1.f)); }
    };
    auto picker = [this](Control c, const LLUUID& id)
    {
        if (LLTextureCtrl* t = dynamic_cast<LLTextureCtrl*>(mCtrl[c])) { t->setValue(id); }
    };
    if (mSky)
    {
        swatch(C_AMBIENT, mSky->getAmbientColor() / kSunScale);
        swatch(C_SUNLIGHT, mSky->getSunlightColor() / kSunScale);
        swatch(C_BLUE_HORIZON, mSky->getBlueHorizon() / kBlueScale);
        swatch(C_BLUE_DENSITY, mSky->getBlueDensity() / kBlueScale);
        swatch(C_CLOUD_COLOR, mSky->getCloudColor());
        picker(C_CLOUD_MAP, mSky->getCloudNoiseTextureId());
        picker(C_SUN_IMAGE, mSky->getSunTextureId());
        picker(C_MOON_IMAGE, mSky->getMoonTextureId());
        if (LLVirtualTrackball* ball = dynamic_cast<LLVirtualTrackball*>(mCtrl[C_SUN_BALL])) { ball->setRotation(mSky->getSunRotation()); }
        if (LLVirtualTrackball* ball = dynamic_cast<LLVirtualTrackball*>(mCtrl[C_MOON_BALL])) { ball->setRotation(mSky->getMoonRotation()); }
    }
    if (mWater)
    {
        swatch(C_FOG_COLOR, mWater->getWaterFogColor());
        picker(C_NORMAL_MAP, mWater->getNormalMapID());
    }
}

// [S24] a drawn slider dragged to x
void KVEnvironmentView::slide(S32 slider, S32 x)
{
    const SliderDef& def = kSlider[slider];
    const LLRect track = mTracks[slider];
    if (!editable() || track.getWidth() < 1 || (def.water ? !mWater : !mSky)) { return; }
    const F32 t = llclamp((F32)(x - track.mLeft) / (F32)track.getWidth(), 0.f, 1.f);
    const F32 value = def.lo + (def.hi - def.lo) * powf(t, def.curve);
    if (def.water) { writeWater(slider, mWater, value); }
    else
    {
        writeSky(slider, mSky, value);
        if (slider <= MOON_AZ) { mStale = true; }   // the trackballs follow
    }
    touched(def.water);
}

// +--------------------------------------------------------------------------+
// | LAND                                                                     |
// +--------------------------------------------------------------------------+

// [S24] rights over the land, and over what is being put on it
bool KVEnvironmentView::canApplyToLand(bool region) const
{
    if (locked() || !rootSettings()) { return false; }
    LLEnvironment& env = LLEnvironment::instance();
    if (region ? !env.canAgentUpdateRegionEnvironment() : !env.canAgentUpdateParcelEnvironment()) { return false; }
    if (mCurrent.source == S_NOW) { return canSaveAs(); }
    // the land's own day goes back only where it came from
    if (mCurrent.source == S_LAND && (region != mLandRegion || !gAgent.getRegion() || gAgent.getRegion()->getRegionID() != mLandRegionId)) { return false; }
    return !mDirty || mRights.mod;
}

// [S24] confirmed first; the parcel is the one chosen when the button was pressed
void KVEnvironmentView::applyToLand(bool region)
{
    if (!canApplyToLand(region)) { return; }
    LLParcel* parcel = LLViewerParcelMgr::instance().getAgentOrSelectedParcel();
    if (!region && (!parcel || parcel->getLocalID() == INVALID_PARCEL_ID)) { mNote = kvtr("The parcel could not be identified."); return; }
    S32 parcel_id = parcel ? parcel->getLocalID() : INVALID_PARCEL_ID;
    std::string where = region ? kvtr("the whole region") : parcel->getName();
    if (mCurrent.source == S_LAND && !region && parcel_id != mLandParcel)
    {
        parcel_id = mLandParcel;
        where = kvtr("the parcel it came from");
    }

    // an untouched item goes by reference, anything else is sent as it stands now
    LLUUID asset;
    U32 flags = 0;
    if (mCurrent.source == S_INVENTORY && !mDirty)
    {
        if (const LLViewerInventoryItem* item = gInventory.getItem(mCurrent.item)) { asset = item->getAssetUUID(); }
        if (!mRights.mod) { flags |= LLSettingsBase::FLAG_NOMOD; }
        if (!mRights.trans) { flags |= LLSettingsBase::FLAG_NOTRANS; }
    }
    const LLSettingsBase::ptr_t settings = rootSettings()->buildDerivedClone();
    const std::string name = mCurrent.name;

    // [S24] a lone sky or water is sent as a day built from the parcel stood on, so only that parcel may take it
    const std::string kind = settings ? settings->getSettingsType() : std::string();
    const bool stand_on_it = !region && asset.isNull() && (kind == "sky" || kind == "water");
    const auto elsewhere = [parcel_id]() { const LLParcel* here = LLViewerParcelMgr::instance().getAgentParcel(); return !here || here->getLocalID() != parcel_id; };
    if (stand_on_it && elsewhere())
    {
        mNote = kvtr("To change only the sky or water of a parcel, stand on it first. A whole day, or an unedited item from your inventory, can be applied from here.");
        return;
    }

    LLHandle<LLView> handle = getHandle();
    const LLSD args = LLSDMap("MESSAGE", kvtrf("Apply [NAME] to [WHERE]? You will also be switched back to the shared environment.", { { "[NAME]", name }, { "[WHERE]", where } }));
    LLNotificationsUtil::add("GenericAlertYesCancel", args, LLSD(),
        [handle, region, parcel_id, asset, flags, settings, name, stand_on_it, elsewhere](const LLSD& n, const LLSD& response)
    {
        // KRLV_TOUCHPOINT: @setenv=n
        if (LLNotificationsUtil::getSelectedOption(n, response) != 0 || locked()) { return; }
        if (stand_on_it && elsewhere()) // [S24] may have walked off while the question was open
        {
            if (KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get())) { self->mNote = kvtr("To change only the sky or water of a parcel, stand on it first. A whole day, or an unedited item from your inventory, can be applied from here."); }
            return;
        }
        LLEnvironment& env = LLEnvironment::instance();
        const std::string type = settings ? settings->getSettingsType() : std::string();
        if (asset.notNull())
        {
            if (region) { env.updateRegion(asset, name, LLEnvironment::NO_TRACK, -1, -1, flags); }
            else { env.updateParcel(parcel_id, asset, name, LLEnvironment::NO_TRACK, -1, -1, flags); }
        }
        else if (type == "sky")
        {
            const LLSettingsSky::ptr_t sky = std::static_pointer_cast<LLSettingsSky>(settings);
            if (region) { env.updateRegion(sky, -1, -1); } else { env.updateParcel(parcel_id, sky, -1, -1); }
        }
        else if (type == "water")
        {
            const LLSettingsWater::ptr_t water = std::static_pointer_cast<LLSettingsWater>(settings);
            if (region) { env.updateRegion(water, -1, -1); } else { env.updateParcel(parcel_id, water, -1, -1); }
        }
        else if (type == "daycycle")
        {
            const LLSettingsDay::ptr_t day = std::static_pointer_cast<LLSettingsDay>(settings);
            if (region) { env.updateRegion(day, -1, -1); } else { env.updateParcel(parcel_id, day, -1, -1); }
        }
        else { return; }
        if (KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get()))
        {
            self->endPreview();
            if (self->mCurrent.source == S_LAND)
            {
                self->mDirty = false;
                if (self->mDay) { self->mLandDay = self->mDay->buildDeepCloneAndUncompress(); }
            }
            self->mNote = kvtr("Sent to the land.");
        }
        env.setSharedEnvironment();
    });
}

// +--------------------------------------------------------------------------+
// | DAY                                                                      |
// +--------------------------------------------------------------------------+

// [S24] show the chosen frame, or the blend at the cursor
void KVEnvironmentView::showDay()
{
    if (!mDay) { return; }
    if (!mScratchSky) { mScratchSky = LLSettingsVOSky::buildDefaultSky(); }
    if (!mScratchWater) { mScratchWater = LLSettingsVOWater::buildDefaultWater(); }
    const F32 at = mFrame >= 0.f ? mFrame : mTime;

    LLSettingsBase::ptr_t chosen;
    if (mFrame >= 0.f)
    {
        auto& cycle = mDay->getCycleTrack(mTrack);
        auto found = cycle.find(mFrame);
        if (found != cycle.end()) { chosen = found->second; }
    }
    if (chosen && mTrack > 0) { mSky = std::static_pointer_cast<LLSettingsSky>(chosen); }
    else
    {
        const S32 track = mTrack > 0 && !mDay->isTrackEmpty(mTrack) ? mTrack : (S32)LLSettingsDay::TRACK_GROUND_LEVEL;
        std::make_shared<LLTrackBlenderLoopingManual>(mScratchSky, mDay, track)->setPosition(at);
        mSky = mScratchSky;
    }
    if (chosen && mTrack == 0) { mWater = std::static_pointer_cast<LLSettingsWater>(chosen); }
    else
    {
        std::make_shared<LLTrackBlenderLoopingManual>(mScratchWater, mDay, LLSettingsDay::TRACK_WATER)->setPosition(at);
        mWater = mScratchWater;
    }
    mStale = true;

    // KRLV_TOUCHPOINT: @setenv=n
    if (locked() || (mPreviewing && mEnvSky == mSky.get() && mEnvWater == mWater.get())) { return; }
    LLEnvironment& env = LLEnvironment::instance();
    env.setEnvironment(LLEnvironment::ENV_EDIT, mSky, mWater, kEnvVersion);
    env.setSelectedEnvironment(LLEnvironment::ENV_EDIT, LLEnvironment::TRANSITION_INSTANT);
    env.updateEnvironment(LLEnvironment::TRANSITION_INSTANT);
    mEnvSky = mSky.get();
    mEnvWater = mWater.get();
    mPreviewing = true;
}

// [S24] position below 0 selects the track only
void KVEnvironmentView::selectFrame(S32 track, F32 position)
{
    if (mTrack == 0 || track == 0) { mTab = 0; }
    mTrack = track;
    mFrame = position;
    if (position >= 0.f) { mTime = position; }
    mPlaying = false;
    showDay();
}

// [S24] adds a frame, replacing one that is already about there
void KVEnvironmentView::insertFrame(S32 track, F32 position, const LLSettingsBase::ptr_t& settings)
{
    if (!mDay || !settings || !mRights.mod) { return; }
    const auto near_one = mDay->getSettingsNearKeyframe(position, track, LLSettingsDay::DEFAULT_FRAME_SLOP_FACTOR);
    if (near_one.first != LLSettingsDay::INVALID_TRACKPOS)
    {
        position = near_one.first;
        mDay->removeTrackKeyframe(track, position);
    }
    else if ((S32)mDay->getCycleTrack(track).size() >= kMaxFrames)
    {
        mNote = kvtr("That track is full.");
        return;
    }
    mDay->setSettingsAtKeyframe(settings, position, track);
    mDirty = true;
    selectFrame(track, position);
}

// [S24] drag a frame along its track, stopping short of its neighbours
void KVEnvironmentView::moveFrame(F32 position)
{
    if (!mDay || mFrame < 0.f || !mRights.mod || position == mFrame) { return; }
    const auto near_one = mDay->getSettingsNearKeyframe(position, mTrack, LLSettingsDay::DEFAULT_FRAME_SLOP_FACTOR);
    if (near_one.first != LLSettingsDay::INVALID_TRACKPOS && near_one.first != mFrame) { return; }
    if (mDay->moveTrackKeyframe(mTrack, mFrame, position))
    {
        mFrame = mTime = position;
        mDirty = true;
        showDay();
    }
}

// [S24] water and ground must keep at least one frame
void KVEnvironmentView::deleteFrame()
{
    if (!mDay || mFrame < 0.f || !mRights.mod) { return; }
    if (mTrack <= (S32)LLSettingsDay::TRACK_GROUND_LEVEL && mDay->getCycleTrack(mTrack).size() < 2)
    {
        mNote = kvtr("Water and ground need at least one frame.");
        return;
    }
    mDay->removeTrackKeyframe(mTrack, mFrame);
    mDirty = true;
    selectFrame(mTrack, -1.f);
}

// [S24] kept for pasting onto another track of the same day
void KVEnvironmentView::copyTrack()
{
    if (!mDay || !mRights.mod) { return; }
    mTrackCopy.clear();
    for (const auto& frame : mDay->getCycleTrack(mTrack)) { mTrackCopy[frame.first] = frame.second->buildDerivedClone(); }
    mCopyWater = mTrack == 0;
    mNote = mTrackCopy.empty() ? kvtr("That track is empty.") : kvtr("Track copied.");
}

void KVEnvironmentView::pasteTrack()
{
    if (!mDay || !mRights.mod || mTrackCopy.empty()) { return; }
    if (mCopyWater != (mTrack == 0)) { mNote = kvtr("Water goes on the water track, skies on the others."); return; }
    mDay->getCycleTrack(mTrack).clear();
    for (const auto& frame : mTrackCopy) { mDay->setSettingsAtKeyframe(frame.second->buildDerivedClone(), frame.first, mTrack); }
    mDirty = true;
    selectFrame(mTrack, -1.f);
}

// [S24] the higher sky tracks empty completely; water and ground keep their first frame
void KVEnvironmentView::clearTrack()
{
    if (!mDay || !mRights.mod) { return; }
    auto& cycle = mDay->getCycleTrack(mTrack);
    if (cycle.empty()) { return; }
    if (mTrack > (S32)LLSettingsDay::TRACK_GROUND_LEVEL) { cycle.clear(); }
    else { cycle.erase(std::next(cycle.begin()), cycle.end()); }
    mDirty = true;
    selectFrame(mTrack, -1.f);
}

// [S24] replace a track with the same one from another day, or its ground track if that has none
void KVEnvironmentView::loadTrack(S32 track, const LLSettingsBase::ptr_t& source)
{
    if (!mDay || !source || source->getSettingsType() != "daycycle") { return; }
    const LLSettingsDay::ptr_t other = std::static_pointer_cast<LLSettingsDay>(source)->buildDeepCloneAndUncompress();
    if (!other) { return; }
    S32 from = track;
    if (from > (S32)LLSettingsDay::TRACK_GROUND_LEVEL && other->isTrackEmpty(from)) { from = LLSettingsDay::TRACK_GROUND_LEVEL; }
    if (other->isTrackEmpty(from)) { mNote = kvtr("That track is empty."); return; }
    mDay->getCycleTrack(track).clear();
    for (const auto& frame : other->getCycleTrack(from)) { mDay->setSettingsAtKeyframe(frame.second->buildDerivedClone(), frame.first, track); }
    mDirty = true;
    selectFrame(track, -1.f);
}

// [S24] a library sky or water dropped on a track, or a day to take its track; only what may be passed on goes in
void KVEnvironmentView::dropEntry(S32 entry, S32 track, F32 position)
{
    if (!mDay || entry < 0 || entry >= (S32)mEntries.size()) { return; }
    if (!mRights.mod) { mNote = kvtr("This day cycle cannot be changed."); return; }
    const Entry e = mEntries[entry];
    if (e.source == S_NOW) { mNote = kvtr("Drag a sky, water or day onto a track."); return; }
    const bool whole = e.kind == K_DAY;
    if (!whole && (e.kind == K_WATER) != (track == 0)) { mNote = kvtr("Water goes on the water track, skies on the others."); return; }
    if (e.source == S_PRESET || e.source == S_FILE)
    {
        const LLSettingsBase::ptr_t settings = loadFile(e.path);
        if (!settings) { mNote = kvtr("That file could not be read."); return; }
        if (whole) { loadTrack(track, settings); }
        else { insertFrame(track, position, settings->buildDerivedClone()); }
        return;
    }
    const LLViewerInventoryItem* item = gInventory.getItem(e.item);
    if (!item) { return; }
    if (!item->getPermissions().allowOperationBy(PERM_COPY, gAgent.getID())
        || !item->getPermissions().allowOperationBy(PERM_TRANSFER, gAgent.getID()))
    {
        mNote = kvtr("Only items you may copy and pass on can go into a day cycle here.");
        return;
    }
    LLHandle<LLView> handle = getHandle();
    const LLSettingsDay* day = mDay.get();
    LLSettingsVOBase::getSettingsAsset(item->getAssetUUID(),
        [handle, day, track, position, whole, name = e.name](LLUUID, LLSettingsBase::ptr_t settings, S32 status, LLExtStat)
    {
        KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
        if (!self || self->mDay.get() != day) { return; }
        if (!settings || status || settings->getFlag(LLSettingsBase::FLAG_NOSAVE)) { self->mNote = kvtr("That item could not be loaded."); return; }
        if (whole) { self->loadTrack(track, settings); return; }
        LLSettingsBase::ptr_t frame = settings->buildDerivedClone();
        if (frame) { frame->setName(name); }
        self->insertFrame(track, position, frame);
    });
}

F32 KVEnvironmentView::railPosition(S32 track, S32 x) const
{
    const LLRect& rail = mRail[track];
    if (rail.getWidth() < 1) { return 0.f; }
    // whole percents; the end of the day is its beginning
    const F32 t = llclamp((F32)(x - rail.mLeft) / (F32)rail.getWidth(), 0.f, 0.99f);
    return llround(t * 100.f) / 100.f;
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

// [S24] library on the left, editor on the right; Quick mode is the editor column alone
void KVEnvironmentView::draw()
{
    if (mGather) { gather(); }
    if (mCurrent.source == S_NOW && !(mTouchedSky && mTouchedWater) && mDrag < 0 && !mComparing && LLTimer::getTotalSeconds() > mNextCapture) { captureNow(); }
    if (mPlaying && isDay())
    {
        const F64 now = LLTimer::getTotalSeconds();
        mTime = (F32)fmod(mTime + (now - mPlayClock) / kPlaySeconds, 1.0);
        mPlayClock = now;
        showDay();
    }

    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    const S32 row = lh + 12;
    const bool lock = locked();
    TextList text;
    mHits.clear();
    mDots.clear();
    for (LLRect& rail : mRail) { rail = LLRect(); }
    mTracks.assign(SLIDER_COUNT, LLRect());
    bool wanted[C_COUNT] = {};

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action a, S32 index) { mHits.push_back({ rc, a, index }); };
    auto box = [&](const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, bool enabled, Action a, S32 index)
    {
        const bool hov = enabled && over(rc);
        if (!kvui::plate(rc, accent, enabled, hov, false, on))
        {
            box(rc, on ? withAlpha(accent, 0.24f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)),
                on || hov ? withAlpha(accent, 0.85f) : kvpalette::veil(enabled ? 0.16f : 0.08f));
        }
        addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
                enabled ? (on || hov ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { hit(rc, a, index); }
    };
    // a row of equal chips
    auto chips = [&](S32 left, S32 right, S32 top, const char* const* words, S32 count, S32 on, Action a)
    {
        const S32 w = (right - left - (count - 1) * 4) / count;
        for (S32 i = 0; i < count; ++i)
        {
            chip(LLRect(left + i * (w + 4), top, left + i * (w + 4) + w, top - row), kvtr(words[i]), i == on, true, a, i);
        }
    };
    // a real control, moved (and for the search box sized) to fit
    auto place = [&](Control c, S32 left, S32 top, S32 width, S32 height)
    {
        LLView* view = mCtrl[c];
        if (!view) { return; }
        LLRect local(left, top, left + width, top - height), r_c;
        localRectToOtherView(local, &r_c, view->getParent());
        if (!(view->getRect() == r_c)) { view->setShape(r_c); }
        wanted[c] = true;
    };

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    S32 y = H - pad;
    {
        addText(text, kvui::headTitle("S24 " + kvtr("ENVIRONMENT")), bold, pad, y - row / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        const S32 dw = sm->getWidth(disp) + 18;
        chip(LLRect(W - pad - dw, y, W - pad, y - row), disp, false, true, A_DISP, 0);
        const S32 qw = sm->getWidth(kvtr("QUICK")) + 24;
        chip(LLRect(W - pad - dw - 4 - qw, y, W - pad - dw - 4, y - row), kvtr("QUICK"), mQuick, true, A_QUICK, 0);
        static LLCachedControl<bool> keep(gSavedSettings, "EnvironmentPersistAcrossLogin", true);
        const std::string keep_word = mQuick ? kvtr("KEEP") : kvtr("KEEP AFTER RELOG");
        const S32 kw = sm->getWidth(keep_word) + 24;
        chip(LLRect(W - pad - dw - 8 - qw - kw, y, W - pad - dw - 8 - qw, y - row), keep_word, keep, true, A_KEEP, 0);
        y -= row + 8;
    }
    if (lock)
    {
        const LLRect bar(pad, y, W - pad, y - row);
        box(bar, withAlpha(kWarn, 0.12f), kWarn);
        addText(text, fitText(sm, kvtr("A restriction is stopping environment changes."), bar.getWidth() - 16), sm, bar.mLeft + 8, (bar.mTop + bar.mBottom) / 2, kWarn, DXFont::LEFT, DXFont::VCENTER);
        y -= row + 8;
    }
    const S32 top = y;

    // ---- library ------------------------------------------------------------
    S32 left = pad;
    mListRect = LLRect();
    if (!mQuick)
    {
        const S32 lib_w = 230;
        static const char* const kSources[4] = { KVTR_NOOP("ALL"), KVTR_NOOP("INVENTORY"), KVTR_NOOP("PRESETS"), KVTR_NOOP("FILES") };
        static const char* const kKinds[4] = { KVTR_NOOP("ALL"), KVTR_NOOP("SKY"), KVTR_NOOP("WATER"), KVTR_NOOP("DAY") };
        {
            // widths follow the words
            S32 words = 0;
            for (const char* word : kSources) { words += sm->getWidth(kvtr(word)); }
            const S32 spare = std::max(0, lib_w - 12 - words);
            S32 cx = pad;
            for (S32 i = 0; i < 4; ++i)
            {
                const S32 w = i == 3 ? pad + lib_w - cx : sm->getWidth(kvtr(kSources[i])) + spare / 4;
                chip(LLRect(cx, y, cx + w, y - row), kvtr(kSources[i]), i == mSourceFilter, true, A_SOURCE, i);
                cx += w + 4;
            }
        }
        chips(pad, pad + lib_w, y - row - 4, kKinds, 4, mKindFilter, A_KINDFILTER);
        static LLCachedControl<bool> hide_library(gSavedSettings, "KVEnvHideLibrary", false);
        static LLCachedControl<bool> mine_only(gSavedSettings, "KVEnvMineOnly", false);
        {
            const S32 half = (lib_w - 4) / 2;
            const S32 ftop = y - (row + 4) * 2;
            chip(LLRect(pad, ftop, pad + half, ftop - row), kvtr("HIDE LIBRARY"), hide_library, true, A_HIDELIB, 0);
            chip(LLRect(pad + half + 4, ftop, pad + lib_w, ftop - row), kvtr("MADE BY ME"), mine_only, true, A_MINE, 0);
        }
        const S32 search_top = y - (row + 4) * 3;
        place(C_SEARCH, pad, search_top, lib_w, 23);
        std::string find;
        if (LLFilterEditor* search = dynamic_cast<LLFilterEditor*>(mCtrl[C_SEARCH])) { find = search->getText(); }
        LLStringUtil::toLower(find);

        mList.clear();
        for (S32 i = 0; i < (S32)mEntries.size(); ++i)
        {
            const Entry& e = mEntries[i];
            if (e.source != S_NOW)
            {
                if (mSourceFilter && (S32)e.source != mSourceFilter) { continue; }
                if (mKindFilter && (S32)e.kind != mKindFilter - 1) { continue; }
                if (hide_library && e.library) { continue; }
                if (mine_only && !e.mine) { continue; }
                if (!find.empty())
                {
                    std::string name = e.name;
                    LLStringUtil::toLower(name);
                    if (name.find(find) == std::string::npos) { continue; }
                }
            }
            mList.push_back(i);
        }
        if (mReveal && mCurrent.source == S_INVENTORY)
        {
            mReveal = false;
            for (S32 n = 0; n < (S32)mList.size(); ++n)
            {
                if (mEntries[mList[n]].item == mCurrent.item) { mScroll = std::max(0, n - 3); }
            }
        }

        {
            const S32 w = (lib_w - 8) / 3;
            const S32 bottom = pad + row;
            chip(LLRect(pad, bottom, pad + w, pad), kvtr("IMPORT"), false, true, A_IMPORT, 0);
            chip(LLRect(pad + w + 4, bottom, pad + w * 2 + 4, pad), kvtr("EXPORT"), false, canExport(), A_EXPORT, 0);
            chip(LLRect(pad + w * 2 + 8, bottom, pad + lib_w, pad), kvtr("REMOVE"), false, mCurrent.source == S_FILE || (mCurrent.source == S_INVENTORY && !mCurrent.library), A_REMOVE, 0);
        }
        {
            const S32 ntop = pad + row * 2 + 4;
            addText(text, kvtr("NEW"), bold, pad, ntop - row / 2, accent, DXFont::LEFT, DXFont::VCENTER);
            const S32 x0 = pad + bold->getWidth(kvtr("NEW")) + 10;
            const S32 w = (pad + lib_w - x0 - 8) / 3;
            static const char* const kNewWords[3] = { KVTR_NOOP("SKY"), KVTR_NOOP("WATER"), KVTR_NOOP("DAY") };
            for (S32 i = 0; i < 3; ++i)
            {
                chip(LLRect(x0 + i * (w + 4), ntop, i == 2 ? pad + lib_w : x0 + i * (w + 4) + w, ntop - row), kvtr(kNewWords[i]), false, !lock, A_NEW, i);
            }
        }
        mListRect = LLRect(pad, search_top - 29, pad + lib_w, pad + row * 2 + 10);
        box(mListRect, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 0.8f)), kvpalette::veil(0.14f));
        const S32 item_h = lh + 9;
        const S32 page = std::max(1, (mListRect.getHeight() - 4) / item_h);
        mScrollMax = std::max(0, (S32)mList.size() - page);
        mScroll = llclamp(mScroll, 0, mScrollMax);
        for (S32 n = 0; n < page && mScroll + n < (S32)mList.size(); ++n)
        {
            const Entry& e = mEntries[mList[mScroll + n]];
            const LLRect rc(mListRect.mLeft + 1, mListRect.mTop - 2 - n * item_h, mListRect.mRight - 1, mListRect.mTop - 2 - (n + 1) * item_h);
            const S32 mid = (rc.mTop + rc.mBottom) / 2;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            if (e.source == mCurrent.source && e.item == mCurrent.item && e.path == mCurrent.path)
            {
                dx_rect_2d(rc, withAlpha(accent, 0.20f), true);
                dx_rect_2d(LLRect(rc.mLeft, rc.mTop, rc.mLeft + 3, rc.mBottom), accent, true);
            }
            else if (over(rc)) { dx_rect_2d(rc, kvpalette::veil(0.05f), true); }
            fillCircle((F32)rc.mLeft + 13.f, (F32)mid, 4.f, e.source == S_NOW ? accent : kKindColor[e.kind], 12);
            addText(text, fitText(sm, e.name, rc.getWidth() - 76), sm, rc.mLeft + 24, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            if (e.source != S_NOW) { addText(text, kvtr(kKindWord[e.kind]), sm, rc.mRight - 10, mid, kMute, DXFont::RIGHT, DXFont::VCENTER); }
            hit(rc, A_ROW, mList[mScroll + n]);
        }
        if ((S32)mList.size() > page)
        {
            const S32 h = std::max(16, mListRect.getHeight() * page / (S32)mList.size());
            const S32 bar_top = mListRect.mTop - (mListRect.getHeight() - h) * mScroll / std::max(1, (S32)mList.size() - page);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(mListRect.mRight + 3, bar_top, mListRect.mRight + 6, bar_top - h), withAlpha(accent, 0.6f), true);
        }
        left = pad + lib_w + 16;
    }

    // ---- editor -------------------------------------------------------------
    const S32 right = W - pad;
    const Kind kind = editKind();
    y = top;
    {
        S32 end = right;
        if (mCurrent.source == S_INVENTORY && !mCurrent.library && mRights.mod)
        {
            const S32 w = sm->getWidth(kvtr("RENAME")) + 22;
            chip(LLRect(end - w, y, end, y - row), kvtr("RENAME"), false, true, A_RENAME, 0);
            end -= w + 8;
        }
        // the cursor's place in a day sits here: the timeline buttons fill their row
        std::string at;
        if (isDay() && mDay && !mQuick)
        {
            at = llformat("%d%%", llround((mFrame >= 0.f ? mFrame : mTime) * 100.f));
            if (mFrame < 0.f) { at += "  " + kvtr("between frames"); }
        }
        const S32 at_w = at.empty() ? 0 : sm->getWidth(at) + 14;
        addText(text, fitText(bold, mCurrent.name, end - left - 90 - at_w), bold, left, y - row / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        if (!at.empty())
        {
            addText(text, at, sm, end, y - row / 2, kDim, DXFont::RIGHT, DXFont::VCENTER);
            end -= at_w;
        }
        if (mDirty) { addText(text, kvtr("unsaved"), sm, end, y - row / 2, kWarn, DXFont::RIGHT, DXFont::VCENTER); }
        y -= row + 4;
    }
    if (mCurrent.source == S_NOW)
    {
        static const char* const kTwo[2] = { KVTR_NOOP("SKY"), KVTR_NOOP("WATER") };
        chips(left, right, y, kTwo, 2, mNowKind, A_NOWKIND);
        y -= row + 4;
    }

    // one slider row in a column
    auto slider = [&](S32 s, S32 x0, S32 x1, S32 ytop)
    {
        const SliderDef& def = kSlider[s];
        if (def.water ? !mWater : !mSky) { return; }
        const F32 value = def.water ? readWater(s, mWater) : readSky(s, mSky);
        const S32 label_w = std::min(130, (x1 - x0) * 2 / 5);
        const S32 value_w = 52;
        const S32 mid = ytop - 11;
        addText(text, fitText(sm, kvtr(def.label), label_w - 4), sm, x0, mid, lock ? kMute : kDim, DXFont::LEFT, DXFont::VCENTER);
        const LLRect track(x0 + label_w, mid + 3, x1 - value_w, mid - 3);
        const F32 t = powf(llclamp((value - def.lo) / (def.hi - def.lo), 0.f, 1.f), 1.f / def.curve);
        const S32 knob = track.mLeft + (S32)(t * (F32)track.getWidth());
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(track, LLColor4(0.f, 0.f, 0.f, 0.45f), true);
        dx_rect_2d(LLRect(track.mLeft, track.mTop, knob, track.mBottom), withAlpha(accent, editable() ? 0.75f : 0.25f), true);
        kvui::sliderKnob(LLRect(knob - 6, mid + 6, knob + 6, mid - 6), accent, editable(), mDrag == s || over(LLRect(track.mLeft, mid + 9, track.mRight, mid - 9)));
        addText(text, llformat("%.*f", def.places, value), sm, x1, mid, kDim, DXFont::RIGHT, DXFont::VCENTER);
        mTracks[s] = track;
        if (editable()) { hit(LLRect(track.mLeft - 7, mid + 10, track.mRight + 7, mid - 10), A_SLIDER, s); }
    };
    auto sliders = [&](std::initializer_list<S32> list, S32 x0, S32 x1, S32& ytop)
    {
        for (S32 s : list) { slider(s, x0, x1, ytop); ytop -= 23; }
    };
    // a labelled swatch or picker
    auto labelled = [&](Control c, const char* label, S32 x0, S32 ytop, S32 w, S32 h)
    {
        addText(text, fitText(sm, kvtr(label), w + 30), sm, x0, ytop - lh / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
        place(c, x0, ytop - lh - 2, w, h);
    };
    auto beacon = [&](S32 x0, S32 ytop, const char* setting, Action a)
    {
        const S32 w = sm->getWidth(kvtr("BEACON")) + 12;
        chip(LLRect(x0 + 130 - w, ytop + 2, x0 + 130, ytop - lh - 1), kvtr("BEACON"), gSavedSettings.getBOOL(setting), true, a, 0);
    };
    auto balls = [&](S32 x0, S32 x1, S32& ytop)
    {
        beacon(x0 + (x1 - x0) / 4 - 65, ytop, "sunbeacon", A_SUNBEACON);
        beacon(x0 + (x1 - x0) * 3 / 4 - 65, ytop, "moonbeacon", A_MOONBEACON);
        const S32 half = (x1 - x0) / 2;
        labelled(C_SUN_BALL, KVTR_NOOP("Sun position"), x0 + (half - 130) / 2, ytop, 130, 130);
        labelled(C_MOON_BALL, KVTR_NOOP("Moon position"), x0 + half + (half - 130) / 2, ytop, 130, 130);
        ytop -= lh + 138;
    };

    if (isDay() && mDay && !mQuick)
    {
        const S32 label_w = 56;
        for (S32 t = 0; t < kTracks; ++t)
        {
            const S32 mid = y - 9;
            mRail[t] = LLRect(left + label_w, mid + 8, right, mid - 8);
            addText(text, kvtr(kTrackName[t]), sm, left, mid, t == mTrack ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
            box(mRail[t], LLColor4(0.f, 0.f, 0.f, 0.45f), t == mTrack ? withAlpha(accent, 0.6f) : kvpalette::veil(0.08f));
            for (const auto& frame : mDay->getCycleTrack(t))
            {
                const S32 fx = mRail[t].mLeft + (S32)(frame.first * (F32)mRail[t].getWidth());
                const bool sel = t == mTrack && frame.first == mFrame;
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                fillCircle((F32)fx, (F32)mid, sel ? 8.f : 6.f, sel ? kText : kKindColor[t == 0 ? K_WATER : K_SKY], 16);
                hit(LLRect(fx - 8, mid + 9, fx + 8, mid - 9), A_FRAME, (S32)mDots.size());
                mDots.emplace_back(t, frame.first);
            }
            y -= 19;
        }
        // the frame hits come first, so they win over their rail
        for (S32 t = 0; t < kTracks; ++t) { hit(mRail[t], A_RAIL, t); }
        const S32 cursor = mRail[0].mLeft + (S32)((mFrame >= 0.f ? mFrame : mTime) * (F32)mRail[0].getWidth());
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(cursor, mRail[0].mTop, cursor, mRail[kTracks - 1].mBottom, withAlpha(accent, 0.8f));
        y -= 4;
        S32 tx = left;
        auto tool = [&](const char* word, bool on, bool enabled, Action a)
        {
            const S32 w = sm->getWidth(kvtr(word)) + 22;
            chip(LLRect(tx, y, tx + w, y - row), kvtr(word), on, enabled, a, 0);
            tx += w + 4;
        };
        tool(KVTR_NOOP("ADD FRAME"), false, !lock && mRights.mod && mFrame < 0.f && !mPlaying, A_ADDFRAME);
        tool(KVTR_NOOP("DELETE FRAME"), false, !lock && mRights.mod && mFrame >= 0.f, A_DELFRAME);
        tool(KVTR_NOOP("PLAY"), mPlaying, !lock, A_PLAY);
        tx += 6;
        addText(text, kvtr("TRACK"), bold, tx, y - row / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        tx += bold->getWidth(kvtr("TRACK")) + 6;
        tool(KVTR_NOOP("COPY"), false, !lock && mRights.mod, A_COPYTRACK);
        tool(KVTR_NOOP("PASTE"), false, !lock && mRights.mod && !mTrackCopy.empty(), A_PASTETRACK);
        tool(KVTR_NOOP("CLEAR"), false, !lock && mRights.mod, A_CLEARTRACK);
        y -= row + 6;
    }

    const bool ready = kind == K_DAY ? mDay != nullptr : (kind == K_SKY ? mSky != nullptr : mWater != nullptr);
    if (!ready)
    {
        addText(text, kvtr("Loading..."), sm, (left + right) / 2, y - 60, kMute, DXFont::HCENTER, DXFont::VCENTER);
    }
    else if (mQuick)
    {
        if (kind == K_SKY)
        {
            balls(left, right, y);
            sliders({ SUN_EL, SUN_AZ, MOON_EL, MOON_AZ }, left, right, y);
            y -= 4;
            const S32 third = (right - left) / 3;
            labelled(C_AMBIENT, KVTR_NOOP("Ambient"), left, y, 56, 32);
            labelled(C_SUNLIGHT, KVTR_NOOP("Sunlight"), left + third, y, 56, 32);
            labelled(C_CLOUD_COLOR, KVTR_NOOP("Cloud"), left + third * 2, y, 56, 32);
            y -= lh + 42;
            sliders({ GAMMA, HAZE_DENSITY, COVERAGE, CLOUD_SCALE, STARS }, left, right, y);
        }
        else
        {
            labelled(C_FOG_COLOR, KVTR_NOOP("Fog colour"), left, y, 56, 32);
            y -= lh + 42;
            sliders({ FOG_DENSITY, FRESNEL_SCALE, FRESNEL_OFFSET, BLUR }, left, right, y);
        }
    }
    else if (kind == K_SKY)
    {
        static const char* const kTabs[4] = { KVTR_NOOP("LIGHT"), KVTR_NOOP("ATMOSPHERE"), KVTR_NOOP("CLOUDS"), KVTR_NOOP("SUN & MOON") };
        chips(left, right, y, kTabs, 4, mTab, A_TAB);
        y -= row + 12;
        const S32 half = (right - left - 20) / 2;
        const S32 col = left + half + 20;
        if (mTab == 0)
        {
            labelled(C_AMBIENT, KVTR_NOOP("Ambient"), left, y, 56, 32);
            labelled(C_SUNLIGHT, KVTR_NOOP("Sunlight"), left + 100, y, 56, 32);
            y -= lh + 46;
            sliders({ SUN_EL, SUN_AZ, GAMMA, PROBE, HAZE_DENSITY, COVERAGE }, left, right, y);
        }
        else if (mTab == 1)
        {
            labelled(C_BLUE_HORIZON, KVTR_NOOP("Blue horizon"), left, y, 56, 32);
            labelled(C_BLUE_DENSITY, KVTR_NOOP("Blue density"), left + 120, y, 56, 32);
            y -= lh + 46;
            sliders({ HAZE_HORIZON, HAZE_DENSITY, MOISTURE, DROPLET, ICE, DENSITY_MULT, DISTANCE_MULT, MAX_ALT, PROBE, GAMMA }, left, right, y);
        }
        else if (mTab == 2)
        {
            labelled(C_CLOUD_COLOR, KVTR_NOOP("Cloud colour"), left, y, 56, 32);
            labelled(C_CLOUD_MAP, KVTR_NOOP("Cloud image"), left + 120, y, 72, 80);
            y -= lh + 90;
            S32 a = y, b = y;
            sliders({ COVERAGE, CLOUD_SCALE, VARIANCE, SCROLL_X, SCROLL_Y }, left, left + half, a);
            sliders({ DENSITY_X, DENSITY_Y, DENSITY_D, DETAIL_X, DETAIL_Y, DETAIL_D }, col, right, b);
        }
        else
        {
            beacon(left, y, "sunbeacon", A_SUNBEACON);
            beacon(col, y, "moonbeacon", A_MOONBEACON);
            labelled(C_SUN_BALL, KVTR_NOOP("Sun position"), left, y, 130, 130);
            labelled(C_SUN_IMAGE, KVTR_NOOP("Sun image"), left + 150, y, 72, 80);
            labelled(C_MOON_BALL, KVTR_NOOP("Moon position"), col, y, 130, 130);
            labelled(C_MOON_IMAGE, KVTR_NOOP("Moon image"), col + 150, y, 72, 80);
            y -= lh + 138;
            S32 a = y, b = y;
            sliders({ SUN_EL, SUN_AZ, SUN_SCALE, GLOW_SIZE, GLOW_FOCUS }, left, left + half, a);
            sliders({ MOON_EL, MOON_AZ, MOON_SCALE, MOON_BRIGHT, STARS }, col, right, b);
        }
    }
    else if (kind == K_WATER)
    {
        static const char* const kTabs[3] = { KVTR_NOOP("FOG"), KVTR_NOOP("WAVES"), KVTR_NOOP("SURFACE") };
        chips(left, right, y, kTabs, 3, mTab, A_TAB);
        y -= row + 12;
        if (mTab == 0)
        {
            labelled(C_FOG_COLOR, KVTR_NOOP("Fog colour"), left, y, 56, 32);
            y -= lh + 46;
            sliders({ FOG_DENSITY, UNDERWATER }, left, right, y);
        }
        else if (mTab == 1)
        {
            labelled(C_NORMAL_MAP, KVTR_NOOP("Normal map"), left, y, 72, 80);
            y -= lh + 90;
            sliders({ LARGE_X, LARGE_Y, SMALL_X, SMALL_Y, NORMAL_X, NORMAL_Y, NORMAL_Z }, left, right, y);
        }
        else
        {
            sliders({ FRESNEL_SCALE, FRESNEL_OFFSET, REFRACT_ABOVE, REFRACT_BELOW, BLUR }, left, right, y);
        }
    }

    // ---- footer -------------------------------------------------------------
    {
        const S32 by = pad + row;
        const bool from_item = mCurrent.source != S_NOW;
        const bool can_apply = !lock && from_item && rootSettings() != nullptr;
        auto button = [&](S32& x, S32 ytop, const char* word, bool enabled, Action a)
        {
            const S32 w = sm->getWidth(kvtr(word)) + 22;
            chip(LLRect(x, ytop, x + w, ytop - row), kvtr(word), a == A_COMPARE && mComparing, enabled, a, 0);
            x += w + 4;
        };
        auto width = [&](const char* word) { return sm->getWidth(kvtr(word)) + 26; };
        // bottom row: the way back, and saving (their own row in quick mode)
        const S32 first = mQuick ? by + row + 4 : by;
        S32 x = left;
        button(x, first, KVTR_NOOP("BACK TO SHARED"), !lock, A_SHARED);
        button(x, first, KVTR_NOOP("REVERT"), !lock && mDirty, A_REVERT);
        button(x, first, KVTR_NOOP("COMPARE"), !lock, A_COMPARE);
        S32 sx = mQuick ? left : right - width(KVTR_NOOP("SAVE")) - width(KVTR_NOOP("SAVE AS"));
        button(sx, by, KVTR_NOOP("SAVE"), canSave() && mDirty, A_SAVE);
        button(sx, by, KVTR_NOOP("SAVE AS"), canSaveAs(), A_SAVEAS);
        // the row above: where to put it
        const S32 apply_top = first + row + 4;
        S32 ax = left;
        addText(text, kvtr("APPLY TO"), bold, ax, apply_top - row / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        ax += bold->getWidth(kvtr("APPLY TO")) + 10;
        if (from_item) { button(ax, apply_top, KVTR_NOOP("ME"), can_apply, A_APPLY); }
        button(ax, apply_top, KVTR_NOOP("PARCEL"), canApplyToLand(false), A_PARCEL);
        button(ax, apply_top, KVTR_NOOP("REGION"), canApplyToLand(true), A_REGION);

        std::string line = mNote;
        if (line.empty())
        {
            if (ready && !canSaveAs()) { line = kvtr("Not yours to copy, so it cannot be saved. Start from one of your own to keep changes."); }
            else if (mCurrent.source == S_LAND) { line = kvtr(mLandRegion ? "The region's day cycle. Apply to REGION to keep changes." : "The parcel's day cycle. Apply to PARCEL to keep changes."); }
            else if (isDay()) { line = kvtr("Click a frame to edit it. Drag a sky, water or day from the library onto a track."); }
            else if (from_item) { line = kvtr("Previewing only. Nothing is applied until you say so."); }
            else { line = mTouched ? kvtr("This is your own lighting now.") : kvtr("Nothing changes until you touch a control."); }
        }
        const S32 line_top = apply_top + row + 2;
        addText(text, fitText(sm, line, right - left), sm, left, line_top - row / 2, mNote.empty() ? kMute : kWarn, DXFont::LEFT, DXFont::VCENTER);
    }
    // show only the controls this page placed
    for (S32 i = 0; i < C_COUNT; ++i)
    {
        if (!mCtrl[i]) { continue; }
        mCtrl[i]->setVisible(wanted[i]);
        if (wanted[i] && i != C_SEARCH) { mCtrl[i]->setEnabled(editable()); }
        if (wanted[i] && !mShown[i]) { mStale = true; }
        mShown[i] = wanted[i];
    }
    if (mStale) { refreshControls(); }

    if (mRowDrag && mPress >= 0 && mPress < (S32)mEntries.size())
    {
        const std::string& name = mEntries[mPress].name;
        const LLRect tag(mMouseX + 10, mMouseY + 12, mMouseX + 24 + sm->getWidth(name), mMouseY - 8);
        box(tag, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 0.95f)), accent);
        addText(text, name, sm, tag.mLeft + 7, (tag.mTop + tag.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// [S24] drawn buttons and sliders
bool KVEnvironmentView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (LLView::childrenHandleMouseDown(x, y, mask)) { return true; }
    for (const Hit& h : mHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        switch (h.action)
        {
        case A_DISP: kvui::nextWindowTheme(this); break;
        case A_QUICK:
            // quick mode adjusts what is on screen
            if (!mQuick && mCurrent.source != S_NOW)
            {
                if (mDirty) { mNote = kvtr("Save or revert first: Quick mode works on what you see."); break; }
                mPlaying = false;
                select(0);
            }
            setQuick(!mQuick);
            break;
        case A_SOURCE: mSourceFilter = h.index; mScroll = 0; break;
        case A_KINDFILTER: mKindFilter = h.index; mScroll = 0; break;
        case A_ROW:
            // chosen on release, unless it is dragged to the timeline
            mPress = h.index;
            mPressX = x;
            mPressY = y;
            mRowDrag = false;
            gFocusMgr.setMouseCapture(this);
            break;
        case A_HIDELIB: gSavedSettings.setBOOL("KVEnvHideLibrary", !gSavedSettings.getBOOL("KVEnvHideLibrary")); mScroll = 0; break;
        case A_MINE: gSavedSettings.setBOOL("KVEnvMineOnly", !gSavedSettings.getBOOL("KVEnvMineOnly")); mScroll = 0; break;
        case A_FRAME:
            if (h.index < (S32)mDots.size())
            {
                selectFrame(mDots[h.index].first, mDots[h.index].second);
                mFrameDrag = true;
                gFocusMgr.setMouseCapture(this);
            }
            break;
        case A_RAIL:
            mTime = railPosition(h.index, x);
            selectFrame(h.index, -1.f);
            mScrub = true;
            gFocusMgr.setMouseCapture(this);
            break;
        case A_ADDFRAME:
            if (mDay)
            {
                // a copy of the blend at the cursor
                LLSettingsBase::ptr_t blend = editSettings();
                if (blend) { insertFrame(mTrack, mTime, blend->buildDerivedClone()); }
            }
            break;
        case A_DELFRAME: deleteFrame(); break;
        case A_PLAY:
            mPlaying = !mPlaying;
            if (mPlaying) { mFrame = -1.f; mPlayClock = LLTimer::getTotalSeconds(); showDay(); }
            break;
        case A_NEW: requestNew((Kind)h.index); break;
        case A_KEEP: gSavedSettings.setBOOL("EnvironmentPersistAcrossLogin", !gSavedSettings.getBOOL("EnvironmentPersistAcrossLogin")); break;
        case A_RENAME: rename(); break;
        case A_COPYTRACK: copyTrack(); break;
        case A_PASTETRACK: pasteTrack(); break;
        case A_CLEARTRACK: clearTrack(); break;
        case A_SUNBEACON: gSavedSettings.setBOOL("sunbeacon", !gSavedSettings.getBOOL("sunbeacon")); break;
        case A_MOONBEACON: gSavedSettings.setBOOL("moonbeacon", !gSavedSettings.getBOOL("moonbeacon")); break;
        case A_IMPORT:
        {
            LLHandle<LLView> handle = getHandle();
            LLFilePickerReplyThread::startPicker(
                [handle](const std::vector<std::string>& files, LLFilePicker::ELoadFilter, LLFilePicker::ESaveFilter)
            {
                KVEnvironmentView* self = static_cast<KVEnvironmentView*>(handle.get());
                if (self && !files.empty()) { self->importFrom(files[0]); }
            }, LLFilePicker::FFLOAD_ALL, false);
            break;
        }
        case A_EXPORT: exportSettings(); break;
        case A_REMOVE: removeFile(); break;
        case A_PARCEL: applyToLand(false); break;
        case A_REGION: applyToLand(true); break;
        case A_NOWKIND: mNowKind = h.index; mTab = 0; mNote.clear(); break;
        case A_TAB: mTab = h.index; break;
        case A_SLIDER:
            mDrag = h.index;
            gFocusMgr.setMouseCapture(this);
            slide(mDrag, x);
            break;
        case A_SHARED:
            if (!locked())
            {
                if (mCurrent.source != S_NOW && mDirty) { mNote = kvtr("Save or revert first."); break; }
                endPreview();
                LLEnvironment::instance().setSharedEnvironment();
                mDirty = false;
                select(0);
            }
            break;
        case A_REVERT: revert(); break;
        case A_COMPARE:
            gFocusMgr.setMouseCapture(this);
            compare(true);
            break;
        case A_SAVE: save(); break;
        case A_SAVEAS: saveAs(); break;
        case A_APPLY: applyToMe(); break;
        default: break;
        }
        return true;
    }
    return false;
}

bool KVEnvironmentView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    return handleMouseDown(x, y, mask);
}

bool KVEnvironmentView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (hasMouseCapture())
    {
        // releasing the capture clears these, so read them first
        const S32 pressed = mPress;
        const bool dragged = mRowDrag;
        gFocusMgr.setMouseCapture(nullptr);
        if (pressed >= 0)
        {
            if (!dragged) { request(pressed); }
            else
            {
                for (S32 t = 0; t < kTracks; ++t)
                {
                    if (mRail[t].pointInRect(x, y)) { dropEntry(pressed, t, railPosition(t, x)); break; }
                }
            }
        }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

// [S24] ends a slider drag or a compare, however the capture was lost
void KVEnvironmentView::onMouseCaptureLost()
{
    mDrag = -1;
    mPress = -1;
    mRowDrag = false;
    mFrameDrag = false;
    mScrub = false;
    compare(false);
}

bool KVEnvironmentView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    if (hasMouseCapture())
    {
        if (mDrag >= 0) { slide(mDrag, x); }
        else if (mFrameDrag) { moveFrame(railPosition(mTrack, x)); }
        else if (mScrub)
        {
            mTime = railPosition(mTrack, x);
            showDay();
        }
        else if (mPress >= 0 && (abs(x - mPressX) > 6 || abs(y - mPressY) > 6)) { mRowDrag = true; }
        return true;
    }
    LLView::childrenHandleHover(x, y, mask);
    return true;
}

bool KVEnvironmentView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (!mListRect.pointInRect(x, y)) { return LLView::handleScrollWheel(x, y, clicks); }
    mScroll = std::clamp(mScroll + clicks * 3, 0, mScrollMax);
    return true;
}

void KVEnvironmentView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

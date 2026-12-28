/**
 * @file llviewershadermgr.cpp
 * @brief Viewer shader manager implementation.
 *
 * $LicenseInfo:firstyear=2005&license=viewerlgpl$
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

#include <boost/lexical_cast.hpp>

#include "llfeaturemanager.h"
#include "llviewershadermgr.h"
#include "llviewercontrol.h"
#include "llversioninfo.h"

#include "DXRender.h"
#include "llenvironment.h"
#include "llerrorcontrol.h"
#include "llworld.h"
#include "llsky.h"

#include "dxpipeline.h"

#include "lldir.h"
#include "llfile.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include "lljoint.h"
#include "llskinningutil.h"

#include "DXShader.h"
#include "workqueue.h"
#include <condition_variable>
#include <unordered_set>
#include <mutex>

static LLStaticHashedString sTexture0("texture0");
static LLStaticHashedString sTexture1("texture1");
static LLStaticHashedString sTex0("tex0");
static LLStaticHashedString sTex1("tex1");
static LLStaticHashedString sDitherTex("dither_tex");
static LLStaticHashedString sGlowMap("glowMap");
static LLStaticHashedString sScreenMap("screenMap");

// Lots of STL stuff in here, using namespace std to keep things more readable
using std::vector;
using std::pair;
using std::make_pair;
using std::string;

bool                LLViewerShaderMgr::sInitialized = false;
bool                LLViewerShaderMgr::sSkipReload = false;

LLVector4           gShinyOrigin;

S32 clamp_terrain_mapping(S32 mapping)
{
    // 1 = "flat", 2 not implemented, 3 = triplanar mapping
    mapping = llclamp(mapping, 1, 3);
    if (mapping == 2) { mapping = 1; }
    return mapping;
}

//utility shaders
DXShaderProgram    gOcclusionProgram;
DXShaderProgram    gSkinnedOcclusionProgram;
DXShaderProgram    gOcclusionCubeProgram;
DXShaderProgram    gGlowCombineProgram;
DXShaderProgram    gReflectionMipProgram;
DXShaderProgram    gSSRProgram;
DXShaderProgram    gSSRResolveProgram;
DXShaderProgram    gGaussianProgram;
DXShaderProgram    gRadianceGenProgram;
DXShaderProgram    gHeroRadianceGenProgram;
DXShaderProgram    gIrradianceGenProgram;
DXShaderProgram    gEquirectProjectProgram;
DXShaderProgram    gFlipXProgram;
DXShaderProgram    gLoginBackdropProgram;
DXShaderProgram    gGlowCombineFXAAProgram;
DXShaderProgram    gTwoTextureCompareProgram;
DXShaderProgram    gOneTextureFilterProgram;
DXShaderProgram    gDebugProgram;
DXShaderProgram    gSkinnedDebugProgram;
DXShaderProgram    gNormalDebugProgram[NORMAL_DEBUG_SHADER_COUNT];
DXShaderProgram    gSkinnedNormalDebugProgram[NORMAL_DEBUG_SHADER_COUNT];
DXShaderProgram    gClipProgram;
DXShaderProgram    gAlphaMaskProgram;
DXShaderProgram    gBenchmarkProgram;
DXShaderProgram    gReflectionProbeDisplayProgram;
DXShaderProgram    gCopyProgram;
DXShaderProgram    gCopyDepthProgram;
DXShaderProgram    gPBRTerrainBakeProgram;
DXShaderProgram    gDrawColorProgram;

//object shaders
DXShaderProgram        gObjectPreviewProgram;
DXShaderProgram        gSkinnedObjectPreviewProgram;
DXShaderProgram        gPhysicsPreviewProgram;
DXShaderProgram        gObjectBumpProgram;
DXShaderProgram        gSkinnedObjectBumpProgram;
DXShaderProgram        gObjectAlphaMaskNoColorProgram;

//environment shaders
DXShaderProgram        gWaterProgram;
DXShaderProgram        gUnderWaterProgram;

//interface shaders
DXShaderProgram        gHighlightProgram;
DXShaderProgram        gSkinnedHighlightProgram;
DXShaderProgram        gHighlightNormalProgram;
DXShaderProgram        gHighlightSpecularProgram;

DXShaderProgram        gDeferredHighlightProgram;

DXShaderProgram        gPathfindingProgram;
DXShaderProgram        gPathfindingNoNormalsProgram;

//avatar shader handles
DXShaderProgram        gAvatarProgram;
DXShaderProgram        gImpostorProgram;

// Effects Shaders
DXShaderProgram            gGlowProgram;
DXShaderProgram            gGlowExtractProgram;
DXShaderProgram            gPostScreenSpaceReflectionProgram;

// Deferred rendering shaders
DXShaderProgram            gDeferredImpostorProgram;
DXShaderProgram            gDeferredJellyGhostProgram;
DXShaderProgram            gDeferredDiffuseProgram;
DXShaderProgram            gDeferredDiffuseAlphaMaskProgram;
DXShaderProgram            gDeferredSkinnedDiffuseAlphaMaskProgram;
DXShaderProgram            gDeferredNonIndexedDiffuseAlphaMaskProgram;
DXShaderProgram            gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram;
DXShaderProgram            gDeferredSkinnedDiffuseProgram;
DXShaderProgram            gDeferredSkinnedBumpProgram;
DXShaderProgram            gDeferredBumpProgram;
DXShaderProgram            gDeferredTerrainProgram;
DXShaderProgram            gDeferredTreeProgram;
DXShaderProgram            gDeferredTreeShadowProgram;
DXShaderProgram            gDeferredSkinnedTreeShadowProgram;
DXShaderProgram            gDeferredAvatarProgram;
DXShaderProgram            gDeferredAvatarAlphaProgram;
DXShaderProgram            gDeferredLightProgram;
DXShaderProgram            gDeferredMultiLightProgram[16];
DXShaderProgram            gDeferredSpotLightProgram;
DXShaderProgram            gDeferredAlphaProjectorProgram;
DXShaderProgram            gDeferredMultiSpotLightProgram;
DXShaderProgram            gDeferredSunProgram;
DXShaderProgram            gDeferredSunProbeProgram;
DXShaderProgram            gHazeProgram;
DXShaderProgram            gHazeWaterProgram;
DXShaderProgram            gDeferredBlurLightProgram;
DXShaderProgram            gDeferredTemporalResolveSSAOProgram;
DXShaderProgram            gDeferredSoftenProgram;
DXShaderProgram            gDeferredShadowProgram;
DXShaderProgram            gDeferredSkinnedShadowProgram;
DXShaderProgram            gDeferredShadowCubeProgram;
DXShaderProgram            gDeferredShadowAlphaMaskProgram;
DXShaderProgram            gDeferredSkinnedShadowAlphaMaskProgram;
DXShaderProgram            gDeferredShadowGLTFAlphaMaskProgram;
DXShaderProgram            gDeferredSkinnedShadowGLTFAlphaMaskProgram;
DXShaderProgram            gDeferredShadowGLTFAlphaBlendProgram;
DXShaderProgram            gDeferredSkinnedShadowGLTFAlphaBlendProgram;
DXShaderProgram            gDeferredShadowFullbrightAlphaMaskProgram;
DXShaderProgram            gDeferredSkinnedShadowFullbrightAlphaMaskProgram;
DXShaderProgram            gDeferredAvatarShadowProgram;
DXShaderProgram            gDeferredAvatarAlphaShadowProgram;
DXShaderProgram            gDeferredAvatarAlphaMaskShadowProgram;
DXShaderProgram            gDeferredAlphaProgram;
DXShaderProgram            gHUDAlphaProgram;
DXShaderProgram            gDeferredSkinnedAlphaProgram;
DXShaderProgram            gDeferredAlphaImpostorProgram;
DXShaderProgram            gDeferredSkinnedAlphaImpostorProgram;
DXShaderProgram            gDeferredAvatarEyesProgram;
DXShaderProgram            gDeferredFullbrightProgram;
DXShaderProgram            gHUDFullbrightProgram;
DXShaderProgram            gDeferredFullbrightAlphaMaskProgram;
DXShaderProgram            gHUDFullbrightAlphaMaskProgram;
DXShaderProgram            gDeferredFullbrightAlphaMaskAlphaProgram;
DXShaderProgram            gHUDFullbrightAlphaMaskAlphaProgram;
DXShaderProgram            gDeferredEmissiveProgram;
DXShaderProgram            gDeferredSkinnedEmissiveProgram;
DXShaderProgram            gDeferredPostProgram;
DXShaderProgram            gDeferredCoFProgram;
DXShaderProgram            gDeferredDoFCombineProgram;
DXShaderProgram            gDeferredPostTonemapProgram;
DXShaderProgram            gNoPostTonemapProgram;
DXShaderProgram            gDeferredPostTonemapGammaCorrectProgram;
DXShaderProgram            gNoPostTonemapGammaCorrectProgram;
DXShaderProgram            gDeferredPostTonemapLegacyGammaCorrectProgram;
DXShaderProgram            gNoPostTonemapLegacyGammaCorrectProgram;
DXShaderProgram            gDeferredPostGammaCorrectProgram;
DXShaderProgram            gLegacyPostGammaCorrectProgram;
DXShaderProgram            gExposureProgram;
DXShaderProgram            gExposureProgramNoFade;
DXShaderProgram            gLuminanceProgram;
DXShaderProgram            gFXAAProgram[4];
DXShaderProgram            gSMAAEdgeDetectProgram[4];
DXShaderProgram            gSMAABlendWeightsProgram[4];
DXShaderProgram            gSMAANeighborhoodBlendProgram[4];
DXShaderProgram            gCASProgram;
DXShaderProgram            gFSR1RcasProgram;
DXShaderProgram            gFSR1EasuProgram;
DXShaderProgram            gKVEffectProgram[KVFX_COUNT];
DXShaderProgram            gDeferredPostNoDoFProgram;
DXShaderProgram            gKrlvCamDrawFogProgram; // KRLV_TOUCHPOINT: @camdrawmin/@camdrawmax/@camdrawalphamin/@camdrawalphamax/@camdrawcolor
DXShaderProgram            gDeferredPostNoDoFNoiseProgram;
DXShaderProgram            gStereoAnaglyphProgram;
DXShaderProgram            gGreenScreenProgram; // [S24]
DXShaderProgram            gDeferredWLSkyProgram;
DXShaderProgram            gEnvironmentMapProgram;
DXShaderProgram            gDeferredWLCloudProgram;
DXShaderProgram            gDeferredWLSunProgram;
DXShaderProgram            gDeferredWLMoonProgram;
DXShaderProgram            gDeferredStarProgram;
DXShaderProgram            gDeferredStarShootingProgram;
DXShaderProgram            gDeferredSkyLineProgram;
DXShaderProgram            gDeferredGalacticBandProgram;
DXShaderProgram            gDeferredFullbrightShinyProgram;
DXShaderProgram            gHUDFullbrightShinyProgram;
DXShaderProgram            gDeferredSkinnedFullbrightShinyProgram;
DXShaderProgram            gDeferredSkinnedFullbrightProgram;
DXShaderProgram            gDeferredSkinnedFullbrightAlphaMaskProgram;
DXShaderProgram            gDeferredSkinnedFullbrightAlphaMaskAlphaProgram;
DXShaderProgram            gDeferredGenBrdfLutProgram;
DXShaderProgram            gDeferredGenBrdfLutFallbackProgram;
DXShaderProgram            gDeferredBufferVisualProgram;

// Deferred materials shaders
DXShaderProgram            gDeferredMaterialProgram[LLMaterial::SHADER_COUNT*2];
DXShaderProgram            gHUDPBROpaqueProgram;
DXShaderProgram            gPBRGlowProgram;
DXShaderProgram            gPBRGlowSkinnedProgram;
DXShaderProgram            gDeferredPBROpaqueProgram;
DXShaderProgram            gDeferredSkinnedPBROpaqueProgram;
DXShaderProgram            gHUDPBRAlphaProgram;
DXShaderProgram            gDeferredPBRAlphaProgram;
DXShaderProgram            gDeferredSkinnedPBRAlphaProgram;
DXShaderProgram            gDeferredPBRTerrainProgram[TERRAIN_PAINT_TYPE_COUNT];

DXShaderProgram            gGLTFPBRMetallicRoughnessProgram;


// +-------------------------------------------------------------------------+
// | PERMUTATION HELPERS                                                     |
// +-------------------------------------------------------------------------+

//helper for making a rigged variant of a given shader
static bool make_rigged_variant(DXShaderProgram& shader, DXShaderProgram& riggedShader)
{
    riggedShader.mName = llformat("Skinned %s", shader.mName.c_str());
    riggedShader.mFeatures = shader.mFeatures;
    riggedShader.mFeatures.hasObjectSkinning = true;
    riggedShader.mDefines = shader.mDefines;    // NOTE: Must come before addPermutation

    riggedShader.addPermutation("HAS_SKIN", "1");
    riggedShader.mShaderFiles = shader.mShaderFiles;
    riggedShader.mShaderLevel = shader.mShaderLevel;
    riggedShader.mShaderGroup = shader.mShaderGroup;
    riggedShader.mEmissiveInColor0 = shader.mEmissiveInColor0;

    shader.mRiggedVariant = &riggedShader;
    return riggedShader.createShader();
}

static void add_common_permutations(DXShaderProgram* shader)
{
    static LLCachedControl<bool> emissive(gSavedSettings, "RenderEnableEmissiveBuffer", false);

    if (emissive)
    {
        shader->addPermutation("HAS_EMISSIVE", "1");
    }
}


static bool make_gltf_variant(DXShaderProgram& shader, DXShaderProgram& variant, bool alpha_blend, bool rigged, bool unlit, bool multi_uv, bool use_sun_shadow)
{
    variant.mName = shader.mName.c_str();
    variant.mFeatures = shader.mFeatures;
    variant.mShaderFiles = shader.mShaderFiles;
    variant.mShaderLevel = shader.mShaderLevel;
    variant.mShaderGroup = shader.mShaderGroup;

    variant.mDefines = shader.mDefines;    // NOTE: Must come before addPermutation

    U32 node_size = 16 * 3;
    U32 max_nodes = gDXDeviceInfo.mMaxUniformBlockSize / node_size;
    variant.addPermutation("MAX_NODES_PER_GLTF_OBJECT", std::to_string(max_nodes));

    U32 material_size = 16 * 12;
    U32 max_materials = gDXDeviceInfo.mMaxUniformBlockSize / material_size;

    variant.addPermutation("MAX_MATERIALS_PER_GLTF_OBJECT", std::to_string(max_materials));

    U32 max_vec4s = gDXDeviceInfo.mMaxUniformBlockSize / 16;
    variant.addPermutation("MAX_UBO_VEC4S", std::to_string(max_vec4s));

    if (rigged)
    {
        variant.addPermutation("HAS_SKIN", "1");
    }

    if (unlit)
    {
        variant.addPermutation("UNLIT", "1");
    }

    if (multi_uv)
    {
        variant.addPermutation("MULTI_UV", "1");
    }

    if (alpha_blend)
    {
        variant.addPermutation("ALPHA_BLEND", "1");

        variant.mFeatures.calculatesLighting = false;
        variant.mFeatures.hasLighting = false;
        variant.mFeatures.isAlphaLighting = true;
        variant.mFeatures.hasSrgb = true;
        variant.mFeatures.calculatesAtmospherics = true;
        variant.mFeatures.hasAtmospherics = true;
        variant.mFeatures.hasGamma = true;
        variant.mFeatures.hasShadows = use_sun_shadow;
        variant.mFeatures.isDeferred = true; // include deferredUtils
        variant.mFeatures.hasReflectionProbes = true;

        if (use_sun_shadow)
        {
            variant.addPermutation("HAS_SUN_SHADOW", "1");
        }

        bool success = variant.createShader();
        llassert(success);

        // Alpha Shader Hack
        // See: DXRender::syncMatrices()
        variant.mFeatures.calculatesLighting = true;
        variant.mFeatures.hasLighting = true;

        return success;
    }
    else
    {
        return variant.createShader();
    }
}

static bool make_gltf_variants(DXShaderProgram& shader, bool use_sun_shadow)
{
    shader.mGLTFVariants.resize(DXShaderProgram::NUM_GLTF_VARIANTS);

    for (U32 i = 0; i < DXShaderProgram::NUM_GLTF_VARIANTS; ++i)
    {
        bool alpha_blend = i & DXShaderProgram::GLTFVariant::ALPHA_BLEND;
        bool rigged = i & DXShaderProgram::GLTFVariant::RIGGED;
        bool unlit = i & DXShaderProgram::GLTFVariant::UNLIT;
        bool multi_uv = i & DXShaderProgram::GLTFVariant::MULTI_UV;

        if (!make_gltf_variant(shader, shader.mGLTFVariants[i], alpha_blend, rigged, unlit, multi_uv, use_sun_shadow))
        {
            return false;
        }
    }

    return true;
}

#ifdef SHOW_ASSERT
// return true if there are no redundant shaders in the given vector
// also checks for redundant variants
static bool no_redundant_shaders(const std::vector<DXShaderProgram*>& shaders)
{
    std::set<std::string> names;
    for (DXShaderProgram* shader : shaders)
    {
        if (names.find(shader->mName) != names.end())
        {
            LL_WARNS("Shader") << "Redundant shader: " << shader->mName << LL_ENDL;
            return false;
        }
        names.insert(shader->mName);

        if (shader->mRiggedVariant)
        {
            if (names.find(shader->mRiggedVariant->mName) != names.end())
            {
                LL_WARNS("Shader") << "Redundant shader: " << shader->mRiggedVariant->mName << LL_ENDL;
                return false;
            }
            names.insert(shader->mRiggedVariant->mName);
        }
    }
    return true;
}
#endif


// +-------------------------------------------------------------------------+
// | MANAGER LIFETIME                                                        |
// +-------------------------------------------------------------------------+

LLViewerShaderMgr::LLViewerShaderMgr() :
    mShaderLevel(SHADER_COUNT, 0),
    mMaxAvatarShaderLevel(0)
{
}

LLViewerShaderMgr::~LLViewerShaderMgr()
{
    mShaderLevel.clear();
    mShaderList.clear();
}

void LLViewerShaderMgr::finalizeShaderList()
{
    //ONLY shaders that need WL Param management should be added here
    mShaderList.push_back(&gAvatarProgram);
    mShaderList.push_back(&gWaterProgram);
    mShaderList.push_back(&gImpostorProgram);
    mShaderList.push_back(&gObjectBumpProgram);
    mShaderList.push_back(&gObjectAlphaMaskNoColorProgram);
    mShaderList.push_back(&gUnderWaterProgram);
    mShaderList.push_back(&gDeferredSunProgram);
    mShaderList.push_back(&gDeferredSunProbeProgram);
    mShaderList.push_back(&gHazeProgram);
    mShaderList.push_back(&gHazeWaterProgram);
    mShaderList.push_back(&gDeferredSoftenProgram);
    mShaderList.push_back(&gDeferredAlphaProgram);
    mShaderList.push_back(&gHUDAlphaProgram);
    mShaderList.push_back(&gDeferredAlphaImpostorProgram);
    mShaderList.push_back(&gDeferredFullbrightProgram);
    mShaderList.push_back(&gHUDFullbrightProgram);
    mShaderList.push_back(&gDeferredFullbrightAlphaMaskProgram);
    mShaderList.push_back(&gHUDFullbrightAlphaMaskProgram);
    mShaderList.push_back(&gDeferredFullbrightAlphaMaskAlphaProgram);
    mShaderList.push_back(&gHUDFullbrightAlphaMaskAlphaProgram);
    mShaderList.push_back(&gDeferredFullbrightShinyProgram);
    mShaderList.push_back(&gHUDFullbrightShinyProgram);
    mShaderList.push_back(&gDeferredEmissiveProgram);
    mShaderList.push_back(&gDeferredAvatarEyesProgram);
    mShaderList.push_back(&gDeferredAvatarAlphaProgram);
    mShaderList.push_back(&gEnvironmentMapProgram);
    mShaderList.push_back(&gDeferredWLSkyProgram);
    mShaderList.push_back(&gDeferredWLCloudProgram);
    mShaderList.push_back(&gDeferredWLMoonProgram);
    mShaderList.push_back(&gDeferredWLSunProgram);
    mShaderList.push_back(&gDeferredPBRAlphaProgram);
    mShaderList.push_back(&gHUDPBRAlphaProgram);
    mShaderList.push_back(&gDeferredPostTonemapProgram);
    mShaderList.push_back(&gNoPostTonemapProgram);
    mShaderList.push_back(&gDeferredPostTonemapGammaCorrectProgram);
    mShaderList.push_back(&gNoPostTonemapGammaCorrectProgram);
    mShaderList.push_back(&gDeferredPostTonemapLegacyGammaCorrectProgram);
    mShaderList.push_back(&gNoPostTonemapLegacyGammaCorrectProgram);
    mShaderList.push_back(&gDeferredPostGammaCorrectProgram); // for gamma
    mShaderList.push_back(&gLegacyPostGammaCorrectProgram);
    mShaderList.push_back(&gDeferredDiffuseProgram);
    mShaderList.push_back(&gDeferredBumpProgram);
    mShaderList.push_back(&gDeferredPBROpaqueProgram);
    // gHUDPBROpaqueProgram needs its own push_back here like every other Deferred/HUD pair
    // (Alpha, Fullbright, PBRAlpha) - a shader missing from mShaderList never gets
    // LLEnvironment::update()'s per-frame updateShaderUniforms() call (mUniformsDirty), so its
    // WindLight/environment params (gamma, sun/ambient, atmospherics) are never uploaded.
    mShaderList.push_back(&gHUDPBROpaqueProgram);

    if (gSavedSettings.getBOOL("GLTFEnabled"))
    {
        mShaderList.push_back(&gGLTFPBRMetallicRoughnessProgram);
    }

    mShaderList.push_back(&gDeferredAvatarProgram);
    mShaderList.push_back(&gDeferredTerrainProgram);

    for (U32 paint_type = 0; paint_type < TERRAIN_PAINT_TYPE_COUNT; ++paint_type)
    {
        mShaderList.push_back(&gDeferredPBRTerrainProgram[paint_type]);
    }

    mShaderList.push_back(&gDeferredDiffuseAlphaMaskProgram);
    mShaderList.push_back(&gDeferredNonIndexedDiffuseAlphaMaskProgram);
    mShaderList.push_back(&gDeferredTreeProgram);

    // make sure there are no redundancies
    llassert(no_redundant_shaders(mShaderList));
}

// static
LLViewerShaderMgr * LLViewerShaderMgr::instance()
{
    if(NULL == sInstance)
    {
        sInstance = new LLViewerShaderMgr();
    }

    return static_cast<LLViewerShaderMgr*>(sInstance);
}

// static
void LLViewerShaderMgr::releaseInstance()
{
    if (sInstance != NULL)
    {
        delete sInstance;
        sInstance = NULL;
    }
}

// static
void LLViewerShaderMgr::purgeShaderCache()
{
    std::string shader_cache_dir = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "shader_cache");

    if (gDirUtilp->fileExists(shader_cache_dir))
    {
        LL_INFOS("ShaderCache") << "S24: Purging shader cache directory: " << shader_cache_dir << LL_ENDL;

        // Delete all files in the shader_cache directory
        S32 deleted = gDirUtilp->deleteFilesInDir(shader_cache_dir, "*");

        LL_INFOS("ShaderCache") << "S24: Deleted " << deleted << " shader cache files. Shaders will rebuild on next launch." << LL_ENDL;
    }
    else
    {
        LL_INFOS("ShaderCache") << "S24: Shader cache directory not found: " << shader_cache_dir << LL_ENDL;
    }
}

void LLViewerShaderMgr::initAttribsAndUniforms(void)
{
    if (mReservedAttribs.empty())
    {
        DXShaderLibrary::initAttribsAndUniforms();
    }
}


//============================================================================
// Set Levels

S32 LLViewerShaderMgr::getShaderLevel(S32 type)
{
    return mShaderLevel[type];
}

//============================================================================
// Shader Management

void LLViewerShaderMgr::requestDeferredShaderReload()
{
    mDeferredShaderReloadPending = true;
    LL_INFOS("ShaderLoading") << "Shader reload requested, will process on next frame" << LL_ENDL;
}

void LLViewerShaderMgr::processDeferredShaderReload()
{
    if (mDeferredShaderReloadPending)
    {
        mDeferredShaderReloadPending = false;
        LL_INFOS("ShaderLoading") << "Processing deferred shader reload" << LL_ENDL;
        setShaders();
    }
}

// +-------------------------------------------------------------------------+
// | SHADER LOADING                                                          |
// +-------------------------------------------------------------------------+

void LLViewerShaderMgr::setShaders()
{
    //setShaders might be called redundantly by gSavedSettings, so return on reentrance
    static bool reentrance = false;

    if (!gPipeline.mInitialized || !sInitialized || reentrance || sSkipReload)
    {
        return;
    }

    mShaderList.clear();

    if (!gDXDeviceInfo.mHasRequirements)
    {
        // Viewer will show 'hardware requirements' warning later
        LL_INFOS("ShaderLoading") << "Not supported hardware/software" << LL_ENDL;
        return;
    }

    static LLCachedControl<U32> max_texture_index(gSavedSettings, "RenderMaxTextureIndex", 16);

    // when using indexed texture rendering, leave some texture units available for shadow and reflection maps
    static LLCachedControl<S32> reserved_texture_units(gSavedSettings, "RenderReservedTextureIndices", 14);

    DXShaderProgram::sIndexedTextureChannels = 4;
        //llclamp<S32>(max_texture_index, 1, gDXDeviceInfo.mNumTextureImageUnits-reserved_texture_units);

    reentrance = true;

    // S24: a full shader reload (triggered by toggling SSR/Mirrors/HDR/Water/Reflection
    // Probe settings in Preferences) blocks the message pump for real seconds - long enough
    // that Windows paints the "(Not Responding)" ghost overlay, which has led users to
    // conclude the viewer crashed and kill it via Task Manager mid-reload. Reuses the exact
    // same native dialog already proven for this at startup (LLSplashScreenWin32 runs its
    // window on a dedicated thread pumping its own message queue, so it stays visually
    // responsive no matter how long this thread blocks) instead of building a new one.
    // LLSplashScreen::show()/update() are idempotent - if this reload happens to run during
    // actual startup (the splash is already up from llappviewer.cpp), this only updates its
    // message; splashWasAlreadyVisible then makes sure this function's own hide() below
    // doesn't tear down a dialog it didn't show, leaving that to the normal startup flow.
    //
    // S24: the FIRST call (true startup, not a settings-triggered reload) gets its own
    // message - this is the pass where every shader's driver-side DXBC->ISA backend compile
    // happens for the first time this session, which can genuinely stall for a while on a
    // cold GPU vendor shader cache (first run after install/update) with no way for us to
    // speed it up - see memory "BRDF first-run compile hang" 2026-10-31. Telling the user
    // this up front, instead of the generic "Updating graphics settings" wording, is meant
    // to stop them from assuming it crashed and force-quitting mid-compile.
    static bool sFirstSetShadersCall = true;
    bool is_first_call = sFirstSetShadersCall;
    sFirstSetShadersCall = false;

    bool splashWasAlreadyVisible = LLSplashScreen::isVisible();
    LLSplashScreen::update(is_first_call
        ? "Compiling shaders for your graphics hardware - first launch after install or a driver update can take a minute, please wait..."
        : "Updating graphics settings, please wait...");
    struct SplashGuard
    {
        bool mSkipHide;
        explicit SplashGuard(bool skip_hide) : mSkipHide(skip_hide) {}
        ~SplashGuard() { if (!mSkipHide) { LLSplashScreen::hide(); } }
    } splash_guard(splashWasAlreadyVisible);

    LLTimer setShadersTimer;

    initAttribsAndUniforms();
    DXPipeline::releaseDXBuffers(gPipeline);

    unloadShaders();

    DXPipeline::sRenderGlow = gSavedSettings.getBOOL("RenderGlow");
    DXPipeline::RenderAvatarCloth = gSavedSettings.getBOOL("RenderAvatarCloth");

    if (gViewerWindow)
    {
        gViewerWindow->setCursor(UI_CURSOR_WAIT);
    }

    // Shaders
    LL_INFOS("ShaderLoading") << "\n~~~~~~~~~~~~~~~~~~\n Loading Shaders:\n~~~~~~~~~~~~~~~~~~" << LL_ENDL;
    LL_INFOS("ShaderLoading") << llformat("Using GLSL %d.%d", gDXDeviceInfo.mGLSLVersionMajor, gDXDeviceInfo.mGLSLVersionMinor) << LL_ENDL;

    for (S32 i = 0; i < SHADER_COUNT; i++)
    {
        mShaderLevel[i] = 0;
    }
    mMaxAvatarShaderLevel = 0;

    DXVertexBuffer::unbind();

    S32 light_class = 3;
    S32 interface_class = 2;
    S32 env_class = 2;
    S32 obj_class = 2;
    S32 effect_class = 2;
    S32 wl_class = 2;
    S32 water_class = 3;
    S32 deferred_class = 3;

    // Trigger a full rebuild of the fallback skybox / cubemap if we've toggled windlight shaders
    if (!wl_class || (mShaderLevel[SHADER_WINDLIGHT] != wl_class && gSky.mVOSkyp.notNull()))
    {
        gSky.mVOSkyp->forceSkyUpdate();
    }

    // Load lighting shaders
    mShaderLevel[SHADER_LIGHTING] = light_class;
    mShaderLevel[SHADER_INTERFACE] = interface_class;
    mShaderLevel[SHADER_ENVIRONMENT] = env_class;
    mShaderLevel[SHADER_WATER] = water_class;
    mShaderLevel[SHADER_OBJECT] = obj_class;
    mShaderLevel[SHADER_EFFECT] = effect_class;
    mShaderLevel[SHADER_WINDLIGHT] = wl_class;
    mShaderLevel[SHADER_DEFERRED] = deferred_class;

    std::string shader_name = loadBasicShaders();
    if (shader_name.empty())
    {
        LL_INFOS("Shader") << "Loaded basic shaders." << LL_ENDL;
    }
    else
    {
        // "ShaderLoading" and "Shader" need to be logged
        LL_WARNS("Shader") << "Failed loading basic shaders.  Retrying with increased log level..." << LL_ENDL;

        LLError::ELevel lvl = LLError::getDefaultLevel();
        LLError::setDefaultLevel(LLError::LEVEL_DEBUG);
        loadBasicShaders();
        LLError::setDefaultLevel(lvl);
        LL_ERRS() << "Unable to load basic shader " << shader_name << ", verify graphics driver installed and current." << LL_ENDL;
        reentrance = false; // For hygiene only, re-try probably helps nothing
        return;
    }

    gPipeline.mShadersLoaded = true;

    // S24: per-stage timing - this is the diagnostic for the "BRDF compile hang" reports
    // (see memory "BRDF first-run compile hang" 2026-10-31). Each loadShaders*() stage
    // below drives a batch of synchronous, main-thread CreateVertexShader/CreatePixelShader
    // driver calls with zero caching we control (our own disk cache only covers the
    // D3DCompile front-end, not the GPU vendor's backend DXBC->ISA compile - see
    // DXShader::isCacheEligible()'s comment). If a stall is real, these numbers will show
    // whether it's spread across every stage (cold vendor driver cache, expected on a first
    // launch/after a driver update) or concentrated in one, which is the question that
    // actually matters before changing any code here again.
    LLTimer stageTimer;
    bool loaded = loadShadersWater();

    if (loaded)
    {
        LL_WARNS("ShaderLoading") << "Loaded water shaders. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;
    }
    else
    {
        LL_WARNS() << "Failed to load water shaders." << LL_ENDL;
        llassert(loaded);
    }

    if (loaded)
    {
        stageTimer.reset();
        loaded = loadShadersEffects();
        if (loaded)
        {
            LL_WARNS("ShaderLoading") << "Loaded effects shaders. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;
        }
        else
        {
            LL_WARNS() << "Failed to load effects shaders." << LL_ENDL;
            llassert(loaded);
        }
    }

    if (loaded)
    {
        stageTimer.reset();
        loaded = loadShadersInterface();
        if (loaded)
        {
            LL_WARNS("ShaderLoading") << "Loaded interface shaders. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;
        }
        else
        {
            LL_WARNS() << "Failed to load interface shaders." << LL_ENDL;
            llassert(loaded);
        }
    }

    if (loaded)
    {
        // Load max avatar shaders to set the max level
        mShaderLevel[SHADER_AVATAR] = 3;
        mMaxAvatarShaderLevel = 3;

        stageTimer.reset();
        if (loadShadersObject())
        { //hardware skinning is enabled and rigged attachment shaders loaded correctly
            // cloth is a class3 shader
            constexpr S32 avatar_class = 1;

            // Set the actual level
            mShaderLevel[SHADER_AVATAR] = avatar_class;

            LL_WARNS("ShaderLoading") << "Loaded object shaders. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;

            stageTimer.reset();
            loaded = loadShadersAvatar();
            llassert(loaded);
            if (loaded)
            {
                LL_WARNS("ShaderLoading") << "Loaded avatar shaders. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;
            }
        }
        else
        {
            // SHOULD NOT BE POSSIBLE
            // Hardware skinning not possible, neither is deferred rendering,
            // but both are a hard requirement - can't keep going, but prefer
            // an orderly quit (flush settings/cache, clean disconnect) over
            // LL_ERRS()'s abrupt fatal-abort.
            LL_WARNS() << "Failed to load object shaders, cannot continue." << LL_ENDL;
            LLAppViewer::instance()->earlyExitNoNotify();
            return;
        }
    }

    llassert(loaded);
    stageTimer.reset();
    loaded = loaded && loadShadersDeferred();
    llassert(loaded);
    if (loaded)
    {
        LL_WARNS("ShaderLoading") << "Loaded deferred shaders. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;
    }

    if (gViewerWindow)
    {
        gViewerWindow->setCursor(UI_CURSOR_ARROW);
    }
    stageTimer.reset();
    DXPipeline::createDXBuffers(gPipeline);
    LL_WARNS("ShaderLoading") << "DXPipeline::createDXBuffers (incl. BRDF LUT bake/load) done. (" << stageTimer.getElapsedTimeF32() << "s)" << LL_ENDL;

    finalizeShaderList();

    LL_WARNS("ShaderLoading") << "setShaders() total: " << setShadersTimer.getElapsedTimeF32() << "s" << (is_first_call ? " [first call this session]" : "") << LL_ENDL;

    reentrance = false;
}

void LLViewerShaderMgr::unloadShaders()
{
    while (!DXShaderProgram::sInstances.empty())
    {
        DXShaderProgram* shader = *(DXShaderProgram::sInstances.begin());
        shader->unload();
    }

    mShaderLevel[SHADER_LIGHTING] = 0;
    mShaderLevel[SHADER_OBJECT] = 0;
    mShaderLevel[SHADER_AVATAR] = 0;
    mShaderLevel[SHADER_ENVIRONMENT] = 0;
    mShaderLevel[SHADER_WATER] = 0;
    mShaderLevel[SHADER_INTERFACE] = 0;
    mShaderLevel[SHADER_EFFECT] = 0;
    mShaderLevel[SHADER_WINDLIGHT] = 0;

    gPipeline.mShadersLoaded = false;
}

std::string LLViewerShaderMgr::loadBasicShaders()
{
    // Load basic dependency shaders first
    // All of these have to load for any shaders to function

    S32 sum_lights_class = 3;

    S32 hw_tier = LLFeatureManager::getInstance()->getEffectiveShaderTier();
    S32 tier_light_ceiling = (hw_tier <= 1) ? 2 : 3;

    // RenderShaderLightingMaxLevel is still an independent, user-settable escape
    // valve for shader-compiler-bug workarounds; the hardware tier is an
    // additional ceiling on top of it, not a replacement for it.
    S32 max_light_class = gSavedSettings.getS32("RenderShaderLightingMaxLevel");
    sum_lights_class = llclamp(sum_lights_class, 1, llmin(max_light_class, tier_light_ceiling));
    LL_WARNS("ShaderLoading") << "Hardware shader tier " << hw_tier
        << ", lighting ceiling " << tier_light_ceiling
        << ", sum_lights_class " << sum_lights_class << LL_ENDL;

    // Load the Basic Vertex Shaders at the appropriate level.
    // (in order of shader function call depth for reference purposes, deepest level first)

    vector< pair<string, S32> > shaders;
    shaders.push_back( make_pair( "windlight/atmosphericsVarsV.hlsl",       mShaderLevel[SHADER_WINDLIGHT] ) );
    shaders.push_back( make_pair( "windlight/atmosphericsHelpersV.hlsl",    mShaderLevel[SHADER_WINDLIGHT] ) );
    shaders.push_back( make_pair( "lighting/lightFuncV.hlsl",               mShaderLevel[SHADER_LIGHTING] ) );
    shaders.push_back( make_pair( "lighting/sumLightsV.hlsl",               sum_lights_class ) );
    shaders.push_back( make_pair( "lighting/lightV.hlsl",                   mShaderLevel[SHADER_LIGHTING] ) );
    shaders.push_back( make_pair( "lighting/lightFuncSpecularV.hlsl",       mShaderLevel[SHADER_LIGHTING] ) );
    shaders.push_back( make_pair( "lighting/sumLightsSpecularV.hlsl",       sum_lights_class ) );
    shaders.push_back( make_pair( "lighting/lightSpecularV.hlsl",           mShaderLevel[SHADER_LIGHTING] ) );
    shaders.push_back( make_pair( "windlight/atmosphericsFuncs.hlsl",       mShaderLevel[SHADER_WINDLIGHT] ) );
    shaders.push_back( make_pair( "windlight/atmosphericsV.hlsl",           mShaderLevel[SHADER_WINDLIGHT] ) );
    shaders.push_back( make_pair( "environment/srgbF.hlsl",                 1 ) );
    shaders.push_back( make_pair( "avatar/avatarSkinV.hlsl",                1 ) );
    shaders.push_back( make_pair( "avatar/objectSkinV.hlsl",                1 ) );
    shaders.push_back( make_pair( "deferred/textureUtilV.hlsl",             1 ) );
    shaders.push_back( make_pair( "objects/indexedTextureV.hlsl",           1 ) );
    shaders.push_back( make_pair( "objects/nonindexedTextureV.hlsl",        1 ) );

    std::map<std::string, std::string> attribs;
    attribs["MAX_JOINTS_PER_MESH_OBJECT"] =
        std::to_string(LLSkinningUtil::getMaxJointCount());

    static LLCachedControl<bool> emissive(gSavedSettings, "RenderEnableEmissiveBuffer", false);

    if (emissive)
    {
        attribs["HAS_EMISSIVE"] = "1";
    }

    bool ssr = gSavedSettings.getBOOL("RenderScreenSpaceReflections");

    bool mirrors = gSavedSettings.getBOOL("RenderMirrors");

    bool has_reflection_probes = gSavedSettings.getBOOL("RenderReflectionsEnabled");

    S32 probe_level = llclamp(gSavedSettings.getS32("RenderReflectionProbeLevel"), 0, 3);

    S32 shadow_detail            = gSavedSettings.getS32("RenderShadowDetail");

    if (shadow_detail >= 1)
    {
        attribs["SUN_SHADOW"] = "1";

        if (shadow_detail >= 2)
        {
            attribs["SPOT_SHADOW"] = "1";

            // S24: real-time point/omni light shadows - separate opt-in on top of
            // the existing shadow_detail>=2 spotlight gate (not folded in
            // unconditionally - see RenderPointLightShadows' settings.xml comment).
            static LLCachedControl<bool> point_shadows_enabled(gSavedSettings, "RenderPointLightShadows", false);
            if (point_shadows_enabled)
            {
                attribs["POINT_SHADOW"] = "1";
            }
        }
    }

    if (ssr)
    {
        attribs["SSR"] = "1";
    }

    // REFMAP_LEVEL/REF_SAMPLE_COUNT must be defined unconditionally, not only when
    // has_reflection_probes is true: reflectionProbeF.hlsl uses REF_SAMPLE_COUNT as a fixed
    // HLSL array size regardless of that flag, so leaving it undefined is a compile-time gap.
    attribs["REFMAP_LEVEL"] = std::to_string(probe_level);
    S32 ref_sample_count = (hw_tier <= 1) ? 8 : (hw_tier == 2) ? 16 : 32;
    attribs["REF_SAMPLE_COUNT"] = std::to_string(ref_sample_count);

    if (mirrors)
    {
        attribs["HERO_PROBES"] = "1";
    }

    { // PBR terrain
        const S32 mapping = clamp_terrain_mapping(gSavedSettings.getS32("RenderTerrainPBRPlanarSampleCount"));
        attribs["TERRAIN_PLANAR_TEXTURE_SAMPLE_COUNT"] = llformat("%d", mapping);
        const F32 triplanar_factor = gSavedSettings.getF32("RenderTerrainPBRTriplanarBlendFactor");
        attribs["TERRAIN_TRIPLANAR_BLEND_FACTOR"] = llformat("%.2f", triplanar_factor);
        S32 detail = gSavedSettings.getS32("RenderTerrainPBRDetail");
        detail = llclamp(detail, TERRAIN_PBR_DETAIL_MIN, TERRAIN_PBR_DETAIL_MAX);
        attribs["TERRAIN_PBR_DETAIL"] = llformat("%d", detail);
    }

    DXShaderProgram::sGlobalDefines = attribs;

    // We no longer have to bind the shaders to global glhandles, they are automatically added to a map now.
    for (U32 i = 0; i < shaders.size(); i++)
    {
        // vertex stage
        if (loadShaderFile(shaders[i].first, shaders[i].second, DXShaderStage::Vertex, &attribs) == 0)
        {
            LL_WARNS("Shader") << "Failed to load basic vertex shader " << i << ": " << shaders[i].first << LL_ENDL;
            return shaders[i].first;
        }
    }

    // Load the Basic Fragment Shaders at the appropriate level.
    // (in order of shader function call depth for reference purposes, deepest level first)

    shaders.clear();
    S32 ch = 1;

    ch = llmax(DXShaderProgram::sIndexedTextureChannels, 1);


    std::vector<S32> index_channels;
    index_channels.push_back(-1);    shaders.push_back( make_pair( "windlight/atmosphericsVarsF.hlsl",      mShaderLevel[SHADER_WINDLIGHT] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "windlight/atmosphericsHelpersF.hlsl",       mShaderLevel[SHADER_WINDLIGHT] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "windlight/gammaF.hlsl",                 mShaderLevel[SHADER_WINDLIGHT]) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "windlight/atmosphericsFuncs.hlsl",       mShaderLevel[SHADER_WINDLIGHT] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "windlight/atmosphericsF.hlsl",          mShaderLevel[SHADER_WINDLIGHT] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "environment/waterFogF.hlsl",                mShaderLevel[SHADER_WATER] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "environment/srgbF.hlsl",                    mShaderLevel[SHADER_ENVIRONMENT] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/deferredUtil.hlsl",                    1) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/gbufferUtil.hlsl",                    1) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/globalF.hlsl",                          1));
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/shadowUtil.hlsl",                      1) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/aoUtil.hlsl",                          1) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/pbrterrainUtilF.hlsl",                 1) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/tonemapUtilF.hlsl",                    1) );
    // DXShaderLibrary::mFragmentShaderSourceText caches each file's resolved source once, keyed by
    // bare filename, and reuses it regardless of the requesting shader's own class level. Always
    // request the highest tier (3) here so an already-compiled shader needing the higher-tier
    // body is never handed a lower-tier cached text if has_reflection_probes/ssr toggles later.
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/reflectionProbeF.hlsl",                3) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "deferred/screenSpaceReflUtil.hlsl",             3) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "lighting/lightNonIndexedF.hlsl",                    mShaderLevel[SHADER_LIGHTING] ) );
    index_channels.push_back(-1);    shaders.push_back( make_pair( "lighting/lightAlphaMaskNonIndexedF.hlsl",                   mShaderLevel[SHADER_LIGHTING] ) );
    index_channels.push_back(ch);    shaders.push_back( make_pair( "lighting/lightF.hlsl",                  mShaderLevel[SHADER_LIGHTING] ) );
    index_channels.push_back(ch);    shaders.push_back( make_pair( "lighting/lightAlphaMaskF.hlsl",                 mShaderLevel[SHADER_LIGHTING] ) );

    for (U32 i = 0; i < shaders.size(); i++)
    {
        // pixel stage
        if (loadShaderFile(shaders[i].first, shaders[i].second, DXShaderStage::Pixel, &attribs, index_channels[i]) == 0)
        {
            LL_WARNS("Shader") << "Failed to load fragment shader " << shaders[i].first << LL_ENDL;
            return shaders[i].first;
        }
    }

    return std::string();
}

// +-------------------------------------------------------------------------+
// | WATER AND EFFECTS                                                       |
// +-------------------------------------------------------------------------+

bool LLViewerShaderMgr::loadShadersWater()
{
    bool success = true;
    bool terrainWaterSuccess = true;

    bool use_sun_shadow = mShaderLevel[SHADER_DEFERRED] > 1 &&
        gSavedSettings.getS32("RenderShadowDetail") > 0;

    if (mShaderLevel[SHADER_WATER] == 0)
    {
        gWaterProgram.unload();
        gUnderWaterProgram.unload();
        return true;
    }

    if (success)
    {
        // load water shader
        gWaterProgram.mName = "Water Shader";
        gWaterProgram.mFeatures.calculatesAtmospherics = true;
        gWaterProgram.mFeatures.hasAtmospherics = true;
        gWaterProgram.mFeatures.hasGamma = true;
        gWaterProgram.mFeatures.hasSrgb = true;
        gWaterProgram.mFeatures.hasReflectionProbes = true;
        gWaterProgram.mFeatures.hasTonemap = true;
        gWaterProgram.mFeatures.hasShadows = use_sun_shadow;
        gWaterProgram.mShaderFiles.clear();
        gWaterProgram.mShaderFiles.push_back(make_pair("environment/waterV.hlsl", DXShaderStage::Vertex));
        gWaterProgram.mShaderFiles.push_back(make_pair("environment/waterF.hlsl", DXShaderStage::Pixel));
        gWaterProgram.clearPermutations();
        if (DXPipeline::sRenderTransparentWater)
        {
            gWaterProgram.addPermutation("TRANSPARENT_WATER", "1");
        }

        if (use_sun_shadow)
        {
            gWaterProgram.addPermutation("HAS_SUN_SHADOW", "1");
        }

        gWaterProgram.mShaderGroup = DXShaderProgram::SG_WATER;
        gWaterProgram.mShaderLevel = mShaderLevel[SHADER_WATER];
        success = gWaterProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        //load under water vertex shader
        gUnderWaterProgram.mName = "Underwater Shader";
        gUnderWaterProgram.mFeatures.calculatesAtmospherics = true;
        gUnderWaterProgram.mFeatures.hasAtmospherics = true;
        gUnderWaterProgram.mShaderFiles.clear();
        gUnderWaterProgram.mShaderFiles.push_back(make_pair("environment/waterV.hlsl", DXShaderStage::Vertex));
        gUnderWaterProgram.mShaderFiles.push_back(make_pair("environment/underWaterF.hlsl", DXShaderStage::Pixel));
        gUnderWaterProgram.mShaderLevel = mShaderLevel[SHADER_WATER];
        gUnderWaterProgram.mShaderGroup = DXShaderProgram::SG_WATER;
        gUnderWaterProgram.clearPermutations();
        if (DXPipeline::sRenderTransparentWater)
        {
            gUnderWaterProgram.addPermutation("TRANSPARENT_WATER", "1");
        }
        success = gUnderWaterProgram.createShader();
        llassert(success);
    }

    /// Keep track of water shader levels
    if (gWaterProgram.mShaderLevel != mShaderLevel[SHADER_WATER]
        || gUnderWaterProgram.mShaderLevel != mShaderLevel[SHADER_WATER])
    {
        mShaderLevel[SHADER_WATER] = llmin(gWaterProgram.mShaderLevel, gUnderWaterProgram.mShaderLevel);
    }

    if (!success)
    {
        mShaderLevel[SHADER_WATER] = 0;
        return false;
    }

    // if we failed to load the terrain water shaders and we need them (using class2 water),
    // then drop down to class1 water.
    if (mShaderLevel[SHADER_WATER] > 1 && !terrainWaterSuccess)
    {
        mShaderLevel[SHADER_WATER]--;
        return loadShadersWater();
    }

    LLWorld::getInstance()->updateWaterObjects();

    return true;
}

bool LLViewerShaderMgr::loadShadersEffects()
{
    bool success = true;

    if (mShaderLevel[SHADER_EFFECT] == 0)
    {
        gGlowProgram.unload();
        gGlowExtractProgram.unload();
        return true;
    }

    if (success)
    {
        gGlowProgram.mName = "Glow Shader (Post)";
        gGlowProgram.mShaderFiles.clear();
        gGlowProgram.mShaderFiles.push_back(make_pair("effects/glowV.hlsl", DXShaderStage::Vertex));
        gGlowProgram.mShaderFiles.push_back(make_pair("effects/glowF.hlsl", DXShaderStage::Pixel));
        gGlowProgram.mShaderLevel = mShaderLevel[SHADER_EFFECT];
        success = gGlowProgram.createShader();
        if (!success)
        {
            DXPipeline::sRenderGlow = false;
        }
    }

    if (success)
    {
        const bool use_glow_noise = gSavedSettings.getBOOL("RenderGlowNoise");
        const std::string glow_noise_label = use_glow_noise ? " (+Noise)" : "";

        gGlowExtractProgram.mName = llformat("Glow Extract Shader (Post)%s", glow_noise_label.c_str());
        gGlowExtractProgram.mShaderFiles.clear();
        gGlowExtractProgram.mShaderFiles.push_back(make_pair("effects/glowExtractV.hlsl", DXShaderStage::Vertex));
        gGlowExtractProgram.mShaderFiles.push_back(make_pair("effects/glowExtractF.hlsl", DXShaderStage::Pixel));
        gGlowExtractProgram.mShaderLevel = mShaderLevel[SHADER_EFFECT];

        if (use_glow_noise)
        {
            gGlowExtractProgram.addPermutation("HAS_NOISE", "1");
        }

        success = gGlowExtractProgram.createShader();
        if (!success)
        {
            DXPipeline::sRenderGlow = false;
        }
    }

    return success;

}

// +-------------------------------------------------------------------------+
// | DEFERRED                                                                |
// +-------------------------------------------------------------------------+

bool LLViewerShaderMgr::loadShadersDeferred()
{
    bool use_sun_shadow = mShaderLevel[SHADER_DEFERRED] > 1 &&
        gSavedSettings.getS32("RenderShadowDetail") > 0;

    if (mShaderLevel[SHADER_DEFERRED] == 0)
    {
        gDeferredTreeProgram.unload();
        gDeferredTreeShadowProgram.unload();
        gDeferredSkinnedTreeShadowProgram.unload();
        gDeferredDiffuseProgram.unload();
        gDeferredSkinnedDiffuseProgram.unload();
        gDeferredDiffuseAlphaMaskProgram.unload();
        gDeferredSkinnedDiffuseAlphaMaskProgram.unload();
        gDeferredNonIndexedDiffuseAlphaMaskProgram.unload();
        gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.unload();
        gDeferredBumpProgram.unload();
        gDeferredSkinnedBumpProgram.unload();
        gDeferredImpostorProgram.unload();
        gDeferredJellyGhostProgram.unload();
        gDeferredTerrainProgram.unload();
        gDeferredLightProgram.unload();
        for (U32 i = 0; i < LL_DEFERRED_MULTI_LIGHT_COUNT; ++i)
        {
            gDeferredMultiLightProgram[i].unload();
        }
        gDeferredSpotLightProgram.unload();
        gDeferredAlphaProjectorProgram.unload();
        gDeferredMultiSpotLightProgram.unload();
        gDeferredSunProgram.unload();
        gDeferredBlurLightProgram.unload();
        gDeferredTemporalResolveSSAOProgram.unload();
        gDeferredSoftenProgram.unload();
        gDeferredShadowProgram.unload();
        gDeferredSkinnedShadowProgram.unload();
        gDeferredShadowCubeProgram.unload();
        gDeferredShadowAlphaMaskProgram.unload();
        gDeferredSkinnedShadowAlphaMaskProgram.unload();
        gDeferredShadowGLTFAlphaMaskProgram.unload();
        gDeferredSkinnedShadowGLTFAlphaMaskProgram.unload();
        gDeferredShadowFullbrightAlphaMaskProgram.unload();
        gDeferredSkinnedShadowFullbrightAlphaMaskProgram.unload();
        gDeferredAvatarShadowProgram.unload();
        gDeferredAvatarAlphaShadowProgram.unload();
        gDeferredAvatarAlphaMaskShadowProgram.unload();
        gDeferredAvatarProgram.unload();
        gDeferredAvatarAlphaProgram.unload();
        gDeferredAlphaProgram.unload();
        gHUDAlphaProgram.unload();
        gDeferredSkinnedAlphaProgram.unload();
        gDeferredFullbrightProgram.unload();
        gHUDFullbrightProgram.unload();
        gDeferredFullbrightAlphaMaskProgram.unload();
        gHUDFullbrightAlphaMaskProgram.unload();
        gDeferredFullbrightAlphaMaskAlphaProgram.unload();
        gHUDFullbrightAlphaMaskAlphaProgram.unload();
        gDeferredEmissiveProgram.unload();
        gDeferredSkinnedEmissiveProgram.unload();
        gDeferredAvatarEyesProgram.unload();
        gDeferredPostProgram.unload();
        gDeferredCoFProgram.unload();
        gDeferredDoFCombineProgram.unload();
        gExposureProgram.unload();
        gExposureProgramNoFade.unload();
        gLuminanceProgram.unload();
        gDeferredPostGammaCorrectProgram.unload();
        gLegacyPostGammaCorrectProgram.unload();
        gDeferredPostTonemapProgram.unload();
        gNoPostTonemapProgram.unload();
        gDeferredPostTonemapGammaCorrectProgram.unload();
        gNoPostTonemapGammaCorrectProgram.unload();
        gDeferredPostTonemapLegacyGammaCorrectProgram.unload();
        gNoPostTonemapLegacyGammaCorrectProgram.unload();

        for (auto i = 0; i < 4; ++i)
        {
            gFXAAProgram[i].unload();
            gSMAAEdgeDetectProgram[i].unload();
            gSMAABlendWeightsProgram[i].unload();
            gSMAANeighborhoodBlendProgram[i].unload();
        }
        gCASProgram.unload();
        gGreenScreenProgram.unload();
        gFSR1RcasProgram.unload();
        gFSR1EasuProgram.unload();
        for (int i = 0; i < KVFX_COUNT; ++i)
        {
            gKVEffectProgram[i].unload();
        }
        gEnvironmentMapProgram.unload();
        gDeferredWLSkyProgram.unload();
        gDeferredWLCloudProgram.unload();
        gDeferredWLSunProgram.unload();
        gDeferredWLMoonProgram.unload();
        gDeferredStarProgram.unload();
        gDeferredStarShootingProgram.unload();
        gDeferredSkyLineProgram.unload();
        gDeferredGalacticBandProgram.unload();
        gDeferredFullbrightShinyProgram.unload();
        gHUDFullbrightShinyProgram.unload();
        gDeferredSkinnedFullbrightShinyProgram.unload();
        gDeferredSkinnedFullbrightProgram.unload();
        gDeferredSkinnedFullbrightAlphaMaskProgram.unload();
        gDeferredSkinnedFullbrightAlphaMaskAlphaProgram.unload();

        gDeferredHighlightProgram.unload();

        gDeferredGenBrdfLutProgram.unload();
        gDeferredGenBrdfLutFallbackProgram.unload();
        gDeferredBufferVisualProgram.unload();

        for (U32 i = 0; i < LLMaterial::SHADER_COUNT*2; ++i)
        {
            gDeferredMaterialProgram[i].unload();
        }

        gHUDPBROpaqueProgram.unload();
        gPBRGlowProgram.unload();
        gDeferredPBROpaqueProgram.unload();
        gGLTFPBRMetallicRoughnessProgram.unload();
        gDeferredSkinnedPBROpaqueProgram.unload();
        gDeferredPBRAlphaProgram.unload();
        gDeferredSkinnedPBRAlphaProgram.unload();
        for (U32 paint_type = 0; paint_type < TERRAIN_PAINT_TYPE_COUNT; ++paint_type)
        {
            gDeferredPBRTerrainProgram[paint_type].unload();
        }

        return true;
    }

    bool success = true;

    if (success)
    {
        gDeferredHighlightProgram.mName = "Deferred Highlight Shader";
        gDeferredHighlightProgram.mShaderFiles.clear();
        gDeferredHighlightProgram.mShaderFiles.push_back(make_pair("interface/highlightV.hlsl", DXShaderStage::Vertex));
        gDeferredHighlightProgram.mShaderFiles.push_back(make_pair("deferred/highlightF.hlsl", DXShaderStage::Pixel));
        gDeferredHighlightProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        add_common_permutations(&gDeferredHighlightProgram);
        success = gDeferredHighlightProgram.createShader();
    }

    if (success)
    {
        gDeferredDiffuseProgram.mName = "Deferred Diffuse Shader";
        gDeferredDiffuseProgram.mFeatures.hasSrgb = true;
        gDeferredDiffuseProgram.mShaderFiles.clear();
        gDeferredDiffuseProgram.mShaderFiles.push_back(make_pair("deferred/diffuseV.hlsl", DXShaderStage::Vertex));
        gDeferredDiffuseProgram.mShaderFiles.push_back(make_pair("deferred/diffuseIndexedF.hlsl", DXShaderStage::Pixel));
        gDeferredDiffuseProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredDiffuseProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        add_common_permutations(&gDeferredDiffuseProgram);
        success = make_rigged_variant(gDeferredDiffuseProgram, gDeferredSkinnedDiffuseProgram);
        success = success && gDeferredDiffuseProgram.createShader();
    }

    if (success)
    {
        gDeferredDiffuseAlphaMaskProgram.mName = "Deferred Diffuse Alpha Mask Shader";
        gDeferredDiffuseAlphaMaskProgram.mShaderFiles.clear();
        gDeferredDiffuseAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/diffuseV.hlsl", DXShaderStage::Vertex));
        gDeferredDiffuseAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/diffuseAlphaMaskIndexedF.hlsl", DXShaderStage::Pixel));
        gDeferredDiffuseAlphaMaskProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredDiffuseAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        add_common_permutations(&gDeferredDiffuseAlphaMaskProgram);
        success = make_rigged_variant(gDeferredDiffuseAlphaMaskProgram, gDeferredSkinnedDiffuseAlphaMaskProgram);
        success = success && gDeferredDiffuseAlphaMaskProgram.createShader();
    }

    if (success)
    {
        gDeferredNonIndexedDiffuseAlphaMaskProgram.mName = "Deferred Diffuse Non-Indexed Alpha Mask Shader";
        gDeferredNonIndexedDiffuseAlphaMaskProgram.mShaderFiles.clear();
        gDeferredNonIndexedDiffuseAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/diffuseV.hlsl", DXShaderStage::Vertex));
        gDeferredNonIndexedDiffuseAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/diffuseAlphaMaskF.hlsl", DXShaderStage::Pixel));
        gDeferredNonIndexedDiffuseAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        add_common_permutations(&gDeferredNonIndexedDiffuseAlphaMaskProgram);
        success = gDeferredNonIndexedDiffuseAlphaMaskProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.mName = "Deferred Diffuse Non-Indexed Alpha Mask No Color Shader";
        gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.mShaderFiles.clear();
        gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.mShaderFiles.push_back(make_pair("deferred/diffuseNoColorV.hlsl", DXShaderStage::Vertex));
        gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.mShaderFiles.push_back(make_pair("deferred/diffuseAlphaMaskNoColorF.hlsl", DXShaderStage::Pixel));
        gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        add_common_permutations(&gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram);
        success = gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredBumpProgram.mName = "Deferred Bump Shader";
        gDeferredBumpProgram.mShaderFiles.clear();
        gDeferredBumpProgram.mShaderFiles.push_back(make_pair("deferred/bumpV.hlsl", DXShaderStage::Vertex));
        gDeferredBumpProgram.mShaderFiles.push_back(make_pair("deferred/bumpF.hlsl", DXShaderStage::Pixel));
        gDeferredBumpProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        add_common_permutations(&gDeferredBumpProgram);
        success = make_rigged_variant(gDeferredBumpProgram, gDeferredSkinnedBumpProgram);
        success = success && gDeferredBumpProgram.createShader();
        llassert(success);
    }

    gDeferredMaterialProgram[1].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[5].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[9].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[13].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[1+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[5+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[9+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = false;
    gDeferredMaterialProgram[13+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = false;

    // Pending-count + mutex/cv wait for the background D3DCompile() prefetch below to finish
    // before the real sequential compile loop runs; guarded by material_prefetch_mutex per the
    // standard mutate-and-check-predicate-under-the-same-lock idiom, so a plain int suffices.
    int material_prefetch_pending = 0;
    std::mutex material_prefetch_mutex;
    std::condition_variable material_prefetch_cv;
    // S24: audit mode bypasses the bytecode cache, so a warm-up compile would only be thrown away and repeated
    auto material_prefetch_queue = (DXShader::sShaderCacheEnabled && !DXShader::sAuditEnabled) ? LL::WorkQueue::getInstance("DXPool") : nullptr;

    // S24: a permutation whose final source matches one already queued (Material N and Skinned Material N+16 pixel
    // sources are byte-identical) is not queued again; two workers would otherwise compile the same text at once.
    // Warm-up only: the real createShader() loop below still builds every program, so a hash collision costs nothing.
    std::unordered_set<size_t> prefetched_vs;
    std::unordered_set<size_t> prefetched_ps;

    for (U32 i = 0; i < LLMaterial::SHADER_COUNT*2; ++i)
    {
        if (success)
        {
            bool has_skin = i & 0x10;

            if (!has_skin)
            {
                mShaderList.push_back(&gDeferredMaterialProgram[i]);
                gDeferredMaterialProgram[i].mName = llformat("Material Shader %d", i);
            }
            else
            {
                gDeferredMaterialProgram[i].mName = llformat("Skinned Material Shader %d", i);
            }

            U32 alpha_mode = i & 0x3;

            gDeferredMaterialProgram[i].mShaderFiles.clear();
            gDeferredMaterialProgram[i].mShaderFiles.push_back(make_pair("deferred/materialV.hlsl", DXShaderStage::Vertex));
            gDeferredMaterialProgram[i].mShaderFiles.push_back(make_pair("deferred/materialF.hlsl", DXShaderStage::Pixel));
            gDeferredMaterialProgram[i].mShaderLevel = mShaderLevel[SHADER_DEFERRED];

            gDeferredMaterialProgram[i].clearPermutations();

            bool has_normal_map   = (i & 0x8) > 0;
            bool has_specular_map = (i & 0x4) > 0;

            if (has_normal_map)
            {
                gDeferredMaterialProgram[i].addPermutation("HAS_NORMAL_MAP", "1");
            }

            if (has_specular_map)
            {
                gDeferredMaterialProgram[i].addPermutation("HAS_SPECULAR_MAP", "1");
            }

            gDeferredMaterialProgram[i].addPermutation("DIFFUSE_ALPHA_MODE", llformat("%d", alpha_mode));

            if (alpha_mode != 0)
            {
                gDeferredMaterialProgram[i].mFeatures.hasAlphaMask = true;
                gDeferredMaterialProgram[i].addPermutation("HAS_ALPHA_MASK", "1");
            }

            if (use_sun_shadow)
            {
                gDeferredMaterialProgram[i].addPermutation("HAS_SUN_SHADOW", "1");
            }

            add_common_permutations(&gDeferredMaterialProgram[i]);

            gDeferredMaterialProgram[i].mFeatures.hasSrgb = true;
            gDeferredMaterialProgram[i].mFeatures.calculatesAtmospherics = true;
            gDeferredMaterialProgram[i].mFeatures.hasAtmospherics = true;
            gDeferredMaterialProgram[i].mFeatures.hasGamma = true;
            gDeferredMaterialProgram[i].mFeatures.hasShadows = use_sun_shadow;
            gDeferredMaterialProgram[i].mFeatures.hasReflectionProbes = true;

            if (has_skin)
            {
                gDeferredMaterialProgram[i].addPermutation("HAS_SKIN", "1");
                gDeferredMaterialProgram[i].mFeatures.hasObjectSkinning = true;
            }
            else
            {
                gDeferredMaterialProgram[i].mRiggedVariant = &gDeferredMaterialProgram[i + 0x10];
            }

            // Warms the D3DCompile() bytecode disk cache for this permutation on a DXPool worker
            // thread while setup continues on the main thread - purely a speed warm-up, the real
            // createShader() loop below is unchanged either way. buildDXSource() itself stays on
            // the main thread since it touches DXShaderLibrary's shared source-text caches; only the
            // device-touching compile is unsafe to parallelize (see DXShader::prefetchVertexShader()).
            if (material_prefetch_queue && gDeferredMaterialProgram[i].buildDXSource())
            {
                std::string debug_name = gDeferredMaterialProgram[i].mName;
                std::string vs_source = gDeferredMaterialProgram[i].mDXVertexSource;
                std::string ps_source = gDeferredMaterialProgram[i].mDXPixelSource;

                if (!vs_source.empty() && prefetched_vs.insert(std::hash<std::string>{}(vs_source)).second)
                {
                    {
                        std::lock_guard<std::mutex> lk(material_prefetch_mutex);
                        ++material_prefetch_pending;
                    }
                    bool posted = material_prefetch_queue->post(
                        [vs_source, debug_name, &material_prefetch_pending, &material_prefetch_mutex, &material_prefetch_cv]()
                        {
                            DXShader::prefetchVertexShader(vs_source, debug_name);
                            // [S24] signalled under the lock: the waiter owns the condition variable on its stack
                            std::lock_guard<std::mutex> lk(material_prefetch_mutex);
                            --material_prefetch_pending;
                            material_prefetch_cv.notify_one();
                        });
                    if (!posted)
                    {
                        std::lock_guard<std::mutex> lk(material_prefetch_mutex);
                        --material_prefetch_pending;
                    }
                }

                if (!ps_source.empty() && prefetched_ps.insert(std::hash<std::string>{}(ps_source)).second)
                {
                    {
                        std::lock_guard<std::mutex> lk(material_prefetch_mutex);
                        ++material_prefetch_pending;
                    }
                    bool posted = material_prefetch_queue->post(
                        [ps_source, debug_name, &material_prefetch_pending, &material_prefetch_mutex, &material_prefetch_cv]()
                        {
                            DXShader::prefetchPixelShader(ps_source, debug_name);
                            // [S24] signalled under the lock: the waiter owns the condition variable on its stack
                            std::lock_guard<std::mutex> lk(material_prefetch_mutex);
                            --material_prefetch_pending;
                            material_prefetch_cv.notify_one();
                        });
                    if (!posted)
                    {
                        std::lock_guard<std::mutex> lk(material_prefetch_mutex);
                        --material_prefetch_pending;
                    }
                }
            }
        }
    }

    if (material_prefetch_queue)
    {
        std::unique_lock<std::mutex> lk(material_prefetch_mutex);
        material_prefetch_cv.wait(lk, [&material_prefetch_pending] { return material_prefetch_pending == 0; });
    }

    for (U32 i = 0; i < LLMaterial::SHADER_COUNT*2; ++i)
    {
        if (success)
        {
            success = gDeferredMaterialProgram[i].createShader();
            llassert(success);
        }
    }

    gDeferredMaterialProgram[1].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[5].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[9].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[13].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[1+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[5+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[9+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = true;
    gDeferredMaterialProgram[13+LLMaterial::SHADER_COUNT].mFeatures.hasLighting = true;

    if (success)
    {
        gDeferredPBROpaqueProgram.mName = "Deferred PBR Opaque Shader";
        gDeferredPBROpaqueProgram.mFeatures.hasSrgb = true;

        gDeferredPBROpaqueProgram.mShaderFiles.clear();
        gDeferredPBROpaqueProgram.mShaderFiles.push_back(make_pair("deferred/pbropaqueV.hlsl", DXShaderStage::Vertex));
        gDeferredPBROpaqueProgram.mShaderFiles.push_back(make_pair("deferred/pbropaqueF.hlsl", DXShaderStage::Pixel));
        gDeferredPBROpaqueProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredPBROpaqueProgram.clearPermutations();

        add_common_permutations(&gDeferredPBROpaqueProgram);

        success = make_rigged_variant(gDeferredPBROpaqueProgram, gDeferredSkinnedPBROpaqueProgram);
        if (success)
        {
            success = gDeferredPBROpaqueProgram.createShader();
        }
        llassert(success);
    }

    if (gSavedSettings.getBOOL("GLTFEnabled"))
    {
        if (success)
        {
            gGLTFPBRMetallicRoughnessProgram.mName = "GLTF PBR Metallic Roughness Shader";
            gGLTFPBRMetallicRoughnessProgram.mFeatures.hasSrgb = true;

            gGLTFPBRMetallicRoughnessProgram.mShaderFiles.clear();
            gGLTFPBRMetallicRoughnessProgram.mShaderFiles.push_back(make_pair("gltf/pbrmetallicroughnessV.hlsl", DXShaderStage::Vertex));
            gGLTFPBRMetallicRoughnessProgram.mShaderFiles.push_back(make_pair("gltf/pbrmetallicroughnessF.hlsl", DXShaderStage::Pixel));
            gGLTFPBRMetallicRoughnessProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
            gGLTFPBRMetallicRoughnessProgram.clearPermutations();

            add_common_permutations(&gGLTFPBRMetallicRoughnessProgram);

            success = make_gltf_variants(gGLTFPBRMetallicRoughnessProgram, use_sun_shadow);

            //llassert(success);
            if (!success)
            {
                LL_WARNS() << "Failed to create GLTF PBR Metallic Roughness Shader, disabling!" << LL_ENDL;
                gSavedSettings.setBOOL("RenderCanUseGLTFPBROpaqueShaders", false);
                // continue as if this shader never happened
                success = true;
            }
        }
    }

    if (success)
    {
        gPBRGlowProgram.mName = " PBR Glow Shader";
        gPBRGlowProgram.mEmissiveInColor0 = true;
        gPBRGlowProgram.mFeatures.hasSrgb = true;
        gPBRGlowProgram.mShaderFiles.clear();
        gPBRGlowProgram.mShaderFiles.push_back(make_pair("deferred/pbrglowV.hlsl", DXShaderStage::Vertex));
        gPBRGlowProgram.mShaderFiles.push_back(make_pair("deferred/pbrglowF.hlsl", DXShaderStage::Pixel));
        gPBRGlowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gPBRGlowProgram);

        success = make_rigged_variant(gPBRGlowProgram, gPBRGlowSkinnedProgram);
        if (success)
        {
            success = gPBRGlowProgram.createShader();
        }
        llassert(success);
    }

    if (success)
    {
        gHUDPBROpaqueProgram.mName = "HUD PBR Opaque Shader";
        gHUDPBROpaqueProgram.mFeatures.hasSrgb = true;
        gHUDPBROpaqueProgram.mShaderFiles.clear();
        gHUDPBROpaqueProgram.mShaderFiles.push_back(make_pair("deferred/pbropaqueV.hlsl", DXShaderStage::Vertex));
        gHUDPBROpaqueProgram.mShaderFiles.push_back(make_pair("deferred/pbropaqueF.hlsl", DXShaderStage::Pixel));
        gHUDPBROpaqueProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gHUDPBROpaqueProgram.clearPermutations();
        gHUDPBROpaqueProgram.addPermutation("IS_HUD", "1");

        add_common_permutations(&gHUDPBROpaqueProgram);

        success = gHUDPBROpaqueProgram.createShader();

        llassert(success);
    }

    if (success)
    {
        DXShaderProgram* shader = &gDeferredPBRAlphaProgram;
        shader->mName = "Deferred PBR Alpha Shader";

        shader->mFeatures.calculatesLighting = false;
        shader->mFeatures.hasLighting = false;
        shader->mFeatures.isAlphaLighting = true;
        shader->mFeatures.hasSrgb = true;
        shader->mFeatures.calculatesAtmospherics = true;
        shader->mFeatures.hasAtmospherics = true;
        shader->mFeatures.hasGamma = true;
        shader->mFeatures.hasShadows = use_sun_shadow;
        shader->mFeatures.isDeferred = true; // include deferredUtils
        shader->mFeatures.hasReflectionProbes = mShaderLevel[SHADER_DEFERRED];

        shader->mShaderFiles.clear();
        shader->mShaderFiles.push_back(make_pair("deferred/pbralphaV.hlsl", DXShaderStage::Vertex));
        shader->mShaderFiles.push_back(make_pair("deferred/pbralphaF.hlsl", DXShaderStage::Pixel));

        shader->clearPermutations();

        U32 alpha_mode = LLMaterial::DIFFUSE_ALPHA_MODE_BLEND;
        shader->addPermutation("DIFFUSE_ALPHA_MODE", llformat("%d", alpha_mode));
        shader->addPermutation("HAS_NORMAL_MAP", "1");
        shader->addPermutation("HAS_SPECULAR_MAP", "1"); // PBR: Packed: Occlusion, Metal, Roughness
        shader->addPermutation("HAS_EMISSIVE_MAP", "1");
        shader->addPermutation("USE_VERTEX_COLOR", "1");

        add_common_permutations(shader);

        if (use_sun_shadow)
        {
            shader->addPermutation("HAS_SUN_SHADOW", "1");
        }

        shader->mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = make_rigged_variant(*shader, gDeferredSkinnedPBRAlphaProgram);
        if (success)
        {
            success = shader->createShader();
        }
        llassert(success);

        // Alpha Shader Hack
        // See: DXRender::syncMatrices()
        shader->mFeatures.calculatesLighting = true;
        shader->mFeatures.hasLighting = true;

        shader->mRiggedVariant->mFeatures.calculatesLighting = true;
        shader->mRiggedVariant->mFeatures.hasLighting = true;
    }

    if (success)
    {
        DXShaderProgram* shader = &gHUDPBRAlphaProgram;
        shader->mName = "HUD PBR Alpha Shader";

        shader->mFeatures.hasSrgb = true;

        shader->mShaderFiles.clear();
        shader->mShaderFiles.push_back(make_pair("deferred/pbralphaV.hlsl", DXShaderStage::Vertex));
        shader->mShaderFiles.push_back(make_pair("deferred/pbralphaF.hlsl", DXShaderStage::Pixel));

        shader->clearPermutations();

        shader->addPermutation("IS_HUD", "1");

        add_common_permutations(shader);

        shader->mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = shader->createShader();
        llassert(success);
    }

    if (success)
    {
        S32 detail = gSavedSettings.getS32("RenderTerrainPBRDetail");
        detail = llclamp(detail, TERRAIN_PBR_DETAIL_MIN, TERRAIN_PBR_DETAIL_MAX);
        const S32 mapping = clamp_terrain_mapping(gSavedSettings.getS32("RenderTerrainPBRPlanarSampleCount"));
        for (U32 paint_type = 0; paint_type < TERRAIN_PAINT_TYPE_COUNT; ++paint_type)
        {
            DXShaderProgram* shader = &gDeferredPBRTerrainProgram[paint_type];
            shader->mName = llformat("Deferred PBR Terrain Shader %d %s %s",
                    detail,
                    (paint_type == TERRAIN_PAINT_TYPE_PBR_PAINTMAP ? "paintmap" : "heightmap-with-noise"),
                    (mapping == 1 ? "flat" : "triplanar"));
            shader->mFeatures.hasSrgb = true;
            shader->mFeatures.isAlphaLighting = true;
            shader->mFeatures.calculatesAtmospherics = true;
            shader->mFeatures.hasAtmospherics = true;
            shader->mFeatures.hasGamma = true;
            shader->mFeatures.isPBRTerrain = true;

            shader->mShaderFiles.clear();
            shader->mShaderFiles.push_back(make_pair("deferred/pbrterrainV.hlsl", DXShaderStage::Vertex));
            shader->mShaderFiles.push_back(make_pair("deferred/pbrterrainF.hlsl", DXShaderStage::Pixel));
            shader->mShaderLevel = mShaderLevel[SHADER_DEFERRED];
            shader->addPermutation("TERRAIN_PBR_DETAIL", llformat("%d", detail));
            shader->addPermutation("TERRAIN_PAINT_TYPE", llformat("%d", paint_type));
            shader->addPermutation("TERRAIN_PLANAR_TEXTURE_SAMPLE_COUNT", llformat("%d", mapping));

            add_common_permutations(shader);

            success = success && shader->createShader();
            llassert(success);
        }
    }

    if (success)
    {
        gDeferredTreeProgram.mName = "Deferred Tree Shader";
        gDeferredTreeProgram.mShaderFiles.clear();
        gDeferredTreeProgram.mShaderFiles.push_back(make_pair("deferred/treeV.hlsl", DXShaderStage::Vertex));
        gDeferredTreeProgram.mShaderFiles.push_back(make_pair("deferred/treeF.hlsl", DXShaderStage::Pixel));
        gDeferredTreeProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredTreeProgram);

        success = gDeferredTreeProgram.createShader();
    }

    if (success)
    {
        gDeferredTreeShadowProgram.mName = "Deferred Tree Shadow Shader";
        gDeferredTreeShadowProgram.mShaderFiles.clear();
        gDeferredTreeShadowProgram.mShaderFiles.push_back(make_pair("deferred/treeShadowV.hlsl", DXShaderStage::Vertex));
        gDeferredTreeShadowProgram.mShaderFiles.push_back(make_pair("deferred/treeShadowF.hlsl", DXShaderStage::Pixel));
        gDeferredTreeShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredTreeShadowProgram.mRiggedVariant = &gDeferredSkinnedTreeShadowProgram;
        success = gDeferredTreeShadowProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredSkinnedTreeShadowProgram.mName = "Deferred Skinned Tree Shadow Shader";
        gDeferredSkinnedTreeShadowProgram.mShaderFiles.clear();
        gDeferredSkinnedTreeShadowProgram.mFeatures.hasObjectSkinning = true;
        gDeferredSkinnedTreeShadowProgram.mShaderFiles.push_back(make_pair("deferred/treeShadowSkinnedV.hlsl", DXShaderStage::Vertex));
        gDeferredSkinnedTreeShadowProgram.mShaderFiles.push_back(make_pair("deferred/treeShadowF.hlsl", DXShaderStage::Pixel));
        gDeferredSkinnedTreeShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredSkinnedTreeShadowProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredImpostorProgram.mName = "Deferred Impostor Shader";
        gDeferredImpostorProgram.mFeatures.hasSrgb = true;
        gDeferredImpostorProgram.mShaderFiles.clear();
        gDeferredImpostorProgram.mShaderFiles.push_back(make_pair("deferred/impostorV.hlsl", DXShaderStage::Vertex));
        gDeferredImpostorProgram.mShaderFiles.push_back(make_pair("deferred/impostorF.hlsl", DXShaderStage::Pixel));
        gDeferredImpostorProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredImpostorProgram);

        success = gDeferredImpostorProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Jelly-doll ghost: alpha-blended, post-deferred draw of the cached impostor quad.
        // See LLDrawPoolAvatar::renderJellyDollGhosts().
        gDeferredJellyGhostProgram.mName = "Deferred Jelly Ghost Shader";
        gDeferredJellyGhostProgram.mFeatures.hasSrgb = true;
        gDeferredJellyGhostProgram.mShaderFiles.clear();
        gDeferredJellyGhostProgram.mShaderFiles.push_back(make_pair("deferred/jellyGhostV.hlsl", DXShaderStage::Vertex));
        gDeferredJellyGhostProgram.mShaderFiles.push_back(make_pair("deferred/jellyGhostF.hlsl", DXShaderStage::Pixel));
        gDeferredJellyGhostProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredJellyGhostProgram);

        success = gDeferredJellyGhostProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredLightProgram.mName = "Deferred Light Shader";
        gDeferredLightProgram.mFeatures.isDeferred = true;
        gDeferredLightProgram.mFeatures.hasFullGBuffer = true;
        gDeferredLightProgram.mFeatures.hasShadows = true;
        gDeferredLightProgram.mFeatures.hasSrgb = true;

        gDeferredLightProgram.mShaderFiles.clear();
        gDeferredLightProgram.mShaderFiles.push_back(make_pair("deferred/pointLightV.hlsl", DXShaderStage::Vertex));
        gDeferredLightProgram.mShaderFiles.push_back(make_pair("deferred/pointLightF.hlsl", DXShaderStage::Pixel));
        gDeferredLightProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        gDeferredLightProgram.clearPermutations();

        add_common_permutations(&gDeferredLightProgram);

        success = gDeferredLightProgram.createShader();
        llassert(success);
    }

    for (U32 i = 0; i < LL_DEFERRED_MULTI_LIGHT_COUNT; i++)
    {
        if (success)
        {
            gDeferredMultiLightProgram[i].mName = llformat("Deferred MultiLight Shader %d", i);
            gDeferredMultiLightProgram[i].mFeatures.isDeferred = true;
            gDeferredMultiLightProgram[i].mFeatures.hasFullGBuffer = true;
            gDeferredMultiLightProgram[i].mFeatures.hasShadows = true;
            gDeferredMultiLightProgram[i].mFeatures.hasSrgb = true;

            gDeferredMultiLightProgram[i].clearPermutations();
            gDeferredMultiLightProgram[i].mShaderFiles.clear();
            gDeferredMultiLightProgram[i].mShaderFiles.push_back(make_pair("deferred/multiPointLightV.hlsl", DXShaderStage::Vertex));
            gDeferredMultiLightProgram[i].mShaderFiles.push_back(make_pair("deferred/multiPointLightF.hlsl", DXShaderStage::Pixel));
            gDeferredMultiLightProgram[i].mShaderLevel = mShaderLevel[SHADER_DEFERRED];
            gDeferredMultiLightProgram[i].addPermutation("LIGHT_COUNT", llformat("%d", i+1));

            add_common_permutations(&gDeferredMultiLightProgram[i]);

            success = gDeferredMultiLightProgram[i].createShader();
            llassert(success);
        }
    }

    if (success)
    {
        gDeferredSpotLightProgram.mName = "Deferred SpotLight Shader";
        gDeferredSpotLightProgram.mShaderFiles.clear();
        gDeferredSpotLightProgram.mFeatures.hasSrgb = true;
        gDeferredSpotLightProgram.mFeatures.isDeferred = true;
        gDeferredSpotLightProgram.mFeatures.hasFullGBuffer = true;
        gDeferredSpotLightProgram.mFeatures.hasShadows = true;

        gDeferredSpotLightProgram.clearPermutations();
        gDeferredSpotLightProgram.mShaderFiles.push_back(make_pair("deferred/pointLightV.hlsl", DXShaderStage::Vertex));
        gDeferredSpotLightProgram.mShaderFiles.push_back(make_pair("deferred/spotLightF.hlsl", DXShaderStage::Pixel));
        gDeferredSpotLightProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredSpotLightProgram);

        success = gDeferredSpotLightProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredMultiSpotLightProgram.mName = "Deferred MultiSpotLight Shader";
        gDeferredMultiSpotLightProgram.mFeatures.hasSrgb = true;
        gDeferredMultiSpotLightProgram.mFeatures.isDeferred = true;
        gDeferredMultiSpotLightProgram.mFeatures.hasFullGBuffer = true;
        gDeferredMultiSpotLightProgram.mFeatures.hasShadows = true;

        gDeferredMultiSpotLightProgram.clearPermutations();
        gDeferredMultiSpotLightProgram.addPermutation("MULTI_SPOTLIGHT", "1");
        gDeferredMultiSpotLightProgram.mShaderFiles.clear();
        gDeferredMultiSpotLightProgram.mShaderFiles.push_back(make_pair("deferred/multiPointLightV.hlsl", DXShaderStage::Vertex));
        gDeferredMultiSpotLightProgram.mShaderFiles.push_back(make_pair("deferred/spotLightF.hlsl", DXShaderStage::Pixel));
        gDeferredMultiSpotLightProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredMultiSpotLightProgram);

        success = gDeferredMultiSpotLightProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        std::string fragment;
        bool use_ao = gSavedSettings.getBOOL("RenderDeferredSSAO");
        if (use_ao)
        {
            fragment = "deferred/sunLightSSAOF.hlsl";
        }
        else
        {
            fragment = "deferred/sunLightF.hlsl";
        }

        gDeferredSunProgram.mName = "Deferred Sun Shader";
        gDeferredSunProgram.mFeatures.isDeferred    = true;
        gDeferredSunProgram.mFeatures.hasShadows    = true;
        gDeferredSunProgram.mFeatures.hasAmbientOcclusion = use_ao;

        gDeferredSunProgram.mShaderFiles.clear();
        gDeferredSunProgram.mShaderFiles.push_back(make_pair("deferred/sunLightV.hlsl", DXShaderStage::Vertex));
        gDeferredSunProgram.mShaderFiles.push_back(make_pair(fragment, DXShaderStage::Pixel));
        gDeferredSunProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredSunProgram);

        success = gDeferredSunProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredSunProbeProgram.mName = "Deferred Sun Probe Shader";
        gDeferredSunProbeProgram.mFeatures.isDeferred = true;
        gDeferredSunProbeProgram.mFeatures.hasShadows = true;

        gDeferredSunProbeProgram.mShaderFiles.clear();
        gDeferredSunProbeProgram.mShaderFiles.push_back(make_pair("deferred/sunLightV.hlsl", DXShaderStage::Vertex));
        gDeferredSunProbeProgram.mShaderFiles.push_back(make_pair("deferred/sunLightF.hlsl", DXShaderStage::Pixel));
        gDeferredSunProbeProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredSunProbeProgram);

        success = gDeferredSunProbeProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredBlurLightProgram.mName = "Deferred Blur Light Shader";
        gDeferredBlurLightProgram.mFeatures.isDeferred = true;

        gDeferredBlurLightProgram.mShaderFiles.clear();
        gDeferredBlurLightProgram.mShaderFiles.push_back(make_pair("deferred/blurLightV.hlsl", DXShaderStage::Vertex));
        gDeferredBlurLightProgram.mShaderFiles.push_back(make_pair("deferred/blurLightF.hlsl", DXShaderStage::Pixel));
        gDeferredBlurLightProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredBlurLightProgram);

        success = gDeferredBlurLightProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Temporal AO: reprojects and blends last frame's AO history with this frame's
        // spatially-blurred AO to remove screen-locked-noise flicker during camera movement.
        // Reuses blurLightV.hlsl unchanged; see dxpipeline.cpp's renderDeferredLighting().
        gDeferredTemporalResolveSSAOProgram.mName = "Deferred Temporal Resolve SSAO Shader";
        gDeferredTemporalResolveSSAOProgram.mFeatures.isDeferred = true;

        gDeferredTemporalResolveSSAOProgram.mShaderFiles.clear();
        gDeferredTemporalResolveSSAOProgram.mShaderFiles.push_back(make_pair("deferred/blurLightV.hlsl", DXShaderStage::Vertex));
        gDeferredTemporalResolveSSAOProgram.mShaderFiles.push_back(make_pair("deferred/temporalResolveSSAOF.hlsl", DXShaderStage::Pixel));
        gDeferredTemporalResolveSSAOProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredTemporalResolveSSAOProgram);

        success = gDeferredTemporalResolveSSAOProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        for (int i = 0; i < 3 && success; ++i)
        {
            DXShaderProgram* shader = nullptr;
            bool rigged = (i == 1);
            bool hud = (i == 2);

            if (hud)
            {
                shader = &gHUDAlphaProgram;
                shader->mName = "HUD Alpha Shader";
            }
            else if (!rigged)
            {
                shader = &gDeferredAlphaProgram;
                shader->mName = "Deferred Alpha Shader";
                shader->mRiggedVariant = &gDeferredSkinnedAlphaProgram;
            }
            else
            {
                shader = &gDeferredSkinnedAlphaProgram;
                shader->mName = "Skinned Deferred Alpha Shader";
                shader->mFeatures.hasObjectSkinning = true;
            }

            shader->mFeatures.calculatesLighting = false;
            shader->mFeatures.hasLighting = false;
            shader->mFeatures.isAlphaLighting = true;
            shader->mFeatures.hasSrgb = true;
            shader->mFeatures.calculatesAtmospherics = true;
            shader->mFeatures.hasAtmospherics = true;
            shader->mFeatures.hasGamma = true;
            shader->mFeatures.hasShadows = use_sun_shadow;
            shader->mFeatures.hasReflectionProbes = true;
            shader->mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;

            shader->mShaderFiles.clear();
            shader->mShaderFiles.push_back(make_pair("deferred/alphaV.hlsl", DXShaderStage::Vertex));
            shader->mShaderFiles.push_back(make_pair("deferred/alphaF.hlsl", DXShaderStage::Pixel));

            shader->clearPermutations();
            shader->addPermutation("USE_VERTEX_COLOR", "1");
            shader->addPermutation("HAS_ALPHA_MASK", "1");
            shader->addPermutation("USE_INDEXED_TEX", "1");
            if (use_sun_shadow)
            {
                shader->addPermutation("HAS_SUN_SHADOW", "1");
            }

            add_common_permutations(shader);

            if (rigged)
            {
                shader->addPermutation("HAS_SKIN", "1");
            }

            if (hud)
            {
                shader->addPermutation("IS_HUD", "1");
            }

            shader->mShaderLevel = mShaderLevel[SHADER_DEFERRED];

            success = shader->createShader();
            llassert(success);

            // Hack
            shader->mFeatures.calculatesLighting = true;
            shader->mFeatures.hasLighting = true;
        }
    }

    if (success)
    {
        DXShaderProgram* shaders[] = {
            &gDeferredAlphaImpostorProgram,
            &gDeferredSkinnedAlphaImpostorProgram
        };

        for (int i = 0; i < 2 && success; ++i)
        {
            bool rigged = i == 1;
            DXShaderProgram* shader = shaders[i];

            shader->mName = rigged ? "Skinned Deferred Alpha Impostor Shader" : "Deferred Alpha Impostor Shader";

            // Begin Hack
            shader->mFeatures.calculatesLighting = false;
            shader->mFeatures.hasLighting = false;

            shader->mFeatures.hasSrgb = true;
            shader->mFeatures.isAlphaLighting = true;
            shader->mFeatures.hasShadows = use_sun_shadow;
            shader->mFeatures.hasReflectionProbes = true;
            shader->mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;

            shader->mShaderFiles.clear();
            shader->mShaderFiles.push_back(make_pair("deferred/alphaV.hlsl", DXShaderStage::Vertex));
            shader->mShaderFiles.push_back(make_pair("deferred/alphaF.hlsl", DXShaderStage::Pixel));

            shader->clearPermutations();
            shader->addPermutation("USE_INDEXED_TEX", "1");
            shader->addPermutation("FOR_IMPOSTOR", "1");
            shader->addPermutation("HAS_ALPHA_MASK", "1");
            shader->addPermutation("USE_VERTEX_COLOR", "1");
            if (rigged)
            {
                shader->mFeatures.hasObjectSkinning = true;
                shader->addPermutation("HAS_SKIN", "1");
            }

            if (use_sun_shadow)
            {
                shader->addPermutation("HAS_SUN_SHADOW", "1");
            }

            add_common_permutations(shader);

            shader->mRiggedVariant = &gDeferredSkinnedAlphaImpostorProgram;
            shader->mShaderLevel = mShaderLevel[SHADER_DEFERRED];
            if (!rigged)
            {
                shader->mRiggedVariant = shaders[1];
            }
            success = shader->createShader();
            llassert(success);

            // End Hack
            shader->mFeatures.calculatesLighting = true;
            shader->mFeatures.hasLighting = true;
        }
    }

    if (success)
    {
        gDeferredAvatarEyesProgram.mName = "Deferred Avatar Eyes Shader";
        gDeferredAvatarEyesProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredAvatarEyesProgram.mFeatures.hasGamma = true;
        gDeferredAvatarEyesProgram.mFeatures.hasAtmospherics = true;
        gDeferredAvatarEyesProgram.mFeatures.hasSrgb = true;
        gDeferredAvatarEyesProgram.mFeatures.hasShadows = true;

        gDeferredAvatarEyesProgram.mShaderFiles.clear();
        gDeferredAvatarEyesProgram.mShaderFiles.push_back(make_pair("deferred/avatarEyesV.hlsl", DXShaderStage::Vertex));
        gDeferredAvatarEyesProgram.mShaderFiles.push_back(make_pair("deferred/diffuseF.hlsl", DXShaderStage::Pixel));
        gDeferredAvatarEyesProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredAvatarEyesProgram);

        success = gDeferredAvatarEyesProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredFullbrightProgram.mName = "Deferred Fullbright Shader";
        gDeferredFullbrightProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredFullbrightProgram.mFeatures.hasGamma = true;
        gDeferredFullbrightProgram.mFeatures.hasAtmospherics = true;
        gDeferredFullbrightProgram.mFeatures.hasSrgb = true;
        gDeferredFullbrightProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredFullbrightProgram.mShaderFiles.clear();
        gDeferredFullbrightProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightV.hlsl", DXShaderStage::Vertex));
        gDeferredFullbrightProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightF.hlsl", DXShaderStage::Pixel));
        gDeferredFullbrightProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredFullbrightProgram);

        success = make_rigged_variant(gDeferredFullbrightProgram, gDeferredSkinnedFullbrightProgram);
        success = gDeferredFullbrightProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gHUDFullbrightProgram.mName = "HUD Fullbright Shader";
        gHUDFullbrightProgram.mFeatures.calculatesAtmospherics = true;
        gHUDFullbrightProgram.mFeatures.hasGamma = true;
        gHUDFullbrightProgram.mFeatures.hasAtmospherics = true;
        gHUDFullbrightProgram.mFeatures.hasSrgb = true;
        gHUDFullbrightProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gHUDFullbrightProgram.mShaderFiles.clear();
        gHUDFullbrightProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightV.hlsl", DXShaderStage::Vertex));
        gHUDFullbrightProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightF.hlsl", DXShaderStage::Pixel));
        gHUDFullbrightProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gHUDFullbrightProgram.clearPermutations();
        gHUDFullbrightProgram.addPermutation("IS_HUD", "1");

        add_common_permutations(&gHUDFullbrightProgram);

        success = gHUDFullbrightProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredFullbrightAlphaMaskProgram.mName = "Deferred Fullbright Alpha Masking Shader";
        gDeferredFullbrightAlphaMaskProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredFullbrightAlphaMaskProgram.mFeatures.hasGamma = true;
        gDeferredFullbrightAlphaMaskProgram.mFeatures.hasAtmospherics = true;
        gDeferredFullbrightAlphaMaskProgram.mFeatures.hasSrgb = true;
        gDeferredFullbrightAlphaMaskProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredFullbrightAlphaMaskProgram.mShaderFiles.clear();
        gDeferredFullbrightAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightV.hlsl", DXShaderStage::Vertex));
        gDeferredFullbrightAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightF.hlsl", DXShaderStage::Pixel));
        gDeferredFullbrightAlphaMaskProgram.clearPermutations();
        gDeferredFullbrightAlphaMaskProgram.addPermutation("HAS_ALPHA_MASK","1");
        gDeferredFullbrightAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredFullbrightAlphaMaskProgram);

        success = make_rigged_variant(gDeferredFullbrightAlphaMaskProgram, gDeferredSkinnedFullbrightAlphaMaskProgram);
        success = success && gDeferredFullbrightAlphaMaskProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gHUDFullbrightAlphaMaskProgram.mName = "HUD Fullbright Alpha Masking Shader";
        gHUDFullbrightAlphaMaskProgram.mFeatures.calculatesAtmospherics = true;
        gHUDFullbrightAlphaMaskProgram.mFeatures.hasGamma = true;
        gHUDFullbrightAlphaMaskProgram.mFeatures.hasAtmospherics = true;
        gHUDFullbrightAlphaMaskProgram.mFeatures.hasSrgb = true;
        gHUDFullbrightAlphaMaskProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gHUDFullbrightAlphaMaskProgram.mShaderFiles.clear();
        gHUDFullbrightAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightV.hlsl", DXShaderStage::Vertex));
        gHUDFullbrightAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightF.hlsl", DXShaderStage::Pixel));
        gHUDFullbrightAlphaMaskProgram.clearPermutations();
        gHUDFullbrightAlphaMaskProgram.addPermutation("HAS_ALPHA_MASK", "1");
        gHUDFullbrightAlphaMaskProgram.addPermutation("IS_HUD", "1");

        add_common_permutations(&gHUDFullbrightAlphaMaskProgram);

        gHUDFullbrightAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gHUDFullbrightAlphaMaskProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredFullbrightAlphaMaskAlphaProgram.mName = "Deferred Fullbright Alpha Masking Alpha Shader";
        gDeferredFullbrightAlphaMaskAlphaProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredFullbrightAlphaMaskAlphaProgram.mFeatures.hasGamma = true;
        gDeferredFullbrightAlphaMaskAlphaProgram.mFeatures.hasAtmospherics = true;
        gDeferredFullbrightAlphaMaskAlphaProgram.mFeatures.hasSrgb = true;
        gDeferredFullbrightAlphaMaskAlphaProgram.mFeatures.isDeferred = true;
        gDeferredFullbrightAlphaMaskAlphaProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredFullbrightAlphaMaskAlphaProgram.mShaderFiles.clear();
        gDeferredFullbrightAlphaMaskAlphaProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightV.hlsl", DXShaderStage::Vertex));
        gDeferredFullbrightAlphaMaskAlphaProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightF.hlsl", DXShaderStage::Pixel));
        gDeferredFullbrightAlphaMaskAlphaProgram.clearPermutations();
        gDeferredFullbrightAlphaMaskAlphaProgram.addPermutation("HAS_ALPHA_MASK", "1");
        gDeferredFullbrightAlphaMaskAlphaProgram.addPermutation("IS_ALPHA", "1");

        add_common_permutations(&gDeferredFullbrightAlphaMaskAlphaProgram);

        gDeferredFullbrightAlphaMaskAlphaProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = make_rigged_variant(gDeferredFullbrightAlphaMaskAlphaProgram, gDeferredSkinnedFullbrightAlphaMaskAlphaProgram);
        success = success && gDeferredFullbrightAlphaMaskAlphaProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gHUDFullbrightAlphaMaskAlphaProgram.mName = "HUD Fullbright Alpha Masking Alpha Shader";
        gHUDFullbrightAlphaMaskAlphaProgram.mFeatures.calculatesAtmospherics = true;
        gHUDFullbrightAlphaMaskAlphaProgram.mFeatures.hasGamma = true;
        gHUDFullbrightAlphaMaskAlphaProgram.mFeatures.hasAtmospherics = true;
        gHUDFullbrightAlphaMaskAlphaProgram.mFeatures.hasSrgb = true;
        gHUDFullbrightAlphaMaskAlphaProgram.mFeatures.isDeferred = true;
        gHUDFullbrightAlphaMaskAlphaProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gHUDFullbrightAlphaMaskAlphaProgram.mShaderFiles.clear();
        gHUDFullbrightAlphaMaskAlphaProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightV.hlsl", DXShaderStage::Vertex));
        gHUDFullbrightAlphaMaskAlphaProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightF.hlsl", DXShaderStage::Pixel));
        gHUDFullbrightAlphaMaskAlphaProgram.clearPermutations();
        gHUDFullbrightAlphaMaskAlphaProgram.addPermutation("HAS_ALPHA_MASK", "1");
        gHUDFullbrightAlphaMaskAlphaProgram.addPermutation("IS_ALPHA", "1");
        gHUDFullbrightAlphaMaskAlphaProgram.addPermutation("IS_HUD", "1");

        add_common_permutations(&gHUDFullbrightAlphaMaskAlphaProgram);

        gHUDFullbrightAlphaMaskAlphaProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = success && gHUDFullbrightAlphaMaskAlphaProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredFullbrightShinyProgram.mName = "Deferred FullbrightShiny Shader";
        gDeferredFullbrightShinyProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredFullbrightShinyProgram.mFeatures.hasAtmospherics = true;
        gDeferredFullbrightShinyProgram.mFeatures.hasGamma = true;
        gDeferredFullbrightShinyProgram.mFeatures.hasSrgb = true;
        gDeferredFullbrightShinyProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredFullbrightShinyProgram.mShaderFiles.clear();
        gDeferredFullbrightShinyProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightShinyV.hlsl", DXShaderStage::Vertex));
        gDeferredFullbrightShinyProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightShinyF.hlsl", DXShaderStage::Pixel));
        gDeferredFullbrightShinyProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredFullbrightShinyProgram.mFeatures.hasReflectionProbes = true;

        add_common_permutations(&gDeferredFullbrightShinyProgram);

        success = make_rigged_variant(gDeferredFullbrightShinyProgram, gDeferredSkinnedFullbrightShinyProgram);
        success = success && gDeferredFullbrightShinyProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gHUDFullbrightShinyProgram.mName = "HUD FullbrightShiny Shader";
        gHUDFullbrightShinyProgram.mFeatures.calculatesAtmospherics = true;
        gHUDFullbrightShinyProgram.mFeatures.hasAtmospherics = true;
        gHUDFullbrightShinyProgram.mFeatures.hasGamma = true;
        gHUDFullbrightShinyProgram.mFeatures.hasSrgb = true;
        gHUDFullbrightShinyProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gHUDFullbrightShinyProgram.mShaderFiles.clear();
        gHUDFullbrightShinyProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightShinyV.hlsl", DXShaderStage::Vertex));
        gHUDFullbrightShinyProgram.mShaderFiles.push_back(make_pair("deferred/fullbrightShinyF.hlsl", DXShaderStage::Pixel));
        gHUDFullbrightShinyProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gHUDFullbrightShinyProgram.mFeatures.hasReflectionProbes = true;
        gHUDFullbrightShinyProgram.clearPermutations();
        gHUDFullbrightShinyProgram.addPermutation("IS_HUD", "1");

        add_common_permutations(&gHUDFullbrightShinyProgram);

        success = gHUDFullbrightShinyProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredEmissiveProgram.mName = "Deferred Emissive Shader";
        gDeferredEmissiveProgram.mEmissiveInColor0 = true;
        gDeferredEmissiveProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredEmissiveProgram.mFeatures.hasGamma = true;
        gDeferredEmissiveProgram.mFeatures.hasAtmospherics = true;
        gDeferredEmissiveProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;
        gDeferredEmissiveProgram.mShaderFiles.clear();
        gDeferredEmissiveProgram.mShaderFiles.push_back(make_pair("deferred/emissiveV.hlsl", DXShaderStage::Vertex));
        gDeferredEmissiveProgram.mShaderFiles.push_back(make_pair("deferred/emissiveF.hlsl", DXShaderStage::Pixel));
        gDeferredEmissiveProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredEmissiveProgram);

        success = make_rigged_variant(gDeferredEmissiveProgram, gDeferredSkinnedEmissiveProgram);
        success = success && gDeferredEmissiveProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredSoftenProgram.mName = "Deferred Soften Shader";
        gDeferredSoftenProgram.mShaderFiles.clear();
        gDeferredSoftenProgram.mFeatures.hasSrgb = true;
        gDeferredSoftenProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredSoftenProgram.mFeatures.hasAtmospherics = true;
        gDeferredSoftenProgram.mFeatures.hasGamma = true;
        gDeferredSoftenProgram.mFeatures.isDeferred = true;
        gDeferredSoftenProgram.mFeatures.hasFullGBuffer = true;
        gDeferredSoftenProgram.mFeatures.hasShadows = use_sun_shadow;
        gDeferredSoftenProgram.mFeatures.hasReflectionProbes = mShaderLevel[SHADER_DEFERRED] > 2;

        gDeferredSoftenProgram.clearPermutations();
        add_common_permutations(&gDeferredSoftenProgram);
        gDeferredSoftenProgram.mShaderFiles.push_back(make_pair("deferred/softenLightV.hlsl", DXShaderStage::Vertex));
        gDeferredSoftenProgram.mShaderFiles.push_back(make_pair("deferred/softenLightF.hlsl", DXShaderStage::Pixel));

        gDeferredSoftenProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        if (use_sun_shadow)
        {
            gDeferredSoftenProgram.addPermutation("HAS_SUN_SHADOW", "1");
        }

        if (gSavedSettings.getBOOL("RenderDeferredSSAO"))
        { //if using SSAO, take screen space light map into account as if shadows are enabled
            gDeferredSoftenProgram.mShaderLevel = llmax(gDeferredSoftenProgram.mShaderLevel, 2);
            gDeferredSoftenProgram.addPermutation("HAS_SSAO", "1");
        }

        success = gDeferredSoftenProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gHazeProgram.mName = "Haze Shader";
        gHazeProgram.mShaderFiles.clear();
        gHazeProgram.mFeatures.hasSrgb                = true;
        gHazeProgram.mFeatures.calculatesAtmospherics = true;
        gHazeProgram.mFeatures.hasAtmospherics        = true;
        gHazeProgram.mFeatures.hasGamma               = true;
        gHazeProgram.mFeatures.isDeferred             = true;
        gHazeProgram.mFeatures.hasShadows             = use_sun_shadow;
        gHazeProgram.mFeatures.hasReflectionProbes    = mShaderLevel[SHADER_DEFERRED] > 2;

        gHazeProgram.clearPermutations();
        gHazeProgram.mShaderFiles.push_back(make_pair("deferred/softenLightV.hlsl", DXShaderStage::Vertex));
        gHazeProgram.mShaderFiles.push_back(make_pair("deferred/hazeF.hlsl", DXShaderStage::Pixel));

        add_common_permutations(&gHazeProgram);

        gHazeProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        success = gHazeProgram.createShader();
        llassert(success);
    }


    if (success)
    {
        gHazeWaterProgram.mName = "Water Haze Shader";
        gHazeWaterProgram.mShaderFiles.clear();
        gHazeWaterProgram.mShaderGroup           = DXShaderProgram::SG_WATER;
        gHazeWaterProgram.mFeatures.hasSrgb                = true;
        gHazeWaterProgram.mFeatures.calculatesAtmospherics = true;
        gHazeWaterProgram.mFeatures.hasAtmospherics        = true;
        gHazeWaterProgram.mFeatures.hasGamma               = true;
        gHazeWaterProgram.mFeatures.isDeferred             = true;
        gHazeWaterProgram.mFeatures.hasShadows             = use_sun_shadow;
        gHazeWaterProgram.mFeatures.hasReflectionProbes    = mShaderLevel[SHADER_DEFERRED] > 2;

        gHazeWaterProgram.clearPermutations();
        gHazeWaterProgram.mShaderFiles.push_back(make_pair("deferred/waterHazeV.hlsl", DXShaderStage::Vertex));
        gHazeWaterProgram.mShaderFiles.push_back(make_pair("deferred/waterHazeF.hlsl", DXShaderStage::Pixel));

        add_common_permutations(&gHazeWaterProgram);

        gHazeWaterProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        success = gHazeWaterProgram.createShader();
        llassert(success);
    }


    if (success)
    {
        gDeferredShadowProgram.mName = "Deferred Shadow Shader";
        gDeferredShadowProgram.mShaderFiles.clear();
        gDeferredShadowProgram.mShaderFiles.push_back(make_pair("deferred/shadowV.hlsl", DXShaderStage::Vertex));
        gDeferredShadowProgram.mShaderFiles.push_back(make_pair("deferred/shadowF.hlsl", DXShaderStage::Pixel));
        gDeferredShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredShadowProgram.mRiggedVariant = &gDeferredSkinnedShadowProgram;
        success = gDeferredShadowProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredSkinnedShadowProgram.mName = "Deferred Skinned Shadow Shader";
        gDeferredSkinnedShadowProgram.mFeatures.isDeferred = true;
        gDeferredSkinnedShadowProgram.mFeatures.hasShadows = true;
        gDeferredSkinnedShadowProgram.mFeatures.hasObjectSkinning = true;
        gDeferredSkinnedShadowProgram.mShaderFiles.clear();
        gDeferredSkinnedShadowProgram.mShaderFiles.push_back(make_pair("deferred/shadowSkinnedV.hlsl", DXShaderStage::Vertex));
        gDeferredSkinnedShadowProgram.mShaderFiles.push_back(make_pair("deferred/shadowF.hlsl", DXShaderStage::Pixel));
        gDeferredSkinnedShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredSkinnedShadowProgram);

        // gDeferredSkinnedShadowProgram.addPermutation("DEPTH_CLAMP", "1"); // disable depth clamp for now
        success = gDeferredSkinnedShadowProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredShadowCubeProgram.mName = "Deferred Shadow Cube Shader";
        gDeferredShadowCubeProgram.mFeatures.isDeferred = true;
        gDeferredShadowCubeProgram.mFeatures.hasShadows = true;
        gDeferredShadowCubeProgram.mShaderFiles.clear();
        gDeferredShadowCubeProgram.mShaderFiles.push_back(make_pair("deferred/shadowCubeV.hlsl", DXShaderStage::Vertex));
        gDeferredShadowCubeProgram.mShaderFiles.push_back(make_pair("deferred/shadowF.hlsl", DXShaderStage::Pixel));
        // gDeferredShadowCubeProgram.addPermutation("DEPTH_CLAMP", "1");
        gDeferredShadowCubeProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredShadowCubeProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredShadowFullbrightAlphaMaskProgram.mName = "Deferred Shadow Fullbright Alpha Mask Shader";
        gDeferredShadowFullbrightAlphaMaskProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;

        gDeferredShadowFullbrightAlphaMaskProgram.mShaderFiles.clear();
        gDeferredShadowFullbrightAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/shadowAlphaMaskV.hlsl", DXShaderStage::Vertex));
        gDeferredShadowFullbrightAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/shadowAlphaMaskF.hlsl", DXShaderStage::Pixel));

        gDeferredShadowFullbrightAlphaMaskProgram.clearPermutations();
        gDeferredShadowFullbrightAlphaMaskProgram.addPermutation("DEPTH_CLAMP", "1");
        gDeferredShadowFullbrightAlphaMaskProgram.addPermutation("IS_FULLBRIGHT", "1");

        add_common_permutations(&gDeferredShadowFullbrightAlphaMaskProgram);

        gDeferredShadowFullbrightAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = make_rigged_variant(gDeferredShadowFullbrightAlphaMaskProgram, gDeferredSkinnedShadowFullbrightAlphaMaskProgram);
        success = success && gDeferredShadowFullbrightAlphaMaskProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredShadowAlphaMaskProgram.mName = "Deferred Shadow Alpha Mask Shader";
        gDeferredShadowAlphaMaskProgram.mFeatures.mIndexedTextureChannels = DXShaderProgram::sIndexedTextureChannels;

        gDeferredShadowAlphaMaskProgram.mShaderFiles.clear();
        gDeferredShadowAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/shadowAlphaMaskV.hlsl", DXShaderStage::Vertex));
        gDeferredShadowAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/shadowAlphaMaskF.hlsl", DXShaderStage::Pixel));
        gDeferredShadowAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = make_rigged_variant(gDeferredShadowAlphaMaskProgram, gDeferredSkinnedShadowAlphaMaskProgram);
        success = success && gDeferredShadowAlphaMaskProgram.createShader();
        llassert(success);
    }


    if (success)
    {
        gDeferredShadowGLTFAlphaMaskProgram.mName = "Deferred GLTF Shadow Alpha Mask Shader";
        gDeferredShadowGLTFAlphaMaskProgram.mShaderFiles.clear();
        gDeferredShadowGLTFAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/pbrShadowAlphaMaskV.hlsl", DXShaderStage::Vertex));
        gDeferredShadowGLTFAlphaMaskProgram.mShaderFiles.push_back(make_pair("deferred/pbrShadowAlphaMaskF.hlsl", DXShaderStage::Pixel));
        gDeferredShadowGLTFAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredShadowGLTFAlphaMaskProgram.clearPermutations();

        add_common_permutations(&gDeferredShadowGLTFAlphaMaskProgram);

        success = make_rigged_variant(gDeferredShadowGLTFAlphaMaskProgram, gDeferredSkinnedShadowGLTFAlphaMaskProgram);
        success = success && gDeferredShadowGLTFAlphaMaskProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredShadowGLTFAlphaBlendProgram.mName = "Deferred GLTF Shadow Alpha Blend Shader";
        gDeferredShadowGLTFAlphaBlendProgram.mShaderFiles.clear();
        gDeferredShadowGLTFAlphaBlendProgram.mShaderFiles.push_back(make_pair("deferred/pbrShadowAlphaMaskV.hlsl", DXShaderStage::Vertex));
        gDeferredShadowGLTFAlphaBlendProgram.mShaderFiles.push_back(make_pair("deferred/pbrShadowAlphaBlendF.hlsl", DXShaderStage::Pixel));
        gDeferredShadowGLTFAlphaBlendProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredShadowGLTFAlphaBlendProgram.clearPermutations();

        add_common_permutations(&gDeferredShadowGLTFAlphaBlendProgram);

        success = make_rigged_variant(gDeferredShadowGLTFAlphaBlendProgram, gDeferredSkinnedShadowGLTFAlphaBlendProgram);
        success = success && gDeferredShadowGLTFAlphaBlendProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredAvatarShadowProgram.mName = "Deferred Avatar Shadow Shader";
        gDeferredAvatarShadowProgram.mFeatures.hasSkinning = true;

        gDeferredAvatarShadowProgram.mShaderFiles.clear();
        gDeferredAvatarShadowProgram.mShaderFiles.push_back(make_pair("deferred/avatarShadowV.hlsl", DXShaderStage::Vertex));
        gDeferredAvatarShadowProgram.mShaderFiles.push_back(make_pair("deferred/avatarShadowF.hlsl", DXShaderStage::Pixel));
        gDeferredAvatarShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredAvatarShadowProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredAvatarAlphaShadowProgram.mName = "Deferred Avatar Alpha Shadow Shader";
        gDeferredAvatarAlphaShadowProgram.mFeatures.hasSkinning = true;
        gDeferredAvatarAlphaShadowProgram.mShaderFiles.clear();
        gDeferredAvatarAlphaShadowProgram.mShaderFiles.push_back(make_pair("deferred/avatarAlphaShadowV.hlsl", DXShaderStage::Vertex));
        gDeferredAvatarAlphaShadowProgram.mShaderFiles.push_back(make_pair("deferred/avatarAlphaShadowF.hlsl", DXShaderStage::Pixel));
        gDeferredAvatarAlphaShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredAvatarAlphaShadowProgram.createShader();
        llassert(success);
    }
    if (success)
    {
        gDeferredAvatarAlphaMaskShadowProgram.mName = "Deferred Avatar Alpha Mask Shadow Shader";
        gDeferredAvatarAlphaMaskShadowProgram.mFeatures.hasSkinning  = true;
        gDeferredAvatarAlphaMaskShadowProgram.mShaderFiles.clear();
        gDeferredAvatarAlphaMaskShadowProgram.mShaderFiles.push_back(make_pair("deferred/avatarAlphaShadowV.hlsl", DXShaderStage::Vertex));
        gDeferredAvatarAlphaMaskShadowProgram.mShaderFiles.push_back(make_pair("deferred/avatarAlphaMaskShadowF.hlsl", DXShaderStage::Pixel));
        gDeferredAvatarAlphaMaskShadowProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredAvatarAlphaMaskShadowProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredTerrainProgram.mName = "Deferred Terrain Shader";
        gDeferredTerrainProgram.mFeatures.hasSrgb = true;
        gDeferredTerrainProgram.mFeatures.isAlphaLighting = true;
        gDeferredTerrainProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredTerrainProgram.mFeatures.hasAtmospherics = true;
        gDeferredTerrainProgram.mFeatures.hasGamma = true;

        gDeferredTerrainProgram.mShaderFiles.clear();
        gDeferredTerrainProgram.mShaderFiles.push_back(make_pair("deferred/terrainV.hlsl", DXShaderStage::Vertex));
        gDeferredTerrainProgram.mShaderFiles.push_back(make_pair("deferred/terrainF.hlsl", DXShaderStage::Pixel));

        add_common_permutations(&gDeferredTerrainProgram);

        gDeferredTerrainProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredTerrainProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredAvatarProgram.mName = "Deferred Avatar Shader";
        gDeferredAvatarProgram.mFeatures.hasSkinning = true;
        gDeferredAvatarProgram.mShaderFiles.clear();
        gDeferredAvatarProgram.mShaderFiles.push_back(make_pair("deferred/avatarV.hlsl", DXShaderStage::Vertex));
        gDeferredAvatarProgram.mShaderFiles.push_back(make_pair("deferred/avatarF.hlsl", DXShaderStage::Pixel));
        gDeferredAvatarProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        gDeferredAvatarProgram.clearPermutations();
        add_common_permutations(&gDeferredAvatarProgram);
        gDeferredAvatarProgram.addPermutation("AVATAR_CLOTH", DXPipeline::RenderAvatarCloth ? "1" : "0");

        success = gDeferredAvatarProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredAvatarAlphaProgram.mName = "Deferred Avatar Alpha Shader";
        gDeferredAvatarAlphaProgram.mFeatures.hasSkinning = true;
        gDeferredAvatarAlphaProgram.mFeatures.calculatesLighting = false;
        gDeferredAvatarAlphaProgram.mFeatures.hasLighting = false;
        gDeferredAvatarAlphaProgram.mFeatures.isAlphaLighting = true;
        gDeferredAvatarAlphaProgram.mFeatures.hasSrgb = true;
        gDeferredAvatarAlphaProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredAvatarAlphaProgram.mFeatures.hasAtmospherics = true;
        gDeferredAvatarAlphaProgram.mFeatures.hasGamma = true;
        gDeferredAvatarAlphaProgram.mFeatures.isDeferred = true;
        gDeferredAvatarAlphaProgram.mFeatures.hasShadows = true;
        gDeferredAvatarAlphaProgram.mFeatures.hasReflectionProbes = true;

        gDeferredAvatarAlphaProgram.mShaderFiles.clear();
        gDeferredAvatarAlphaProgram.mShaderFiles.push_back(make_pair("deferred/alphaV.hlsl", DXShaderStage::Vertex));
        gDeferredAvatarAlphaProgram.mShaderFiles.push_back(make_pair("deferred/alphaF.hlsl", DXShaderStage::Pixel));

        gDeferredAvatarAlphaProgram.clearPermutations();
        gDeferredAvatarAlphaProgram.addPermutation("USE_DIFFUSE_TEX", "1");
        gDeferredAvatarAlphaProgram.addPermutation("IS_AVATAR_SKIN", "1");
        if (use_sun_shadow)
        {
            gDeferredAvatarAlphaProgram.addPermutation("HAS_SUN_SHADOW", "1");
        }

        gDeferredAvatarAlphaProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

        add_common_permutations(&gDeferredAvatarAlphaProgram);

        success = gDeferredAvatarAlphaProgram.createShader();
        llassert(success);

        gDeferredAvatarAlphaProgram.mFeatures.calculatesLighting = true;
        gDeferredAvatarAlphaProgram.mFeatures.hasLighting = true;
    }

    if (success)
    {
        gExposureProgram.mName = "Exposure";
        gExposureProgram.mFeatures.hasSrgb = true;
        gExposureProgram.mFeatures.isDeferred = true;
        gExposureProgram.mShaderFiles.clear();
        gExposureProgram.clearPermutations();
        gExposureProgram.addPermutation("USE_LAST_EXPOSURE", "1");
        gExposureProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gExposureProgram.mShaderFiles.push_back(make_pair("deferred/exposureF.hlsl", DXShaderStage::Pixel));
        gExposureProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gExposureProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gExposureProgramNoFade.mName = "Exposure (no fade)";
        gExposureProgramNoFade.mFeatures.hasSrgb = true;
        gExposureProgramNoFade.mFeatures.isDeferred = true;
        gExposureProgramNoFade.mShaderFiles.clear();
        gExposureProgramNoFade.clearPermutations();
        gExposureProgramNoFade.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gExposureProgramNoFade.mShaderFiles.push_back(make_pair("deferred/exposureF.hlsl", DXShaderStage::Pixel));
        gExposureProgramNoFade.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gExposureProgramNoFade.createShader();
        llassert(success);
    }

    if (success)
    {
        gLuminanceProgram.mName = "Luminance";
        gLuminanceProgram.mShaderFiles.clear();
        gLuminanceProgram.clearPermutations();
        gLuminanceProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gLuminanceProgram.mShaderFiles.push_back(make_pair("deferred/luminanceF.hlsl", DXShaderStage::Pixel));
        gLuminanceProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gLuminanceProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredPostGammaCorrectProgram.mName = "Deferred Gamma Correction Post Process";
        gDeferredPostGammaCorrectProgram.mFeatures.hasSrgb = true;
        gDeferredPostGammaCorrectProgram.mFeatures.isDeferred = true;
        gDeferredPostGammaCorrectProgram.mShaderFiles.clear();
        gDeferredPostGammaCorrectProgram.clearPermutations();
        gDeferredPostGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredGammaCorrect.hlsl", DXShaderStage::Pixel));
        gDeferredPostGammaCorrectProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostGammaCorrectProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gLegacyPostGammaCorrectProgram.mName = "Legacy Gamma Correction Post Process";
        gLegacyPostGammaCorrectProgram.mFeatures.hasSrgb = true;
        gLegacyPostGammaCorrectProgram.mFeatures.isDeferred = true;
        gLegacyPostGammaCorrectProgram.mShaderFiles.clear();
        gLegacyPostGammaCorrectProgram.clearPermutations();
        gLegacyPostGammaCorrectProgram.addPermutation("LEGACY_GAMMA", "1");
        gLegacyPostGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gLegacyPostGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredGammaCorrect.hlsl", DXShaderStage::Pixel));
        gLegacyPostGammaCorrectProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gLegacyPostGammaCorrectProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredPostTonemapProgram.mName = "Deferred Tonemap Post Process";
        gDeferredPostTonemapProgram.mFeatures.hasSrgb = true;
        gDeferredPostTonemapProgram.mFeatures.isDeferred = true;
        gDeferredPostTonemapProgram.mFeatures.hasTonemap = true;
        gDeferredPostTonemapProgram.mShaderFiles.clear();
        gDeferredPostTonemapProgram.clearPermutations();
        gDeferredPostTonemapProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostTonemapProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredTonemap.hlsl", DXShaderStage::Pixel));
        gDeferredPostTonemapProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostTonemapProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gNoPostTonemapProgram.mName = "No Post Tonemap Post Process";
        gNoPostTonemapProgram.mFeatures.hasSrgb = true;
        gNoPostTonemapProgram.mFeatures.isDeferred = true;
        gNoPostTonemapProgram.mFeatures.hasTonemap = true;
        gNoPostTonemapProgram.mShaderFiles.clear();
        gNoPostTonemapProgram.clearPermutations();
        gNoPostTonemapProgram.addPermutation("NO_POST", "1");
        gNoPostTonemapProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gNoPostTonemapProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredTonemap.hlsl", DXShaderStage::Pixel));
        gNoPostTonemapProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gNoPostTonemapProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredPostTonemapGammaCorrectProgram.mName = "Deferred Tonemap Gamma Post Process";
        gDeferredPostTonemapGammaCorrectProgram.mFeatures.hasSrgb = true;
        gDeferredPostTonemapGammaCorrectProgram.mFeatures.isDeferred = true;
        gDeferredPostTonemapGammaCorrectProgram.mFeatures.hasTonemap = true;
        gDeferredPostTonemapGammaCorrectProgram.mShaderFiles.clear();
        gDeferredPostTonemapGammaCorrectProgram.clearPermutations();
        gDeferredPostTonemapGammaCorrectProgram.addPermutation("GAMMA_CORRECT", "1");
        gDeferredPostTonemapGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostTonemapGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredTonemap.hlsl", DXShaderStage::Pixel));
        gDeferredPostTonemapGammaCorrectProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostTonemapGammaCorrectProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gNoPostTonemapGammaCorrectProgram.mName = "No Post Tonemap Gamma Post Process";
        gNoPostTonemapGammaCorrectProgram.mFeatures.hasSrgb = true;
        gNoPostTonemapGammaCorrectProgram.mFeatures.isDeferred = true;
        gNoPostTonemapGammaCorrectProgram.mFeatures.hasTonemap = true;
        gNoPostTonemapGammaCorrectProgram.mShaderFiles.clear();
        gNoPostTonemapGammaCorrectProgram.clearPermutations();
        gNoPostTonemapGammaCorrectProgram.addPermutation("GAMMA_CORRECT", "1");
        gNoPostTonemapGammaCorrectProgram.addPermutation("NO_POST", "1");
        gNoPostTonemapGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gNoPostTonemapGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredTonemap.hlsl", DXShaderStage::Pixel));
        gNoPostTonemapGammaCorrectProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gNoPostTonemapGammaCorrectProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredPostTonemapLegacyGammaCorrectProgram.mName = "Deferred Tonemap Legacy Gamma Post Process";
        gDeferredPostTonemapLegacyGammaCorrectProgram.mFeatures.hasSrgb = true;
        // S24: was gDeferredPostTonemapProgram (copy-paste typo) - that program already sets its
        // own isDeferred at its own registration above; this line meant to set it on THIS program,
        // leaving it unset here (deferredUtil.hlsl, and therefore depthMap/getDepth(), never
        // attached to this permutation even though it's reachable at runtime via the legacy_gamma
        // branch in DXPipeline::presentDeferredScreen()).
        gDeferredPostTonemapLegacyGammaCorrectProgram.mFeatures.isDeferred = true;
        gDeferredPostTonemapLegacyGammaCorrectProgram.mFeatures.hasTonemap = true;
        gDeferredPostTonemapLegacyGammaCorrectProgram.mShaderFiles.clear();
        gDeferredPostTonemapLegacyGammaCorrectProgram.clearPermutations();
        gDeferredPostTonemapLegacyGammaCorrectProgram.addPermutation("GAMMA_CORRECT", "1");
        gDeferredPostTonemapLegacyGammaCorrectProgram.addPermutation("LEGACY_GAMMA", "1");
        gDeferredPostTonemapLegacyGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostTonemapLegacyGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredTonemap.hlsl", DXShaderStage::Pixel));
        gDeferredPostTonemapLegacyGammaCorrectProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostTonemapLegacyGammaCorrectProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gNoPostTonemapLegacyGammaCorrectProgram.mName = "No Post Tonemap Legacy Gamma Post Process";
        gNoPostTonemapLegacyGammaCorrectProgram.mFeatures.hasSrgb = true;
        gNoPostTonemapLegacyGammaCorrectProgram.mFeatures.isDeferred = true;
        gNoPostTonemapLegacyGammaCorrectProgram.mFeatures.hasTonemap = true;
        gNoPostTonemapLegacyGammaCorrectProgram.mShaderFiles.clear();
        gNoPostTonemapLegacyGammaCorrectProgram.clearPermutations();
        gNoPostTonemapLegacyGammaCorrectProgram.addPermutation("NO_POST", "1");
        gNoPostTonemapLegacyGammaCorrectProgram.addPermutation("GAMMA_CORRECT", "1");
        gNoPostTonemapLegacyGammaCorrectProgram.addPermutation("LEGACY_GAMMA", "1");
        gNoPostTonemapLegacyGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gNoPostTonemapLegacyGammaCorrectProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredTonemap.hlsl", DXShaderStage::Pixel));
        gNoPostTonemapLegacyGammaCorrectProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gNoPostTonemapLegacyGammaCorrectProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        std::vector<std::pair<std::string, std::string>> quality_levels = { {"12", "Low"},
                                                                             {"23", "Medium"},
                                                                             {"28", "High"},
                                                                             {"39", "Ultra"} };
        int i = 0;
        bool failed = false;
        for (const auto& quality_pair : quality_levels)
        {
            if (success)
            {
                gFXAAProgram[i].mName = llformat("FXAA Shader (%s)", quality_pair.second.c_str());
                gFXAAProgram[i].mFeatures.isDeferred = true;
                gFXAAProgram[i].mShaderFiles.clear();
                gFXAAProgram[i].mShaderFiles.push_back(make_pair("deferred/postDeferredV.hlsl", DXShaderStage::Vertex));
                gFXAAProgram[i].mShaderFiles.push_back(make_pair("deferred/fxaaF.hlsl", DXShaderStage::Pixel));

                gFXAAProgram[i].clearPermutations();
                gFXAAProgram[i].addPermutation("FXAA_QUALITY__PRESET", quality_pair.first);
                gFXAAProgram[i].addPermutation("FXAA_GLSL_400", "1");

                gFXAAProgram[i].mShaderLevel = mShaderLevel[SHADER_DEFERRED];
                success = gFXAAProgram[i].createShader();
                // llassert(success);
                if (!success)
                {
                    LL_WARNS() << "Failed to create shader '" << gFXAAProgram[i].mName << "', disabling!" << LL_ENDL;
                    // continue as if this shader never happened
                    failed = true;
                    success = true;
                    break;
                }
            }
            ++i;
        }

        if (failed)
        {
            for (auto i = 0; i < 4; ++i)
            {
                gFXAAProgram[i].unload();
            }
        }
    }

    if (success)
    {
        std::vector<std::pair<std::string, std::string>> quality_levels = { {"SMAA_PRESET_LOW", "Low"},
                                                                             {"SMAA_PRESET_MEDIUM", "Medium"},
                                                                             {"SMAA_PRESET_HIGH", "High"},
                                                                          {"SMAA_PRESET_ULTRA", "Ultra"} };
        int i = 0;
        bool failed = false;
        for (const auto& smaa_pair : quality_levels)
        {
            std::map<std::string, std::string> defines;
            defines.emplace("SMAA_GLSL_4", "1");
            defines.emplace("SMAA_PREDICATION", "0");
            defines.emplace("SMAA_REPROJECTION", "0");
            defines.emplace(smaa_pair.first, "1");

            if (success)
            {
                gSMAAEdgeDetectProgram[i].mName = llformat("SMAA Edge Detection (%s)", smaa_pair.second.c_str());
                gSMAAEdgeDetectProgram[i].mFeatures.isDeferred = true;

                gSMAAEdgeDetectProgram[i].clearPermutations();
                gSMAAEdgeDetectProgram[i].addPermutations(defines);

                gSMAAEdgeDetectProgram[i].mShaderFiles.clear();
                gSMAAEdgeDetectProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAAEdgeDetectF.hlsl", DXShaderStage::Pixel));
                gSMAAEdgeDetectProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAAEdgeDetectV.hlsl", DXShaderStage::Vertex));
                gSMAAEdgeDetectProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAA.hlsl", DXShaderStage::Pixel));
                gSMAAEdgeDetectProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAA.hlsl", DXShaderStage::Vertex));
                gSMAAEdgeDetectProgram[i].mShaderLevel = mShaderLevel[SHADER_DEFERRED];
                success = gSMAAEdgeDetectProgram[i].createShader();
                // llassert(success);
                if (!success)
                {
                    LL_WARNS() << "Failed to create shader '" << gSMAAEdgeDetectProgram[i].mName << "', disabling!" << LL_ENDL;
                    // continue as if this shader never happened
                    failed = true;
                    success = true;
                    break;
                }
            }

            if (success)
            {
                gSMAABlendWeightsProgram[i].mName = llformat("SMAA Blending Weights (%s)", smaa_pair.second.c_str());
                gSMAABlendWeightsProgram[i].mFeatures.isDeferred = true;

                gSMAABlendWeightsProgram[i].clearPermutations();
                gSMAABlendWeightsProgram[i].addPermutations(defines);

                gSMAABlendWeightsProgram[i].mShaderFiles.clear();
                gSMAABlendWeightsProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAABlendWeightsF.hlsl", DXShaderStage::Pixel));
                gSMAABlendWeightsProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAABlendWeightsV.hlsl", DXShaderStage::Vertex));
                gSMAABlendWeightsProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAA.hlsl", DXShaderStage::Pixel));
                gSMAABlendWeightsProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAA.hlsl", DXShaderStage::Vertex));
                gSMAABlendWeightsProgram[i].mShaderLevel = mShaderLevel[SHADER_DEFERRED];
                success = gSMAABlendWeightsProgram[i].createShader();
                // llassert(success);
                if (!success)
                {
                    LL_WARNS() << "Failed to create shader '" << gSMAABlendWeightsProgram[i].mName << "', disabling!" << LL_ENDL;
                    // continue as if this shader never happened
                    failed = true;
                    success = true;
                    break;
                }
            }

            if (success)
            {
                gSMAANeighborhoodBlendProgram[i].mName = llformat("SMAA Neighborhood Blending (%s)", smaa_pair.second.c_str());
                gSMAANeighborhoodBlendProgram[i].mFeatures.isDeferred = true;

                gSMAANeighborhoodBlendProgram[i].clearPermutations();
                gSMAANeighborhoodBlendProgram[i].addPermutations(defines);

                gSMAANeighborhoodBlendProgram[i].mShaderFiles.clear();
                gSMAANeighborhoodBlendProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAANeighborhoodBlendF.hlsl", DXShaderStage::Pixel));
                gSMAANeighborhoodBlendProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAANeighborhoodBlendV.hlsl", DXShaderStage::Vertex));
                gSMAANeighborhoodBlendProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAA.hlsl", DXShaderStage::Pixel));
                gSMAANeighborhoodBlendProgram[i].mShaderFiles.push_back(make_pair("deferred/SMAA.hlsl", DXShaderStage::Vertex));
                gSMAANeighborhoodBlendProgram[i].mShaderLevel = mShaderLevel[SHADER_DEFERRED];
                success = gSMAANeighborhoodBlendProgram[i].createShader();
                // llassert(success);
                if (!success)
                {
                    LL_WARNS() << "Failed to create shader '" << gSMAANeighborhoodBlendProgram[i].mName << "', disabling!" << LL_ENDL;
                    // continue as if this shader never happened
                    failed = true;
                    success = true;
                    break;
                }
            }
            ++i;
        }

        if (failed)
        {
            for (auto i = 0; i < 4; ++i)
            {
                gSMAAEdgeDetectProgram[i].unload();
                gSMAABlendWeightsProgram[i].unload();
                gSMAANeighborhoodBlendProgram[i].unload();
            }
        }
    }

    if (success)
    {
        gCASProgram.mName = "Contrast Adaptive Sharpening Shader";
        gCASProgram.mFeatures.hasSrgb = true;
        gCASProgram.mShaderFiles.clear();
        gCASProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gCASProgram.mShaderFiles.push_back(make_pair("deferred/CASF.hlsl", DXShaderStage::Pixel));
        gCASProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gCASProgram.createShader();
        // llassert(success);
        if (!success)
        {
            LL_WARNS() << "Failed to create shader '" << gCASProgram.mName << "', disabling!" << LL_ENDL;
            // continue as if this shader never happened
            success = true;
        }
    }

    if (success)
    {
        gFSR1RcasProgram.mName = "FSR1 RCAS Sharpening Shader";
        gFSR1RcasProgram.mFeatures.hasSrgb = true;
        gFSR1RcasProgram.mShaderFiles.clear();
        gFSR1RcasProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gFSR1RcasProgram.mShaderFiles.push_back(make_pair("deferred/RCASF.hlsl", DXShaderStage::Pixel));
        gFSR1RcasProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gFSR1RcasProgram.createShader();
        // llassert(success);
        if (!success)
        {
            LL_WARNS() << "Failed to create shader '" << gFSR1RcasProgram.mName << "', disabling!" << LL_ENDL;
            // continue as if this shader never happened
            success = true;
        }
    }

    if (success)
    {
        // Pure spatial resampler - no gamma/tonemap-adjacent logic at all,
        // unlike CAS/FSR1 RCAS, so no legacy-gamma permutation variant.
        gFSR1EasuProgram.mName = "FSR1 EASU Upscale Shader";
        gFSR1EasuProgram.mFeatures.hasSrgb = true;
        gFSR1EasuProgram.mShaderFiles.clear();
        gFSR1EasuProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gFSR1EasuProgram.mShaderFiles.push_back(make_pair("deferred/EASUF.hlsl", DXShaderStage::Pixel));
        gFSR1EasuProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gFSR1EasuProgram.createShader();
        // llassert(success);
        if (!success)
        {
            LL_WARNS() << "Failed to create shader '" << gFSR1EasuProgram.mName << "', disabling!" << LL_ENDL;
            // continue as if this shader never happened
            success = true;
        }
    }

    if (success)
    {
        // KV Effects. Each is a self-contained pixel pass with no deferred helpers; edge glow is one file built three
        // times (KV_EDGE_STAGE). If any of these fails to build, KVEffectsGPU::ready() is false and the frame is handled
        // by the OpenCL chain instead.
        struct KVEffectDef
        {
            const char* name;
            const char* file;
            const char* edge_stage; // KV_EDGE_STAGE for the edge glow passes, else null
        };
        static const KVEffectDef defs[KVFX_COUNT] =
        {
            { "KV Effect Desaturate Shader",  "deferred/kvEffectDesaturateF.hlsl", nullptr },
            { "KV Effect Invert Shader",      "deferred/kvEffectInvertF.hlsl",     nullptr },
            { "KV Effect RGB Control Shader", "deferred/kvEffectRgbControlF.hlsl", nullptr },
            { "KV Effect Cel Shade Shader",   "deferred/kvEffectCelShadeF.hlsl",   nullptr },
            { "KV Effect Vignette Shader",    "deferred/kvEffectVignetteF.hlsl",   nullptr },
            { "KV Effect Night Vision Shader","deferred/kvEffectNightVisionF.hlsl",nullptr },
            { "KV Effect Edge Map Shader",    "deferred/kvEffectEdgeGlowF.hlsl",   "0" },
            { "KV Effect Edge Blur Shader",   "deferred/kvEffectEdgeGlowF.hlsl",   "1" },
            { "KV Effect Edge Glow Shader",   "deferred/kvEffectEdgeGlowF.hlsl",   "2" },
            { "KV Effect Motion Blur Shader", "deferred/kvEffectMotionBlurF.hlsl", nullptr },
        };
        for (int i = 0; i < KVFX_COUNT; ++i)
        {
            DXShaderProgram& program = gKVEffectProgram[i];
            program.mName = defs[i].name;
            program.mShaderFiles.clear();
            program.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
            program.mShaderFiles.push_back(make_pair(defs[i].file, DXShaderStage::Pixel));
            program.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
            program.clearPermutations();
            if (defs[i].edge_stage)
            {
                program.addPermutation("KV_EDGE_STAGE", defs[i].edge_stage);
            }
            if (!program.createShader())
            {
                LL_WARNS() << "Failed to create shader '" << program.mName << "', the OpenCL effect chain will be used" << LL_ENDL;
            }
        }
    }

    if (success)
    {
        gDeferredPostProgram.mName = "Deferred Post Shader";
        gDeferredPostProgram.mFeatures.isDeferred = true;
        gDeferredPostProgram.mShaderFiles.clear();
        gDeferredPostProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredF.hlsl", DXShaderStage::Pixel));
        gDeferredPostProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredCoFProgram.mName = "Deferred CoF Shader";
        gDeferredCoFProgram.mShaderFiles.clear();
        gDeferredCoFProgram.mFeatures.isDeferred = true;
        gDeferredCoFProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredCoFProgram.mShaderFiles.push_back(make_pair("deferred/cofF.hlsl", DXShaderStage::Pixel));
        gDeferredCoFProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredCoFProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredDoFCombineProgram.mName = "Deferred DoFCombine Shader";
        gDeferredDoFCombineProgram.mFeatures.isDeferred = true;
        gDeferredDoFCombineProgram.mShaderFiles.clear();
        gDeferredDoFCombineProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredDoFCombineProgram.mShaderFiles.push_back(make_pair("deferred/dofCombineF.hlsl", DXShaderStage::Pixel));
        gDeferredDoFCombineProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredDoFCombineProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredPostNoDoFProgram.mName = "Deferred Post NoDoF Shader";
        gDeferredPostNoDoFProgram.mFeatures.isDeferred = true;
        gDeferredPostNoDoFProgram.mShaderFiles.clear();
        gDeferredPostNoDoFProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostNoDoFProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoDoFF.hlsl", DXShaderStage::Pixel));
        gDeferredPostNoDoFProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostNoDoFProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredPostNoDoFNoiseProgram.mName = "Deferred Post NoDoF Noise Shader";
        gDeferredPostNoDoFNoiseProgram.mFeatures.isDeferred = true;
        gDeferredPostNoDoFNoiseProgram.mShaderFiles.clear();
        gDeferredPostNoDoFNoiseProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gDeferredPostNoDoFNoiseProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoDoFF.hlsl", DXShaderStage::Pixel));

        gDeferredPostNoDoFNoiseProgram.clearPermutations();
        gDeferredPostNoDoFNoiseProgram.addPermutation("HAS_NOISE", "1");

        gDeferredPostNoDoFNoiseProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredPostNoDoFNoiseProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // KRLV_TOUCHPOINT: @camdrawmin/@camdrawmax/@camdrawalphamin/
        // @camdrawalphamax/@camdrawcolor - see krlv/README.md's Camera
        // section. isDeferred=true for the same reason every other
        // shader in this block sets it: deferredUtil.hlsl's
        // getDepth()/getPositionWithDepth() (see krlvCamDrawFogF.hlsl).
        gKrlvCamDrawFogProgram.mName = "KRLV Cam Draw Fog Shader";
        gKrlvCamDrawFogProgram.mFeatures.isDeferred = true;
        gKrlvCamDrawFogProgram.mShaderFiles.clear();
        gKrlvCamDrawFogProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
        gKrlvCamDrawFogProgram.mShaderFiles.push_back(make_pair("deferred/krlvCamDrawFogF.hlsl", DXShaderStage::Pixel));
        gKrlvCamDrawFogProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gKrlvCamDrawFogProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Final stereo composite. Deliberately not mFeatures.isDeferred=true - self-contained
        // (own t0/s0+t1/s1 eye textures), needs no deferredUtil.hlsl helpers.
        gStereoAnaglyphProgram.mName = "Stereo Anaglyph Composite Shader";
        gStereoAnaglyphProgram.mShaderFiles.clear();
        gStereoAnaglyphProgram.mShaderFiles.push_back(make_pair("deferred/stereoAnaglyphV.hlsl", DXShaderStage::Vertex));
        gStereoAnaglyphProgram.mShaderFiles.push_back(make_pair("deferred/stereoAnaglyphF.hlsl", DXShaderStage::Pixel));

        gStereoAnaglyphProgram.clearPermutations();

        gStereoAnaglyphProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gStereoAnaglyphProgram.createShader();
        llassert(success);
    }

    if (success)
    {   // [S24] not part of the 'success' chain: if it fails to build, the green screen simply stays off
        gGreenScreenProgram.mName = "Green Screen Shader";
        gGreenScreenProgram.mShaderFiles.clear();
        gGreenScreenProgram.mShaderFiles.push_back(make_pair("deferred/stereoAnaglyphV.hlsl", DXShaderStage::Vertex));
        gGreenScreenProgram.mShaderFiles.push_back(make_pair("deferred/greenScreenF.hlsl", DXShaderStage::Pixel));
        gGreenScreenProgram.clearPermutations();
        gGreenScreenProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        if (!gGreenScreenProgram.createShader())
        {
            LL_WARNS() << "Failed to create shader '" << gGreenScreenProgram.mName << "'" << LL_ENDL;
        }
    }

    if (success)
    {
        gEnvironmentMapProgram.mName = "Environment Map Program";
        gEnvironmentMapProgram.mShaderFiles.clear();
        gEnvironmentMapProgram.mFeatures.calculatesAtmospherics = true;
        gEnvironmentMapProgram.mFeatures.hasAtmospherics = true;
        gEnvironmentMapProgram.mFeatures.hasGamma = true;
        gEnvironmentMapProgram.mFeatures.hasSrgb = true;

        gEnvironmentMapProgram.clearPermutations();
        gEnvironmentMapProgram.addPermutation("HAS_HDRI", "1");
        add_common_permutations(&gEnvironmentMapProgram);
        gEnvironmentMapProgram.mShaderFiles.push_back(make_pair("deferred/skyV.hlsl", DXShaderStage::Vertex));
        gEnvironmentMapProgram.mShaderFiles.push_back(make_pair("deferred/skyF.hlsl", DXShaderStage::Pixel));
        gEnvironmentMapProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gEnvironmentMapProgram.mShaderGroup = DXShaderProgram::SG_SKY;

        success = gEnvironmentMapProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredWLSkyProgram.mName = "Deferred Windlight Sky Shader";
        gDeferredWLSkyProgram.mShaderFiles.clear();
        gDeferredWLSkyProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredWLSkyProgram.mFeatures.hasAtmospherics = true;
        gDeferredWLSkyProgram.mFeatures.hasGamma = true;
        gDeferredWLSkyProgram.mFeatures.hasSrgb = true;

        gDeferredWLSkyProgram.mShaderFiles.push_back(make_pair("deferred/skyV.hlsl", DXShaderStage::Vertex));
        gDeferredWLSkyProgram.mShaderFiles.push_back(make_pair("deferred/skyF.hlsl", DXShaderStage::Pixel));
        gDeferredWLSkyProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredWLSkyProgram.mShaderGroup = DXShaderProgram::SG_SKY;

        add_common_permutations(&gDeferredWLSkyProgram);

        success = gDeferredWLSkyProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredWLCloudProgram.mName = "Deferred Windlight Cloud Program";
        gDeferredWLCloudProgram.mShaderFiles.clear();
        gDeferredWLCloudProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredWLCloudProgram.mFeatures.hasAtmospherics = true;
        gDeferredWLCloudProgram.mFeatures.hasGamma = true;
        gDeferredWLCloudProgram.mFeatures.hasSrgb = true;

        gDeferredWLCloudProgram.mShaderFiles.push_back(make_pair("deferred/cloudsV.hlsl", DXShaderStage::Vertex));
        gDeferredWLCloudProgram.mShaderFiles.push_back(make_pair("deferred/cloudsF.hlsl", DXShaderStage::Pixel));
        gDeferredWLCloudProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredWLCloudProgram.mShaderGroup = DXShaderProgram::SG_SKY;
        gDeferredWLCloudProgram.addConstant( DXShaderProgram::SHADER_CONST_CLOUD_MOON_DEPTH ); // SL-14113

        add_common_permutations(&gDeferredWLCloudProgram);

        success = gDeferredWLCloudProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredWLSunProgram.mName = "Deferred Windlight Sun Program";
        gDeferredWLSunProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredWLSunProgram.mFeatures.hasAtmospherics = true;
        gDeferredWLSunProgram.mFeatures.hasGamma = true;
        gDeferredWLSunProgram.mFeatures.hasAtmospherics = true;
        gDeferredWLSunProgram.mFeatures.hasSrgb = true;
        gDeferredWLSunProgram.mShaderFiles.clear();
        gDeferredWLSunProgram.mShaderFiles.push_back(make_pair("deferred/sunDiscV.hlsl", DXShaderStage::Vertex));
        gDeferredWLSunProgram.mShaderFiles.push_back(make_pair("deferred/sunDiscF.hlsl", DXShaderStage::Pixel));
        gDeferredWLSunProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredWLSunProgram.mShaderGroup = DXShaderProgram::SG_SKY;

        add_common_permutations(&gDeferredWLSunProgram);

        success = gDeferredWLSunProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredWLMoonProgram.mName = "Deferred Windlight Moon Program";
        gDeferredWLMoonProgram.mFeatures.calculatesAtmospherics = true;
        gDeferredWLMoonProgram.mFeatures.hasAtmospherics = true;
        gDeferredWLMoonProgram.mFeatures.hasGamma = true;
        gDeferredWLMoonProgram.mFeatures.hasAtmospherics = true;
        gDeferredWLMoonProgram.mFeatures.hasSrgb = true;

        gDeferredWLMoonProgram.mShaderFiles.clear();
        gDeferredWLMoonProgram.mShaderFiles.push_back(make_pair("deferred/moonV.hlsl", DXShaderStage::Vertex));
        gDeferredWLMoonProgram.mShaderFiles.push_back(make_pair("deferred/moonF.hlsl", DXShaderStage::Pixel));
        gDeferredWLMoonProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredWLMoonProgram.mShaderGroup = DXShaderProgram::SG_SKY;
        gDeferredWLMoonProgram.addConstant( DXShaderProgram::SHADER_CONST_CLOUD_MOON_DEPTH ); // SL-14113

        add_common_permutations(&gDeferredWLMoonProgram);

        success = gDeferredWLMoonProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        gDeferredStarProgram.mName = "Deferred Star Program";
        gDeferredStarProgram.mShaderFiles.clear();
        gDeferredStarProgram.mShaderFiles.push_back(make_pair("deferred/starsV.hlsl", DXShaderStage::Vertex));
        gDeferredStarProgram.mShaderFiles.push_back(make_pair("deferred/starsF.hlsl", DXShaderStage::Pixel));
        gDeferredStarProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredStarProgram.mShaderGroup = DXShaderProgram::SG_SKY;
        gDeferredStarProgram.addConstant( DXShaderProgram::SHADER_CONST_STAR_DEPTH ); // SL-14113

        add_common_permutations(&gDeferredStarProgram);

        success = gDeferredStarProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Mirrors gDeferredStarProgram above; see starsShootingV/F.hlsl and LLVOWLSky::drawShootingStars().
        gDeferredStarShootingProgram.mName = "Deferred Shooting Star Program";
        gDeferredStarShootingProgram.mShaderFiles.clear();
        gDeferredStarShootingProgram.mShaderFiles.push_back(make_pair("deferred/starsShootingV.hlsl", DXShaderStage::Vertex));
        gDeferredStarShootingProgram.mShaderFiles.push_back(make_pair("deferred/starsShootingF.hlsl", DXShaderStage::Pixel));
        gDeferredStarShootingProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredStarShootingProgram.mShaderGroup = DXShaderProgram::SG_SKY;

        add_common_permutations(&gDeferredStarShootingProgram);

        success = gDeferredStarShootingProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Minimal flat-vertex-color line shader for sky-dome-distance immediate-mode geometry
        // (constellation connector lines) - see skyLineV.hlsl's comment for why gUIProgram can't
        // be reused here (no far-clip pin, silently clips sky-dome-distance geometry away).
        gDeferredSkyLineProgram.mName = "Deferred Sky Line Program";
        gDeferredSkyLineProgram.mShaderFiles.clear();
        gDeferredSkyLineProgram.mShaderFiles.push_back(make_pair("deferred/skyLineV.hlsl", DXShaderStage::Vertex));
        gDeferredSkyLineProgram.mShaderFiles.push_back(make_pair("deferred/skyLineF.hlsl", DXShaderStage::Pixel));
        gDeferredSkyLineProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredSkyLineProgram.mShaderGroup = DXShaderProgram::SG_SKY;

        add_common_permutations(&gDeferredSkyLineProgram);

        success = gDeferredSkyLineProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Procedural galactic-dust band - see galacticBandV.hlsl's comment.
        gDeferredGalacticBandProgram.mName = "Deferred Galactic Band Program";
        gDeferredGalacticBandProgram.mShaderFiles.clear();
        gDeferredGalacticBandProgram.mShaderFiles.push_back(make_pair("deferred/galacticBandV.hlsl", DXShaderStage::Vertex));
        gDeferredGalacticBandProgram.mShaderFiles.push_back(make_pair("deferred/galacticBandF.hlsl", DXShaderStage::Pixel));
        gDeferredGalacticBandProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gDeferredGalacticBandProgram.mShaderGroup = DXShaderProgram::SG_SKY;

        add_common_permutations(&gDeferredGalacticBandProgram);

        success = gDeferredGalacticBandProgram.createShader();
        llassert(success);
    }

    if (success)
    {
        // Loop-free analytic fallback - see genbrdflutFallbackF.hlsl's comment. Cheap and safe
        // to compile eagerly; the real (1024-sample) gDeferredGenBrdfLutProgram deliberately is
        // NOT compiled here - see loadShaderGenBrdfLut()/bakeBrdfLut() and this same comment
        // below for gPostScreenSpaceReflectionProgram/gDeferredBufferVisualProgram, the same
        // "don't eagerly compile a shader every user pays for but almost none need" pattern.
        gDeferredGenBrdfLutFallbackProgram.mName = "Brdf Gen Fallback Shader";
        gDeferredGenBrdfLutFallbackProgram.mShaderFiles.clear();
        gDeferredGenBrdfLutFallbackProgram.mShaderFiles.push_back(make_pair("deferred/genbrdflutV.hlsl", DXShaderStage::Vertex));
        gDeferredGenBrdfLutFallbackProgram.mShaderFiles.push_back(make_pair("deferred/genbrdflutFallbackF.hlsl", DXShaderStage::Pixel));
        gDeferredGenBrdfLutFallbackProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        success = gDeferredGenBrdfLutFallbackProgram.createShader();
    }

    // gDeferredGenBrdfLutProgram's createShader() call moved out of this eager startup chain -
    // its driver-side ISA compile (1024-sample Monte Carlo loop, sin/cos/sqrt/pow per iteration)
    // stalled startup for every user on some NVIDIA drivers, even though the LUT it generates is
    // a fixed, content-independent function baked to a static asset and loaded instead - see
    // LLPipeline::createLUTBuffers(). Only compiled on demand now, by LLPipeline::bakeBrdfLut()
    // (dev-only, Develop > Rendering > "Bake BRDF LUT") via loadShaderGenBrdfLut() below.

    // gPostScreenSpaceReflectionProgram is never bound/drawn anywhere on either backend (zero
    // .bind()/.isComplete() call sites, only its own creation) and caused a startup hang on its
    // driver-side compile. Simply never compiling it is safe: mName/mShaderFiles are left unset
    // (default-constructed DXShaderProgram, isComplete() stays false, matching "never bound" reality).

    // gDeferredBufferVisualProgram's createShader() call moved out of this eager startup chain -
    // see loadShaderBufferVisualization() below.

    return success;
}

// +-------------------------------------------------------------------------+
// | OBJECT, AVATAR AND INTERFACE                                            |
// +-------------------------------------------------------------------------+

// "Deferred Buffer Visualization Shader" (Develop > Rendering > Buffer Visualization,
// postDeferredVisualizeBuffers.hlsl) is a debug-only feature that was being compiled eagerly
// during loadShadersDeferred()'s mandatory startup chain, where a driver-side compile hang
// (CreatePixelShader(), GPU-vendor-specific) blocked startup for every user, not just those who
// open the debug view. Compiled lazily on first use from LLPipeline::visualizeBuffers() instead.
bool LLViewerShaderMgr::loadShaderBufferVisualization()
{
    gDeferredBufferVisualProgram.mName = "Deferred Buffer Visualization Shader";
    gDeferredBufferVisualProgram.mShaderFiles.clear();
    gDeferredBufferVisualProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredNoTCV.hlsl", DXShaderStage::Vertex));
    gDeferredBufferVisualProgram.mShaderFiles.push_back(make_pair("deferred/postDeferredVisualizeBuffers.hlsl", DXShaderStage::Pixel));
    gDeferredBufferVisualProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

    add_common_permutations(&gDeferredBufferVisualProgram);

    return gDeferredBufferVisualProgram.createShader();
}

// Compiles the real (1024-sample) BRDF LUT generator shader. Lazy - see this function's
// declaration comment and bakeBrdfLut(), its only caller.
bool LLViewerShaderMgr::loadShaderGenBrdfLut()
{
    gDeferredGenBrdfLutProgram.mName = "Brdf Gen Shader";
    gDeferredGenBrdfLutProgram.mShaderFiles.clear();
    gDeferredGenBrdfLutProgram.mShaderFiles.push_back(make_pair("deferred/genbrdflutV.hlsl", DXShaderStage::Vertex));
    gDeferredGenBrdfLutProgram.mShaderFiles.push_back(make_pair("deferred/genbrdflutF.hlsl", DXShaderStage::Pixel));
    gDeferredGenBrdfLutProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];

    return gDeferredGenBrdfLutProgram.createShader();
}

bool LLViewerShaderMgr::loadShadersObject()
{
    bool success = true;

    if (success)
    {
        gObjectBumpProgram.mName = "Bump Shader";
        gObjectBumpProgram.mShaderFiles.clear();
        gObjectBumpProgram.mShaderFiles.push_back(make_pair("objects/bumpV.hlsl", DXShaderStage::Vertex));
        gObjectBumpProgram.mShaderFiles.push_back(make_pair("objects/bumpF.hlsl", DXShaderStage::Pixel));
        gObjectBumpProgram.mShaderLevel = mShaderLevel[SHADER_OBJECT];
        success = make_rigged_variant(gObjectBumpProgram, gSkinnedObjectBumpProgram);
        success = success && gObjectBumpProgram.createShader();
        if (success)
        { //dxdrawpoolbump assumes "texture0" has channel 0 and "texture1" has channel 1
            DXShaderProgram* shader[] = { &gObjectBumpProgram, &gSkinnedObjectBumpProgram };
            for (int i = 0; i < 2; ++i)
            {
                shader[i]->bind();
                shader[i]->uniform1i(sTexture0, 0);
                shader[i]->uniform1i(sTexture1, 1);
                shader[i]->unbind();
            }
        }
    }

    if (success)
    {
        gObjectAlphaMaskNoColorProgram.mName = "No color alpha mask Shader";
        gObjectAlphaMaskNoColorProgram.mFeatures.calculatesLighting = true;
        gObjectAlphaMaskNoColorProgram.mFeatures.calculatesAtmospherics = true;
        gObjectAlphaMaskNoColorProgram.mFeatures.hasGamma = true;
        gObjectAlphaMaskNoColorProgram.mFeatures.hasAtmospherics = true;
        gObjectAlphaMaskNoColorProgram.mFeatures.hasLighting = true;
        gObjectAlphaMaskNoColorProgram.mFeatures.hasAlphaMask = true;
        gObjectAlphaMaskNoColorProgram.mShaderFiles.clear();
        gObjectAlphaMaskNoColorProgram.mShaderFiles.push_back(make_pair("objects/simpleNoColorV.hlsl", DXShaderStage::Vertex));
        gObjectAlphaMaskNoColorProgram.mShaderFiles.push_back(make_pair("objects/simpleF.hlsl", DXShaderStage::Pixel));
        gObjectAlphaMaskNoColorProgram.mShaderLevel = mShaderLevel[SHADER_OBJECT];
        success = gObjectAlphaMaskNoColorProgram.createShader();
    }

    if (success)
    {
        gImpostorProgram.mName = "Impostor Shader";
        gImpostorProgram.mFeatures.hasSrgb = true;
        gImpostorProgram.mShaderFiles.clear();
        gImpostorProgram.mShaderFiles.push_back(make_pair("objects/impostorV.hlsl", DXShaderStage::Vertex));
        gImpostorProgram.mShaderFiles.push_back(make_pair("objects/impostorF.hlsl", DXShaderStage::Pixel));
        gImpostorProgram.mShaderLevel = mShaderLevel[SHADER_OBJECT];
        success = gImpostorProgram.createShader();
    }

    if (success)
    {
        gObjectPreviewProgram.mName = "Object Preview Shader";
        gObjectPreviewProgram.mShaderFiles.clear();
        gObjectPreviewProgram.mShaderFiles.push_back(make_pair("objects/previewV.hlsl", DXShaderStage::Vertex));
        gObjectPreviewProgram.mShaderFiles.push_back(make_pair("objects/previewF.hlsl", DXShaderStage::Pixel));
        gObjectPreviewProgram.mShaderLevel = mShaderLevel[SHADER_OBJECT];
        success = make_rigged_variant(gObjectPreviewProgram, gSkinnedObjectPreviewProgram);
        success = gObjectPreviewProgram.createShader();
        gObjectPreviewProgram.mFeatures.hasLighting = true;
        gSkinnedObjectPreviewProgram.mFeatures.hasLighting = true;
    }

    if (success)
    {
        gPhysicsPreviewProgram.mName = "Preview Physics Shader";
        gPhysicsPreviewProgram.mFeatures.calculatesLighting = false;
        gPhysicsPreviewProgram.mFeatures.calculatesAtmospherics = false;
        gPhysicsPreviewProgram.mFeatures.hasGamma = false;
        gPhysicsPreviewProgram.mFeatures.hasAtmospherics = false;
        gPhysicsPreviewProgram.mFeatures.hasLighting = false;
        gPhysicsPreviewProgram.mShaderFiles.clear();
        gPhysicsPreviewProgram.mShaderFiles.push_back(make_pair("objects/previewPhysicsV.hlsl", DXShaderStage::Vertex));
        gPhysicsPreviewProgram.mShaderFiles.push_back(make_pair("objects/previewPhysicsF.hlsl", DXShaderStage::Pixel));
        gPhysicsPreviewProgram.mShaderLevel = mShaderLevel[SHADER_OBJECT];
        success = gPhysicsPreviewProgram.createShader();
        gPhysicsPreviewProgram.mFeatures.hasLighting = false;
    }

    if (!success)
    {
        mShaderLevel[SHADER_OBJECT] = 0;
        return false;
    }

    return true;
}

bool LLViewerShaderMgr::loadShadersAvatar()
{
#if 1 // DEPRECATED -- forward rendering is deprecated
    bool success = true;
    if (success)
    {
        gAvatarProgram.mName = "Avatar Shader";
        gAvatarProgram.mFeatures.hasSkinning = true;
        gAvatarProgram.mFeatures.calculatesAtmospherics = true;
        gAvatarProgram.mFeatures.calculatesLighting = true;
        gAvatarProgram.mFeatures.hasGamma = true;
        gAvatarProgram.mFeatures.hasAtmospherics = true;
        gAvatarProgram.mFeatures.hasLighting = true;
        gAvatarProgram.mFeatures.hasAlphaMask = true;
        gAvatarProgram.mShaderFiles.clear();
        gAvatarProgram.mShaderFiles.push_back(make_pair("avatar/avatarV.hlsl", DXShaderStage::Vertex));
        gAvatarProgram.mShaderFiles.push_back(make_pair("avatar/avatarF.hlsl", DXShaderStage::Pixel));
        gAvatarProgram.mShaderLevel = mShaderLevel[SHADER_AVATAR];
        success = gAvatarProgram.createShader();

        /// Keep track of avatar levels
        if (gAvatarProgram.mShaderLevel != mShaderLevel[SHADER_AVATAR])
        {
            mMaxAvatarShaderLevel = mShaderLevel[SHADER_AVATAR] = gAvatarProgram.mShaderLevel;
        }
    }

    if( !success )
    {
        // This isn't supposed to fail, otherwise defferred shaders would have failed.
        // Is only used for avatar previews (like LLVisualParamHint)
        mShaderLevel[SHADER_AVATAR] = 0;
        mMaxAvatarShaderLevel = 0;
        LL_WARNS() << "Failed to create avatar shader!" << LL_ENDL;
        return false;
    }
#endif
    return true;
}

bool LLViewerShaderMgr::loadShadersInterface()
{
    bool success = true;

    if (success)
    {
        gHighlightProgram.mName = "Highlight Shader";
        gHighlightProgram.mShaderFiles.clear();
        gHighlightProgram.mShaderFiles.push_back(make_pair("interface/highlightV.hlsl", DXShaderStage::Vertex));
        gHighlightProgram.mShaderFiles.push_back(make_pair("interface/highlightF.hlsl", DXShaderStage::Pixel));
        gHighlightProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = make_rigged_variant(gHighlightProgram, gSkinnedHighlightProgram);
        success = success && gHighlightProgram.createShader();
    }

    if (success)
    {
        gHighlightNormalProgram.mName = "Highlight Normals Shader";
        gHighlightNormalProgram.mShaderFiles.clear();
        gHighlightNormalProgram.mShaderFiles.push_back(make_pair("interface/highlightNormV.hlsl", DXShaderStage::Vertex));
        gHighlightNormalProgram.mShaderFiles.push_back(make_pair("interface/highlightF.hlsl", DXShaderStage::Pixel));
        gHighlightNormalProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gHighlightNormalProgram.createShader();
    }

    if (success)
    {
        gHighlightSpecularProgram.mName = "Highlight Spec Shader";
        gHighlightSpecularProgram.mShaderFiles.clear();
        gHighlightSpecularProgram.mShaderFiles.push_back(make_pair("interface/highlightSpecV.hlsl", DXShaderStage::Vertex));
        gHighlightSpecularProgram.mShaderFiles.push_back(make_pair("interface/highlightF.hlsl", DXShaderStage::Pixel));
        gHighlightSpecularProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gHighlightSpecularProgram.createShader();
    }

    if (success)
    {
        gUIProgram.mName = "UI Shader";
        gUIProgram.mShaderFiles.clear();
        gUIProgram.mShaderFiles.push_back(make_pair("interface/uiV.hlsl", DXShaderStage::Vertex));
        gUIProgram.mShaderFiles.push_back(make_pair("interface/uiF.hlsl", DXShaderStage::Pixel));
        gUIProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gUIProgram.createShader();
    }

    if (success)
    {
        // [S24] drawn controls; if it fails to build they keep the skin's pictures, so it does not fail the set
        gKVShapeProgram.mName = "UI Shape Shader";
        gKVShapeProgram.mShaderFiles.clear();
        gKVShapeProgram.mShaderFiles.push_back(make_pair("interface/kvshapeV.hlsl", DXShaderStage::Vertex));
        gKVShapeProgram.mShaderFiles.push_back(make_pair("interface/kvshapeF.hlsl", DXShaderStage::Pixel));
        gKVShapeProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        gKVShapeProgram.createShader();

        gKVFrameProgram.mName = "UI Window Frame Shader";
        gKVFrameProgram.mShaderFiles.clear();
        gKVFrameProgram.mShaderFiles.push_back(make_pair("interface/kvshapeV.hlsl", DXShaderStage::Vertex));
        gKVFrameProgram.mShaderFiles.push_back(make_pair("interface/kvframeF.hlsl", DXShaderStage::Pixel));
        gKVFrameProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        gKVFrameProgram.createShader();
    }

    if (success)
    {
        // S24: uiHueShiftF.hlsl variant - see shaders/DXShaderProgram.h's own comment on
        // gUIHueShiftProgram for why this is a separate program from gUIProgram.
        gUIHueShiftProgram.mName = "UI Hue Shift Shader";
        gUIHueShiftProgram.mShaderFiles.clear();
        gUIHueShiftProgram.mShaderFiles.push_back(make_pair("interface/uiV.hlsl", DXShaderStage::Vertex));
        gUIHueShiftProgram.mShaderFiles.push_back(make_pair("interface/uiHueShiftF.hlsl", DXShaderStage::Pixel));
        gUIHueShiftProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gUIHueShiftProgram.createShader();
    }

    if (success)
    {
        gPathfindingProgram.mName = "Pathfinding Shader";
        gPathfindingProgram.mShaderFiles.clear();
        gPathfindingProgram.mShaderFiles.push_back(make_pair("interface/pathfindingV.hlsl", DXShaderStage::Vertex));
        gPathfindingProgram.mShaderFiles.push_back(make_pair("interface/pathfindingF.hlsl", DXShaderStage::Pixel));
        gPathfindingProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gPathfindingProgram.createShader();
    }

    if (success)
    {
        gPathfindingNoNormalsProgram.mName = "PathfindingNoNormals Shader";
        gPathfindingNoNormalsProgram.mShaderFiles.clear();
        gPathfindingNoNormalsProgram.mShaderFiles.push_back(make_pair("interface/pathfindingNoNormalV.hlsl", DXShaderStage::Vertex));
        gPathfindingNoNormalsProgram.mShaderFiles.push_back(make_pair("interface/pathfindingF.hlsl", DXShaderStage::Pixel));
        gPathfindingNoNormalsProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gPathfindingNoNormalsProgram.createShader();
    }

    if (success)
    {
        gGlowCombineProgram.mName = "Glow Combine Shader";
        gGlowCombineProgram.mShaderFiles.clear();
        gGlowCombineProgram.mShaderFiles.push_back(make_pair("interface/glowcombineV.hlsl", DXShaderStage::Vertex));
        gGlowCombineProgram.mShaderFiles.push_back(make_pair("interface/glowcombineF.hlsl", DXShaderStage::Pixel));
        gGlowCombineProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gGlowCombineProgram.createShader();
        if (success)
        {
            gGlowCombineProgram.bind();
            gGlowCombineProgram.uniform1i(sGlowMap, 0);
            gGlowCombineProgram.uniform1i(sScreenMap, 1);
            gGlowCombineProgram.unbind();
        }
    }

    if (success)
    {
        gGlowCombineFXAAProgram.mName = "Glow CombineFXAA Shader";
        gGlowCombineFXAAProgram.mShaderFiles.clear();
        gGlowCombineFXAAProgram.mShaderFiles.push_back(make_pair("interface/glowcombineFXAAV.hlsl", DXShaderStage::Vertex));
        gGlowCombineFXAAProgram.mShaderFiles.push_back(make_pair("interface/glowcombineFXAAF.hlsl", DXShaderStage::Pixel));
        gGlowCombineFXAAProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gGlowCombineFXAAProgram.createShader();
        if (success)
        {
            gGlowCombineFXAAProgram.bind();
            gGlowCombineFXAAProgram.uniform1i(sGlowMap, 0);
            gGlowCombineFXAAProgram.uniform1i(sScreenMap, 1);
            gGlowCombineFXAAProgram.unbind();
        }
    }

#ifdef LL_WINDOWS
    if (success)
    {
        gTwoTextureCompareProgram.mName = "Two Texture Compare Shader";
        gTwoTextureCompareProgram.mShaderFiles.clear();
        gTwoTextureCompareProgram.mShaderFiles.push_back(make_pair("interface/twotexturecompareV.hlsl", DXShaderStage::Vertex));
        gTwoTextureCompareProgram.mShaderFiles.push_back(make_pair("interface/twotexturecompareF.hlsl", DXShaderStage::Pixel));
        gTwoTextureCompareProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gTwoTextureCompareProgram.createShader();
        if (success)
        {
            gTwoTextureCompareProgram.bind();
            gTwoTextureCompareProgram.uniform1i(sTex0, 0);
            gTwoTextureCompareProgram.uniform1i(sTex1, 1);
            gTwoTextureCompareProgram.uniform1i(sDitherTex, 2);
        }
    }

    if (success)
    {
        gOneTextureFilterProgram.mName = "One Texture Filter Shader";
        gOneTextureFilterProgram.mShaderFiles.clear();
        gOneTextureFilterProgram.mShaderFiles.push_back(make_pair("interface/onetexturefilterV.hlsl", DXShaderStage::Vertex));
        gOneTextureFilterProgram.mShaderFiles.push_back(make_pair("interface/onetexturefilterF.hlsl", DXShaderStage::Pixel));
        gOneTextureFilterProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gOneTextureFilterProgram.createShader();
        if (success)
        {
            gOneTextureFilterProgram.bind();
            gOneTextureFilterProgram.uniform1i(sTex0, 0);
        }
    }
#endif

    if (success)
    {
        gSolidColorProgram.mName = "Solid Color Shader";
        gSolidColorProgram.mShaderFiles.clear();
        gSolidColorProgram.mShaderFiles.push_back(make_pair("interface/solidcolorV.hlsl", DXShaderStage::Vertex));
        gSolidColorProgram.mShaderFiles.push_back(make_pair("interface/solidcolorF.hlsl", DXShaderStage::Pixel));
        gSolidColorProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gSolidColorProgram.createShader();
        if (success)
        {
            gSolidColorProgram.bind();
            gSolidColorProgram.uniform1i(sTex0, 0);
            gSolidColorProgram.unbind();
        }
    }

    if (success)
    {
        gOcclusionProgram.mName = "Occlusion Shader";
        gOcclusionProgram.mShaderFiles.clear();
        gOcclusionProgram.mShaderFiles.push_back(make_pair("interface/occlusionV.hlsl", DXShaderStage::Vertex));
        gOcclusionProgram.mShaderFiles.push_back(make_pair("interface/occlusionF.hlsl", DXShaderStage::Pixel));
        gOcclusionProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        gOcclusionProgram.mRiggedVariant = &gSkinnedOcclusionProgram;
        success = gOcclusionProgram.createShader();
    }

    if (success)
    {
        gSkinnedOcclusionProgram.mName = "Skinned Occlusion Shader";
        gSkinnedOcclusionProgram.mFeatures.hasObjectSkinning = true;
        gSkinnedOcclusionProgram.mShaderFiles.clear();
        gSkinnedOcclusionProgram.mShaderFiles.push_back(make_pair("interface/occlusionSkinnedV.hlsl", DXShaderStage::Vertex));
        gSkinnedOcclusionProgram.mShaderFiles.push_back(make_pair("interface/occlusionF.hlsl", DXShaderStage::Pixel));
        gSkinnedOcclusionProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gSkinnedOcclusionProgram.createShader();
    }

    if (success)
    {
        gOcclusionCubeProgram.mName = "Occlusion Cube Shader";
        gOcclusionCubeProgram.mShaderFiles.clear();
        gOcclusionCubeProgram.mShaderFiles.push_back(make_pair("interface/occlusionCubeV.hlsl", DXShaderStage::Vertex));
        gOcclusionCubeProgram.mShaderFiles.push_back(make_pair("interface/occlusionF.hlsl", DXShaderStage::Pixel));
        gOcclusionCubeProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gOcclusionCubeProgram.createShader();
    }

    if (success)
    {
        gDebugProgram.mName = "Debug Shader";
        gDebugProgram.mShaderFiles.clear();
        gDebugProgram.mShaderFiles.push_back(make_pair("interface/debugV.hlsl", DXShaderStage::Vertex));
        gDebugProgram.mShaderFiles.push_back(make_pair("interface/debugF.hlsl", DXShaderStage::Pixel));
        gDebugProgram.mRiggedVariant = &gSkinnedDebugProgram;
        gDebugProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = make_rigged_variant(gDebugProgram, gSkinnedDebugProgram);
        success = success && gDebugProgram.createShader();
    }

    if (success)
    {
        for (S32 variant = 0; variant < NORMAL_DEBUG_SHADER_COUNT; ++variant)
        {
            DXShaderProgram& shader = gNormalDebugProgram[variant];
            DXShaderProgram& skinned_shader = gSkinnedNormalDebugProgram[variant];
            shader.mName = "Normal Debug Shader";
            shader.mShaderFiles.clear();
            shader.mShaderFiles.push_back(make_pair("interface/normaldebugV.hlsl", DXShaderStage::Vertex));
            // *NOTE: Geometry shaders have a reputation for being slow.
            // Consider using compute shaders instead, which have a reputation
            // for being fast. This geometry shader in particular seems to run
            // fine on my machine, but I won't vouch for this in
            // performance-critical areas.  -Cosmic,2023-09-28
            shader.mShaderFiles.push_back(make_pair("interface/normaldebugG.hlsl", DXShaderStage::Geometry));
            shader.mShaderFiles.push_back(make_pair("interface/normaldebugF.hlsl", DXShaderStage::Pixel));
            shader.mRiggedVariant = &skinned_shader;
            shader.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
            if (variant == NORMAL_DEBUG_SHADER_WITH_TANGENTS)
            {
                shader.addPermutation("HAS_ATTRIBUTE_TANGENT", "1");
            }
            success = make_rigged_variant(shader, skinned_shader);
            success = success && shader.createShader();
        }
    }

    if (success)
    {
        gClipProgram.mName = "Clip Shader";
        gClipProgram.mShaderFiles.clear();
        gClipProgram.mShaderFiles.push_back(make_pair("interface/clipV.hlsl", DXShaderStage::Vertex));
        gClipProgram.mShaderFiles.push_back(make_pair("interface/clipF.hlsl", DXShaderStage::Pixel));
        gClipProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gClipProgram.createShader();
    }

    if (success)
    {
        gBenchmarkProgram.mName = "Benchmark Shader";
        gBenchmarkProgram.mShaderFiles.clear();
        gBenchmarkProgram.mShaderFiles.push_back(make_pair("interface/benchmarkV.hlsl", DXShaderStage::Vertex));
        gBenchmarkProgram.mShaderFiles.push_back(make_pair("interface/benchmarkF.hlsl", DXShaderStage::Pixel));
        gBenchmarkProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gBenchmarkProgram.createShader();
    }

    if (success)
    {
        gReflectionProbeDisplayProgram.mName = "Reflection Probe Display Shader";
        gReflectionProbeDisplayProgram.mFeatures.hasReflectionProbes = true;
        gReflectionProbeDisplayProgram.mFeatures.hasSrgb = true;
        gReflectionProbeDisplayProgram.mFeatures.calculatesAtmospherics = true;
        gReflectionProbeDisplayProgram.mFeatures.hasAtmospherics = true;
        gReflectionProbeDisplayProgram.mFeatures.hasGamma = true;
        gReflectionProbeDisplayProgram.mFeatures.isDeferred = true;
        gReflectionProbeDisplayProgram.mShaderFiles.clear();
        gReflectionProbeDisplayProgram.mShaderFiles.push_back(make_pair("interface/reflectionprobeV.hlsl", DXShaderStage::Vertex));
        gReflectionProbeDisplayProgram.mShaderFiles.push_back(make_pair("interface/reflectionprobeF.hlsl", DXShaderStage::Pixel));
        gReflectionProbeDisplayProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gReflectionProbeDisplayProgram.createShader();
    }

    if (success)
    {
        gCopyProgram.mName = "Copy Shader";
        gCopyProgram.mShaderFiles.clear();
        gCopyProgram.mShaderFiles.push_back(make_pair("interface/copyV.hlsl", DXShaderStage::Vertex));
        gCopyProgram.mShaderFiles.push_back(make_pair("interface/copyF.hlsl", DXShaderStage::Pixel));
        gCopyProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gCopyProgram.createShader();
    }

    if (success)
    {
        gCopyDepthProgram.mName = "Copy Depth Shader";
        gCopyDepthProgram.mShaderFiles.clear();
        gCopyDepthProgram.mShaderFiles.push_back(make_pair("interface/copyV.hlsl", DXShaderStage::Vertex));
        gCopyDepthProgram.mShaderFiles.push_back(make_pair("interface/copyF.hlsl", DXShaderStage::Pixel));
        gCopyDepthProgram.clearPermutations();
        gCopyDepthProgram.addPermutation("COPY_DEPTH", "1");
        gCopyDepthProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gCopyDepthProgram.createShader();
    }

    if (success)
    {
        gDrawColorProgram.mName = "Draw Color Shader";
        gDrawColorProgram.mShaderFiles.clear();
        gDrawColorProgram.mShaderFiles.push_back(make_pair("objects/simpleNoAtmosV.hlsl", DXShaderStage::Vertex));
        gDrawColorProgram.mShaderFiles.push_back(make_pair("objects/simpleColorF.hlsl", DXShaderStage::Pixel));
        gDrawColorProgram.clearPermutations();
        gDrawColorProgram.mShaderLevel = mShaderLevel[SHADER_OBJECT];
        success = gDrawColorProgram.createShader();
    }

    if (success)
    {
        // S24: Always compile this, like every other interface shader in this function. Gating
        // it on "LocalTerrainPaintEnabled" is unsafe: that setting starts false every session and
        // is only set true by Develop > Terrain > Create Local Paintmap, after the bake already
        // needs this shader, with nothing forcing a reload once it flips. An uncompiled shader
        // here means DXShaderProgram::bind() silently no-ops and DXVertexBuffer::setupVertexBuffer()'s
        // unguarded null sCurBoundShaderPtr deref right after crashes. It's a small utility shader,
        // so there's no cost to always compiling it.
        DXShaderProgram* shader = &gPBRTerrainBakeProgram;
        U32 bit_depth = gSavedSettings.getU32("TerrainPaintBitDepth");
        // LLTerrainPaintMap currently uses an RGB8 texture internally
        bit_depth = llclamp(bit_depth, 1, 8);
        shader->mName = llformat("Terrain Bake Shader RGB%o", bit_depth);
        shader->mFeatures.isPBRTerrain = true;

        shader->mShaderFiles.clear();
        shader->mShaderFiles.push_back(make_pair("interface/pbrTerrainBakeV.hlsl", DXShaderStage::Vertex));
        shader->mShaderFiles.push_back(make_pair("interface/pbrTerrainBakeF.hlsl", DXShaderStage::Pixel));
        shader->mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        const U32 value_range = (1 << bit_depth) - 1;
        shader->addPermutation("TERRAIN_PAINT_PRECISION", llformat("%d", value_range));
        success = success && shader->createShader();
        //llassert(success);
        if (!success)
        {
            LL_WARNS() << "Failed to create shader '" << shader->mName << "', disabling!" << LL_ENDL;
            gSavedSettings.setBOOL("RenderCanUseTerrainBakeShaders", false);
            // continue as if this shader never happened
            success = true;
        }
    }

    if (success)
    {
        gAlphaMaskProgram.mName = "Alpha Mask Shader";
        gAlphaMaskProgram.mShaderFiles.clear();
        gAlphaMaskProgram.mShaderFiles.push_back(make_pair("interface/alphamaskV.hlsl", DXShaderStage::Vertex));
        gAlphaMaskProgram.mShaderFiles.push_back(make_pair("interface/alphamaskF.hlsl", DXShaderStage::Pixel));
        gAlphaMaskProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gAlphaMaskProgram.createShader();
    }

    if (success)
    {
        gReflectionMipProgram.mName = "Reflection Mip Shader";
        gReflectionMipProgram.mFeatures.isDeferred = true;
        gReflectionMipProgram.mFeatures.hasGamma = true;
        gReflectionMipProgram.mFeatures.hasAtmospherics = true;
        gReflectionMipProgram.mFeatures.calculatesAtmospherics = true;
        gReflectionMipProgram.mShaderFiles.clear();
        gReflectionMipProgram.mShaderFiles.push_back(make_pair("interface/splattexturerectV.hlsl", DXShaderStage::Vertex));
        gReflectionMipProgram.mShaderFiles.push_back(make_pair("interface/reflectionmipF.hlsl", DXShaderStage::Pixel));
        gReflectionMipProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gReflectionMipProgram.createShader();
    }

    if (success)
    {
        // Renamed from a copy-paste duplicate of gReflectionMipProgram.mName - shared names
        // make D3D11 debug-layer crash logs unable to distinguish which program is at fault.
        gGaussianProgram.mName = "Gaussian Blur Shader";
        gGaussianProgram.mFeatures.isDeferred = true;
        gGaussianProgram.mFeatures.hasGamma = true;
        gGaussianProgram.mFeatures.hasAtmospherics = true;
        gGaussianProgram.mFeatures.calculatesAtmospherics = true;
        gGaussianProgram.mShaderFiles.clear();
        gGaussianProgram.mShaderFiles.push_back(make_pair("interface/splattexturerectV.hlsl", DXShaderStage::Vertex));
        gGaussianProgram.mShaderFiles.push_back(make_pair("interface/gaussianF.hlsl", DXShaderStage::Pixel));
        gGaussianProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gGaussianProgram.createShader();
    }

    if (success)
    {
        // Screen-space reflection pass for opaque deferred surfaces (deferred/ssrF.hlsl).
        // Runs before deferred lighting and writes the SSR buffer that softenLight reads.
        gSSRProgram.mName = "Screen Space Reflection Shader";
        gSSRProgram.mFeatures.isDeferred = true;
        gSSRProgram.mFeatures.hasFullGBuffer = true;
        gSSRProgram.mFeatures.hasScreenSpaceReflections = true;
        gSSRProgram.mShaderFiles.clear();
        gSSRProgram.mShaderFiles.push_back(make_pair("interface/splattexturerectV.hlsl", DXShaderStage::Vertex));
        gSSRProgram.mShaderFiles.push_back(make_pair("deferred/ssrF.hlsl", DXShaderStage::Pixel));
        gSSRProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        // Not part of the shared 'success' chain: if this fails, the lighting shader falls back to its
        // inline trace (see LLPipeline::bindSSRBuffer) and the remaining programs still load.
        gSSRProgram.createShader();

        // Temporal resolve of the SSR buffer (deferred/ssrResolveF.hlsl). Also outside the chain.
        gSSRResolveProgram.mName = "Screen Space Reflection Resolve Shader";
        gSSRResolveProgram.mFeatures.isDeferred = true;
        gSSRResolveProgram.mShaderFiles.clear();
        gSSRResolveProgram.mShaderFiles.push_back(make_pair("interface/splattexturerectV.hlsl", DXShaderStage::Vertex));
        gSSRResolveProgram.mShaderFiles.push_back(make_pair("deferred/ssrResolveF.hlsl", DXShaderStage::Pixel));
        gSSRResolveProgram.mShaderLevel = mShaderLevel[SHADER_DEFERRED];
        gSSRResolveProgram.createShader();
    }

    if (success && gDXDeviceInfo.mHasCubeMapArray)
    {
        gRadianceGenProgram.mName = "Radiance Gen Shader";
        gRadianceGenProgram.mShaderFiles.clear();
        gRadianceGenProgram.mShaderFiles.push_back(make_pair("interface/radianceGenV.hlsl", DXShaderStage::Vertex));
        gRadianceGenProgram.mShaderFiles.push_back(make_pair("interface/radianceGenF.hlsl", DXShaderStage::Pixel));
        gRadianceGenProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        gRadianceGenProgram.addPermutation("PROBE_FILTER_SAMPLES", "64");
        success = gRadianceGenProgram.createShader();
    }

    if (success && gDXDeviceInfo.mHasCubeMapArray)
    {
        gHeroRadianceGenProgram.mName = "Hero Radiance Gen Shader";
        gHeroRadianceGenProgram.mShaderFiles.clear();
        gHeroRadianceGenProgram.mShaderFiles.push_back(make_pair("interface/radianceGenV.hlsl", DXShaderStage::Vertex));
        gHeroRadianceGenProgram.mShaderFiles.push_back(make_pair("interface/radianceGenF.hlsl", DXShaderStage::Pixel));
        gHeroRadianceGenProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        gHeroRadianceGenProgram.addPermutation("HERO_PROBES", "1");
        gHeroRadianceGenProgram.addPermutation("PROBE_FILTER_SAMPLES", "4");
        success                              = gHeroRadianceGenProgram.createShader();
    }

    if (success && gDXDeviceInfo.mHasCubeMapArray)
    {
        gIrradianceGenProgram.mName = "Irradiance Gen Shader";
        gIrradianceGenProgram.mShaderFiles.clear();
        gIrradianceGenProgram.mShaderFiles.push_back(make_pair("interface/irradianceGenV.hlsl", DXShaderStage::Vertex));
        gIrradianceGenProgram.mShaderFiles.push_back(make_pair("interface/irradianceGenF.hlsl", DXShaderStage::Pixel));
        gIrradianceGenProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gIrradianceGenProgram.createShader();
    }

    if (success)
    {
        // S24 : cube-to-equirectangular projection (360 capture). Samples a
        // real TextureCube (DXCubeTexture) via hardware Sample().
        gEquirectProjectProgram.mName = "Equirect Projection Shader";
        gEquirectProjectProgram.mShaderFiles.clear();
        gEquirectProjectProgram.mShaderFiles.push_back(make_pair("interface/equirectV.hlsl", DXShaderStage::Vertex));
        gEquirectProjectProgram.mShaderFiles.push_back(make_pair("interface/equirectF.hlsl", DXShaderStage::Pixel));
        gEquirectProjectProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gEquirectProjectProgram.createShader();
    }

    if (success)
    {
        // S24 : un-mirrors one captured cube face before it is stored in the
        // cube resource - see flipXF.hlsl. Reuses copyV.hlsl verbatim.
        gFlipXProgram.mName = "Flip X Shader";
        gFlipXProgram.mShaderFiles.clear();
        gFlipXProgram.mShaderFiles.push_back(make_pair("interface/copyV.hlsl", DXShaderStage::Vertex));
        gFlipXProgram.mShaderFiles.push_back(make_pair("interface/flipXF.hlsl", DXShaderStage::Pixel));
        gFlipXProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        success = gFlipXProgram.createShader();
    }

    if (success)
    {
        // [S24] login backdrop (kvloginbackdrop.cpp). Not part of the 'success' chain: if it fails to build,
        // KVLoginBackdrop::draw() returns false and the login panel keeps its plain ground.
        gLoginBackdropProgram.mName = "Login Backdrop Shader";
        gLoginBackdropProgram.mShaderFiles.clear();
        gLoginBackdropProgram.mShaderFiles.push_back(make_pair("interface/uiV.hlsl", DXShaderStage::Vertex));
        gLoginBackdropProgram.mShaderFiles.push_back(make_pair("interface/loginBackdropF.hlsl", DXShaderStage::Pixel));
        gLoginBackdropProgram.mShaderLevel = mShaderLevel[SHADER_INTERFACE];
        if (!gLoginBackdropProgram.createShader())
        {
            LL_WARNS() << "Failed to create the login backdrop shader, the login panel keeps its plain ground" << LL_ENDL;
        }
    }

    if( !success )
    {
        mShaderLevel[SHADER_INTERFACE] = 0;
        return false;
    }

    return true;
}


std::string LLViewerShaderMgr::getShaderDirPrefix(void)
{
    // S24: no more class1/class2/class3 directory tiers (2026-10-31 flattening) -
    // this is just the shaders root now; loadShaderFile() appends the category
    // subfolder + filename directly.
    return gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "shaders", "");
}

void LLViewerShaderMgr::updateShaderUniforms(DXShaderProgram * shader)
{
    LLEnvironment::instance().updateShaderUniforms(shader);
}

LLViewerShaderMgr::shader_iter LLViewerShaderMgr::beginShaders() const
{
    return mShaderList.begin();
}

LLViewerShaderMgr::shader_iter LLViewerShaderMgr::endShaders() const
{
    return mShaderList.end();
}

// Forward projector program for alpha-pool surfaces. Compiled on first use, so nothing extra is built
// unless RenderAlphaProjectors is on. Deliberately kept out of the shared success chain.
bool loadAlphaProjectorShader()
{
    static bool sAttempted = false;
    if (sAttempted)
    {
        return gDeferredAlphaProjectorProgram.isComplete();
    }
    sAttempted = true;

    gDeferredAlphaProjectorProgram.mName = "Alpha Projector Shader";
    gDeferredAlphaProjectorProgram.mShaderFiles.clear();
    gDeferredAlphaProjectorProgram.mFeatures.hasSrgb = true;
    gDeferredAlphaProjectorProgram.mFeatures.hasLighting = false;
    gDeferredAlphaProjectorProgram.mFeatures.isAlphaLighting = true;

    gDeferredAlphaProjectorProgram.clearPermutations();
    gDeferredAlphaProjectorProgram.mShaderFiles.push_back(make_pair("deferred/alphaV.hlsl", DXShaderStage::Vertex));
    gDeferredAlphaProjectorProgram.mShaderFiles.push_back(make_pair("deferred/alphaProjectorF.hlsl", DXShaderStage::Pixel));
    gDeferredAlphaProjectorProgram.mShaderLevel = LLViewerShaderMgr::instance()->getShaderLevel(LLViewerShaderMgr::SHADER_DEFERRED);

    add_common_permutations(&gDeferredAlphaProjectorProgram);

    bool success = gDeferredAlphaProjectorProgram.createShader();
    if (!success)
    {
        LL_WARNS() << "Alpha projector shader failed to compile; RenderAlphaProjectors has no effect." << LL_ENDL;
    }
    return success;
}

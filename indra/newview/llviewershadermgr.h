/**
 * @file llviewershadermgr.h
 * @brief Viewer Shader Manager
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

#ifndef LL_VIEWER_SHADER_MGR_H
#define LL_VIEWER_SHADER_MGR_H

#include "DXShaderLibrary.h"
#include "llmaterial.h"

#define LL_DEFERRED_MULTI_LIGHT_COUNT 16

class LLViewerShaderMgr : public DXShaderLibrary
{
public:
	static bool sInitialized;
	static bool sSkipReload;

	LLViewerShaderMgr();
	/* virtual */ ~LLViewerShaderMgr();

	// Add shaders to mShaderList for later uniform propagation
	// Will assert on redundant shader entries in debug builds
	void finalizeShaderList();

	// singleton pattern implementation
	static LLViewerShaderMgr* instance();
	static void releaseInstance();

	void initAttribsAndUniforms(void);
	void setShaders();
	void unloadShaders();
	S32  getShaderLevel(S32 type);

	// Request deferred shader reload on next frame (to avoid blocking main thread)
	void requestDeferredShaderReload();
	// Check and process any pending shader reload requests
	void processDeferredShaderReload();
	// True if a deferred reload is queued and hasn't run yet - lets a caller that's about to do
	// its own immediate setShaders() skip it instead, since the pending one will cover the same work.
	bool isDeferredShaderReloadPending() const { return mDeferredShaderReloadPending; }

	// loadBasicShaders in case of a failure returns
	// name of a file error happened at, otherwise
	// returns an empty string
	std::string loadBasicShaders();
	bool loadShadersEffects();
	bool loadShadersDeferred();
	// Not called from loadShadersDeferred()'s eager startup chain; called lazily instead from
	// LLPipeline::visualizeBuffers() on first use of the debug view (see llviewershadermgr.cpp).
	bool loadShaderBufferVisualization();
	// Same reasoning, different trigger: compiles the real (1024-sample) BRDF LUT generator
	// shader. Not called from loadShadersDeferred() at all - only from bakeBrdfLut() (dev-only,
	// Develop > Rendering > "Bake BRDF LUT"). Normal startup never needs this shader to exist.
	bool loadShaderGenBrdfLut();
	bool loadShadersObject();
	bool loadShadersAvatar();
	bool loadShadersWater();
	bool loadShadersInterface();

	std::vector<S32> mShaderLevel;
	S32 mMaxAvatarShaderLevel;

	enum EShaderClass
	{
		SHADER_LIGHTING,
		SHADER_OBJECT,
		SHADER_AVATAR,
		SHADER_ENVIRONMENT,
		SHADER_INTERFACE,
		SHADER_EFFECT,
		SHADER_WINDLIGHT,
		SHADER_WATER,
		SHADER_DEFERRED,
		SHADER_COUNT
	};

	// simple model of forward iterator
	// http://www.sgi.com/tech/stl/ForwardIterator.html
	class shader_iter
	{
	private:
		friend bool operator == (shader_iter const& a, shader_iter const& b);
		friend bool operator != (shader_iter const& a, shader_iter const& b);

		typedef std::vector<DXShaderProgram*>::const_iterator base_iter_t;
	public:
		shader_iter()
		{
		}

		shader_iter(base_iter_t iter) : mIter(iter)
		{
		}

		DXShaderProgram& operator * () const
		{
			return **mIter;
		}

		DXShaderProgram* operator -> () const
		{
			return *mIter;
		}

		shader_iter& operator++ ()
		{
			++mIter;
			return *this;
		}

		shader_iter operator++ (int)
		{
			return mIter++;
		}

	private:
		base_iter_t mIter;
	};

	shader_iter beginShaders() const;
	shader_iter endShaders() const;

	/* virtual */ std::string getShaderDirPrefix(void);

	/* virtual */ void updateShaderUniforms(DXShaderProgram* shader);

	static void purgeShaderCache();

private:
	// the list of shaders we need to propagate parameters to.
	std::vector<DXShaderProgram*> mShaderList;

	// Flag to indicate shader reload is pending
	bool mDeferredShaderReloadPending = false;
}; //LLViewerShaderMgr

inline bool operator == (LLViewerShaderMgr::shader_iter const& a, LLViewerShaderMgr::shader_iter const& b)
{
	return a.mIter == b.mIter;
}

inline bool operator != (LLViewerShaderMgr::shader_iter const& a, LLViewerShaderMgr::shader_iter const& b)
{
	return a.mIter != b.mIter;
}

extern LLVector4            gShinyOrigin;

//utility shaders
extern DXShaderProgram         gOcclusionProgram;
extern DXShaderProgram         gOcclusionCubeProgram;
extern DXShaderProgram         gGlowCombineProgram;
extern DXShaderProgram         gReflectionMipProgram;
extern DXShaderProgram         gSSRProgram;
extern DXShaderProgram         gSSRResolveProgram;
extern DXShaderProgram         gGaussianProgram;
extern DXShaderProgram         gRadianceGenProgram;
extern DXShaderProgram         gHeroRadianceGenProgram;
extern DXShaderProgram         gIrradianceGenProgram;
// S24 : cube-to-equirectangular projection (360 capture).
extern DXShaderProgram         gEquirectProjectProgram;
// S24 : un-mirrors one captured cube face before storage - see flipXF.hlsl.
extern DXShaderProgram         gFlipXProgram;
// [S24] login backdrop (kvloginbackdrop.cpp): the reduced-size sky, and the pass that paints it on the login panel.
// Optional: neither failing to build counts as a shader failure.
extern DXShaderProgram         gLoginBackdropProgram;
extern DXShaderProgram         gGlowCombineFXAAProgram;
extern DXShaderProgram         gDebugProgram;
enum NormalDebugShaderVariant : S32
{
	NORMAL_DEBUG_SHADER_DEFAULT,
	NORMAL_DEBUG_SHADER_WITH_TANGENTS,
	NORMAL_DEBUG_SHADER_COUNT
};
extern DXShaderProgram         gNormalDebugProgram[NORMAL_DEBUG_SHADER_COUNT];
extern DXShaderProgram         gSkinnedNormalDebugProgram[NORMAL_DEBUG_SHADER_COUNT];
extern DXShaderProgram         gClipProgram;
extern DXShaderProgram         gBenchmarkProgram;
extern DXShaderProgram         gReflectionProbeDisplayProgram;
extern DXShaderProgram         gCopyProgram;
extern DXShaderProgram         gCopyDepthProgram;
extern DXShaderProgram         gPBRTerrainBakeProgram;
extern DXShaderProgram         gDrawColorProgram;

//output tex0[tc0] - tex1[tc1]
extern DXShaderProgram         gTwoTextureCompareProgram;
//discard some fragments based on user-set color tolerance
extern DXShaderProgram         gOneTextureFilterProgram;

//object shaders
extern DXShaderProgram     gObjectPreviewProgram;
extern DXShaderProgram        gPhysicsPreviewProgram;
extern DXShaderProgram     gObjectBumpProgram;
extern DXShaderProgram        gSkinnedObjectBumpProgram;
extern DXShaderProgram     gObjectAlphaMaskNoColorProgram;

//environment shaders
extern DXShaderProgram         gWaterProgram;
extern DXShaderProgram         gUnderWaterProgram;
extern DXShaderProgram         gGlowProgram;
extern DXShaderProgram         gGlowExtractProgram;

//interface shaders
extern DXShaderProgram         gHighlightProgram;
extern DXShaderProgram         gHighlightNormalProgram;
extern DXShaderProgram         gHighlightSpecularProgram;

extern DXShaderProgram         gDeferredHighlightProgram;

extern DXShaderProgram         gPathfindingProgram;
extern DXShaderProgram         gPathfindingNoNormalsProgram;

// avatar shader handles
extern DXShaderProgram         gAvatarProgram;
extern DXShaderProgram         gImpostorProgram;

// Post Process Shaders
extern DXShaderProgram         gPostScreenSpaceReflectionProgram;

// Deferred rendering shaders
extern DXShaderProgram         gDeferredImpostorProgram;
// Jelly-doll "ghost" impostor: alpha-blended, rim-glowing silhouette drawn post-deferred
// instead of into the opaque G-buffer. See LLDrawPoolAvatar::renderJellyDollGhosts().
extern DXShaderProgram         gDeferredJellyGhostProgram;
extern DXShaderProgram         gDeferredDiffuseProgram;
extern DXShaderProgram         gDeferredDiffuseAlphaMaskProgram;
extern DXShaderProgram         gDeferredNonIndexedDiffuseAlphaMaskProgram;
extern DXShaderProgram         gDeferredNonIndexedDiffuseAlphaMaskNoColorProgram;
extern DXShaderProgram         gDeferredNonIndexedDiffuseProgram;
extern DXShaderProgram         gDeferredBumpProgram;
extern DXShaderProgram         gDeferredTerrainProgram;
extern DXShaderProgram         gDeferredTreeProgram;
extern DXShaderProgram         gDeferredTreeShadowProgram;
extern DXShaderProgram         gDeferredLightProgram;
extern DXShaderProgram         gDeferredMultiLightProgram[LL_DEFERRED_MULTI_LIGHT_COUNT];
extern DXShaderProgram         gDeferredSpotLightProgram;
extern DXShaderProgram         gDeferredAlphaProjectorProgram;

// Compiles the alpha projector program on first call. Returns false if it is unavailable.
bool loadAlphaProjectorShader();
extern DXShaderProgram         gDeferredMultiSpotLightProgram;
extern DXShaderProgram         gDeferredSunProgram;
extern DXShaderProgram         gDeferredSunProbeProgram;
extern DXShaderProgram         gHazeProgram;
extern DXShaderProgram         gHazeWaterProgram;
extern DXShaderProgram         gDeferredBlurLightProgram;
extern DXShaderProgram         gDeferredTemporalResolveSSAOProgram;
extern DXShaderProgram         gDeferredAvatarProgram;
extern DXShaderProgram         gDeferredSoftenProgram;
extern DXShaderProgram         gDeferredShadowProgram;
extern DXShaderProgram         gDeferredShadowCubeProgram;
extern DXShaderProgram         gDeferredShadowAlphaMaskProgram;
extern DXShaderProgram         gDeferredShadowGLTFAlphaMaskProgram;
extern DXShaderProgram         gDeferredShadowGLTFAlphaBlendProgram;
extern DXShaderProgram         gDeferredShadowFullbrightAlphaMaskProgram;
extern DXShaderProgram         gDeferredPostProgram;
extern DXShaderProgram         gDeferredCoFProgram;
extern DXShaderProgram         gDeferredDoFCombineProgram;
extern DXShaderProgram         gFXAAProgram[4];
extern DXShaderProgram         gSMAAEdgeDetectProgram[4];
extern DXShaderProgram         gSMAABlendWeightsProgram[4];
extern DXShaderProgram         gSMAANeighborhoodBlendProgram[4];
extern DXShaderProgram         gCASProgram;
extern DXShaderProgram         gFSR1RcasProgram;
extern DXShaderProgram         gFSR1EasuProgram;

// KV Effects: each effect as an in-engine pixel pass (see kveffectsgpu.cpp); edge glow takes three
enum KVEffectProgram
{
    KVFX_DESATURATE,
    KVFX_INVERT,
    KVFX_RGB_CONTROL,
    KVFX_CEL_SHADE,
    KVFX_VIGNETTE,
    KVFX_NIGHT_VISION,
    KVFX_EDGE_MAP,
    KVFX_EDGE_BLUR,
    KVFX_EDGE_GLOW,
    KVFX_MOTION_BLUR,
    KVFX_COUNT
};
extern DXShaderProgram         gKVEffectProgram[KVFX_COUNT];
extern DXShaderProgram         gDeferredPostNoDoFProgram;
extern DXShaderProgram         gDeferredPostNoDoFNoiseProgram;
extern DXShaderProgram         gKrlvCamDrawFogProgram; // KRLV_TOUCHPOINT: @camdrawmin/@camdrawmax/@camdrawalphamin/@camdrawalphamax/@camdrawcolor

// Final stereo composite; see stereoAnaglyphF.hlsl.
extern DXShaderProgram         gStereoAnaglyphProgram;
extern DXShaderProgram         gDeferredPostGammaCorrectProgram;
// Separable Catmull-Rom bicubic resize: one program, bound twice (horizontal then vertical)
// via LLGPUResize::resize() (newview/llgpuresize.h); see resizeBicubic.hlsl.
extern DXShaderProgram         gResizeBicubicProgram;
extern DXShaderProgram         gLegacyPostGammaCorrectProgram;
extern DXShaderProgram         gDeferredPostTonemapProgram;
extern DXShaderProgram         gNoPostTonemapProgram;
extern DXShaderProgram         gDeferredPostTonemapGammaCorrectProgram;
extern DXShaderProgram         gNoPostTonemapGammaCorrectProgram;
extern DXShaderProgram         gDeferredPostTonemapLegacyGammaCorrectProgram;
extern DXShaderProgram         gNoPostTonemapLegacyGammaCorrectProgram;
extern DXShaderProgram         gExposureProgram;
extern DXShaderProgram         gExposureProgramNoFade;
extern DXShaderProgram         gLuminanceProgram;
extern DXShaderProgram         gDeferredAvatarShadowProgram;
extern DXShaderProgram         gDeferredAvatarAlphaShadowProgram;
extern DXShaderProgram         gDeferredAvatarAlphaMaskShadowProgram;
extern DXShaderProgram         gDeferredAlphaProgram;
extern DXShaderProgram         gHUDAlphaProgram;
extern DXShaderProgram         gDeferredAlphaImpostorProgram;
extern DXShaderProgram         gDeferredFullbrightProgram;
extern DXShaderProgram         gHUDFullbrightProgram;
extern DXShaderProgram         gDeferredFullbrightAlphaMaskProgram;
extern DXShaderProgram         gHUDFullbrightAlphaMaskProgram;
extern DXShaderProgram         gDeferredFullbrightAlphaMaskAlphaProgram;
extern DXShaderProgram         gHUDFullbrightAlphaMaskAlphaProgram;
extern DXShaderProgram         gDeferredEmissiveProgram;
extern DXShaderProgram         gDeferredAvatarEyesProgram;
extern DXShaderProgram         gDeferredAvatarAlphaProgram;
extern DXShaderProgram         gEnvironmentMapProgram;
extern DXShaderProgram         gDeferredWLSkyProgram;
extern DXShaderProgram         gDeferredWLCloudProgram;
extern DXShaderProgram         gDeferredWLSunProgram;
extern DXShaderProgram         gDeferredWLMoonProgram;
extern DXShaderProgram         gDeferredStarProgram;
extern DXShaderProgram         gDeferredStarShootingProgram;
// Minimal flat-vertex-color line shader for sky-dome-distance immediate-mode geometry
// (constellation connector lines, dxLineWidth()-based) - see skyLineV.hlsl's comment for why this
// can't just reuse gUIProgram (no far-clip pin, silently clips sky-dome-distance geometry away).
extern DXShaderProgram         gDeferredSkyLineProgram;
// Procedural galactic-dust band (RenderStarDustIntensity) - a real noise-based cloudy lane rendered
// on the existing sky-dome mesh, replacing the earlier photo-overlay attempt (pole/horizon warping,
// see git history) and the original sprite-scatter dust patches (read as dots/streaks, not a haze) -
// see galacticBandV.hlsl's comment.
extern DXShaderProgram         gDeferredGalacticBandProgram;
extern DXShaderProgram         gDeferredFullbrightShinyProgram;
extern DXShaderProgram         gHUDFullbrightShinyProgram;
extern DXShaderProgram         gDeferredGenBrdfLutProgram;
// S24: loop-free analytic fallback for gDeferredGenBrdfLutProgram - see
// LLPipeline::createLUTBuffers()'s comment. Compiled eagerly (cheap, no
// driver-compile pathology); gDeferredGenBrdfLutProgram itself is NOT -
// see LLPipeline::bakeBrdfLut().
extern DXShaderProgram         gDeferredGenBrdfLutFallbackProgram;
extern DXShaderProgram         gDeferredBufferVisualProgram;

// Deferred materials shaders
extern DXShaderProgram         gDeferredMaterialProgram[LLMaterial::SHADER_COUNT * 2];

extern DXShaderProgram         gHUDPBROpaqueProgram;
extern DXShaderProgram         gPBRGlowProgram;
extern DXShaderProgram         gDeferredPBROpaqueProgram;
extern DXShaderProgram         gDeferredPBRAlphaProgram;
extern DXShaderProgram         gHUDPBRAlphaProgram;

// GLTF shaders
extern DXShaderProgram         gGLTFPBRMetallicRoughnessProgram;

// Encodes detail level for dropping textures, in accordance with the GLTF spec where possible
// 0 is highest detail, -1 drops emissive, etc
// Dropping metallic roughness is off-spec - Reserve for potato machines as needed
// https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#additional-textures
enum TerrainPBRDetail : S32
{
	TERRAIN_PBR_DETAIL_MAX = 0,
	TERRAIN_PBR_DETAIL_EMISSIVE = 0,
	TERRAIN_PBR_DETAIL_OCCLUSION = -1,
	TERRAIN_PBR_DETAIL_NORMAL = -2,
	TERRAIN_PBR_DETAIL_METALLIC_ROUGHNESS = -3,
	TERRAIN_PBR_DETAIL_BASE_COLOR = -4,
	TERRAIN_PBR_DETAIL_MIN = -4,
};
enum TerrainPaintType : U32
{
	// Use LLVLComposition::mDatap (heightmap) generated by generateHeights, plus noise from TERRAIN_ALPHARAMP
	TERRAIN_PAINT_TYPE_HEIGHTMAP_WITH_NOISE = 0,
	// Use paint map if PBR terrain, otherwise fall back to TERRAIN_PAINT_TYPE_HEIGHTMAP_WITH_NOISE
	TERRAIN_PAINT_TYPE_PBR_PAINTMAP = 1,
	TERRAIN_PAINT_TYPE_COUNT = 2,
};
extern DXShaderProgram         gDeferredPBRTerrainProgram[TERRAIN_PAINT_TYPE_COUNT];
#endif

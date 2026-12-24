/**
 * @file DXReservedUniforms.inl
 * @brief Reserved shader uniforms: one X(enum id, HLSL name) row each. Row order is the enum value.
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
 *
 * Portions of this file derive from llshadermgr.h of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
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

// Define X(id, name) before including this. DXShaderLibrary builds both the enum and the name list from it,
// and code reaches runs of rows by arithmetic (DEFERRED_SHADOW0 + i), so keep such rows together and in order.

X(MODELVIEW_MATRIX, "modelview_matrix")
X(PROJECTION_MATRIX, "projection_matrix")
X(INVERSE_PROJECTION_MATRIX, "inv_proj")
X(MODELVIEW_PROJECTION_MATRIX, "modelview_projection_matrix")
X(INVERSE_MODELVIEW_MATRIX, "inv_modelview")
X(IDENTITY_MATRIX, "identity_matrix")
X(NORMAL_MATRIX, "normal_matrix")
X(TEXTURE_MATRIX0, "texture_matrix0")
X(TEXTURE_MATRIX1, "texture_matrix1")
X(TEXTURE_MATRIX2, "texture_matrix2")
X(TEXTURE_MATRIX3, "texture_matrix3")
X(OBJECT_PLANE_S, "object_plane_s")
X(OBJECT_PLANE_T, "object_plane_t")

X(TEXTURE_BASE_COLOR_TRANSFORM, "texture_base_color_transform") // (GLTF)
X(TEXTURE_NORMAL_TRANSFORM, "texture_normal_transform") // (GLTF)
X(TEXTURE_METALLIC_ROUGHNESS_TRANSFORM, "texture_metallic_roughness_transform") // (GLTF)
X(TEXTURE_OCCLUSION_TRANSFORM, "texture_occlusion_transform") // (GLTF)
X(TEXTURE_EMISSIVE_TRANSFORM, "texture_emissive_transform") // (GLTF)
X(BASE_COLOR_TEXCOORD, "base_color_texcoord") // (GLTF)
X(EMISSIVE_TEXCOORD, "emissive_texcoord") // (GLTF)
X(NORMAL_TEXCOORD, "normal_texcoord") // (GLTF)
X(METALLIC_ROUGHNESS_TEXCOORD, "metallic_roughness_texcoord") // (GLTF)
X(OCCLUSION_TEXCOORD, "occlusion_texcoord") // (GLTF)
X(GLTF_NODE_ID, "gltf_node_id") // (GLTF)
X(GLTF_MATERIAL_ID, "gltf_material_id") // (GLTF)

X(TERRAIN_TEXTURE_TRANSFORMS, "terrain_texture_transforms") // (GLTF)

X(VIEWPORT, "viewport")
X(LIGHT_POSITION, "light_position")
X(LIGHT_DIRECTION, "light_direction")
X(LIGHT_ATTENUATION, "light_attenuation")
X(LIGHT_DEFERRED_ATTENUATION, "light_deferred_attenuation")
X(LIGHT_DIFFUSE, "light_diffuse")
X(LIGHT_AMBIENT, "light_ambient")
X(MULTI_LIGHT_COUNT, "light_count")
X(MULTI_LIGHT, "light")
X(MULTI_LIGHT_COL, "light_col")
X(MULTI_LIGHT_FAR_Z, "far_z")
X(MULTI_LIGHT_SHADOW_IDX, "light_shadow_idx")
// S24: per-light TRUE (un-floored) radius for the falloff/discard math, parallel to
// MULTI_LIGHT's w component (which stays the floored reach bound used for far_z/culling)
// - see dxpipeline.cpp's RenderLocalLightMinRadius handling.
X(MULTI_LIGHT_FALLOFF_RADIUS, "light_falloff_radius")
X(PROJECTOR_MATRIX, "proj_mat")
X(PROJECTOR_NEAR, "proj_near")
X(PROJECTOR_P, "proj_p")
X(PROJECTOR_N, "proj_n")
X(PROJECTOR_ORIGIN, "proj_origin")
X(PROJECTOR_RANGE, "proj_range")
X(PROJECTOR_AMBIANCE, "proj_ambiance")
X(PROJECTOR_SHADOW_INDEX, "proj_shadow_idx")
X(PROJECTOR_SHADOW_FADE, "shadow_fade")
X(POINT_SHADOW_INDEX, "point_shadow_idx")
X(POINT_SHADOW_FADE, "point_shadow_fade")
X(POINT_SHADOW_MATRIX, "point_shadow_matrix")
X(POINT_SHADOW_BIAS, "point_shadow_bias")
X(POINT_SHADOW_RES, "point_shadow_res")
X(POINT_SHADOW_INV_VIEW_ROT, "point_shadow_inv_view_rot")
X(PROJECTOR_FOCUS, "proj_focus")
X(PROJECTOR_LOD, "proj_lod")
X(PROJECTOR_AMBIENT_LOD, "proj_ambient_lod")
X(DIFFUSE_COLOR, "color")
X(EMISSIVE_COLOR, "emissiveColor")
X(METALLIC_FACTOR, "metallicFactor")
X(ROUGHNESS_FACTOR, "roughnessFactor")
X(MIRROR_FLAG, "mirror_flag")
X(CLIP_PLANE, "clipPlane")
X(CLIP_SIGN, "clipSign")
X(DIFFUSE_MAP, "diffuseMap")
X(ALTERNATE_DIFFUSE_MAP, "altDiffuseMap")
X(SPECULAR_MAP, "specularMap")
X(METALLIC_ROUGHNESS_MAP, "metallicRoughnessMap")
X(NORMAL_MAP, "normalMap")
X(OCCLUSION_MAP, "occlusionMap")
X(EMISSIVE_MAP, "emissiveMap")
X(BUMP_MAP, "bumpMap")
X(BUMP_MAP2, "bumpMap2")
X(ENVIRONMENT_MAP, "environmentMap")
X(SCENE_MAP, "sceneMap")
X(SCENE_DEPTH, "sceneDepth")
X(REFLECTION_PROBES, "reflectionProbes")
X(IRRADIANCE_PROBES, "irradianceProbes")
X(HERO_PROBE, "heroProbes")
X(CLOUD_NOISE_MAP, "cloud_noise_texture")
X(CLOUD_NOISE_MAP_NEXT, "cloud_noise_texture_next")
X(LIGHTNORM, "lightnorm")
X(SUNLIGHT_COLOR, "sunlight_color")
X(AMBIENT, "ambient_color")
X(SKY_HDR_SCALE, "sky_hdr_scale")
X(SKY_SUNLIGHT_SCALE, "sky_sunlight_scale")
X(SKY_AMBIENT_SCALE, "sky_ambient_scale")
X(CLASSIC_MODE, "classic_mode")
X(BLUE_HORIZON, "blue_horizon")
X(BLUE_DENSITY, "blue_density")
X(HAZE_HORIZON, "haze_horizon")
X(HAZE_DENSITY, "haze_density")
X(CLOUD_SHADOW, "cloud_shadow")
X(DENSITY_MULTIPLIER, "density_multiplier")
X(DISTANCE_MULTIPLIER, "distance_multiplier")
X(MAX_Y, "max_y")
X(GLOW, "glow")
X(CLOUD_COLOR, "cloud_color")
X(CLOUD_POS_DENSITY1, "cloud_pos_density1")
X(CLOUD_POS_DENSITY2, "cloud_pos_density2")
X(CLOUD_SCALE, "cloud_scale")
X(GAMMA, "gamma")
X(SCENE_LIGHT_STRENGTH, "scene_light_strength")
X(LIGHT_CENTER, "center")
X(LIGHT_SIZE, "size")
X(LIGHT_FALLOFF, "falloff")
// S24: single-light (box-mesh) path's counterpart to MULTI_LIGHT_FALLOFF_RADIUS above -
// the true (un-floored) radius for the falloff/discard math, while LIGHT_SIZE keeps
// its existing value (the floored reach bound) for geometry/outer-bound purposes.
X(LIGHT_FALLOFF_RADIUS, "falloff_radius")
// S24: single tunable scalar (not per-light) controlling the reach-glow tail's
// peak strength as a fraction of each light's own center brightness. Shared by the
// box-mesh and fullscreen multi-light paths alike - see dxpipeline.cpp/*LightF.hlsl.
X(REACH_GLOW_STRENGTH, "reach_glow_strength")
X(BOX_CENTER, "box_center")
X(BOX_SIZE, "box_size")

X(GLOW_MIN_LUMINANCE, "minLuminance")
X(GLOW_MAX_EXTRACT_ALPHA, "maxExtractAlpha")
X(GLOW_LUM_WEIGHTS, "lumWeights")
X(GLOW_WARMTH_WEIGHTS, "warmthWeights")
X(GLOW_WARMTH_AMOUNT, "warmthAmount")
X(GLOW_STRENGTH, "glowStrength")
X(GLOW_DELTA, "glowDelta")
X(GLOW_NOISE_MAP, "glowNoiseMap")

X(MINIMUM_ALPHA, "minimum_alpha")
X(EMISSIVE_BRIGHTNESS, "emissive_brightness")

X(DEFERRED_SHADOW_MATRIX, "shadow_matrix")
X(DEFERRED_ENV_MAT, "env_mat")
X(DEFERRED_SHADOW_CLIP, "shadow_clip")
X(DEFERRED_SUN_WASH, "sun_wash")
X(DEFERRED_SHADOW_NOISE, "shadow_noise")
X(DEFERRED_BLUR_SIZE, "blur_size")
X(DEFERRED_SSAO_RADIUS, "ssao_radius")
X(DEFERRED_SSAO_MAX_RADIUS, "ssao_max_radius")
X(DEFERRED_SSAO_FACTOR, "ssao_factor")
X(DEFERRED_SSAO_FACTOR_INV, "ssao_factor_inv")
X(DEFERRED_SSAO_EFFECT_MAT, "ssao_effect_mat")
X(DEFERRED_SCREEN_RES, "screen_res")
X(DEFERRED_NEAR_CLIP, "near_clip")
X(DEFERRED_SHADOW_OFFSET, "shadow_offset")
X(DEFERRED_SHADOW_BIAS, "shadow_bias")
X(DEFERRED_SPOT_SHADOW_BIAS, "spot_shadow_bias")
X(DEFERRED_SPOT_SHADOW_OFFSET, "spot_shadow_offset")
X(DEFERRED_SUN_DIR, "sun_dir")
X(DEFERRED_MOON_DIR, "moon_dir")
X(DEFERRED_SHADOW_RES, "shadow_res")
X(DEFERRED_PROJ_SHADOW_RES, "proj_shadow_res")
X(DEFERRED_DEPTH_CUTOFF, "depth_cutoff")
X(DEFERRED_NORM_CUTOFF, "norm_cutoff")
X(DEFERRED_SHADOW_TARGET_WIDTH, "shadow_target_width")

X(DEFERRED_SSR_ITR_COUNT, "iterationCount")
X(DEFERRED_SSR_DIST_BIAS, "distanceBias")
X(DEFERRED_SSR_REJECT_BIAS, "depthRejectBias")
X(DEFERRED_SSR_GLOSS_THRESHOLD, "ssrGlossThreshold")

X(MODELVIEW_DELTA_MATRIX, "modelview_delta")
X(INVERSE_MODELVIEW_DELTA_MATRIX, "inv_modelview_delta")
X(CUBE_SNAPSHOT, "cube_snapshot")

// S24: reprojection uniform for the temporal-resolve pass
// (dxpipeline.cpp); used with inv_modelview_delta to reproject a
// current-frame eye-space position into last frame's screen UV.
X(LAST_PROJECTION_MATRIX, "last_projection_matrix")
// History-buffer texture channel for the same pass (mSSAOHistory).
X(DEFERRED_SSAO_HISTORY_MAP, "history_map")

X(FXAA_TC_SCALE, "tc_scale")
X(FXAA_RCP_SCREEN_RES, "rcp_screen_res")
X(FXAA_RCP_FRAME_OPT, "rcp_frame_opt")
X(FXAA_RCP_FRAME_OPT2, "rcp_frame_opt2")

X(DOF_FOCAL_DISTANCE, "focal_distance")
X(DOF_BLUR_CONSTANT, "blur_constant")
X(DOF_TAN_PIXEL_ANGLE, "tan_pixel_angle")
X(DOF_MAGNIFICATION, "magnification")
X(DOF_MAX_COF, "max_cof")
X(DOF_RES_SCALE, "res_scale")
X(DOF_WIDTH, "dof_width")
X(DOF_HEIGHT, "dof_height")

X(DEFERRED_DEPTH, "depthMap")
X(DEFERRED_SHADOW0, "shadowMap0")
X(DEFERRED_SHADOW1, "shadowMap1")
X(DEFERRED_SHADOW2, "shadowMap2")
X(DEFERRED_SHADOW3, "shadowMap3")
X(DEFERRED_SHADOW4, "shadowMap4")
X(DEFERRED_SHADOW5, "shadowMap5")
X(POINT_SHADOW_FACE0, "pointShadowFace0")
X(POINT_SHADOW_FACE1, "pointShadowFace1")
X(POINT_SHADOW_FACE2, "pointShadowFace2")
X(POINT_SHADOW_FACE3, "pointShadowFace3")
X(POINT_SHADOW_FACE4, "pointShadowFace4")
X(POINT_SHADOW_FACE5, "pointShadowFace5")
X(DEFERRED_POSITION, "positionMap")
X(DEFERRED_DIFFUSE, "diffuseRect")
X(DEFERRED_SPECULAR, "specularRect")
X(DEFERRED_EMISSIVE, "emissiveRect")
X(EXPOSURE_MAP, "exposureMap")
X(DEFERRED_BRDF_LUT, "brdfLut")
X(DEFERRED_NOISE, "noiseMap")
X(DEFERRED_LIGHTFUNC, "lightFunc")
X(DEFERRED_LIGHT, "lightMap")
X(DEFERRED_BLOOM, "bloomMap")
X(DEFERRED_PROJECTION, "projectionMap")
X(DEFERRED_NORM_MATRIX, "norm_mat")
X(SPECULAR_COLOR, "specular_color")
X(ENVIRONMENT_INTENSITY, "env_intensity")

X(AVATAR_MATRIX, "matrixPalette")
X(AVATAR_TRANSLATION, "translationPalette")

X(WATER_SCREENTEX, "screenTex")
X(WATER_SCREENDEPTH, "screenDepth")
X(WATER_REFTEX, "refTex")
X(WATER_EXCLUSIONTEX, "exclusionTex")
X(WATER_EYEVEC, "eyeVec")
X(WATER_TIME, "time")
X(WATER_WAVE_DIR1, "waveDir1")
X(WATER_WAVE_DIR2, "waveDir2")
X(WATER_LIGHT_DIR, "lightDir")
X(WATER_SPECULAR, "specular")
X(WATER_SPECULAR_EXP, "lightExp")
X(WATER_FOGCOLOR, "waterFogColor")
X(WATER_FOGCOLOR_LINEAR, "waterFogColorLinear")
X(WATER_FOGDENSITY, "waterFogDensity")
X(WATER_FOGKS, "waterFogKS")
X(WATER_REFSCALE, "refScale")
X(WATER_WATERHEIGHT, "waterHeight")
X(WATER_WATERPLANE, "waterPlane")
X(WATER_NORM_SCALE, "normScale")
X(WATER_FRESNEL_SCALE, "fresnelScale")
X(WATER_FRESNEL_OFFSET, "fresnelOffset")
X(WATER_BLUR_MULTIPLIER, "blurMultiplier")
X(WATER_SUN_ANGLE, "sunAngle")
X(WATER_SCALED_ANGLE, "scaledAngle")
X(WATER_SUN_ANGLE2, "sunAngle2")
X(WATER_METALLIC, "waterMetallic") // // S24
X(WATER_ROUGHNESS_OVERRIDE, "waterRoughnessOverride") // // S24
X(WATER_SPECULAR_INTENSITY, "waterSpecularIntensity") // // S24
X(WATER_REFLECTION_INTENSITY, "waterReflectionIntensity") // // S24
X(WATER_COLOR_TINT, "waterColorTint") // // S24 Advanced
X(WATER_COLOR_TINT_ALPHA, "waterColorTintAlpha") // // S24 Advanced
X(WATER_FRESNEL_POWER, "waterFresnelPower") // // S24 Advanced
X(WATER_WAVE_SPEED, "waterWaveSpeed") // // S24 Advanced
X(WATER_SHORE_FADE_DISTANCE, "waterShoreFadeDistance") // // S24 Advanced
X(WATER_UNDERWATER_FOG_MULT, "waterUnderwaterFogMult") // // S24 Advanced
X(WATER_REFLECTION_WARMTH, "waterReflectionWarmth") // // S24 Advanced
X(WATER_COLOR_ABSORPTION_RATE, "waterColorAbsorptionRate") // // S24 Advanced

X(WL_CAMPOSLOCAL, "camPosLocal")

X(AVATAR_WIND, "gWindDir")
X(AVATAR_SINWAVE, "gSinWaveParams")
X(AVATAR_GRAVITY, "gGravity")

X(TERRAIN_DETAIL0, "detail_0")
X(TERRAIN_DETAIL1, "detail_1")
X(TERRAIN_DETAIL2, "detail_2")
X(TERRAIN_DETAIL3, "detail_3")

X(TERRAIN_ALPHARAMP, "alpha_ramp")
X(TERRAIN_PAINTMAP, "paint_map")

X(TERRAIN_DETAIL0_BASE_COLOR, "detail_0_base_color") // (GLTF)
X(TERRAIN_DETAIL1_BASE_COLOR, "detail_1_base_color") // (GLTF)
X(TERRAIN_DETAIL2_BASE_COLOR, "detail_2_base_color") // (GLTF)
X(TERRAIN_DETAIL3_BASE_COLOR, "detail_3_base_color") // (GLTF)
X(TERRAIN_DETAIL0_NORMAL, "detail_0_normal") // (GLTF)
X(TERRAIN_DETAIL1_NORMAL, "detail_1_normal") // (GLTF)
X(TERRAIN_DETAIL2_NORMAL, "detail_2_normal") // (GLTF)
X(TERRAIN_DETAIL3_NORMAL, "detail_3_normal") // (GLTF)
X(TERRAIN_DETAIL0_METALLIC_ROUGHNESS, "detail_0_metallic_roughness") // (GLTF)
X(TERRAIN_DETAIL1_METALLIC_ROUGHNESS, "detail_1_metallic_roughness") // (GLTF)
X(TERRAIN_DETAIL2_METALLIC_ROUGHNESS, "detail_2_metallic_roughness") // (GLTF)
X(TERRAIN_DETAIL3_METALLIC_ROUGHNESS, "detail_3_metallic_roughness") // (GLTF)
X(TERRAIN_DETAIL0_EMISSIVE, "detail_0_emissive") // (GLTF)
X(TERRAIN_DETAIL1_EMISSIVE, "detail_1_emissive") // (GLTF)
X(TERRAIN_DETAIL2_EMISSIVE, "detail_2_emissive") // (GLTF)
X(TERRAIN_DETAIL3_EMISSIVE, "detail_3_emissive") // (GLTF)

X(TERRAIN_BASE_COLOR_FACTORS, "baseColorFactors") // (GLTF)
X(TERRAIN_METALLIC_FACTORS, "metallicFactors") // (GLTF)
X(TERRAIN_ROUGHNESS_FACTORS, "roughnessFactors") // (GLTF)
X(TERRAIN_EMISSIVE_COLORS, "emissiveColors") // (GLTF)
X(TERRAIN_MINIMUM_ALPHAS, "minimum_alphas") // (GLTF)

X(REGION_SCALE, "region_scale") // (GLTF)

X(SHINY_ORIGIN, "origin")
X(DISPLAY_GAMMA, "display_gamma")

X(INSCATTER_RT, "inscatter")
X(SUN_SIZE, "sun_size")
X(FOG_COLOR, "fog_color")

// precomputed textures
X(TRANSMITTANCE_TEX, "transmittance_texture")
X(SCATTER_TEX, "scattering_texture")
X(SINGLE_MIE_SCATTER_TEX, "single_mie_scattering_texture")
X(ILLUMINANCE_TEX, "irradiance_texture")
X(BLEND_FACTOR, "blend_factor")

X(MOISTURE_LEVEL, "moisture_level")
X(DROPLET_RADIUS, "droplet_radius")
X(ICE_LEVEL, "ice_level")
X(RAINBOW_MAP, "rainbow_map")
X(HALO_MAP, "halo_map")

X(MOON_BRIGHTNESS, "moon_brightness")

X(CLOUD_VARIANCE, "cloud_variance")

X(REFLECTION_PROBE_AMBIANCE, "reflection_probe_ambiance")
X(REFLECTION_PROBE_MAX_LOD, "max_probe_lod")
X(REFLECTION_PROBE_STRENGTH, "probe_strength")
X(SH_INPUT_L1R, "sh_input_r")
X(SH_INPUT_L1G, "sh_input_g")
X(SH_INPUT_L1B, "sh_input_b")

X(SUN_MOON_GLOW_FACTOR, "sun_moon_glow_factor")
X(WATER_EDGE_FACTOR, "water_edge")
X(SUN_UP_FACTOR, "sun_up_factor")
X(MOONLIGHT_COLOR, "moonlight_color")

X(DEBUG_NORMAL_DRAW_LENGTH, "debug_normal_draw_length")

X(SMAA_EDGE_TEX, "edgesTex")
X(SMAA_AREA_TEX, "areaTex")
X(SMAA_SEARCH_TEX, "searchTex")
X(SMAA_BLEND_TEX, "blendTex")

// KRLV_TOUCHPOINT-adjacent: @camtextures/@setcam_textures - see
// krlv/README.md's Camera section, krlvCamDrawFogF.hlsl.
X(KRLV_CAMTEXTURES_STENCIL, "krlvStencilTex")
X(KRLV_CAMTEXTURES_SUBSTITUTE, "krlvSubstituteTex")

// Screen-space reflection result for deferred lighting (deferred/ssrF.hlsl).
X(SSR_BUFFER, "ssrBuffer")
X(SSR_HISTORY, "ssrHistory")


/**
 * @file DXShaderLibrary.cpp
 * @brief DXShaderLibrary implementation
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
 * Portions of this file derive from llshadermgr.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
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

#include "linden_common.h"
#include "DXShaderLibrary.h"
#include "DXRender.h"
#include "llfile.h"
#include "lldir.h"
#include "llsdutil.h"
#include "llsdserialize.h"
#include "hbxxh.h"

using std::vector;
using std::pair;
using std::make_pair;
using std::string;

// +--------------------------------------------------------------------------+
// | DXShaderLibrary - shader source loading, feature files, uniform names    |
// |                                                                          |
// | Origin tags:  [LL]  Linden logic or structure retained                   |
// |               [S24] S24-written, incl. DX versions of Linden functions   |
// | Sections:     STATE | LIFETIME | FEATURES | LOADING |                    |
// |               CACHE | RESERVED NAMES                                     |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE - the singleton                                                    |
// +--------------------------------------------------------------------------+

// [LL] set by the application (LLViewerShaderMgr)
DXShaderLibrary* DXShaderLibrary::sInstance = NULL;

// +--------------------------------------------------------------------------+
// | LIFETIME - construction and access                                       |
// +--------------------------------------------------------------------------+

// [LL] nothing to set up
DXShaderLibrary::DXShaderLibrary()
{
}

// [LL] members release themselves
DXShaderLibrary::~DXShaderLibrary()
{
}

// [LL] the singleton; fatal if the application has not made one
DXShaderLibrary* DXShaderLibrary::instance()
{
	if (NULL == sInstance)
	{
		LL_ERRS("Shaders") << "DXShaderLibrary should already have been instantiated by the application!" << LL_ENDL;
	}

	return sInstance;
}

// +--------------------------------------------------------------------------+
// | FEATURES - which files a program pulls in                                |
// +--------------------------------------------------------------------------+

// [LL] appends the feature files chosen by mFeatures. The order matters: a file must follow what it uses.
bool DXShaderLibrary::attachShaderFeatures(DXShaderProgram* shader)
{
	llassert_always(shader != NULL);
	DXShaderFeatures* features = &shader->mFeatures;

	if (features->attachNothing)
	{
		return true;
	}

	if (features->calculatesAtmospherics || features->hasGamma || features->isDeferred)
	{
		if (!shader->attachVertexObject("windlight/atmosphericsVarsV.hlsl"))
		{
			return false;
		}
	}

	if (features->calculatesLighting || features->calculatesAtmospherics)
	{
		if (!shader->attachVertexObject("windlight/atmosphericsHelpersV.hlsl"))
		{
			return false;
		}
	}

	if (features->calculatesLighting)
	{
		if (features->isSpecular)
		{
			if (!shader->attachVertexObject("lighting/lightFuncSpecularV.hlsl"))
			{
				return false;
			}

			if (!features->isAlphaLighting)
			{
				if (!shader->attachVertexObject("lighting/sumLightsSpecularV.hlsl"))
				{
					return false;
				}
			}

			if (!shader->attachVertexObject("lighting/lightSpecularV.hlsl"))
			{
				return false;
			}
		}
		else
		{
			if (!shader->attachVertexObject("lighting/lightFuncV.hlsl"))
			{
				return false;
			}

			if (!features->isAlphaLighting)
			{
				if (!shader->attachVertexObject("lighting/sumLightsV.hlsl"))
				{
					return false;
				}
			}

			if (!shader->attachVertexObject("lighting/lightV.hlsl"))
			{
				return false;
			}
		}
	}

	if (features->calculatesAtmospherics)
	{
		// srgbF serves both stages despite its name.
		if (!shader->attachVertexObject("environment/srgbF.hlsl"))
		{
			return false;
		}

		if (!shader->attachVertexObject("windlight/atmosphericsFuncs.hlsl")) {
			return false;
		}

		if (!shader->attachVertexObject("windlight/atmosphericsV.hlsl"))
		{
			return false;
		}
	}

	if (features->hasSkinning)
	{
		if (!shader->attachVertexObject("avatar/avatarSkinV.hlsl"))
		{
			return false;
		}
	}

	if (features->hasObjectSkinning)
	{
		shader->mRiggedVariant = shader;
		if (!shader->attachVertexObject("avatar/objectSkinV.hlsl"))
		{
			return false;
		}
	}

	if (!shader->attachVertexObject("deferred/textureUtilV.hlsl"))
	{
		return false;
	}

	if (!shader->attachFragmentObject("deferred/globalF.hlsl"))
	{
		return false;
	}

	if (features->hasSrgb || features->hasAtmospherics || features->calculatesAtmospherics || features->isDeferred)
	{
		if (!shader->attachFragmentObject("environment/srgbF.hlsl"))
		{
			return false;
		}
	}

	if (features->calculatesAtmospherics || features->hasGamma || features->isDeferred)
	{
		if (!shader->attachFragmentObject("windlight/atmosphericsVarsF.hlsl"))
		{
			return false;
		}
	}

	if (features->calculatesLighting || features->calculatesAtmospherics)
	{
		if (!shader->attachFragmentObject("windlight/atmosphericsHelpersF.hlsl"))
		{
			return false;
		}
	}

	// deferredUtil goes before shadows and AO, which use its position and normal helpers.
	if (features->isDeferred || features->hasReflectionProbes)
	{
		if (!shader->attachFragmentObject("deferred/deferredUtil.hlsl"))
		{
			return false;
		}
	}

	if (features->hasFullGBuffer)
	{
		if (!shader->attachFragmentObject("deferred/gbufferUtil.hlsl"))
		{
			return false;
		}
	}

	if (features->hasScreenSpaceReflections || features->hasReflectionProbes)
	{
		if (!shader->attachFragmentObject("deferred/screenSpaceReflUtil.hlsl"))
		{
			return false;
		}
	}

	if (features->hasShadows)
	{
		if (!shader->attachFragmentObject("deferred/shadowUtil.hlsl"))
		{
			return false;
		}
	}

	if (features->hasReflectionProbes)
	{
		if (!shader->attachFragmentObject("deferred/reflectionProbeF.hlsl"))
		{
			return false;
		}
	}

	if (features->hasAmbientOcclusion)
	{
		if (!shader->attachFragmentObject("deferred/aoUtil.hlsl"))
		{
			return false;
		}
	}

	if (features->hasGamma || features->isDeferred)
	{
		if (!shader->attachFragmentObject("windlight/gammaF.hlsl"))
		{
			return false;
		}
	}

	if (features->hasAtmospherics || features->isDeferred)
	{
		if (!shader->attachFragmentObject("windlight/atmosphericsFuncs.hlsl")) {
			return false;
		}

		if (!shader->attachFragmentObject("windlight/atmosphericsF.hlsl"))
		{
			return false;
		}
	}

	if (features->isPBRTerrain)
	{
		if (!shader->attachFragmentObject("deferred/pbrterrainUtilF.hlsl"))
		{
			return false;
		}
	}

	if (features->hasTonemap)
	{
		if (!shader->attachFragmentObject("deferred/tonemapUtilF.hlsl"))
		{
			return false;
		}
	}

	if (features->hasAtmospherics)
	{
		if (!shader->attachFragmentObject("environment/waterFogF.hlsl"))
		{
			return false;
		}
	}

	if (features->hasLighting)
	{
		if (features->mIndexedTextureChannels <= 1)
		{
			if (features->hasAlphaMask)
			{
				if (!shader->attachFragmentObject("lighting/lightAlphaMaskNonIndexedF.hlsl"))
				{
					return false;
				}
			}
			else
			{
				if (!shader->attachFragmentObject("lighting/lightNonIndexedF.hlsl"))
				{
					return false;
				}
			}
		}
		else
		{
			if (features->hasAlphaMask)
			{
				if (!shader->attachFragmentObject("lighting/lightAlphaMaskF.hlsl"))
				{
					return false;
				}
			}
			else
			{
				if (!shader->attachFragmentObject("lighting/lightF.hlsl"))
				{
					return false;
				}
			}
			shader->mFeatures.mIndexedTextureChannels = llmax(DXShaderProgram::sIndexedTextureChannels, 1);
		}
	}

	if (features->mIndexedTextureChannels <= 1)
	{
		if (!shader->attachVertexObject("objects/nonindexedTextureV.hlsl"))
		{
			return false;
		}
	}
	else
	{
		if (!shader->attachVertexObject("objects/indexedTextureV.hlsl"))
		{
			return false;
		}
	}

	return true;
}

// +--------------------------------------------------------------------------+
// | LOADING - disk to source maps                                            |
// +--------------------------------------------------------------------------+

// [S24] reads one file, adds diffuseLookup() where asked and stores it under its name for its stage
bool DXShaderLibrary::loadShaderFile(const std::string& filename, S32& shader_level, DXShaderStage type, std::map<std::string, std::string>* defines, S32 texture_index_channels, bool attaches_deferred_util)
{
	if (filename.empty())
	{
		LL_WARNS("ShaderLoading") << "tried loading empty filename" << LL_ENDL;
		return false;
	}

	LLFILE* file = NULL;

	S32 try_gpu_class = shader_level;

	std::string open_file_name;

	// A settings reload asks for every file again, so the raw text is cached per name and
	// level. Rebuild Shaders and Purge Shader Cache clear it.
	const std::string raw_cache_key = filename + "@" + std::to_string(try_gpu_class);
	std::string source_text;
	bool have_source = false;
	{
		auto cached = mRawShaderFileTextCache.find(raw_cache_key);
		if (cached != mRawShaderFileTextCache.end())
		{
			source_text = cached->second;
			have_source = true;
		}
	}

	// Below lighting level 3 one file has a separate body. Only the disk read is redirected.
	std::string disk_filename = filename;
	if (try_gpu_class < 3 && disk_filename == "lighting/sumLightsSpecularV.hlsl")
	{
		disk_filename = "lighting/sumLightsSpecularV_lowSpec.hlsl";
	}

	if (!have_source)
	{
		open_file_name = getShaderDirPrefix() + disk_filename;

		LL_DEBUGS("ShaderLoading") << "Looking in " << open_file_name << LL_ENDL;
		file = LLFile::fopen(open_file_name, "r");
	if (file == NULL)
	{
        if (gDirUtilp->fileExists(open_file_name))
        {
            LL_WARNS("ShaderLoading") << "Shader file failed to open: " << open_file_name << LL_ENDL;
        }
        else
        {
            LL_WARNS("ShaderLoading") << "Shader file not found: " << open_file_name << LL_ENDL;
        }
        return false;
    }

	{
		char line_buf[1024];
		while (fgets(line_buf, sizeof(line_buf), file) != NULL)
		{
			source_text += line_buf;
		}
	}
	fclose(file);

	// D3DCompile takes text, not a file, so a BOM would land mid-source.
	if (source_text.compare(0, 3, "\xEF\xBB\xBF") == 0)
	{
		source_text.erase(0, 3);
	}

		mRawShaderFileTextCache[raw_cache_key] = source_text;
	}

	if (type == DXShaderStage::Pixel && texture_index_channels > 0)
	{
		// Include guarded: several attached files can carry the marker, and HLSL rejects a redefinition.
		std::string extra = "#ifndef LL_DIFFUSELOOKUP_DECLARED\n#define LL_DIFFUSELOOKUP_DECLARED\n";
		extra += "#define HAS_DIFFUSE_LOOKUP 1\n";
		// deferredUtil holds t0-t3, reflectionProbeF t4 and shadowUtil t10-t15, so indexed textures move to
		// t5 when deferredUtil is attached. They cannot go past s15: SM5 has 16 sampler slots.
		const S32 kIndexedTexRegisterBase = attaches_deferred_util ? 5 : 0;
		for (S32 i = 0; i < texture_index_channels; ++i)
		{
			extra += llformat("Texture2D tex%d : register(t%d);\n", i, kIndexedTexRegisterBase + i);
			extra += llformat("SamplerState tex%dSampler : register(s%d);\n", i, kIndexedTexRegisterBase + i);
		}

		if (texture_index_channels > 1)
		{
			extra += "static int vary_texture_index;\n";
		}

		extra += "float4 diffuseLookup(float2 texcoord)\n{\n";
		if (texture_index_channels == 1)
		{
			extra += "    return tex0.Sample(tex0Sampler, texcoord);\n}\n";
		}
		else
		{
			extra += "    switch (vary_texture_index)\n    {\n";
			for (S32 i = 0; i < texture_index_channels; ++i)
			{
				extra += llformat("        case %d: return tex%d.Sample(tex%dSampler, texcoord);\n", i, i, i);
			}
			extra += "        default: return float4(1,0,1,1);\n    }\n}\n";
		}
		extra += "#endif\n";

		const std::string marker = "/*[EXTRA_CODE_HERE]*/";
		size_t marker_pos = source_text.find(marker);
		if (marker_pos != std::string::npos)
		{
			source_text.replace(marker_pos, marker.length(), extra);
		}
	}

	if (type == DXShaderStage::Vertex)
	{
		mVertexShaderSourceText[filename] = source_text;
	}
	else if (type == DXShaderStage::Pixel)
	{
		mFragmentShaderSourceText[filename] = source_text;
	}

	shader_level = try_gpu_class;
	return true;
}

// +--------------------------------------------------------------------------+
// | CACHE - the on-disk bytecode cache                                       |
// +--------------------------------------------------------------------------+

// [LL] deletes the shader_cache folder, which holds DXShader's bytecode
void DXShaderLibrary::clearShaderCache()
{
	std::string shader_cache = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "shader_cache");
    LL_INFOS("ShaderMgr") << "Removing shader cache at " << shader_cache << LL_ENDL;
	const std::string mask = "*";
	gDirUtilp->deleteFilesInDir(shader_cache, mask);
    LLFile::rmdir(shader_cache);
}

// +--------------------------------------------------------------------------+
// | RESERVED NAMES - attribute and uniform slots                             |
// +--------------------------------------------------------------------------+

// [LL] fills both name lists. A duplicate uniform name is fatal.
void DXShaderLibrary::initAttribsAndUniforms()
{
	// Order must match the attribute enum in DXVertexBuffer.h.
	mReservedAttribs.push_back("position");
	mReservedAttribs.push_back("normal");
	mReservedAttribs.push_back("texcoord0");
	mReservedAttribs.push_back("texcoord1");
	mReservedAttribs.push_back("texcoord2");
	mReservedAttribs.push_back("texcoord3");
	mReservedAttribs.push_back("diffuse_color");
	mReservedAttribs.push_back("emissive");
	mReservedAttribs.push_back("tangent");
	mReservedAttribs.push_back("weight");
	mReservedAttribs.push_back("weight4");
	mReservedAttribs.push_back("clothing");
	mReservedAttribs.push_back("joint");
	mReservedAttribs.push_back("texture_index");

#define X(id, name) mReservedUniforms.push_back(name);
#include "DXReservedUniforms.inl"
#undef X

	llassert(mReservedUniforms.size() == END_RESERVED_UNIFORMS);

	std::set<std::string> dupe_check;

	for (U32 i = 0; i < mReservedUniforms.size(); ++i)
	{
		if (dupe_check.find(mReservedUniforms[i]) != dupe_check.end())
		{
			LL_ERRS() << "Duplicate reserved uniform name found: " << mReservedUniforms[i] << LL_ENDL;
		}
		dupe_check.insert(mReservedUniforms[i]);
	}
}

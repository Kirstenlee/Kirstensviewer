/**
 * @file DXShaderSource.cpp
 * @brief DXShaderProgram source assembly: defines header, feature files and input injection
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
 * Portions of this file derive from llglslshader.cpp of the Second Life Viewer and remain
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

#include "DXShaderProgram.h"
#include "DXShaderLibrary.h"

// +--------------------------------------------------------------------------+
// | DXShaderSource - builds the HLSL text of each stage of a DXShaderProgram |
// |                                                                          |
// | Origin tags:  [LL]  Linden logic or structure retained                   |
// |               [S24] S24-written, incl. DX versions of Linden functions   |
// | Sections:     HELPERS | ASSEMBLY                                         |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | HELPERS - file-local                                                     |
// +--------------------------------------------------------------------------+

namespace
{
	// [S24] the text with // and /* */ comments blanked, so a setting named only in a comment does
	// not key that shader on it. The tree has no string literal holding either marker.
	std::string withoutComments(const std::string& text)
	{
		std::string out = text;
		const size_t len = out.size();
		for (size_t i = 0; i + 1 < len; ++i)
		{
			if (out[i] != '/')
			{
				continue;
			}
			if (out[i + 1] == '/')
			{
				for (; i < len && out[i] != '\n'; ++i) { out[i] = ' '; }
			}
			else if (out[i + 1] == '*')
			{
				size_t end = out.find("*/", i + 2);
				end = end == std::string::npos ? len : end + 2;
				for (; i < end; ++i) { if (out[i] != '\n') { out[i] = ' '; } }
				--i;
			}
		}
		return out;
	}

	// [S24] true if `identifier` is a whole word in `text`; no ## or # macro use exists in the
	// shader tree.
	bool referencesIdentifier(const std::string& text, const std::string& identifier)
	{
		size_t pos = 0;
		while ((pos = text.find(identifier, pos)) != std::string::npos)
		{
			bool left_ok = (pos == 0) || !(isalnum((unsigned char)text[pos - 1]) || text[pos - 1] == '_');
			size_t end = pos + identifier.size();
			bool right_ok = (end >= text.size()) || !(isalnum((unsigned char)text[end]) || text[end] == '_');
			if (left_ok && right_ok)
			{
				return true;
			}
			pos = end;
		}
		return false;
	}

	// [S24] the #define block in front of a stage. Only defines the body refers to are written, so one
	// setting does not change every source and empty the bytecode cache. Per-shader defines win.
	std::string buildDXShaderHeader(bool is_fragment, const DXShaderProgram::defines_map_t& defines, const std::string& body)
	{
		std::string out = is_fragment ? "#define FRAGMENT_SHADER 1\n" : "#define VERTEX_SHADER 1\n";

		out += "#define GBUFFER_FLAG_SKIP_ATMOS 0.0\n";
		out += "#define GBUFFER_FLAG_HAS_ATMOS 0.34\n";
		out += "#define GBUFFER_FLAG_HAS_PBR 0.67\n";
		out += "#define GBUFFER_FLAG_HAS_HDRI 1.0\n";
		out += "#define GET_GBUFFER_FLAG(data, flag) (abs(data-flag)< 0.1)\n";

		const std::string code = withoutComments(body);

		for (auto& d : defines)
		{
			if (referencesIdentifier(code, d.first))
			{
				out += "#define " + d.first + " " + d.second + "\n";
			}
		}

		for (auto& d : DXShaderProgram::sGlobalDefines)
		{
			if (defines.find(d.first) == defines.end() && referencesIdentifier(code, d.first))
			{
				out += "#define " + d.first + " " + d.second + "\n";
			}
		}

		return out;
	}
}

// +--------------------------------------------------------------------------+
// | ASSEMBLY - entry files, feature files, header and injections             |
// +--------------------------------------------------------------------------+

// [S24] fills mDXVertexSource and mDXPixelSource; safe to repeat
bool DXShaderProgram::buildDXSource()
{
	sInstances.insert(this);

	llassert_always(!mShaderFiles.empty());

	mDXVertexSource.clear();
	mDXPixelSource.clear();

	// The program's own files first, then the features. The order is the concatenation order.
	for (auto& file : mShaderFiles)
	{
		bool ok = DXShaderLibrary::instance()->loadShaderFile(file.first, mShaderLevel, file.second, &mDefines, mFeatures.mIndexedTextureChannels, mFeatures.isDeferred || mFeatures.hasReflectionProbes);
		if (!ok)
		{
			LL_SHADER_LOADING_WARNS() << "Failed to load " << file.first << " for shader " << mName << LL_ENDL;
			return false;
		}

		if (file.second == DXShaderStage::Vertex)
		{
			mDXVertexSource += DXShaderLibrary::instance()->mVertexShaderSourceText[file.first];
		}
		else if (file.second == DXShaderStage::Pixel)
		{
			mDXPixelSource += DXShaderLibrary::instance()->mFragmentShaderSourceText[file.first];
		}
	}

	if (!DXShaderLibrary::instance()->attachShaderFeatures(this))
	{
		return false;
	}

	if (!mDXVertexSource.empty())
	{
		// Includes first, so a shared struct exists before its users. Unused injections do nothing.
		DXShader::resolveIncludes(mDXVertexSource);
		DXShader::injectSkinningInputs(mDXVertexSource);
		DXShader::injectTextureIndexInputs(mDXVertexSource);
		mDXVertexSource = buildDXShaderHeader(false, mDefines, mDXVertexSource) + mDXVertexSource;
	}
	if (!mDXPixelSource.empty())
	{
		DXShader::resolveIncludes(mDXPixelSource);
		mDXPixelSource = buildDXShaderHeader(true, mDefines, mDXPixelSource) + mDXPixelSource;
	}

	return true;
}

// [S24] appends a loaded feature file to the vertex source
bool DXShaderProgram::attachVertexObject(std::string object_path)
{
	auto iter = DXShaderLibrary::instance()->mVertexShaderSourceText.find(object_path);
	if (iter != DXShaderLibrary::instance()->mVertexShaderSourceText.end())
	{
		mDXVertexSource += iter->second;
		return true;
	}

	LL_SHADER_LOADING_WARNS() << "Attempting to attach shader object: '" << object_path << "' that hasn't been compiled." << LL_ENDL;
	return false;
}

// [S24] appends a loaded feature file to the pixel source
bool DXShaderProgram::attachFragmentObject(std::string object_path)
{
	auto iter = DXShaderLibrary::instance()->mFragmentShaderSourceText.find(object_path);
	if (iter != DXShaderLibrary::instance()->mFragmentShaderSourceText.end())
	{
		mDXPixelSource += iter->second;
		return true;
	}

	LL_SHADER_LOADING_WARNS() << "Attempting to attach shader object: '" << object_path << "' that hasn't been compiled." << LL_ENDL;
	return false;
}

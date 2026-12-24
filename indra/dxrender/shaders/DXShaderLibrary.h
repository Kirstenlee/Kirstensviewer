/**
 * @file DXShaderLibrary.h
 * @brief Shader source loading, attached feature files and the reserved uniform table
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

#ifndef DXSHADERLIBRARY_H
#define DXSHADERLIBRARY_H

#include "DXShaderProgram.h"

// +--------------------------------------------------------------------------+
// | DXShaderLibrary - shader source loading, feature files, uniform names    |
// |                                                                          |
// | Origin tags:  [LL]  Linden logic or structure retained                   |
// |               [S24] S24-written, incl. DX versions of Linden functions   |
// | Sections:     TYPES | LIFETIME | BUILD | CACHE | STATE                   |
// +--------------------------------------------------------------------------+

class DXShaderLibrary
{
public:
    // +--------------------------------------------------------------------------+
    // | TYPES                                                                    |
    // +--------------------------------------------------------------------------+

    // [LL] reserved uniform slots, one per row of DXReservedUniforms.inl
    // clang-format off
    typedef enum
    {
#define X(id, name) id,
#include "DXReservedUniforms.inl"
#undef X
        END_RESERVED_UNIFORMS
    } eReservedUniforms;
    // clang-format on

    // +--------------------------------------------------------------------------+
    // | LIFETIME                                                                 |
    // +--------------------------------------------------------------------------+

    DXShaderLibrary();                  // [LL]
    virtual ~DXShaderLibrary();         // [LL]

    // [LL] the application's instance
    static DXShaderLibrary * instance();
    // [LL] fills the reserved name lists
    virtual void initAttribsAndUniforms(void);

    // +--------------------------------------------------------------------------+
    // | BUILD                                                                    |
    // +--------------------------------------------------------------------------+

    // [LL] appends the feature files chosen by the program's mFeatures
    bool attachShaderFeatures(DXShaderProgram * shader);
    // [S24] loads one file into the source map of its stage. Pass attaches_deferred_util when the program also
    // attaches deferredUtil.hlsl (deferred or reflection probes): indexed texture registers move clear of it.
    bool loadShaderFile(const std::string& filename, S32 & shader_level, DXShaderStage type, std::map<std::string, std::string>* defines = NULL, S32 texture_index_channels = -1, bool attaches_deferred_util = false);

    // [LL] supplied by the application
    virtual std::string getShaderDirPrefix(void) = 0;
    virtual void updateShaderUniforms(DXShaderProgram * shader) = 0;

    // +--------------------------------------------------------------------------+
    // | CACHE                                                                    |
    // +--------------------------------------------------------------------------+

    // [LL] deletes the shader_cache folder, including DXShader's bytecode
    void clearShaderCache();
    // [S24] forget loaded file text, so edited .hlsl files are read again
    void clearRawShaderFileCache() { mRawShaderFileTextCache.clear(); }

    // +--------------------------------------------------------------------------+
    // | STATE                                                                    |
    // +--------------------------------------------------------------------------+

protected:
    // [LL] vertex attribute names, in reserved-slot order
    std::vector<std::string> mReservedAttribs;

private:
    friend class DXShaderProgram; // reads the source maps and the uniform names

    // [S24] raw file text keyed by "<filename>@<shader level>"
    std::map<std::string, std::string> mRawShaderFileTextCache;

    // [S24] loaded source of each stage, keyed by file name
    std::map<std::string, std::string> mVertexShaderSourceText;
    std::map<std::string, std::string> mFragmentShaderSourceText;

    // [LL] uniform names, indexed by eReservedUniforms
    std::vector<std::string> mReservedUniforms;

protected:
    // [LL] the singleton
    static DXShaderLibrary * sInstance;
};

#endif

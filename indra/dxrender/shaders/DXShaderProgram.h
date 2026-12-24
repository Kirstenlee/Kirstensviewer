/**
 * @file DXShaderProgram.h
 * @brief One HLSL shader program: its source files, permutations, uniforms and texture channels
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
 * Portions of this file derive from llglslshader.h of the Second Life Viewer and remain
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

#ifndef DXSHADERPROGRAM_H
#define DXSHADERPROGRAM_H

#include "DXRender.h"
#include "llstaticstringtable.h"
#include <boost/json.hpp>
#include <unordered_map>

#include "DXShader.h"
#include "DXDevice.h"

// +--------------------------------------------------------------------------+
// | DXShaderProgram - one shader program and the values cached for it        |
// |                                                                          |
// | Origin tags:  [LL]  Linden logic or structure retained                   |
// |               [S24] S24-written, incl. DX versions of Linden functions   |
// | Sections:     TYPES | STATE | LIFETIME | BUILD | BINDING |               |
// |               TEXTURES | UNIFORMS | PROFILING                            |
// +--------------------------------------------------------------------------+

// [LL] which shared feature files and lighting paths a program uses
class DXShaderFeatures
{
public:
    S32 mIndexedTextureChannels = 0;
    bool calculatesLighting = false;
    bool calculatesAtmospherics = false;
    bool hasLighting = false;
    bool isAlphaLighting = false;
    bool isSpecular = false;
    bool hasSkinning = false;
    bool hasObjectSkinning = false;
    bool hasAtmospherics = false;
    bool hasGamma = false;
    bool hasShadows = false;
    bool hasAmbientOcclusion = false;
    bool hasSrgb = false;
    bool isDeferred = false;
    bool hasFullGBuffer = false;
    bool hasScreenSpaceReflections = false;
    bool hasAlphaMask = false;
    bool hasReflectionProbes = false;
    bool attachNothing = false;
    bool isPBRTerrain = false;
    bool hasTonemap = false;
};

// [LL] uniform values recorded now and applied to a program later
class DXShaderProgram;

class DXShaderUniforms
{
public:

    template<typename T>
    struct UniformSetting
    {
        S32 mUniform{ 0 };
        T mValue{};
    };

    typedef UniformSetting<S32> IntSetting;
    typedef UniformSetting<F32> FloatSetting;
    typedef UniformSetting<LLVector4> VectorSetting;
    typedef UniformSetting<LLVector3> Vector3Setting;

    void clear()
    {
        mIntegers.resize(0);
        mFloats.resize(0);
        mVectors.resize(0);
        mVector3s.resize(0);
    }

    void uniform1i(S32 index, S32 value)
    {
        mIntegers.push_back({ index, value });
    }

    void uniform1f(S32 index, F32 value)
    {
        mFloats.push_back({ index, value });
    }

    void uniform4fv(S32 index, const LLVector4& value)
    {
        mVectors.push_back({ index, value });
    }

    void uniform4fv(S32 index, const F32* value)
    {
        mVectors.push_back({ index, LLVector4(value) });
    }

    void uniform3fv(S32 index, const LLVector3& value)
    {
        mVector3s.push_back({ index, value });
    }

    void uniform3fv(S32 index, const F32* value)
    {
        mVector3s.push_back({ index, LLVector3(value) });
    }

    void apply(DXShaderProgram* shader);

private:
    std::vector<IntSetting> mIntegers;
    std::vector<FloatSetting> mFloats;
    std::vector<VectorSetting> mVectors;
    std::vector<Vector3Setting> mVector3s;
};
class DXShaderProgram
{
public:
    // +--------------------------------------------------------------------------+
    // | TYPES                                                                    |
    // +--------------------------------------------------------------------------+

    // [LL] shared constants added as defines by addConstant()
    enum eShaderConsts
    {
        SHADER_CONST_CLOUD_MOON_DEPTH
        , SHADER_CONST_STAR_DEPTH
        , NUM_SHADER_CONSTS
    };

    // [LL] which sky or water settings update this program's uniforms
    typedef enum
    {
        SG_DEFAULT = 0,
        SG_SKY,
        SG_WATER,
        SG_ANY,
        SG_COUNT
    } eGroup;

    // [LL] constant buffer slots by block name
    enum UniformBlock : U32
    {
        UB_REFLECTION_PROBES,
        UB_GLTF_JOINTS,
        UB_GLTF_NODES,
        UB_GLTF_MATERIALS,
        NUM_UNIFORM_BLOCKS
    };

    // [LL] GLTF variant index bits
    struct GLTFVariant
    {
        constexpr static U8 ALPHA_BLEND = 1;
        constexpr static U8 RIGGED = 2;
        constexpr static U8 UNLIT = 4;
        constexpr static U8 MULTI_UV = 8;
    };

    constexpr static U8 NUM_GLTF_VARIANTS = 16;

    // [LL] ordered, so the block of defines is always written the same way
    typedef std::map<std::string, std::string> defines_map_t;

    // +--------------------------------------------------------------------------+
    // | STATE                                                                    |
    // +--------------------------------------------------------------------------+

    // [LL] built programs, the current one, and settings shared by all
    static std::set<DXShaderProgram*> sInstances;
    static bool sProfileEnabled;
    static DXShaderProgram* sCurBoundShaderPtr;
    static S32 sIndexedTextureChannels;
    static defines_map_t sGlobalDefines;

    // [LL] what DXRender last uploaded to this program
    U32 mMatHash[DXRender::NUM_MATRIX_MODES];
    U32 mLightHash;

    // [LL] vertex attributes the shader reads (bits of DXVertexBuffer::getTypeMask())
    U32 mAttributeMask;
    // [S24] texture register of each reserved uniform, or -1
    std::vector<S32> mTexture;
    // [LL] setup: lighting level, settings group, uniform refresh flag, features, files, name
    S32 mShaderLevel;
    S32 mShaderGroup;
    bool mUniformsDirty;
    DXShaderFeatures mFeatures;
    std::vector< std::pair< std::string, DXShaderStage > > mShaderFiles;
    std::string mName;

    // [S24] glow shaders take the emissive vertex stream in COLOR0; rigged variants copy this
    bool mEmissiveInColor0 = false;

    // [LL] defines of this program
    defines_map_t mDefines;

    // [S24] assembled HLSL text and compiled shader of each stage
    std::string mDXVertexSource;
    std::string mDXPixelSource;
    DXShader mDXVertexShader;
    DXShader mDXPixelShader;

    // [LL] profiling results read by the benchmark (llglsandbox.cpp)
    U64 mTimeElapsed;
    U64 mSamplesDrawn;

    // [LL] skinned twin of this program, GLTF variants, alpha pool fast path flag
    DXShaderProgram* mRiggedVariant = nullptr;
    std::vector<DXShaderProgram> mGLTFVariants;
    bool mCanBindFast = false;

    // +--------------------------------------------------------------------------+
    // | LIFETIME                                                                 |
    // +--------------------------------------------------------------------------+

    DXShaderProgram();                  // [LL] empty program
    ~DXShaderProgram();                 // [LL]
    void unload();                      // [LL] forgets the setup and the compiled shaders

    // +--------------------------------------------------------------------------+
    // | BUILD                                                                    |
    // +--------------------------------------------------------------------------+

    // [S24] compiles the entry files plus the attached feature files
    bool createShader();
    // [S24] the text half of createShader(), for the startup prefetch. Main thread only: it reads the
    // library's unsynchronised source caches.
    bool buildDXSource();
    // [S24] both stages have a D3D11 shader object
    bool isComplete() const { return mDXVertexShader.getVS() != nullptr && mDXPixelShader.getPS() != nullptr; }

    // [LL] defines for this program
    void clearPermutations();
    void addPermutation(std::string name, std::string value);
    void addPermutations(const std::map<std::string, std::string>& defines)
    {
        mDefines.insert(defines.begin(), defines.end());
    }
    void addConstant(const DXShaderProgram::eShaderConsts shader_const);

    // +--------------------------------------------------------------------------+
    // | BINDING                                                                  |
    // +--------------------------------------------------------------------------+

    void bind();                        // [S24] make current
    void bind(bool rigged);             // [LL] this program or its rigged variant
    void bind(U8 variant);              // [LL] a GLTF variant
    static void unbind();               // [S24] nothing current

    // +--------------------------------------------------------------------------+
    // | TEXTURES                                                                 |
    // +--------------------------------------------------------------------------+

    // [LL] channel control for a reserved uniform; each returns the channel or -1
    S32 enableTexture(S32 uniform, DXTexUnit::eTextureType mode = DXTexUnit::TT_TEXTURE);
    S32 disableTexture(S32 uniform, DXTexUnit::eTextureType mode = DXTexUnit::TT_TEXTURE);
    S32 getTextureChannel(S32 uniform) const;

    // [S24] bind to a reserved uniform; `stencil` selects a target's stencil plane (used by KRLV)
    S32 bindTexture(S32 uniform, DXTextureBase* texture, DXTexUnit::eTextureType mode = DXTexUnit::TT_TEXTURE);
    S32 bindTexture(S32 uniform, DXRenderTarget* texture, bool depth = false, DXTexUnit::eTextureFilterOptions mode = DXTexUnit::TFO_BILINEAR, U32 index = 0, bool stencil = false);
    S32 bindTexture(S32 uniform, DXCubeTexture* cubeTexture);

    // +--------------------------------------------------------------------------+
    // | UNIFORMS                                                                 |
    // +--------------------------------------------------------------------------+

    // [S24] by reserved uniform index
    void uniform1i(U32 index, S32 i);
    void uniform1f(U32 index, F32 v);
    void uniform2f(U32 index, F32 x, F32 y);
    void uniform3f(U32 index, F32 x, F32 y, F32 z);
    void uniform4f(U32 index, F32 x, F32 y, F32 z, F32 w);
    void uniform1fv(U32 index, U32 count, const F32* v);
    void uniform2fv(U32 index, U32 count, const F32* v);
    void uniform3fv(U32 index, U32 count, const F32* v);
    void uniform4fv(U32 index, U32 count, const F32* v);
    void uniformMatrix3fv(U32 index, U32 count, bool transpose, const F32* v);
    void uniformMatrix3x4fv(U32 index, U32 count, bool transpose, const F32* v);
    void uniformMatrix4fv(U32 index, U32 count, bool transpose, const F32* v);

    // [S24] by name
    void uniform1i(const LLStaticHashedString& uniform, S32 i);
    void uniform1f(const LLStaticHashedString& uniform, F32 v);
    void uniform2f(const LLStaticHashedString& uniform, F32 x, F32 y);
    void uniform3f(const LLStaticHashedString& uniform, F32 x, F32 y, F32 z);
    void uniform4f(const LLStaticHashedString& uniform, F32 x, F32 y, F32 z, F32 w);
    void uniform1fv(const LLStaticHashedString& uniform, U32 count, const F32* v);
    void uniform2fv(const LLStaticHashedString& uniform, U32 count, const F32* v);
    void uniform3fv(const LLStaticHashedString& uniform, U32 count, const F32* v);
    void uniform4fv(const LLStaticHashedString& uniform, U32 count, const F32* v);
    void uniform4uiv(const LLStaticHashedString& uniform, U32 count, const U32* v);
    void uniformMatrix4fv(const LLStaticHashedString& uniform, U32 count, bool transpose, const F32* v);

    // [LL] alpha test threshold
    void setMinimumAlpha(F32 minimum);

    // +--------------------------------------------------------------------------+
    // | PROFILING                                                                |
    // +--------------------------------------------------------------------------+

    // [LL] a profile run over every program
    static void initProfile();
    static void finishProfile(boost::json::value& stats=sDefaultStats);
    // [S24] time this program's draws; `for_runtime` times without a run, `force_read` blocks for the result
    void placeProfileQuery(bool for_runtime = false);
    bool readProfileQuery(bool for_runtime = false, bool force_read = false);

private:
    friend class DXShaderLibrary; // attaches the feature files

    // [S24] build steps
    bool createShaderDX();
    bool attachFragmentObject(std::string object);
    bool attachVertexObject(std::string object);
    void unloadInternal();

    // [LL] per-program statistics
    void clearStats();
    void dumpStats(boost::json::object& stats);

    // [S24] bind() warns once per program that failed to compile
    bool mLoggedIncompleteBind = false;

    // [S24] a disjoint query around two timestamps, plus sample and primitive counts
    struct DXProfileQueries
    {
        ID3D11Query* disjoint = nullptr;
        ID3D11Query* timestampBegin = nullptr;
        ID3D11Query* timestampEnd = nullptr;
        ID3D11Query* occlusion = nullptr;
        ID3D11Query* pipelineStats = nullptr;

        void reset();
    };
    DXProfileQueries mDXProfileQueries;
    bool mProfilePending = false;

    // [LL] counters and run totals
    U32 mTrianglesDrawn;
    U32 mBinds;
    static U64 sTotalTimeElapsed;
    static U32 sTotalTrianglesDrawn;
    static U64 sTotalSamplesDrawn;
    static U32 sTotalBinds;
    static boost::json::value sDefaultStats;
};

// [LL] programs llui and llappearance use, declared here so those libraries link
extern DXShaderProgram         gUIProgram;
// [S24] rotates the texel's hue (uiHueShiftF.hlsl), for recolouring UI art
extern DXShaderProgram         gUIHueShiftProgram;
extern DXShaderProgram         gSolidColorProgram;
extern DXShaderProgram         gKVShapeProgram;
extern DXShaderProgram         gKVFrameProgram;
extern DXShaderProgram         gAlphaMaskProgram;

#endif

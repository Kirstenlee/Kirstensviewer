/**
 * @file DXShader.h
 * @brief HLSL shader compile, cache and binding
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

#pragma once
#include <d3d11.h>
#include <string>
#include <unordered_map>
#include <vector>
#include <atomic>
#include <cstdint>

// Compiles + owns one program's D3D11 vertex/pixel shader pair. Unlike GL,
// there is no separate link step - DXShaderProgram::createShaderDX() hands this
// class one fully concatenated HLSL blob per stage (entry file text + all
// attached utility files' text) and this class compiles+creates the shader
// object directly.
// Stage a shader source file belongs to. Geometry files are listed by one debug
// shader but not compiled: only Vertex and Pixel sources are collected.
enum class DXShaderStage
{
    Vertex,
    Pixel,
    Geometry
};

class DXShader
{
public:
    ~DXShader() { reset(); }

    bool compileVertexShader(const std::string& source, const std::string& debugName);
    bool compilePixelShader(const std::string& source, const std::string& debugName);
    void reset();

    // Device-independent D3DCompile()-only warm-up: compiles (or loads from
    // the disk cache) source into a throwaway blob and immediately releases
    // it, purely to populate the disk cache ahead of a later real
    // compileVertexShader()/compilePixelShader() call. Safe to call from any
    // thread, unlike compileVertexShader()/compilePixelShader() themselves:
    // D3DCompile() has no ID3D11Device dependency, and the disk-cache
    // read/write touches only its own content-hashed file. This project's
    // device is created with D3D11_CREATE_DEVICE_SINGLETHREADED
    // (DXDevice.cpp) precisely because nothing else here calls the device
    // off the main thread - CreateVertexShader()/CreatePixelShader() must
    // stay that way.
    static void prefetchVertexShader(const std::string& source, const std::string& debugName);
    static void prefetchPixelShader(const std::string& source, const std::string& debugName);

    // DX-native shader bytecode disk cache master switch - set once from
    // RenderDXShaderCacheEnabled via settings_to_globals() (llappviewer.cpp)
    // before gPipeline.init() runs, since dxrender has no link to newview's
    // gSavedSettings. GL's own equivalent (glProgramBinary()-based) has no
    // DX_RENDER equivalent and was removed as dead code (DXShaderLibrary.cpp).
    // Caches the raw D3DCompile() bytecode blob to the same shader_cache
    // folder GL's cache used (same purge/reset mechanisms work on it
    // unmodified - see DXShaderLibrary::clearShaderCache()), keyed by a
    // hash of the exact final concatenated HLSL text - any permutation/
    // feature/shader-level change naturally produces a different key. See
    // isCacheEligible()'s comment in the .cpp for why blanket coverage is
    // safe.
    static bool sShaderCacheEnabled;

    // Dev-only shader audit (DXShaderAudit setting): bypasses the bytecode cache and, for every compile, writes the
    // final source to logs/shader_audit/ and a row of compile time and compiled-shader statistics to
    // logs/shader_audit.csv. Off by default; read once at startup before shaders compile.
    static bool sAuditEnabled;

    // Compiles done and microseconds spent inside D3DCompile since launch; any thread may add. KVblackbox reads the
    // per-frame difference so a frame that compiled a shader can say so.
    static std::atomic<uint32_t> sCompileCount;
    static std::atomic<uint64_t> sCompileMicros;

    // Returns sShaderCacheEnabled - kept as its own function (rather than a
    // bare `if (sShaderCacheEnabled)` at each call site) so a future
    // exception can be reintroduced here without touching callers again, per
    // its own comment in the .cpp. Public because DXShader.cpp's file-local
    // getOrCompileHLSL() helper (anonymous namespace, not a member) needs to
    // call it.
    static bool isCacheEligible(const std::string& debugName);

    // GLSL lets an attached utility file declare a free-standing
    // "in vec4 weight;" attribute (e.g. avatar/avatarSkinV.hlsl's
    // getSkinnedTransform()) that main()'s own entry file never touches -
    // legal there since GL links multiple compiled objects into one program.
    // HLSL has no equivalent: every vertex input must flow through the entry
    // function's parameter struct, so a separately-concatenated utility
    // function (e.g. avatarSkinV.hlsl) referencing a bare "weight" global
    // won't compile as-is. Call this on the fully concatenated vertex source
    // (entry file + attached utility files, before compileVertexShader())
    // to bridge the two: if a VSInput field with HLSL semantic BLENDWEIGHT
    // is found (the avatar body mesh's single-float soft-skin blend value -
    // see DXVertexLayout.h's bit-9 comment), declares a matching global and
    // assigns it from IN.<name> as main()'s first statement. No-ops if no
    // such field is present (i.e. every non-skinned shader, unaffected).
    static void injectSkinningInputs(std::string& vertex_source);

    // Same idea as injectSkinningInputs(), for indexedTextureV.hlsl's
    // texture_index (real vertex attribute, TEXTUREINDEX semantic)/
    // vary_texture_index (consumed by diffuseLookup() in the fragment
    // stage) pair - detects that file's real passTextureIndex() body (vs.
    // nonindexedTextureV.hlsl's no-op) and wires both the input and the
    // vertex-to-pixel output side. No-ops if indexed texturing isn't in
    // use for this compile.
    static void injectTextureIndexInputs(std::string& vertex_source);

    // D3DCompile() is called with a null
    // ID3DInclude (see compileHLSL() in the .cpp), so `#include "x.hlsli"`
    // directives are not natively resolved by the compiler. This does the
    // resolution ourselves, in plain text, the same way
    // injectSkinningInputs()/injectTextureIndexInputs() already mutate the
    // concatenated source before compilation - simpler and lower-risk than
    // wiring up a real ID3DInclude COM object for what's currently a small,
    // fixed set of shared struct headers. Paths are resolved relative to
    // the shaders root directory (one level above "classN/") - e.g.
    // `#include "varying/uiVarying.hlsli"` reads
    // app_settings/shaders/varying/uiVarying.hlsli. Single-pass (included
    // files are not themselves scanned for further #includes) - sufficient
    // for plain struct-definition headers with no nested includes of their
    // own. No-op (leaves the line untouched, D3DCompile will then fail with
    // a normal "unexpected token" error pointing at it) if the referenced
    // file can't be read, rather than silently swallowing a real authoring
    // mistake.
    static void resolveIncludes(std::string& source);

    ID3D11VertexShader* getVS() const { return mVS; }
    ID3D11PixelShader* getPS() const { return mPS; }

    // Kept alive after compileVertexShader() - Milestone 3's DXVertexLayout
    // needs the exact VS bytecode to build a matching ID3D11InputLayout.
    ID3DBlob* getVSBytecode() const { return mVSBytecode; }

    // GL populates DXShaderProgram::mAttributeMask via mapAttributes()'s
    // glGetAttribLocation() calls after linking - createShaderDX() has no
    // link step to hook an equivalent into, so mAttributeMask silently
    // stayed 0 for every shader under DX_RENDER (broke DXRender::flush()'s
    // genBuffer(shader->mAttributeMask, ...), the first real immediate-mode
    // 2D/UI vertex buffer allocation to ever run). This is the DX11-native
    // equivalent: reflects which of the known attribute semantics this VS's
    // real input signature actually declares, via D3DReflect. Bit positions
    // match DXVertexBuffer::AttributeType - same table as DXVertexLayout.h,
    // reproduced here for the same "no GL dependency" reason.
    uint32_t reflectVertexAttributeMask() const;

    // Top-level `uniform` HLSL globals (e.g. "modelview_matrix") land in an
    // implicit "$Globals" constant buffer that D3DCompile builds for you -
    // reflected out via D3DReflect right after a successful compile (see
    // reflectConstants()) so callers can push CPU-side matrix/scalar data by
    // the same names the .hlsl source already uses, without this class or
    // its callers needing to hand-compute cbuffer packing/offsets.
    // Returns false (no-op) if this shader doesn't declare that uniform -
    // e.g. a pixel shader that only declares textures/samplers has no
    // $Globals cbuffer at all.
    bool setUniformMatrix4(const std::string& name, const float* column_major_4x4);
    // S24 : true if this stage's constant buffer declares `name`
    bool hasConstant(const std::string& name) const { return mConstants.find(name) != mConstants.end(); }
    bool setUniformMatrix3(const std::string& name, const float* column_major_3x3);

    // S24 : the same setters for a constant that is looked up by its reserved-uniform index (the integer DXShaderLibrary
    // hands out for a uniform name). The name is hashed and found in mConstants only the first time that index is
    // used on this stage; after that it is a vector read. The cache is dropped whenever the constants are rebuilt.
    bool setUniformMatrix4(uint32_t reserved_index, const std::string& name, const float* column_major_4x4);
    bool setUniformMatrix3(uint32_t reserved_index, const std::string& name, const float* column_major_3x3);
    bool setUniformFloatArray(uint32_t reserved_index, const std::string& name, const float* data, size_t float_count);
    bool setUniformPaddedArray(uint32_t reserved_index, const std::string& name, const float* data, int component_count, size_t element_count);

    // S24 : the handful of matrices DXRender::syncMatrices() writes for nearly every draw, resolved once per stage
    // instead of hashing their names (three of them are longer than the string small buffer, so each lookup also
    // allocated) on every draw.
    enum WellKnown
    {
        WK_MODELVIEW,
        WK_MODELVIEW_PROJECTION,
        WK_PROJECTION,
        WK_NORMAL,
        WK_TEXTURE0,
        WK_INV_PROJ,
        WK_COUNT
    };
    bool hasWellKnown(WellKnown which);
    bool setWellKnownMatrix4(WellKnown which, const float* column_major_4x4);
    bool setWellKnownMatrix3(WellKnown which, const float* column_major_3x3);

    // Raw contiguous-float-array uniform (e.g. "matrixPalette[45]", a plain
    // array of float4 elements with no inter-element padding in HLSL, unlike
    // a float3[] which pads each element to 16 bytes) - a straight memcpy of
    // float_count floats into the reflected offset, no reshaping. Returns
    // false if the constant isn't declared or float_count*4 bytes would
    // overrun its reflected size (name found in the wrong shader stage, or a
    // caller passing more elements than the shader declares).
    bool setUniformFloatArray(const std::string& name, const float* data, size_t float_count);

    // General form of setUniformMatrix3()'s per-column
    // padding trick - HLSL's cbuffer packing rule stores EVERY array
    // element (regardless of whether the underlying type is scalar,
    // float2, or float3 - float4 is the only size that doesn't need this)
    // in its own 16-byte-aligned slot, never packed tighter. Needed for
    // uniform1fv()/uniform2fv()/uniform3fv() (e.g. terrain's
    // "float3 emissiveColors[4]") - a plain setUniformFloatArray() memcpy
    // would read/write at the wrong offsets past the first element.
    // component_count is the real per-element float count (1-3);
    // element_count is how many padded 16-byte slots to write.
    bool setUniformPaddedArray(const std::string& name, const float* data, int component_count, size_t element_count);

    // Pushes the CPU staging buffer to the GPU (Map(WRITE_DISCARD)/Unmap) if
    // any setUniform* call queued a change since the last upload. No-op if
    // this shader has no $Globals cbuffer.
    void uploadConstants();

    ID3D11Buffer* getConstantBuffer() const { return mConstantBuffer; }

    // The register(bN) slot the compiler actually assigned to $Globals for
    // THIS shader. Almost always 0 (the implicit-cbuffer allocator picks
    // the lowest free slot) but not guaranteed: e.g.
    // gltf/pbrmetallicroughnessV/F.hlsl explicitly declare
    // `cbuffer GLTFMaterials : register(b0)`, which pushes $Globals to b1
    // for those two files specifically. Reflected via
    // GetResourceBindingDescByName() in reflectConstants() rather than
    // assumed, so callers (DXRender::syncMatrices()) bind to the real slot
    // instead of a hardcoded 0.
    UINT getConstantBufferBindPoint() const { return mConstantBufferBindPoint; }

    // Named Texture2D resource -> its register(tN) bind point
    // (D3D11_SHADER_INPUT_BIND_DESC::BindPoint), reflected the same way
    // reflectConstants() reflects $Globals variables. DX-native equivalent
    // of GL's glGetUniformLocation()-based texture-channel mapping
    // (DXShaderProgram::mTexture[]) - without it, DXShaderProgram::bindTexture()
    // has no way to know which register a named uniform like "diffuseMap"
    // corresponds to.
    bool getTextureBindPoint(const std::string& name, UINT& out_bind_point) const;

private:
    struct ConstantInfo
    {
        UINT offset;
        UINT size;
    };

    void reflectConstants(const void* bytecode, size_t size);

    // S24 : cached lookups into mConstants. The cache holds the offset and size by value (not a pointer into the
    // map), so a copy of this object stays correct; every place that clears or rebuilds mConstants also calls
    // dropConstantCaches().
    struct CachedConstant
    {
        ConstantInfo info{ 0, 0 };
        uint8_t state = 0; // 0 = not resolved yet, 1 = present, 2 = this stage does not declare it
    };
    const ConstantInfo* findReserved(uint32_t reserved_index, const std::string& name);
    const ConstantInfo* findWellKnown(WellKnown which);
    void dropConstantCaches();
    bool writeMatrix4(const ConstantInfo& info, const float* column_major_4x4);
    bool writeMatrix3(const ConstantInfo& info, const float* column_major_3x3);
    bool writeFloats(const ConstantInfo& info, const std::string& name, const float* data, size_t float_count);
    bool writePadded(const ConstantInfo& info, const std::string& name, const float* data, int component_count, size_t element_count);
    std::vector<CachedConstant> mReservedCache;            // by reserved-uniform index
    CachedConstant mWellKnownCache[WK_COUNT];

    ID3D11VertexShader* mVS = nullptr;
    ID3D11PixelShader* mPS = nullptr;
    ID3DBlob* mVSBytecode = nullptr;

    ID3D11Buffer* mConstantBuffer = nullptr;
    UINT mConstantBufferBindPoint = 0;
    std::unordered_map<std::string, ConstantInfo> mConstants;
    std::vector<uint8_t> mConstantStaging;
    bool mConstantsDirty = false;

    std::unordered_map<std::string, UINT> mTextureBindPoints;
};

/**
 * @file DXShader.cpp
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

#include "DXShader.h"
#include "DXDevice.h"
#include "llerror.h"
#include "lldir.h"
#include "llfile.h"
#include "hbxxh.h"
#include "lluuid.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <fstream>
#include <regex>
#include <vector>

bool DXShader::sShaderCacheEnabled = false;
bool DXShader::sAuditEnabled = false;
std::atomic<uint32_t> DXShader::sCompileCount{ 0 };
std::atomic<uint64_t> DXShader::sCompileMicros{ 0 };

namespace
{
    // [S24] audit mode only: dumps the final source and appends one CSV row of compile time and the compiled
    // shader's statistics (D3D reflection), so shaders can be compared on real numbers
    void auditRecord(const std::string& source, const std::string& debugName, const char* target, ID3DBlob* blob,
        double compile_ms, size_t warnings_total, size_t warnings_logged)
    {
        static U32 sIndex = 0;
        static bool sHeaderWritten = false;

        const std::string dir = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "shader_audit");
        LLFile::mkdir(dir);

        std::string sanitized = debugName;
        for (auto& c : sanitized)
        {
            if (!isalnum((unsigned char)c)) c = '_';
        }
        char prefix[16];
        snprintf(prefix, sizeof(prefix), "%04u_", ++sIndex);
        const std::string file = std::string(prefix) + sanitized + "_" + target + ".hlsl";
        {
            std::ofstream out(gDirUtilp->add(dir, file).c_str());
            if (out)
            {
                out << source;
            }
        }

        D3D11_SHADER_DESC d = {};
        ID3D11ShaderReflection* refl = nullptr;
        if (SUCCEEDED(D3DReflect(blob->GetBufferPointer(), blob->GetBufferSize(), IID_ID3D11ShaderReflection, (void**)&refl)) && refl)
        {
            refl->GetDesc(&d);
            refl->Release();
        }

        const std::string csv_path = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, "shader_audit.csv");
        std::ofstream csv(csv_path.c_str(), sHeaderWritten ? std::ios::app : std::ios::trunc);
        if (csv)
        {
            if (!sHeaderWritten)
            {
                csv << "file,name,target,source_bytes,compile_ms,instructions,temp_regs,float_ops,int_ops,uint_ops,"
                       "tex_normal,tex_load,tex_comp,tex_bias,tex_grad,static_flow,dynamic_flow,array_ops,macro_ops,"
                       "warnings_total,warnings_logged\n";
                sHeaderWritten = true;
            }
            std::string name = debugName;
            std::replace(name.begin(), name.end(), ',', ';');
            csv << file << "," << name << "," << target << "," << source.size() << "," << compile_ms << ","
                << d.InstructionCount << "," << d.TempRegisterCount << "," << d.FloatInstructionCount << ","
                << d.IntInstructionCount << "," << d.UintInstructionCount << "," << d.TextureNormalInstructions << ","
                << d.TextureLoadInstructions << "," << d.TextureCompInstructions << "," << d.TextureBiasInstructions << ","
                << d.TextureGradientInstructions << "," << d.StaticFlowControlCount << "," << d.DynamicFlowControlCount << ","
                << d.ArrayInstructionCount << "," << d.MacroInstructionCount << "," << warnings_total << "," << warnings_logged << "\n";
        }
    }

    bool compileHLSL(const std::string& source, const std::string& debugName, const char* entry_point, const char* target, ID3DBlob** out_blob)
    {
        ID3DBlob* error_blob = nullptr;
        UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
        flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
        // D3DCompile's default (no D3DCOMPILE_OPTIMIZATION_LEVEL* flag) is
        // NOT level 3 - set explicitly for every Release compile.
        flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

        const auto compile_start = std::chrono::steady_clock::now();
        HRESULT hr = D3DCompile(
            source.c_str(), source.size(),
            debugName.c_str(),
            nullptr, nullptr,
            entry_point, target,
            flags, 0,
            out_blob, &error_blob);
        DXShader::sCompileMicros.fetch_add((uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - compile_start).count(), std::memory_order_relaxed);
        DXShader::sCompileCount.fetch_add(1, std::memory_order_relaxed);

        if (FAILED(hr))
        {
            // Untagged (not "ShaderLoading") - that tag is suppressed to
            // ERROR-only in logcontrol.xml to quiet routine per-file GL
            // shader-load spam, which would otherwise silently swallow the
            // one piece of text that explains a real compile failure.
            LL_WARNS() << "D3DCompile failed for " << debugName << ": "
                << (error_blob ? (const char*)error_blob->GetBufferPointer() : "unknown error") << LL_ENDL;
            if (error_blob)
            {
                error_blob->Release();
            }

            // Dump the exact failing concatenated source next to the logs -
            // the error's line/column refers to this generated text, not to
            // any single .hlsl file on disk, so the log message alone isn't
            // enough to locate the actual bad line.
            std::string sanitized_name = debugName;
            for (auto& c : sanitized_name)
            {
                if (!isalnum((unsigned char)c)) c = '_';
            }
            std::string dump_path = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, sanitized_name + "_" + target + "_failed.hlsl");
            std::ofstream dump_file(dump_path.c_str());
            if (dump_file)
            {
                dump_file << source;
                LL_WARNS() << "Dumped failing HLSL source to " << dump_path << LL_ENDL;
            }

            return false;
        }

        size_t warnings_total = 0;
        size_t warnings_logged = 0;
        if (error_blob)
        {
            // S24: X3557 ("loop only executes for N iteration(s), forcing loop to
            // unroll") is confirmed benign - FXC already correctly unrolls these
            // cheaply on its own, the warning is purely informational. Filtered out
            // here, not via [unroll] in shader source - adding that attribute to
            // "fix" the warning instead forces a FULL unroll attempt on every
            // permutation reaching that code, which blew bump/GLTF compile time out
            // to minutes (2026-10-30 regression). Filtering the log text has zero
            // effect on compilation itself.
            std::string warnings = (const char*)error_blob->GetBufferPointer();
            error_blob->Release();
            for (size_t p = warnings.find("warning"); p != std::string::npos; p = warnings.find("warning", p + 7))
            {
                ++warnings_total;
            }

            std::string filtered;
            size_t line_start = 0;
            while (line_start < warnings.size())
            {
                size_t line_end = warnings.find('\n', line_start);
                if (line_end == std::string::npos) line_end = warnings.size();
                std::string line = warnings.substr(line_start, line_end - line_start);
                if (line.find("X3557") == std::string::npos && !line.empty())
                {
                    filtered += line + "\n";
                }
                line_start = line_end + 1;
            }

            for (size_t p = filtered.find("warning"); p != std::string::npos; p = filtered.find("warning", p + 7))
            {
                ++warnings_logged;
            }
            if (!filtered.empty())
            {
                // Non-fatal warnings only - compile still succeeded. Untagged
                // LL_WARNS rather than LL_INFOS("ShaderLoading"): that tag is
                // suppressed to ERROR-only in logcontrol.xml, which would
                // otherwise make compile warnings invisible.
                LL_WARNS() << "D3DCompile warnings for " << debugName << ": " << filtered << LL_ENDL;

                // Same source dump as the failure path below (minus `return
                // false`) - a warning's line/column refers to this generated,
                // fully concatenated text, not any single .hlsl file on disk.
                std::string sanitized_name = debugName;
                for (auto& c : sanitized_name)
                {
                    if (!isalnum((unsigned char)c)) c = '_';
                }
                std::string dump_path = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, sanitized_name + "_" + target + "_warnings.hlsl");
                std::ofstream dump_file(dump_path.c_str());
                if (dump_file)
                {
                    dump_file << source;
                }
            }
        }

        if (DXShader::sAuditEnabled)
        {
            const double compile_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - compile_start).count();
            auditRecord(source, debugName, target, *out_blob, compile_ms, warnings_total, warnings_logged);
        }
        return true;
    }

    // Reuses GL's shader_cache directory (DXShaderLibrary.cpp) so the existing
    // purge/reset mechanisms (KVTweaks "Purge Shader Cache",
    // RenderPurgeShaderCacheOnExit) clear this too, with no changes needed.
    std::string getDXShaderCacheDir()
    {
        std::string dir = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "shader_cache");
        LLFile::mkdir(dir);
        return dir;
    }

    // Keyed on the exact final concatenated HLSL text (already fully
    // resolved - #include expanded, feature #defines baked in by
    // buildDXShaderHeader() before this text ever reaches DXShader) plus the
    // compile target - any permutation/feature/shader-level difference
    // naturally produces a different key, so no separate cache-version
    // tagging is needed the way GL's own (now-removed) version-hash
    // metadata scheme needed.
    std::string dxShaderCachePath(const std::string& source, const char* target)
    {
        HBXXH128 hash_obj;
        hash_obj.update(source);
        hash_obj.update(std::string(target));
        return gDirUtilp->add(getDXShaderCacheDir(), hash_obj.digest().asString() + ".dxbc");
    }

    bool loadCachedBlob(const std::string& path, std::vector<uint8_t>& out)
    {
        std::ifstream in(path.c_str(), std::ios::binary | std::ios::ate);
        if (!in.is_open())
        {
            return false;
        }
        std::streampos size = in.tellg();
        if (size <= 0)
        {
            return false;
        }
        out.resize((size_t)size);
        in.seekg(0, std::ios::beg);
        return (bool)in.read(reinterpret_cast<char*>(out.data()), size);
    }

    void saveCachedBlob(const std::string& path, const void* data, size_t size)
    {
        std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
        if (out)
        {
            out.write(reinterpret_cast<const char*>(data), size);
        }
    }

    // [S24] The user's cache first, then the read-only set shipped in app_settings/shader_cache (D3DCompile output,
    // which does not depend on the graphics hardware). Same file names: a shader whose text differs finds neither.
    // The name does not cover compiler flags, so the shipped set is regenerated for every release.
    bool loadCachedOrShippedBlob(const std::string& user_path, std::vector<uint8_t>& out)
    {
        if (loadCachedBlob(user_path, out) && !out.empty())
        {
            return true;
        }
        const std::string shipped = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "shader_cache", gDirUtilp->getBaseFileName(user_path));
        if (loadCachedBlob(shipped, out) && !out.empty())
        {
            // one line per run: LL_WARNS_ONCE repeats at counts 10/50/100/..., a flood for a per-shader event
            static std::atomic<bool> reported(false);
            if (!reported.exchange(true))
            {
                LL_WARNS("ShaderCache") << "S24: using the shipped compiled shaders" << LL_ENDL;
            }
            return true;
        }
        return false;
    }

    // Tries the disk caches first (if eligible); returns the compiled/loaded
    // blob, or nullptr on outright failure. *used_cache tells the caller
    // whether to fall back to a real compile if CreateVertexShader/
    // CreatePixelShader ends up rejecting this blob (a truncated file from a
    // crash mid-write, e.g.) rather than failing the shader outright.
    ID3DBlob* getOrCompileHLSL(const std::string& source, const std::string& debugName, const char* entry_point, const char* target, std::string* out_cache_path, bool* used_cache)
    {
        *used_cache = false;
        out_cache_path->clear();

        if (DXShader::isCacheEligible(debugName))
        {
            *out_cache_path = dxShaderCachePath(source, target);
            std::vector<uint8_t> bytes;
            if (loadCachedOrShippedBlob(*out_cache_path, bytes))
            {
                ID3DBlob* blob = nullptr;
                if (SUCCEEDED(D3DCreateBlob(bytes.size(), &blob)))
                {
                    memcpy(blob->GetBufferPointer(), bytes.data(), bytes.size());
                    *used_cache = true;
                    LL_INFOS("ShaderCache") << "S24: Loaded cached DX bytecode for " << debugName << " (" << target << ")" << LL_ENDL;
                    return blob;
                }
            }
        }

        ID3DBlob* blob = nullptr;
        if (!compileHLSL(source, debugName, entry_point, target, &blob))
        {
            return nullptr;
        }

        if (!out_cache_path->empty())
        {
            saveCachedBlob(*out_cache_path, blob->GetBufferPointer(), blob->GetBufferSize());
        }
        return blob;
    }
}

bool DXShader::isCacheEligible(const std::string& debugName)
{
    if (sAuditEnabled)
    {
        return false; // the audit needs every shader to really compile
    }
    if (!sShaderCacheEnabled)
    {
        return false;
    }

    // Blanket eligibility is safe, not just convenient:
    // - The cache only ever persists the exact D3DCompile() bytecode a
    //   shader would have produced anyway, keyed on that shader's own
    //   fully-resolved HLSL text (dxShaderCachePath()) - identical text
    //   always produces identical output, cached or not, so caching cannot
    //   change rendering behavior or correctness, only whether the compile
    //   step is skipped on a repeat launch.
    // - Fully self-healing: if CreateVertexShader()/CreatePixelShader() ever
    //   rejects a cached blob, compileVertexShader()/compilePixelShader()
    //   fall back to a real compile and re-cache automatically.
    // - Editing a live shader's source changes its content hash (guaranteed
    //   cache miss), so Reload Vertex Shader never serves stale bytecode.
    // - A separate startup-hang family is diagnosed at CreatePixelShader()
    //   (DXBC -> native GPU ISA, the driver's own backend compiler) - a step
    //   this cache never touches (it only caches the upstream D3DCompile()
    //   bytecode), so caching those shaders is harmless either way.
    return true;
}

bool DXShader::compileVertexShader(const std::string& source, const std::string& debugName)
{
    std::string cache_path;
    bool used_cache = false;
    ID3DBlob* blob = getOrCompileHLSL(source, debugName, "main", "vs_5_0", &cache_path, &used_cache);
    if (!blob)
    {
        return false;
    }

    HRESULT hr = gDXDevice.getDevice()->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &mVS);
    if (FAILED(hr) && used_cache)
    {
        // Cached bytecode rejected (e.g. a truncated file from a crash
        // mid-write) - fall back to a real compile rather than failing the
        // shader outright. Re-cache the fresh result so this self-heals.
        LL_WARNS("ShaderCache") << "S24: CreateVertexShader rejected cached bytecode for " << debugName << ", recompiling" << LL_ENDL;
        blob->Release();
        blob = nullptr;
        if (!compileHLSL(source, debugName, "main", "vs_5_0", &blob))
        {
            return false;
        }
        if (!cache_path.empty())
        {
            saveCachedBlob(cache_path, blob->GetBufferPointer(), blob->GetBufferSize());
        }
        hr = gDXDevice.getDevice()->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &mVS);
    }

    if (FAILED(hr))
    {
        LL_WARNS() << "CreateVertexShader failed for " << debugName << LL_ENDL;
        blob->Release();
        return false;
    }

    reflectConstants(blob->GetBufferPointer(), blob->GetBufferSize());
    mVSBytecode = blob;
    return true;
}

bool DXShader::compilePixelShader(const std::string& source, const std::string& debugName)
{
    std::string cache_path;
    bool used_cache = false;
    ID3DBlob* blob = getOrCompileHLSL(source, debugName, "main", "ps_5_0", &cache_path, &used_cache);
    if (!blob)
    {
        return false;
    }

    HRESULT hr = gDXDevice.getDevice()->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &mPS);
    if (FAILED(hr) && used_cache)
    {
        // See compileVertexShader()'s matching comment.
        LL_WARNS("ShaderCache") << "S24: CreatePixelShader rejected cached bytecode for " << debugName << ", recompiling" << LL_ENDL;
        blob->Release();
        blob = nullptr;
        if (!compileHLSL(source, debugName, "main", "ps_5_0", &blob))
        {
            return false;
        }
        if (!cache_path.empty())
        {
            saveCachedBlob(cache_path, blob->GetBufferPointer(), blob->GetBufferSize());
        }
        hr = gDXDevice.getDevice()->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &mPS);
    }

    if (FAILED(hr))
    {
        LL_WARNS() << "CreatePixelShader failed for " << debugName << LL_ENDL;
        blob->Release();
        return false;
    }

    reflectConstants(blob->GetBufferPointer(), blob->GetBufferSize());
    blob->Release(); // no input layout involved on the pixel-shader side, unlike the VS bytecode
    return true;
}

void DXShader::prefetchVertexShader(const std::string& source, const std::string& debugName)
{
    std::string cache_path;
    bool used_cache = false;
    ID3DBlob* blob = getOrCompileHLSL(source, debugName, "main", "vs_5_0", &cache_path, &used_cache);
    if (blob)
    {
        blob->Release();
    }
}

void DXShader::prefetchPixelShader(const std::string& source, const std::string& debugName)
{
    std::string cache_path;
    bool used_cache = false;
    ID3DBlob* blob = getOrCompileHLSL(source, debugName, "main", "ps_5_0", &cache_path, &used_cache);
    if (blob)
    {
        blob->Release();
    }
}

void DXShader::reflectConstants(const void* bytecode, size_t size)
{
    dropConstantCaches(); // S24 : the constants are about to be (re)built
    ID3D11ShaderReflection* reflector = nullptr;
    if (FAILED(D3DReflect(bytecode, size, IID_ID3D11ShaderReflection, (void**)&reflector)))
    {
        return;
    }

    // Top-level `uniform` HLSL globals land in an implicit cbuffer named
    // "$Globals" - a shader with none (e.g. a pixel shader that only
    // declares Texture2D/SamplerState) simply won't have one; that's not an
    // error, just nothing to reflect.
    ID3D11ShaderReflectionConstantBuffer* cb = reflector->GetConstantBufferByName("$Globals");
    D3D11_SHADER_BUFFER_DESC cb_desc = {};
    if (cb && SUCCEEDED(cb->GetDesc(&cb_desc)))
    {
        // Don't assume $Globals lands at b0 - if some other cbuffer in this
        // same file explicitly claims b0 (e.g. GLTFMaterials in the gltf
        // shaders), the compiler's implicit allocator moves $Globals to the
        // next free slot instead. Look up the real bind point so
        // DXRender::syncMatrices() can bind to it correctly rather than
        // hardcoding 0.
        D3D11_SHADER_INPUT_BIND_DESC globals_bind_desc = {};
        if (SUCCEEDED(reflector->GetResourceBindingDescByName("$Globals", &globals_bind_desc)))
        {
            mConstantBufferBindPoint = globals_bind_desc.BindPoint;
        }

        mConstantStaging.resize(cb_desc.Size, 0);

        for (UINT i = 0; i < cb_desc.Variables; ++i)
        {
            ID3D11ShaderReflectionVariable* var = cb->GetVariableByIndex(i);
            D3D11_SHADER_VARIABLE_DESC var_desc = {};
            if (var && SUCCEEDED(var->GetDesc(&var_desc)))
            {
                // S24: a variable the compiled shader never reads cannot affect output; leaving it out of the map
                // makes its setters no-ops, so changing it no longer marks the whole buffer dirty for a re-upload
                if (!(var_desc.uFlags & D3D_SVF_USED))
                {
                    continue;
                }
                mConstants[var_desc.Name] = { var_desc.StartOffset, var_desc.Size };
            }
        }

        D3D11_BUFFER_DESC desc = {};
        desc.ByteWidth = cb_desc.Size;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        // S24 : seed the GPU buffer with mConstantStaging's own (just-zeroed,
        // above) contents at creation, legal for a DYNAMIC buffer. Required
        // companion to the setUniform*() memcmp-skip below: staging starts
        // zeroed, so a shader's first real write of an all-zero value would
        // memcmp-equal against unwritten staging and never set the dirty
        // flag - without this, the GPU buffer would then stay at whatever
        // undefined contents CreateBuffer(..., nullptr, ...) left it in.
        D3D11_SUBRESOURCE_DATA init_data = {};
        init_data.pSysMem = mConstantStaging.data();

        if (FAILED(gDXDevice.getDevice()->CreateBuffer(&desc, &init_data, &mConstantBuffer)))
        {
            LL_WARNS("ShaderLoading") << "CreateBuffer ($Globals constant buffer) failed" << LL_ENDL;
        }
    }

    // Reflect Texture2D resource bind points (register(tN)) by name - see
    // getTextureBindPoint()'s header comment for why this is needed.
    // D3D_SIT_TEXTURE only (not D3D_SIT_SAMPLER) - DXShaderProgram's
    // mTexture[] mapping is keyed by the texture's own uniform name, and
    // this codebase's convention always pairs a Texture2D/SamplerState at
    // the same register index (e.g. diffuseMap:t0/diffuseMapSampler:s0), so
    // the texture's bind point alone is sufficient for DXTexUnit's combined
    // SRV+sampler bind.
    D3D11_SHADER_DESC shader_desc = {};
    if (SUCCEEDED(reflector->GetDesc(&shader_desc)))
    {
        for (UINT i = 0; i < shader_desc.BoundResources; ++i)
        {
            D3D11_SHADER_INPUT_BIND_DESC bind_desc = {};
            if (SUCCEEDED(reflector->GetResourceBindingDesc(i, &bind_desc)) && bind_desc.Type == D3D_SIT_TEXTURE)
            {
                mTextureBindPoints[bind_desc.Name] = bind_desc.BindPoint;
            }
        }
    }

    reflector->Release();
}

bool DXShader::getTextureBindPoint(const std::string& name, UINT& out_bind_point) const
{
    auto iter = mTextureBindPoints.find(name);
    if (iter == mTextureBindPoints.end())
    {
        return false;
    }
    out_bind_point = iter->second;
    return true;
}

uint32_t DXShader::reflectVertexAttributeMask() const
{
    if (!mVSBytecode)
    {
        return 0;
    }

    ID3D11ShaderReflection* reflector = nullptr;
    if (FAILED(D3DReflect(mVSBytecode->GetBufferPointer(), mVSBytecode->GetBufferSize(), IID_ID3D11ShaderReflection, (void**)&reflector)))
    {
        return 0;
    }

    D3D11_SHADER_DESC shader_desc = {};
    reflector->GetDesc(&shader_desc);

    uint32_t mask = 0;
    for (UINT i = 0; i < shader_desc.InputParameters; ++i)
    {
        D3D11_SIGNATURE_PARAMETER_DESC param_desc = {};
        if (FAILED(reflector->GetInputParameterDesc(i, &param_desc)) || !param_desc.SemanticName)
        {
            continue;
        }

        // D3D11 always splits a trailing digit off a semantic name into a
        // separate SemanticIndex - "TEXCOORD0" in .hlsl source reflects back
        // as SemanticName="TEXCOORD"/SemanticIndex=0, never as the literal
        // string "TEXCOORD0". Same for COLOR0/COLOR1 ("COLOR"+0/1). Matches
        // DXVertexLayout.cpp's kAttribs table, which has the same fix.
        const std::string name = param_desc.SemanticName;
        const UINT index = param_desc.SemanticIndex;
        if (name == "POSITION")               mask |= (1u << 0);
        else if (name == "NORMAL")            mask |= (1u << 1);
        else if (name == "TEXCOORD" && index <= 3) mask |= (1u << (2 + index));
        else if (name == "COLOR" && index == 0)    mask |= (1u << 6);
        else if (name == "COLOR" && index == 1)    mask |= (1u << 11);
        else if (name == "TANGENT")           mask |= (1u << 8);
        else if (name == "BLENDWEIGHT")       mask |= (1u << 9);
        else if (name == "TEXTUREINDEX")      mask |= (1u << 13);
    }

    reflector->Release();
    return mask;
}

void DXShader::dropConstantCaches()
{
    mReservedCache.clear();
    for (CachedConstant& cached : mWellKnownCache)
    {
        cached = CachedConstant();
    }
}

const DXShader::ConstantInfo* DXShader::findReserved(uint32_t reserved_index, const std::string& name)
{
    if (reserved_index >= mReservedCache.size())
    {
        mReservedCache.resize((size_t)reserved_index + 1);
    }
    CachedConstant& cached = mReservedCache[reserved_index];
    if (cached.state == 0)
    {
        auto iter = mConstants.find(name);
        if (iter == mConstants.end())
        {
            cached.state = 2;
        }
        else
        {
            cached.info = iter->second;
            cached.state = 1;
        }
    }
    return cached.state == 1 ? &cached.info : nullptr;
}

const DXShader::ConstantInfo* DXShader::findWellKnown(WellKnown which)
{
    static const char* const kNames[WK_COUNT] =
    {
        "modelview_matrix", "modelview_projection_matrix", "projection_matrix", "normal_matrix", "texture_matrix0", "inv_proj"
    };
    CachedConstant& cached = mWellKnownCache[which];
    if (cached.state == 0)
    {
        auto iter = mConstants.find(kNames[which]);
        if (iter == mConstants.end())
        {
            cached.state = 2;
        }
        else
        {
            cached.info = iter->second;
            cached.state = 1;
        }
    }
    return cached.state == 1 ? &cached.info : nullptr;
}

bool DXShader::writeMatrix4(const ConstantInfo& info, const float* column_major_4x4)
{
    // HLSL's default (column_major) cbuffer packing stores a float4x4 as 4
    // consecutive float4-aligned columns - exactly glm::value_ptr()'s native
    // column-major memory layout, so this is a straight 64-byte copy with no
    // reshuffling or transpose needed.
    //
    // S24 : skip the copy (and, crucially, the dirty flag) when the value is
    // unchanged from what's already staged - the common case for most
    // per-frame uniforms (minimum_alpha, frame constants re-set every bind,
    // etc). uploadConstants() re-sends the WHOLE $Globals buffer on any
    // dirty write, so avoiding a no-op write here can skip an entire
    // Map(WRITE_DISCARD)/memcpy/Unmap (and the driver buffer-rename that
    // goes with it) on the next draw. Matches upstream's
    // LLGLSLShader::uniform*, which already skips unchanged values - this
    // port lost it (see the existing comment on this in
    // dxdrawpoolmaterials.cpp).
    uint8_t* dst = mConstantStaging.data() + info.offset;
    if (memcmp(dst, column_major_4x4, 16 * sizeof(float)) != 0)
    {
        memcpy(dst, column_major_4x4, 16 * sizeof(float));
        mConstantsDirty = true;
    }
    return true;
}

bool DXShader::writeMatrix3(const ConstantInfo& info, const float* column_major_3x3)
{
    // Same column_major convention as writeMatrix4(), but each 3-float
    // column is individually padded to a 16-byte slot (HLSL never packs a
    // vec3 flush against the next value) - 3 columns, 12 bytes each, with a
    // 4-byte gap after every column.
    //
    // S24 : same skip-if-unchanged as writeMatrix4() - see its comment.
    // Compared and copied per-column (12 bytes each), never touching the
    // 4-byte padding gap after each column, which holds no meaningful data
    // to compare.
    uint8_t* dst = mConstantStaging.data() + info.offset;
    for (int col = 0; col < 3; ++col)
    {
        const float* src_col = column_major_3x3 + col * 3;
        uint8_t* dst_col = dst + col * 16;
        if (memcmp(dst_col, src_col, 3 * sizeof(float)) != 0)
        {
            memcpy(dst_col, src_col, 3 * sizeof(float));
            mConstantsDirty = true;
        }
    }
    return true;
}

bool DXShader::writeFloats(const ConstantInfo& info, const std::string& name, const float* data, size_t float_count)
{
    const size_t byte_count = float_count * sizeof(float);
    if (info.offset + byte_count > mConstantStaging.size())
    {
        LL_WARNS("ShaderLoading") << "setUniformFloatArray: '" << name << "' would overrun its reflected constant size" << LL_ENDL;
        return false;
    }

    // S24 : same skip-if-unchanged as writeMatrix4() - see its comment.
    uint8_t* dst = mConstantStaging.data() + info.offset;
    if (memcmp(dst, data, byte_count) != 0)
    {
        memcpy(dst, data, byte_count);
        mConstantsDirty = true;
    }
    return true;
}

bool DXShader::writePadded(const ConstantInfo& info, const std::string& name, const float* data, int component_count, size_t element_count)
{
    // Do NOT add a stricter check here comparing `needed` (element_count*16,
    // assuming full 16-byte padding per element) against
    // info.size (D3D11 shader reflection's reported size) - that
    // size is NOT measured in the same fully-padded-per-element convention,
    // so such a check rejects essentially every legitimate array upload.
    const size_t needed = element_count * 16;
    if (info.offset + needed > mConstantStaging.size())
    {
        LL_WARNS("ShaderLoading") << "setUniformPaddedArray: '" << name << "' would overrun its reflected constant size" << LL_ENDL;
        return false;
    }

    // S24 : same skip-if-unchanged as writeMatrix4() - see its comment.
    // Compared and copied per-element (component_count*4 bytes each),
    // matching the size-logic comment above: never touch bytes beyond what
    // each element actually occupies.
    uint8_t* dst = mConstantStaging.data() + info.offset;
    const size_t elem_bytes = component_count * sizeof(float);
    for (size_t i = 0; i < element_count; ++i)
    {
        const float* src_elem = data + i * component_count;
        uint8_t* dst_elem = dst + i * 16;
        if (memcmp(dst_elem, src_elem, elem_bytes) != 0)
        {
            memcpy(dst_elem, src_elem, elem_bytes);
            mConstantsDirty = true;
        }
    }
    return true;
}

bool DXShader::setUniformMatrix4(const std::string& name, const float* column_major_4x4)
{
    auto iter = mConstants.find(name);
    return iter != mConstants.end() && writeMatrix4(iter->second, column_major_4x4);
}

bool DXShader::setUniformMatrix3(const std::string& name, const float* column_major_3x3)
{
    auto iter = mConstants.find(name);
    return iter != mConstants.end() && writeMatrix3(iter->second, column_major_3x3);
}

bool DXShader::setUniformFloatArray(const std::string& name, const float* data, size_t float_count)
{
    auto iter = mConstants.find(name);
    return iter != mConstants.end() && writeFloats(iter->second, name, data, float_count);
}

bool DXShader::setUniformPaddedArray(const std::string& name, const float* data, int component_count, size_t element_count)
{
    auto iter = mConstants.find(name);
    return iter != mConstants.end() && writePadded(iter->second, name, data, component_count, element_count);
}

bool DXShader::setUniformMatrix4(uint32_t reserved_index, const std::string& name, const float* column_major_4x4)
{
    const ConstantInfo* info = findReserved(reserved_index, name);
    return info && writeMatrix4(*info, column_major_4x4);
}

bool DXShader::setUniformMatrix3(uint32_t reserved_index, const std::string& name, const float* column_major_3x3)
{
    const ConstantInfo* info = findReserved(reserved_index, name);
    return info && writeMatrix3(*info, column_major_3x3);
}

bool DXShader::setUniformFloatArray(uint32_t reserved_index, const std::string& name, const float* data, size_t float_count)
{
    const ConstantInfo* info = findReserved(reserved_index, name);
    return info && writeFloats(*info, name, data, float_count);
}

bool DXShader::setUniformPaddedArray(uint32_t reserved_index, const std::string& name, const float* data, int component_count, size_t element_count)
{
    const ConstantInfo* info = findReserved(reserved_index, name);
    return info && writePadded(*info, name, data, component_count, element_count);
}

bool DXShader::hasWellKnown(WellKnown which)
{
    return findWellKnown(which) != nullptr;
}

bool DXShader::setWellKnownMatrix4(WellKnown which, const float* column_major_4x4)
{
    const ConstantInfo* info = findWellKnown(which);
    return info && writeMatrix4(*info, column_major_4x4);
}

bool DXShader::setWellKnownMatrix3(WellKnown which, const float* column_major_3x3)
{
    const ConstantInfo* info = findWellKnown(which);
    return info && writeMatrix3(*info, column_major_3x3);
}

void DXShader::uploadConstants()
{
    if (!mConstantBuffer || !mConstantsDirty)
    {
        return;
    }

    ID3D11DeviceContext* ctx = gDXDevice.getContext();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(ctx->Map(mConstantBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        memcpy(mapped.pData, mConstantStaging.data(), mConstantStaging.size());
        ctx->Unmap(mConstantBuffer, 0);
        mConstantsDirty = false;
    }
}

// [S24] plain scans for injectSkinningInputs(); std::regex cost several ms per shader there
namespace
{
    bool isWordChar(char c) { return isalnum((unsigned char)c) || c == '_'; }
    bool isSpaceChar(char c) { return isspace((unsigned char)c) != 0; }

    // matches "<type> <name> : " ending at `end`
    bool readFieldBefore(const std::string& s, size_t end, std::string& type, std::string& name)
    {
        size_t i = end;
        while (i > 0 && isSpaceChar(s[i - 1])) { --i; }
        if (i == 0 || s[i - 1] != ':') { return false; }
        --i;
        while (i > 0 && isSpaceChar(s[i - 1])) { --i; }
        const size_t name_end = i;
        while (i > 0 && isWordChar(s[i - 1])) { --i; }
        const size_t name_begin = i;
        while (i > 0 && isSpaceChar(s[i - 1])) { --i; }
        const size_t type_end = i;
        while (i > 0 && isWordChar(s[i - 1])) { --i; }
        if (name_begin == name_end || type_end == name_begin || i == type_end) { return false; }
        type = s.substr(i, type_end - i);
        name = s.substr(name_begin, name_end - name_begin);
        return true;
    }

    // position and macro of the last "#ifdef MACRO" starting before `limit`
    size_t lastIfdefBefore(const std::string& s, size_t limit, std::string& macro)
    {
        for (size_t pos = limit; pos > 0 && (pos = s.rfind("#ifdef", pos - 1)) != std::string::npos; )
        {
            size_t i = pos + 6;
            if (i < limit && isSpaceChar(s[i]))
            {
                while (i < limit && isSpaceChar(s[i])) { ++i; }
                const size_t begin = i;
                while (i < limit && isWordChar(s[i])) { ++i; }
                if (i > begin)
                {
                    macro = s.substr(begin, i - begin);
                    return pos;
                }
            }
        }
        return std::string::npos;
    }

    // position of the last "#endif" word ending at or before `limit`
    size_t lastEndifBefore(const std::string& s, size_t limit)
    {
        for (size_t pos = limit; pos > 0 && (pos = s.rfind("#endif", pos - 1)) != std::string::npos; )
        {
            const size_t end = pos + 6;
            if (end == limit || (end < limit && !isWordChar(s[end]))) { return pos; }
        }
        return std::string::npos;
    }

    // offset just past the "{" of "VSOutput main(VSInput IN) {", or npos
    size_t findVertexEntry(const std::string& s)
    {
        for (size_t pos = s.find("VSOutput"); pos != std::string::npos; pos = s.find("VSOutput", pos + 1))
        {
            size_t i = pos + 8;
            auto space = [&]() { const size_t from = i; while (i < s.size() && isSpaceChar(s[i])) { ++i; } return i > from; };
            auto token = [&](const char* t) { const size_t n = strlen(t); if (s.compare(i, n, t) != 0) { return false; } i += n; return true; };
            if (!space() || !token("main")) { continue; }
            space();
            if (!token("(")) { continue; }
            space();
            if (!token("VSInput") || !space() || !token("IN")) { continue; }
            space();
            if (!token(")")) { continue; }
            space();
            if (token("{")) { return i; }
        }
        return std::string::npos;
    }
}

// static
void DXShader::injectSkinningInputs(std::string& vertex_source)
{
    // A single entry file can carry more than one BLENDWEIGHT field for
    // different mutually-exclusive permutations - e.g. alphaV.hlsl has
    // both "weight4" (under #ifdef HAS_SKIN, feeding objectSkinV.hlsl's
    // getObjectSkinnedTransform()) and "weight" (under #ifdef
    // IS_AVATAR_SKIN, feeding avatarSkinV.hlsl's getSkinnedTransform(),
    // gDeferredAvatarAlphaProgram in llviewershadermgr.cpp). Each field may
    // be gated behind a different macro, or not gated at all (dedicated
    // always-skinned variants like shadowSkinnedV.hlsl/avatarV.hlsl, which
    // never define any such macro). This runs on the raw, pre-preprocessed
    // text, so every field found needs its own guard determined
    // independently and its own declaration/assignment pair injected -
    // stopping at the first match (as an earlier version of this function
    // did) silently leaves every field after the first undeclared.
    struct SkinField
    {
        std::string type;
        std::string name;
        std::string guard_macro; // empty if unconditional
    };
    std::vector<SkinField> fields;

    for (size_t match_pos = vertex_source.find("BLENDWEIGHT"); match_pos != std::string::npos;
         match_pos = vertex_source.find("BLENDWEIGHT", match_pos + 1))
    {
        std::string type;
        std::string name;
        if (!readFieldBefore(vertex_source, match_pos, type, name))
        {
            continue;
        }

        // Guard detection: if the last #ifdef before this field is more recent than the last
        // #endif, the field sits inside that still-open block. Nested #ifdefs are not modelled;
        // every guard in this tree is single level.
        std::string last_ifdef_macro;
        const size_t last_ifdef_pos = lastIfdefBefore(vertex_source, match_pos, last_ifdef_macro);
        const size_t last_endif_pos = lastEndifBefore(vertex_source, match_pos);
        const bool guarded = last_ifdef_pos != std::string::npos &&
            (last_endif_pos == std::string::npos || last_ifdef_pos > last_endif_pos);

        if (std::none_of(fields.begin(), fields.end(), [&](const SkinField& f) { return f.name == name; }))
        {
            fields.push_back({type, name, guarded ? last_ifdef_macro : std::string()});
        }
    }

    if (fields.empty())
    {
        return;
    }

    const size_t insert_pos = findVertexEntry(vertex_source);
    if (insert_pos == std::string::npos)
    {
        LL_WARNS("ShaderLoading") << "DXShader::injectSkinningInputs: found a BLENDWEIGHT VSInput field but no matching 'VSOutput main(VSInput IN) {' entry point" << LL_ENDL;
        return;
    }

    // Insert the bridging assignments first (position is relative to the
    // current string, so later edits must not invalidate it) - then prepend
    // the global declarations, which shifts every subsequent offset but
    // this is the last edit made. Each declaration is always unconditional
    // - the skinning-transform function using it (e.g. objectSkinV.hlsl's
    // getObjectSkinnedTransform(), avatarSkinV.hlsl's getSkinnedTransform())
    // is attached and fully compiled/validated whenever the corresponding
    // mFeatures flag is set, independent of whether THIS specific shader
    // instance also defines the guard macro, so it always needs *some*
    // valid value to compile against even when never actually called at
    // runtime. Only the assignment is conditionally gated, and only when
    // the field itself was found to be gated.
    std::string assignments;
    std::string declarations;
    for (const auto& f : fields)
    {
        assignments += f.guard_macro.empty()
            ? ("\n    " + f.name + " = IN." + f.name + ";")
            : ("\n#ifdef " + f.guard_macro + "\n    " + f.name + " = IN." + f.name + ";\n#endif");
        declarations += "static " + f.type + " " + f.name + ";\n";
    }
    vertex_source.insert(insert_pos, assignments);
    vertex_source.insert(0, declarations);
}

// static
void DXShader::resolveIncludes(std::string& source)
{
    // Custom raw-string delimiter (RX) required here - the pattern's own
    // "]+)" sequence contains a literal )" which would otherwise
    // prematurely terminate a default R"(...)" raw string.
    //
    // Anchored to the start of a line (^, with multiline so it matches
    // after every \n) - otherwise the pattern matches `#include "..."`
    // anywhere in the text, including inside a `//` comment merely talking
    // about one, and a failed phantom match breaks the whole loop, leaving
    // every subsequent real #include unresolved.
    static const std::regex include_pattern(R"RX(^[ \t]*#include\s*"([^"]+)"[^\n]*\n?)RX",
        std::regex::ECMAScript | std::regex::multiline);

    std::string shaders_root = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "shaders", "");

    std::smatch match;
    // Loop (not a single regex_replace pass) since each replacement can
    // shift subsequent match positions - re-searching from scratch after
    // every substitution is simplest and safe given how few #include
    // directives any one file has.
    while (std::regex_search(source, match, include_pattern))
    {
        const std::string included_path = match[1];
        const std::string full_path = shaders_root + included_path;

        std::ifstream include_file(full_path.c_str());
        if (!include_file)
        {
            // Untagged, not "ShaderLoading" - that tag is suppressed to
            // ERROR-only in logcontrol.xml, which would otherwise swallow
            // the one message explaining a downstream "X1505: no include
            // handler" compile failure.
            LL_WARNS() << "DXShader::resolveIncludes: could not open '" << full_path
                << "' (referenced via #include \"" << included_path << "\")" << LL_ENDL;
            // Leave the #include line in place - D3DCompile will fail on it
            // with a real, locatable error instead of this silently
            // producing an incomplete shader.
            break;
        }

        std::string included_text((std::istreambuf_iterator<char>(include_file)), std::istreambuf_iterator<char>());
        // Strip a leading UTF-8 BOM, same reasoning as loadShaderFile()'s
        // DX_RENDER branch - this text lands mid-blob, not at a real file
        // start a text editor would have hidden it at.
        if (included_text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        {
            included_text.erase(0, 3);
        }

        source.replace(match.position(0), match.length(0), included_text);
    }
}

// static
void DXShader::injectTextureIndexInputs(std::string& vertex_source)
{
    // indexedTextureV.hlsl's real passTextureIndex() body is the signal
    // that texture_index/vary_texture_index are needed for this compile -
    // nonindexedTextureV.hlsl's no-op has no such text. Unlike BLENDWEIGHT,
    // this isn't a VSInput-struct-field search: texture_index/
    // vary_texture_index are a plain identifier pair with no existing
    // per-file struct declaration to find, and the wiring needs both an
    // input (texture_index <- IN.texture_index) and, uniquely to this
    // function, a real vertex-to-pixel output (OUT.vary_texture_index <-
    // vary_texture_index) that injectSkinningInputs() has no equivalent
    // for at all (BLENDWEIGHT stays vertex-stage-only).
    if (vertex_source.find("vary_texture_index = texture_index;") == std::string::npos)
    {
        return;
    }

    // Guard-macro detection mirrors injectSkinningInputs()'s approach -
    // each entry file's own "int texture_index : TEXTUREINDEX;" VSInput
    // field may or may not be macro-gated (added per-file as this gets
    // wired up; see the project's open-issues ledger for which currently
    // do). Declarations stay unconditional regardless (passTextureIndex()
    // is attached and fully compiled whenever indexedTextureV.hlsl is,
    // independent of whether this specific permutation defines the guard).
    static const std::regex guarded_pattern(R"(#ifdef\s+(\w+)(?:(?!#endif)[\s\S])*?\w+\s+texture_index\s*:\s*TEXTUREINDEX)");
    std::smatch guard_match;
    std::string guard_macro;
    if (std::regex_search(vertex_source, guard_match, guarded_pattern))
    {
        guard_macro = guard_match[1];
    }

    // We only got here because indexed texturing is definitely active for
    // this compile, so define the same guard macro every entry file's
    // VSInput gates its "int texture_index : TEXTUREINDEX;" field behind
    // (HAS_DIFFUSE_LOOKUP, matching GL's own fragment-side #define of the
    // same name - see loadShaderFile()'s DX_RENDER branch). Without this,
    // an entry file compiled for the non-indexed permutation would declare
    // a VSInput field the bound vertex buffer never provides data for,
    // which CreateInputLayout correctly rejects.
    vertex_source.insert(0, "#define HAS_DIFFUSE_LOOKUP 1\nstatic int texture_index;\nstatic int vary_texture_index;\n");

    // Anchor on the passTextureIndex() call site / main()'s final "return
    // OUT;" rather than re-deriving main()'s exact signature text (unlike
    // injectSkinningInputs(), which has to since there's no equivalent
    // fixed call site to anchor on for BLENDWEIGHT) - both are unique,
    // single occurrences per compile (exactly one entry file, exactly one
    // main(), and entry-file text always comes first in concatenation
    // order, before any attached utility file's own content, so the first
    // match is always the right one).
    static const std::string call_site = "passTextureIndex();";
    // rfind, not find - every entry file also has a forward declaration
    // ("void passTextureIndex();") earlier in the file containing this
    // same substring; find() matched that instead of the real call.
    size_t call_pos = vertex_source.rfind(call_site);
    if (call_pos != std::string::npos)
    {
        std::string input_bridge = guard_macro.empty()
            ? ("texture_index = IN.texture_index;\n    " + call_site)
            : ("\n#ifdef " + guard_macro + "\n    texture_index = IN.texture_index;\n#endif\n    " + call_site);
        vertex_source.replace(call_pos, call_site.length(), input_bridge);
    }

    static const std::string return_stmt = "return OUT;";
    size_t return_pos = vertex_source.find(return_stmt);
    if (return_pos != std::string::npos)
    {
        std::string output_bridge = guard_macro.empty()
            ? ("OUT.vary_texture_index = vary_texture_index;\n    " + return_stmt)
            : ("#ifdef " + guard_macro + "\n    OUT.vary_texture_index = vary_texture_index;\n#endif\n    " + return_stmt);
        vertex_source.replace(return_pos, return_stmt.length(), output_bridge);
    }
}

void DXShader::reset()
{
    if (mVS) { mVS->Release(); mVS = nullptr; }
    if (mPS) { mPS->Release(); mPS = nullptr; }
    if (mVSBytecode) { mVSBytecode->Release(); mVSBytecode = nullptr; }
    if (mConstantBuffer) { mConstantBuffer->Release(); mConstantBuffer = nullptr; }
    mConstantBufferBindPoint = 0;
    mConstants.clear();
    dropConstantCaches();
    mConstantStaging.clear();
    mConstantsDirty = false;
    mTextureBindPoints.clear();
}

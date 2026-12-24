/**
 * @file DXDevice.cpp
 * @brief D3D11 device and immediate context ownership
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

#include "DXDevice.h"
#include "DXStateCache.h"
#include "DXQuery.h"
#include "DXGpuTimer.h"
#include "DXReadback.h"
#include "llerror.h"
#include <dxgi.h>
#include <vector>
#include <string>
#include <cstdint>
#include <thread>

DXDevice gDXDevice;

// Default true to match the previously-hardcoded always-on behavior.
bool DXDevice::sDebugLayerEnabled = true;
bool DXDevice::sDebugDX = false;

AGSContext* DXDevice::sAgsContext = nullptr;
bool DXDevice::sAdoptedDeviceViaAgs = false;
bool DXDevice::sNvApiAvailable = false;
bool DXDevice::sNvidiaReflexActive = false;
bool DXDevice::sAgsAsyncShaderCompileEnabled = true;
uint32_t DXDevice::sAgsBreadcrumbMarkerCount = 0;
bool DXDevice::sDepthBoundsTestEnabled = true;

AGSDX11ExtensionParams DXDevice::buildAgsExtensionParams()
{
    AGSDX11ExtensionParams params = {};
    params.numBreadcrumbMarkers = sAgsBreadcrumbMarkerCount;
    return params;
}

void DXDevice::applyAgsPostCreateTuning(AGSContext* context)
{
    if (!context || !sAgsAsyncShaderCompileEnabled)
    {
        return;
    }

    // Upper limit, not a demand - "the driver may create fewer threads than
    // allowed by this function" (amd_ags.h). hardware_concurrency() can
    // return 0 if it can't determine the count; fall back to a small sane
    // default rather than passing 0, which disables async compilation
    // entirely per the same header.
    unsigned int thread_count = std::thread::hardware_concurrency();
    if (thread_count == 0)
    {
        thread_count = 4;
    }

    AGSReturnCode ags_hr = agsDriverExtensionsDX11_SetMaxAsyncCompileThreadCount(context, thread_count);
    if (ags_hr != AGS_SUCCESS)
    {
        LL_WARNS("DXRender") << "agsDriverExtensionsDX11_SetMaxAsyncCompileThreadCount failed, code=" << (int)ags_hr << LL_ENDL;
    }

    ags_hr = agsDriverExtensionsDX11_SetDiskShaderCacheEnabled(context, 1);
    if (ags_hr != AGS_SUCCESS)
    {
        // Expected failure case per the header: disabled explicitly via
        // Radeon Settings or an app profile - not worth warning about.
        LL_INFOS("DXRender") << "agsDriverExtensionsDX11_SetDiskShaderCacheEnabled declined, code=" << (int)ags_hr << LL_ENDL;
    }
}

bool DXDevice::initialize(ID3D11Device* existing_device, ID3D11DeviceContext* existing_context)
{
    if (mDevice)
    {
        // already initialized
        return true;
    }

    if (existing_device && existing_context)
    {
        mDevice = existing_device;
        mContext = existing_context;
        mDevice->AddRef();
        mContext->AddRef();
        mFeatureLevel = mDevice->GetFeatureLevel();
        mDevice->QueryInterface(__uuidof(ID3D11InfoQueue), (void**)&mInfoQueue);
        mCreatedViaAgs = sAdoptedDeviceViaAgs;
        return true;
    }

    // No device to adopt (e.g. a single-adapter system, where
    // selectHighPerformanceAdapter() skips device creation entirely) -
    // create our own.
    D3D_FEATURE_LEVEL requested_levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    // D3D11_CREATE_DEVICE_DEBUG (gated by sDebugLayerEnabled) requires the
    // Windows "Graphics Tools" optional feature - device creation fails
    // outright if it's missing while the flag is on.
    //
    // S24: D3D11_CREATE_DEVICE_SINGLETHREADED removed (Tier 1, DX multithreading investigation) -
    // measurement-only step, no behavior change yet: every device/context call still runs on the
    // main thread exactly as before, this just restores the runtime's normal thread-safety locking
    // so a future worker-thread CreateTexture2D() (not added yet) is legal to add. Re-investigated
    // task #260 (the crash this flag was originally a reaction to, added 3 days AFTER that crash,
    // not the cause of it) - see DXImage.h's sEnabledTextures comment. Must match at every
    // D3D11CreateDevice call site (see llwindowwin32.cpp's selectHighPerformanceAdapter()) since
    // only one site actually creates the device this class adopts or owns.
    UINT flags = (sDebugLayerEnabled ? D3D11_CREATE_DEVICE_DEBUG : 0);
    HRESULT hr = E_FAIL;

    // Prefer the AGS-wrapped creation path when AGS is available (AMD GPU) -
    // gives this device access to AMD's DX11 driver extensions (shader
    // intrinsics, UAV overlap, multi-draw indirect, etc.). Falls back to
    // plain D3D11CreateDevice below on any AGS failure or non-AMD GPU.
    if (sAgsContext)
    {
        AGSDX11DeviceCreationParams creation_params = {};
        creation_params.pAdapter = nullptr;
        creation_params.DriverType = D3D_DRIVER_TYPE_HARDWARE;
        creation_params.Flags = flags;
        creation_params.pFeatureLevels = requested_levels;
        creation_params.FeatureLevels = _countof(requested_levels);
        creation_params.SDKVersion = D3D11_SDK_VERSION;

        AGSDX11ExtensionParams extension_params = buildAgsExtensionParams();
        AGSDX11ReturnedParams returned_params = {};
        AGSReturnCode ags_hr = agsDriverExtensionsDX11_CreateDevice(sAgsContext, &creation_params, &extension_params, &returned_params);
        if (ags_hr == AGS_SUCCESS && returned_params.pDevice && returned_params.pImmediateContext)
        {
            mDevice = returned_params.pDevice;
            mContext = returned_params.pImmediateContext;
            mFeatureLevel = returned_params.featureLevel;
            mCreatedViaAgs = true;
            hr = S_OK;
            applyAgsPostCreateTuning(sAgsContext);
        }
        else
        {
            // S24: AGS_SUCCESS with a null pDevice/pImmediateContext would
            // violate AGS's own documented contract and has never been
            // observed, but costs nothing to guard against - without this,
            // a contract violation here would null-deref at the
            // QueryInterface/queryAdapterLuid calls below instead of
            // falling back to the plain creation path like any other
            // AGS failure already does.
            if (ags_hr == AGS_SUCCESS)
            {
                LL_WARNS("DXRender") << "agsDriverExtensionsDX11_CreateDevice reported success with a null device/context - falling back to plain D3D11CreateDevice" << LL_ENDL;
            }
            else
            {
                LL_WARNS("DXRender") << "agsDriverExtensionsDX11_CreateDevice failed, code=" << (int)ags_hr
                    << " - falling back to plain D3D11CreateDevice" << LL_ENDL;
            }
        }
    }

    if (FAILED(hr))
    {
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            flags,
            requested_levels,
            _countof(requested_levels),
            D3D11_SDK_VERSION,
            &mDevice,
            &mFeatureLevel,
            &mContext);
        mCreatedViaAgs = false;
    }

    if (FAILED(hr))
    {
        LL_WARNS("DXRender") << "D3D11CreateDevice failed, hr=0x" << std::hex << (unsigned long)hr << std::dec << LL_ENDL;
        mDevice = nullptr;
        mContext = nullptr;
        return false;
    }

    mDevice->QueryInterface(__uuidof(ID3D11InfoQueue), (void**)&mInfoQueue);

    return true;
}

void DXDevice::shutdown()
{
    // Permanent, settings-gated tooling, not a leftover diagnostic.
    // logPendingDebugMessages() only logs each distinct message ID once (to
    // avoid per-frame log I/O); this final tally reports the true per-ID
    // occurrence count for the whole session at shutdown instead.
    for (const auto& entry : mSeenMessageIDs)
    {
        // entry.first is now "messageID|context" (see logPendingDebugMessages()'s
        // header comment for why context was added to the dedup key).
        LL_WARNS("DXDebugLayer") << "final tally: message id|context=" << entry.first
            << " occurred " << entry.second << " times this session" << LL_ENDL;
    }

    if (mInfoQueue) { mInfoQueue->Release(); mInfoQueue = nullptr; }

    // S24 : release the cached rasterizer/blend/depth-stencil states while the device is still alive
    DXStateCache::clear();
    DXQuery::clearPool();
    DXGpuTimer::releaseAll();
    DXReadback::clearCache();

    if (mCreatedViaAgs && sAgsContext && mDevice)
    {
        // Also cleans up the AMD-specific driver extensions allocated by
        // agsDriverExtensionsDX11_CreateDevice - a plain Release() pair
        // alone would leak those.
        unsigned int device_refs = 0, context_refs = 0;
        agsDriverExtensionsDX11_DestroyDevice(sAgsContext, mDevice, &device_refs, mContext, &context_refs);
        mContext = nullptr;
        mDevice = nullptr;
    }

    if (mContext) { mContext->Release(); mContext = nullptr; }
    if (mDevice) { mDevice->Release(); mDevice = nullptr; }
}

int DXDevice::logPendingDebugMessages(const char* context)
{
    if (!mInfoQueue)
    {
        return 0;
    }

    UINT64 num_messages = mInfoQueue->GetNumStoredMessages();
    int newly_logged = 0;
    for (UINT64 i = 0; i < num_messages; ++i)
    {
        SIZE_T msg_len = 0;
        if (FAILED(mInfoQueue->GetMessage(i, nullptr, &msg_len)) || msg_len == 0)
        {
            continue;
        }

        std::vector<uint8_t> buffer(msg_len);
        D3D11_MESSAGE* msg = (D3D11_MESSAGE*)buffer.data();
        if (SUCCEEDED(mInfoQueue->GetMessage(i, msg, &msg_len)))
        {
            // Keyed by (message ID, context) together, not ID alone, so a
            // different shader hitting the same validation rule under a
            // different context still gets reported.
            const std::string key = std::to_string((int)msg->ID) + "|" + (context ? context : "");
            uint64_t& seen_count = mSeenMessageIDs[key];
            ++seen_count;
            // Only the FIRST time this distinct message ID is ever seen this
            // process does it actually hit LL_WARNS (real disk I/O) - every
            // repeat just increments the counter above. See this method's
            // header comment for why logging every single occurrence was a
            // real, self-inflicted performance problem.
            if (seen_count == 1)
            {
                LL_WARNS("DXDebugLayer") << "[D3D11 sev=" << (int)msg->Severity
                    << " id=" << (int)msg->ID << "] (first occurrence, will not repeat per-instance) "
                    << (context ? (std::string("context='") + context + "' ") : std::string())
                    << std::string(msg->pDescription, msg->DescriptionByteLength > 0 ? msg->DescriptionByteLength - 1 : 0)
                    << LL_ENDL;
                ++newly_logged;
            }
        }
    }

    mInfoQueue->ClearStoredMessages();
    return newly_logged;
}

// Expose desired use of high-performance graphics processor to Optimus driver and to AMD driver
// https://docs.nvidia.com/gameworks/content/technologies/desktop/optimus.htm
extern "C"
{
    __declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

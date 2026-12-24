/**
 * @file dxbc7uploadmanager.h
 * @brief Queue for BC7 compression and upload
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
#include "llpointer.h"
#include <cstdint>
#include <memory>

class DXImage;

// S24: threading/orchestration layer around DXBC7Compressor's pure encode
// function - builds the raw mip chain (reusing LLImageBase::generateMip(),
// the same box filter LLImageDXT::encodeDXT() uses for legacy S3TC),
// dispatches per-mip encoding to a background LL::ThreadPool (same
// primitive LLImageDecodeThread uses), then applies the result on the main
// thread via DXImage::upgradeToCompressedMips() - deliberately kept
// main-thread-only by design (not merely because of a now-removed device
// flag - see DXDevice.cpp's own comment on D3D11_CREATE_DEVICE_SINGLETHREADED
// for why that's no longer the real reason anything here stays main-thread).
//
// Uploads uncompressed immediately; upgrades to BC7 in the background a
// few frames later so compression never delays first appearance on screen.
class DXBC7UploadManager
{
public:
    // Call once per frame from the main thread (LLViewerTextureList's
    // per-frame pump) - applies any background compression jobs that
    // finished since the last call. Cheap no-op when nothing is pending.
    static void update();

    // Cheap pre-check for requestUpgrade()'s own eligibility gates below -
    // touches no pixel data, so a caller about to do real work to prepare
    // `rgba8` (a repack, an alpha-variance scan, etc.) can skip all of that
    // first if this returns false. requestUpgrade() itself calls this too,
    // so the gates are defined in exactly one place.
    static bool wouldAccept(const LLPointer<DXImage>& tex, int width, int height);

    // Kicks off a background BC7 compression job for `tex`'s just-uploaded
    // pixel content, IF eligible (see wouldAccept()) and a usable OpenCL
    // device is available. Always safe to call unconditionally - internally
    // no-ops (no job dispatched) when ineligible.
    //
    // `rgba8` must be the SAME pixel data `tex` was just uploaded with (top-
    // to-bottom row order, 4 bytes/texel - the same convention
    // DXTexture::create()'s own `data` parameter uses). Moved from, not copied.
    // S24 : takes ownership of the RGBA8 pixels (width * height * 4 bytes) instead of copying them
    static void requestUpgrade(const LLPointer<DXImage>& tex, std::vector<uint8_t>&& rgba8, int width, int height);

    // S24 : same, from the texture's raw pixels with `components` bytes per texel (1-4). The channel repack to
    // RGBA8 is then done on the compression worker instead of on the calling (main) thread. The caller hands
    // over a private copy of the bytes (width * height * components).
    static void requestUpgradeFromRaw(const LLPointer<DXImage>& tex, std::vector<uint8_t>&& raw, int components, int width, int height);

    // S24 : same, from the GPU JPEG 2000 decode: `gpuSource` is the KVJ2KGpuHold the decoder kept (the mips are still in
    // OpenCL memory), so no pixels are copied, uploaded or mipped on the CPU. Only for power-of-two sizes.
    static bool wouldAcceptGpu(const std::shared_ptr<void>& gpuSource, int width, int height);
    static void requestUpgradeFromGpu(const LLPointer<DXImage>& tex, const std::shared_ptr<void>& gpuSource, int width, int height);

private:
    static void startUpgradeJob(const LLPointer<DXImage>& tex, std::vector<uint8_t>&& source, int components, int width, int height,
                                const std::shared_ptr<void>& gpuSource = nullptr);
};

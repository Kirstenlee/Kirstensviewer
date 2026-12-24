/**
 * @file dxbc7compressor.h
 * @brief OpenCL BC7 texture compressor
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
#include <cstdint>

#ifndef CL_TARGET_OPENCL_VERSION
#define CL_TARGET_OPENCL_VERSION 300
#endif
#include <CL/cl.h>
#include <vector>

// S24: real-time BC7 encoder, mode 6 only (single subset, full 8-bit RGBA
// endpoint precision, no partitioning) - the standard fast-encoder
// trade-off over a full mode search. Built on the existing KVOpenCL
// compute wrapper (kvopencl.h, singleton gCL); reuses its shared
// platform/device/context but never its shared per-frame VFX queue or
// kernel cache (see KVOpenCL::getComputeQueue()/getContext()).
//
// Lives in newview/, not dxrender/, despite producing DXGI-BC7-ready bytes
// consumed by dxrender/textures/DXTexture.cpp - dxrender is a lower-level
// library newview links AGAINST (newview -> dxrender, never the reverse),
// and dxrender's own CMakeLists.txt does not link OpenCL at all (only
// newview/CMakeLists.txt does, via cmake/OpenCL.cmake, for kvopencl.cpp/
// kveffects.cpp). Since this class's only real dependency is KVOpenCL
// (newview-local), it belongs here; DXTexture::createCompressedMips()
// (dxrender) stays OpenCL-agnostic and just receives plain compressed byte
// buffers, exactly like its existing BC1-3 createCompressed() sibling
// already does today regardless of where those bytes came from.
//
// This class does no D3D11 work itself and touches no LLViewerFetchedTexture/
// DXImage state - it is a pure CPU-buffer-in, compressed-bytes-out compute
// utility. Safe to call from any single thread once `gCL` has been
// initialized (see encodeMip()'s own comment) - callers on a background
// thread should use the dedicated compute queue/kernel this class owns, not
// KVOpenCL's shared main-thread queue.
class DXBC7Compressor
{
public:
    // One already-block-aligned mip level's worth of compressed BC7 bytes -
    // 16 bytes per 4x4 block, blocks in row-major order (matches D3D11's
    // own expected SysMemPitch/subresource layout for block-compressed
    // formats - no reordering needed by the caller).
    struct CompressedMip
    {
        std::vector<uint8_t> bytes;
        int width = 0;   // original (pre-padding) pixel width
        int height = 0;  // original (pre-padding) pixel height
        int blockWidth = 0;   // width padded up to a multiple of 4
        int blockHeight = 0;  // height padded up to a multiple of 4
    };

    // Encodes one RGBA8 mip level (`width`*`height` uchar4 texels, top-to-
    // bottom row order - same convention as DXTexture::create()'s `data`)
    // to BC7 mode 6. Pads internally (edge-clamped) if width/height aren't
    // already multiples of 4 - the returned CompressedMip still reports the
    // true (unpadded) width/height for the caller's own bookkeeping, but
    // `bytes` covers the padded block grid (blockWidth/blockHeight), which
    // is what actually needs to reach the GPU.
    //
    // Lazily builds this class's own dedicated OpenCL kernel (once, not
    // through KVOpenCL's shared getKernel()/kernelCache) on first call, via
    // gCL.ensureInit()/gCL.getContext()/gCL.getDevice() - safe to call from
    // a background thread as long as no other thread is concurrently
    // calling gCL.init()/ensureInit() for the FIRST time (ordinary run-time
    // use, i.e. once anything has initialized successfully once, is safe -
    // see KVOpenCL::ensureInit()'s own thread-safety comment).
    //
    // Returns an empty CompressedMip (bytes.empty()) on any failure (no
    // usable OpenCL device, kernel build failure, etc.) - callers must treat
    // that as "skip compression, keep the texture uncompressed" rather than
    // an error to surface to the user; this feature is a pure VRAM
    // optimization; correctness/availability must never depend on it.
    static CompressedMip encodeMip(const uint8_t* rgba8, int width, int height);

    // [S24] same encode, reading the RGBA8 texels straight from device memory: `src` holds width*height*4 bytes
    // starting at `srcOffset` (the offset must be aligned for sub-buffers; KVJ2KGpu's mips are). No CPU copy, no
    // upload. width and height must be multiples of 4 (no padding is done here). Empty result on any failure.
    static CompressedMip encodeMipFromBuffer(cl_mem src, size_t srcOffset, int width, int height);

private:
    static bool ensureKernel();

    static const char* kBC7Mode6KernelSource;
};

/**
 * @file kvj2kgpu.h
 * @brief OpenCL JPEG2000 texture decoder: tier-1 and everything after, on the GPU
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
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>

// BlockTable definition shared with the embedded OpenJPEG hook (plain C).
// newview needs llimagej2coj/openjpeg/core on its include path for this one header.
#include "../llimagej2coj/openjpeg/core/sl_gpu_capture.h"

// +--------------------------------------------------------------------------+
// | KVJ2KGpu - JPEG2000 decode on the GPU (OpenCL), same context as BC7      |
// |                                                                          |
// | Origin tags:  [S24] everything here is S24-written; the tier-1 kernel    |
// |               in the .cpp is a port of OpenJPEG's decoder (BSD-2)        |
// | Sections:     TYPES | LIFETIME | DECODE | READBACK | STATE               |
// +--------------------------------------------------------------------------+
//
// Pipeline (one decode() call): upload blocks -> tier-1 (MQ/EBCOT, one block
// per work-item, sliced) -> dequantise + place -> per resolution level:
// inverse DWT 5/3 or 9/7 -> inverse colour transform, DC shift, clamp, RGBA8.
// Every IDWT level is also a finished mip, so one decode yields the whole mip
// chain in a single cl_mem: mip 0 is the decoded image (after the stream's
// discard), mip k is the same image at half size k times, down to the lowest
// resolution of the codestream. The result is bit-identical to the embedded
// OpenJPEG decode at the same discard level (verified, see the stage-1 report).
//
// Rows are top-down (J2K order, same as D3D11 and DXBC7Compressor expect), NOT
// the bottom-up order LLImageRaw uses. Channels: 1 comp -> (L,L,L,255),
// 2 -> (L,L,L,A), 3 -> (R,G,B,255), 4 -> (R,G,B,A).
//
// The caller's CPU fallback is always OpenJPEG. decode() returns false (and says
// why in Result::failReason) for anything unsupported or any OpenCL failure; the
// stream is then decoded by the CPU path exactly as before.
class KVJ2KGpu
{
public:
    // +----------------------------------------------------------------------+
    // | TYPES                                                                |
    // +----------------------------------------------------------------------+

    // [S24] block table filled by the OpenJPEG hook (opj_sl_set_gpu_capture)
    typedef sl_gpu_capture_t BlockTable;

    // [S24] per-call tuning; the defaults are what the viewer should use
    struct Options
    {
        size_t   memoryCapBytes = 512u * 1024u * 1024u; // transient + output, decode() refuses beyond this
        uint32_t sliceBytes     = 0;                    // extra cut: compressed bytes per tier-1 enqueue; 0 = only maxSliceBlocks
        uint32_t maxSliceBlocks = 4096;                 // blocks per tier-1 enqueue (about one GPU wave: more adds no parallelism)
        bool     flushEachSlice = true;                 // clFlush after every enqueue so the driver can interleave rendering
        bool     alignMips      = true;                 // start every mip on the device sub-buffer alignment, so a mip can be wrapped with
                                                        // clCreateSubBuffer() and handed to BC7 as its own srcBuf with no kernel change
    };

    // [S24] timing and size counters of one decode() call (gpu* need setProfiling(true))
    struct Stats
    {
        uint32_t slices      = 0;   // tier-1 enqueues issued
        uint32_t blocks      = 0;   // code-blocks decoded
        size_t   tempBytes   = 0;   // transient device memory used
        double   hostMs      = 0;   // wall time inside decode()
        double   gpuT1Ms     = 0;   // sum of tier-1 enqueue times
        double   gpuMaxSliceMs = 0; // slowest tier-1 enqueue
        double   gpuPostMs   = 0;   // dequant + IDWT + emit
    };

    // [S24] one decoded texture. buffer is OWNED BY THE CALLER (clReleaseMemObject).
    struct Result
    {
        cl_mem   buffer = nullptr;               // all mips, RGBA8, top-down, mips packed back to back
        uint32_t numMips = 0;
        uint32_t numComps = 0;                   // components in the codestream (before RGBA expansion)
        uint32_t width[SL_GPU_MAXRES] = {};      // per mip
        uint32_t height[SL_GPU_MAXRES] = {};
        size_t   offset[SL_GPU_MAXRES] = {};     // per mip, bytes into buffer (sub-buffer aligned when Options::alignMips)
        size_t   totalBytes = 0;
        const char* failReason = nullptr;        // set when decode() returns false
        Stats    stats;
    };

    // +----------------------------------------------------------------------+
    // | LIFETIME                                                             |
    // +----------------------------------------------------------------------+

    KVJ2KGpu();
    ~KVJ2KGpu();

    // [S24] lazy one-time setup on the shared KVOpenCL context: own queue, kernel build.
    // Safe to call from any thread; false = no usable OpenCL device (use the CPU path).
    bool ensureInit();

    // [S24] call BEFORE the first ensureInit() to time enqueues with OpenCL events
    void setProfiling(bool on) { mProfiling = on; }

    // [S24] frees a Result's buffer
    static void release(Result& r);

    // [S24] frees the cached working buffers (they are kept between decodes up to a size limit)
    void trim();

    // +----------------------------------------------------------------------+
    // | DECODE                                                               |
    // +----------------------------------------------------------------------+

    // [S24] decodes a captured table into RGBA8 mips on the GPU.
    //   done == nullptr : blocking; the buffer is complete (and visible to any
    //                     other queue on this context) when decode() returns.
    //   done != nullptr : returns after enqueueing; *done is the completion event
    //                     (caller releases it) and must be waited on before the
    //                     buffer is used from another queue.
    // Thread-safe (serialised internally). Returns false for unsupported input or
    // any OpenCL error; nothing is leaked in that case.
    bool decode(const BlockTable& table, const Options& opts, Result& out, cl_event* done = nullptr);

    // [S24] turns a decoded Result into the mip chain BC7 compresses: mip 0 flipped to bottom-up rows (LLImageRaw order),
    // mips 1.. its 2x2 box-filter chain (what the CPU mip chain gives); power-of-two sizes only, false otherwise
    bool buildBoxMips(const Result& r);

    // +----------------------------------------------------------------------+
    // | READBACK                                                             |
    // +----------------------------------------------------------------------+

    // [S24] copies one mip to the CPU (blocking, on this decoder's queue). For the
    // consumers that still need raw pixels (alpha scan, bakes, picking).
    bool readMip(const Result& r, uint32_t mip, std::vector<uint8_t>& rgba);

    // [S24] this decoder's own command queue (BC7 or interop code may need it)
    cl_command_queue getQueue() const { return mQueue; }

private:
    bool buildProgram();
    void releaseKernels();
    void releaseWork();
    bool ensureWork(cl_mem& m, size_t& cap, size_t need, cl_int& err);

    // +----------------------------------------------------------------------+
    // | STATE                                                                |
    // +----------------------------------------------------------------------+
    std::mutex       mMutex;         // serialises decode(): kernel args are shared
    std::mutex       mInitMutex;     // guards the one-time setup
    std::atomic<bool> mReady{ false };
    bool             mInitTried = false;
    bool             mProfiling = false;
    cl_context       mContext = nullptr;
    cl_device_id     mDevice = nullptr;
    cl_command_queue mQueue = nullptr;
    cl_program       mProgram = nullptr;
    cl_kernel        mKZero = nullptr, mKT1 = nullptr, mKDequant = nullptr;
    cl_kernel        mKBox = nullptr, mKFlip = nullptr;
    cl_kernel        mKH97 = nullptr, mKV97 = nullptr, mKH53 = nullptr, mKV53 = nullptr, mKEmit = nullptr;
    size_t           mLocalMemBytes = 0;
    size_t           mMaxWorkGroup = 0;
    size_t           mMaxAllocBytes = 0;
    size_t           mSubBufferAlign = 1;    // CL_DEVICE_MEM_BASE_ADDR_ALIGN in bytes
    // working buffers reused between decodes (allocating 16+ MB per call costs about a millisecond)
    cl_mem           mPlanes = nullptr, mT1Out = nullptr, mScratch = nullptr;
    size_t           mPlanesCap = 0, mT1OutCap = 0, mScratchCap = 0;
};

// The shared instance (defined in kvj2kgpu.cpp)
extern KVJ2KGpu gKVJ2KGpu;

// [S24] the decoded mips of one texture, kept in GPU memory after decode so BC7 can compress straight from them.
// Held through a std::shared_ptr<void> on the raw image and on the BC7 job; the last owner frees the buffer.
struct KVJ2KGpuHold
{
    KVJ2KGpu::Result result;
    size_t           bytes = 0;
    ~KVJ2KGpuHold();
};

// [S24] the hold inside an opaque handle, or nullptr
const KVJ2KGpuHold* kvJ2KGpuHoldOf(const std::shared_ptr<void>& handle);

// [S24] applies KVGpuJ2KDecode, KVGpuJ2KMinSize and KVGpuJ2KInFlight to LLImageJ2COJ; main thread (settings are read here)
void kvJ2KGpuApplySettings();

// [S24] switches the GPU decode path off from any thread (used when it keeps failing)
void kvJ2KGpuDisable();

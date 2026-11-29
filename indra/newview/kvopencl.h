/**
 * @file kvopencl.h
 * @brief KV OpenCL - shared OpenCL context (used by BC7 compression)
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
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

#ifndef KVOPENCL_HPP
#define KVOPENCL_HPP

#pragma once

#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>

#include <string>
#include <mutex>
#include <atomic>

// ============================================================
//  OpenCL Wrapper Class
//  Owns the shared OpenCL platform, device, context and command queues.
//  The KV effects no longer use OpenCL (they are in-engine GPU passes, see
//  kveffectsgpu.cpp); this is now the context DXBC7Compressor runs on.
// ============================================================
class KVOpenCL
{
public:
    KVOpenCL();
    ~KVOpenCL();

    // ============================================================
    //  Initialization
    // ============================================================
    bool init();

    // Public so an out-of-TU background caller (DXBC7Compressor, dxrender/)
    // can lazy-init this class the same way every run*() method does
    // internally. Guarded by mInitMutex (see .cpp), safe to call concurrently
    // with the main thread's per-frame VFX use.
    bool ensureInit();

    // Accessors for DXBC7Compressor, which needs its own dedicated
    // cl_command_queue (so background-thread writeBuffer/readBuffer never
    // contends with the main thread's per-frame VFX queue) and its own kernel
    // (bypassing kernelCache/getKernel()). context/device/platform are
    // create-once in init(); safe to read from any thread once ensureInit()
    // has returned true.
    cl_context getContext() const { return context; }
    cl_device_id getDevice() const { return device; }
    cl_command_queue getComputeQueue() const { return computeQueue; }

 private:
    // ============================================================
    //  Core OpenCL Objects
    // ============================================================
    cl_platform_id platform;
    cl_device_id device;
    cl_context context;
    // First queue, no longer used by anything (it served the effects). init() still creates it, unchanged, so the
    // context BC7 compresses on is set up exactly as it always was.
    cl_command_queue queue;
    // Second queue, same context/device (OpenCL allows multiple queues per
    // context) - reserved for DXBC7Compressor's background thread.
    cl_command_queue computeQueue;
    // Atomic (not a plain bool): ensureInit()'s fast-path check reads this
    // with no lock for speed. The actual init transition is fully serialized
    // by mInitMutex inside init(); this only makes the cheap "already done"
    // read safe lock-free.
    std::atomic<bool> initialized;

    // Guards the init()/ensureInit() check-then-set.
    std::mutex mInitMutex;
};

// The single shared KVOpenCL instance (defined in kvopencl.cpp)
extern KVOpenCL gCL;

#endif // KVOPENCL_HPP

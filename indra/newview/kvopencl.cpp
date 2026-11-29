/**
 * @file kvopencl.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvopencl.h"

// ============================================================
//  The single shared instance
//  DXBC7Compressor (BC7 texture compression) reaches it from a background thread; it is defined here, with the class.
// ============================================================
KVOpenCL gCL;

// ============================================================
//  Constructor / Destructor
// ============================================================
KVOpenCL::KVOpenCL()
    : platform(nullptr),
    device(nullptr),
    context(nullptr),
    queue(nullptr),
    computeQueue(nullptr),
    initialized(false)
{
}


KVOpenCL::~KVOpenCL()
{
    if (queue)        clReleaseCommandQueue(queue);
    if (computeQueue) clReleaseCommandQueue(computeQueue);
    if (context)      clReleaseContext(context);
}

// ============================================================
//  Internal helpers
// ============================================================
bool KVOpenCL::ensureInit()
{
    // `initialized` is atomic so this fast-path read stays lock-free;
    // init() owns mInitMutex for the actual one-time setup.
    if (!initialized.load(std::memory_order_acquire))
        return init();
    return true;
}

// ============================================================
//  Init OpenCL
// ============================================================
bool KVOpenCL::init()
{
    // Lock guards the one-time context/queue creation below — DXBC7Compressor's
    // background thread can reach init() via ensureInit(), so re-check under
    // the lock in case two threads both lost the atomic fast-path race above.
    std::lock_guard<std::mutex> lock(mInitMutex);
    if (initialized.load(std::memory_order_relaxed)) return true;

    cl_int err;

    // Platform
    err = clGetPlatformIDs(1, &platform, nullptr);
    if (err != CL_SUCCESS) return false;

    // Device
    err = clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 1, &device, nullptr);
    if (err != CL_SUCCESS) return false;

    // No current GL context for wglGetCurrentContext()/wglGetCurrentDC() to
    // reference, and no caller needs GL-CL interop. GL-sharing properties
    // would make clCreateContext() fail outright here.
    cl_context_properties props[] = {
        CL_CONTEXT_PLATFORM, (cl_context_properties)platform,
        0
    };

    context = clCreateContext(props, 1, &device, nullptr, nullptr, &err);
    if (!context || err != CL_SUCCESS) return false;

    // Queue
    queue = clCreateCommandQueue(context, device, 0, &err);
    if (!queue || err != CL_SUCCESS) return false;

    // Second queue, same context/device, reserved for DXBC7Compressor's
    // background-thread use (see getComputeQueue()). Created once here,
    // under mInitMutex; never touched again after init() returns, so
    // reading it from any thread afterward is safe.
    computeQueue = clCreateCommandQueue(context, device, 0, &err);
    if (!computeQueue || err != CL_SUCCESS) return false;

    initialized.store(true, std::memory_order_release);
    return true;
}

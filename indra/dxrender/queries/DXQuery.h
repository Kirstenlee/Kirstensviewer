/**
 * @file DXQuery.h
 * @brief D3D11 event query used as a GPU fence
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

// D3D11 equivalent of a GL fence sync object (glFenceSync/glClientWaitSync/
// glDeleteSync) - tracks when the GPU has actually finished executing up to
// a given point in the command stream, as opposed to just CPU submission.
// Deliberately mirrors GL's manual-handle-lifetime style (create/poll/
// release on a raw opaque handle) rather than RAII, since callers already
// track fence lifetime themselves in a queue (see LLViewerStats::
// notifyFrameSubmitted()/checkGPUFrameCompletion() - real GPU-completion-
// based FPS/frametime telemetry).
class DXQuery
{
public:
    // Creates a new D3D11 event query and issues it (End()) at the current
    // point in the command stream. Returns nullptr on failure (device lost,
    // out of memory, etc.) - non-fatal, caller should just skip tracking
    // this frame.
    static ID3D11Query* issue();

    // Non-blocking check: true once the GPU has completed everything up to
    // and including the matching issue() call. False either means "not
    // signaled yet" or "invalid handle" - callers poll this once per frame
    // rather than stalling the CPU waiting on the GPU.
    static bool isComplete(ID3D11Query* query);

    // Releases a handle returned by issue(). Safe to call with nullptr.
    static void release(ID3D11Query* query);

    // S24 : destroys the queries kept for reuse; called while the device is still alive at shutdown.
    static void clearPool();
};

/**
 * @file DXGpuTimer.h
 * @brief GPU frame and pass timing from D3D11 timestamp queries, polled without stalling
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

#include "stdtypes.h"

// +--------------------------------------------------------------------------+
// | DXGpuTimer - whole-frame GPU time and per-pass split                     |
// |                                                                          |
// | One disjoint query brackets a frame; plain timestamp queries mark pass   |
// | boundaries. A small ring of in-flight frames is polled with              |
// | D3D11_ASYNC_GETDATA_DONOTFLUSH, so results arrive 2-3 frames late and    |
// | nothing ever waits. Main thread only. Inactive by default: every call    |
// | site costs one inline static bool test and nothing else.                 |
// +--------------------------------------------------------------------------+

struct ID3D11Query;

// [S24] pass boundaries inside one frame; a marker that is never reached simply stays unset
enum class DXGpuMarker : U8
{
    FrameStart,
    ShadowsDone,
    GBufferDone,
    LightingDone,
    PostDone,
    FrameEnd,
    Count
};

// [S24] one completed GPU frame. pass_ms[k] is the time since the previous marker that was set
// (0 when marker k was not reached); pass_ms[0] is unused.
struct DXGpuFrame
{
    U32 index = 0;          // matches the tag taken by takeFrameTag() on the frame that issued it
    bool valid = false;     // false when the disjoint flag fired or a timestamp was unreadable
    F32 total_ms = 0.f;
    F32 pass_ms[(U32)DXGpuMarker::Count] = {};
};

class DXGpuTimer
{
public:
    // [S24] true while timing is on
    static bool active() { return sActive; }

    // [S24] turns timing on (queries are created lazily) or off (queries are released)
    static void setActive(bool on);

    // [S24] opens a frame at the first GPU work; a frame still open from before is closed first
    static void beginFrame() { if (sActive) beginFrameImpl(); }

    // [S24] stamps a pass boundary in the open frame; no-op when no frame is open
    static void mark(DXGpuMarker marker) { if (sFrameOpen) markImpl(marker); }

    // [S24] closes the open frame just before Present; no-op when no frame is open
    static void endFrame() { if (sFrameOpen) endFrameImpl(); }

    // [S24] oldest completed frame if its results are ready; false when none is ready yet
    static bool poll(DXGpuFrame& out);

    // [S24] the index of the frame opened since the last call (0 if none was), so one CPU frame record can
    // be paired with its GPU frame later
    static U32 takeFrameTag();

    // [S24] releases every query; called at device teardown
    static void releaseAll();

private:
    static void beginFrameImpl();
    static void markImpl(DXGpuMarker marker);
    static void endFrameImpl();

    static bool sActive;
    static bool sFrameOpen;
};

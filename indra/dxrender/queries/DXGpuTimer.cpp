/**
 * @file DXGpuTimer.cpp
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

#include "DXGpuTimer.h"
#include "DXDevice.h"

#include <d3d11.h>

// +--------------------------------------------------------------------------+
// | DXGpuTimer - GPU frame and pass timing                                   |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | FRAME CAPTURE | RESULTS                            |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE - the in-flight frame ring                                         |
// +--------------------------------------------------------------------------+

bool DXGpuTimer::sActive = false;
bool DXGpuTimer::sFrameOpen = false;

namespace
{
    constexpr U32 kSlots = 4;             // frames in flight; a frame that finds all busy is skipped
    constexpr U32 kMarkers = (U32)DXGpuMarker::Count;
    constexpr U32 kMaxPolls = 240;        // give up on a frame whose query never completes (device removed)

    // [S24] one frame's queries: a disjoint bracket plus a timestamp per marker
    struct Slot
    {
        ID3D11Query* disjoint = nullptr;
        ID3D11Query* stamp[kMarkers] = {};
        U32 mask = 0;                     // markers that were stamped
        U32 index = 0;
        U32 polls = 0;
    };

    Slot sSlots[kSlots];
    U32 sWrite = 0;                       // next slot to fill
    U32 sRead = 0;                        // oldest in-flight slot
    U32 sPending = 0;                     // in-flight (closed, not yet read) frames
    U32 sIssued = 0;                      // monotonic frame index
    U32 sFrameTag = 0;                    // index of the frame opened since takeFrameTag()

    // [S24] creates the slot's queries once; false when the device refuses
    bool ensureQueries(Slot& s)
    {
        if (s.disjoint)
        {
            return true;
        }
        ID3D11Device* device = gDXDevice.getDevice();
        if (!device)
        {
            return false;
        }
        D3D11_QUERY_DESC qd = {};
        qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
        if (FAILED(device->CreateQuery(&qd, &s.disjoint)))
        {
            s.disjoint = nullptr;
            return false;
        }
        qd.Query = D3D11_QUERY_TIMESTAMP;
        for (U32 m = 0; m < kMarkers; ++m)
        {
            if (FAILED(device->CreateQuery(&qd, &s.stamp[m])))
            {
                s.stamp[m] = nullptr;
                return false;
            }
        }
        return true;
    }

    // [S24] releases one slot's queries and clears its bookkeeping
    void releaseSlot(Slot& s)
    {
        if (s.disjoint)
        {
            s.disjoint->Release();
        }
        for (U32 m = 0; m < kMarkers; ++m)
        {
            if (s.stamp[m])
            {
                s.stamp[m]->Release();
            }
        }
        s = Slot();
    }
}

// [S24] on: queries are created lazily on the first frame; off: everything is released
void DXGpuTimer::setActive(bool on)
{
    if (on == sActive)
    {
        return;
    }
    if (!on)
    {
        releaseAll();
    }
    sActive = on;
}

// [S24] drops every query and resets the ring; safe to call repeatedly and at device teardown
void DXGpuTimer::releaseAll()
{
    sFrameOpen = false;
    for (Slot& s : sSlots)
    {
        releaseSlot(s);
    }
    sWrite = sRead = sPending = 0;
    sFrameTag = 0;
}

// +--------------------------------------------------------------------------+
// | FRAME CAPTURE - begin, mark, end                                         |
// +--------------------------------------------------------------------------+

// [S24] opens the next free slot: the disjoint bracket begins and the start timestamp is stamped
void DXGpuTimer::beginFrameImpl()
{
    if (sFrameOpen)
    {
        endFrameImpl(); // an early-out path skipped swap(): close the frame it left open
    }
    sFrameTag = 0;
    ID3D11DeviceContext* ctx = gDXDevice.getContext();
    if (!ctx || sPending >= kSlots)
    {
        return; // every slot is still in flight: skip this frame rather than wait
    }
    Slot& s = sSlots[sWrite];
    if (!ensureQueries(s))
    {
        return;
    }
    ctx->Begin(s.disjoint);
    ctx->End(s.stamp[(U32)DXGpuMarker::FrameStart]);
    s.mask = 1u << (U32)DXGpuMarker::FrameStart;
    s.index = ++sIssued;
    s.polls = 0;
    sFrameTag = s.index;
    sFrameOpen = true;
}

// [S24] stamps one pass boundary in the open frame
void DXGpuTimer::markImpl(DXGpuMarker marker)
{
    ID3D11DeviceContext* ctx = gDXDevice.getContext();
    Slot& s = sSlots[sWrite];
    if (!ctx || !s.stamp[(U32)marker])
    {
        return;
    }
    ctx->End(s.stamp[(U32)marker]);
    s.mask |= 1u << (U32)marker;
}

// [S24] stamps FrameEnd, closes the disjoint bracket and sends the slot in flight
void DXGpuTimer::endFrameImpl()
{
    markImpl(DXGpuMarker::FrameEnd);
    ID3D11DeviceContext* ctx = gDXDevice.getContext();
    Slot& s = sSlots[sWrite];
    if (ctx && s.disjoint)
    {
        ctx->End(s.disjoint);
        sWrite = (sWrite + 1) % kSlots;
        ++sPending;
    }
    sFrameOpen = false;
}

// +--------------------------------------------------------------------------+
// | RESULTS - non-blocking polling and frame pairing                         |
// +--------------------------------------------------------------------------+

// [S24] reads the oldest in-flight frame if the GPU has finished it; never waits
bool DXGpuTimer::poll(DXGpuFrame& out)
{
    ID3D11DeviceContext* ctx = gDXDevice.getContext();
    if (!ctx || sPending == 0)
    {
        return false;
    }
    Slot& s = sSlots[sRead];

    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
    const HRESULT hr = ctx->GetData(s.disjoint, &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH);
    if (hr != S_OK)
    {
        if (++s.polls < kMaxPolls)
        {
            return false;
        }
        // never completed: report the frame as invalid and free the slot
        out = DXGpuFrame();
        out.index = s.index;
    }
    else
    {
        out = DXGpuFrame();
        out.index = s.index;
        out.valid = !disjoint.Disjoint && disjoint.Frequency > 0;

        UINT64 t[kMarkers] = {};
        for (U32 m = 0; m < kMarkers && out.valid; ++m)
        {
            if (s.mask & (1u << m))
            {
                out.valid = ctx->GetData(s.stamp[m], &t[m], sizeof(UINT64), 0) == S_OK;
            }
        }
        if (out.valid)
        {
            const F64 to_ms = 1000.0 / (F64)disjoint.Frequency;
            U32 prev = (U32)DXGpuMarker::FrameStart;
            for (U32 m = 1; m < kMarkers; ++m)
            {
                if ((s.mask & (1u << m)) && t[m] >= t[prev])
                {
                    out.pass_ms[m] = (F32)((F64)(t[m] - t[prev]) * to_ms);
                    prev = m;
                }
            }
            const U32 end = (U32)DXGpuMarker::FrameEnd;
            if (s.mask & (1u << end))
            {
                out.total_ms = (F32)((F64)(t[end] - t[(U32)DXGpuMarker::FrameStart]) * to_ms);
            }
            else
            {
                out.valid = false;
            }
        }
    }

    sRead = (sRead + 1) % kSlots;
    --sPending;
    return true;
}

// [S24] hands the new frame's index to the one CPU record that describes it, then forgets it
U32 DXGpuTimer::takeFrameTag()
{
    const U32 tag = sFrameTag;
    sFrameTag = 0;
    return tag;
}
